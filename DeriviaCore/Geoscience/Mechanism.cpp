#include "Mechanism.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <queue>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace Derivia::Geo
{
namespace
{
bool EvalMetric(const MetricPredicate& pred, const ConditionContext& ctx)
{
  if (!ctx.lookupMetric)
    return false;
  double v = 0.0;
  if (!ctx.lookupMetric(pred.metric, v) || !std::isfinite(v))
    return false;
  switch (pred.op)
  {
    case CompareOp::Less: return v < pred.value;
    case CompareOp::LessEqual: return v <= pred.value;
    case CompareOp::Greater: return v > pred.value;
    case CompareOp::GreaterEqual: return v >= pred.value;
    case CompareOp::Equal: return std::abs(v - pred.value) <= 1e-12;
    case CompareOp::NotEqual: return std::abs(v - pred.value) > 1e-12;
    case CompareOp::InRange: return v >= pred.value && v <= pred.maxValue;
  }
  return false;
}

bool EvalTag(const TagPredicate& pred, const ConditionContext& ctx)
{
  const bool present = ctx.hasTag ? ctx.hasTag(pred.tag) : false;
  return present == pred.expected;
}
} // namespace

void ConditionSpec::Validate() const
{
  for (const auto& m : metrics)
  {
    if (m.metric.empty())
      throw std::invalid_argument("MetricPredicate metric key must not be empty");
    if (!std::isfinite(m.value) || !std::isfinite(m.maxValue))
      throw std::invalid_argument("MetricPredicate threshold must be finite for: " + m.metric);
    if (m.op == CompareOp::InRange && m.value > m.maxValue)
      throw std::invalid_argument("MetricPredicate InRange requires value <= maxValue for: " + m.metric);
  }
  for (const auto& t : tags)
  {
    if (t.tag.empty())
      throw std::invalid_argument("TagPredicate tag must not be empty");
  }
  for (const auto& c : children)
    c.Validate();
}

ConditionContext MapConditionContext::View() const
{
  ConditionContext ctx;
  ctx.lookupMetric = [this](std::string_view key, double& out) -> bool
  {
    const auto it = metrics.find(std::string(key));
    if (it == metrics.end())
      return false;
    out = it->second;
    return true;
  };
  ctx.hasTag = [this](std::string_view tag) -> bool { return tags.find(std::string(tag)) != tags.end(); };
  return ctx;
}

bool EvaluateCondition(const ConditionSpec& spec, const ConditionContext& ctx)
{
  const size_t totalTerms = spec.metrics.size() + spec.tags.size() + spec.children.size();
  if (totalTerms == 0)
    return true;

  if (spec.matchAll)
  {
    for (const auto& m : spec.metrics)
      if (!EvalMetric(m, ctx))
        return false;
    for (const auto& t : spec.tags)
      if (!EvalTag(t, ctx))
        return false;
    for (const auto& c : spec.children)
      if (!EvaluateCondition(c, ctx))
        return false;
    return true;
  }

  for (const auto& m : spec.metrics)
    if (EvalMetric(m, ctx))
      return true;
  for (const auto& t : spec.tags)
    if (EvalTag(t, ctx))
      return true;
  for (const auto& c : spec.children)
    if (EvaluateCondition(c, ctx))
      return true;
  return false;
}

void StateMachineSpec::Validate() const
{
  if (id.empty())
    throw std::invalid_argument("StateMachineSpec id must not be empty");
  if (states.empty())
    throw std::invalid_argument("StateMachineSpec must declare at least one state: " + id);

  std::unordered_set<std::string> stateSet;
  for (const auto& s : states)
  {
    if (s.empty() || s == "*")
      throw std::invalid_argument("Invalid state name in StateMachineSpec: " + id);
    if (!stateSet.insert(s).second)
      throw std::invalid_argument("Duplicate state name '" + s + "' in StateMachineSpec: " + id);
  }
  if (stateSet.find(initialState) == stateSet.end())
    throw std::invalid_argument("StateMachineSpec initialState '" + initialState + "' is not declared in states");

  std::unordered_set<std::string> ruleIds;
  for (const auto& r : transitions)
  {
    if (r.id.empty())
      throw std::invalid_argument("StateTransitionRule id must not be empty in " + id);
    if (!ruleIds.insert(r.id).second)
      throw std::invalid_argument("Duplicate StateTransitionRule id '" + r.id + "' in " + id);
    if (!r.fromState.empty() && r.fromState != "*" && stateSet.find(r.fromState) == stateSet.end())
      throw std::invalid_argument("StateTransitionRule fromState '" + r.fromState + "' not declared in " + id);
    if (stateSet.find(r.toState) == stateSet.end())
      throw std::invalid_argument("StateTransitionRule toState '" + r.toState + "' not declared in " + id);
    if (!std::isfinite(r.probability) || r.probability <= 0.0 || r.probability > 1.0)
      throw std::invalid_argument("StateTransitionRule probability must be in (0, 1] for rule: " + r.id);
    r.when.Validate();
  }
}

TransitionResult StepStateMachine(const StateMachineSpec& sm, std::string_view currentState, const ConditionContext& ctx, double randomUnit01)
{
  std::vector<size_t> order(sm.transitions.size());
  std::iota(order.begin(), order.end(), 0);
  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return sm.transitions[a].priority > sm.transitions[b].priority; });

  const double unit = std::clamp(randomUnit01, 0.0, 0.999999999999);
  for (size_t idx : order)
  {
    const auto& r = sm.transitions[idx];
    const bool fromMatches = r.fromState.empty() || r.fromState == "*" || r.fromState == currentState;
    if (!fromMatches)
      continue;
    if (!EvaluateCondition(r.when, ctx))
      continue;
    if (r.probability < 1.0 && unit >= r.probability)
      continue;
    return { true, r.toState, r.id, r.eventTag };
  }
  return { false, std::string(currentState), {}, {} };
}

std::vector<int> TopologicalSortNodes(const std::vector<std::string>& ids, const std::vector<std::vector<std::string>>& deps)
{
  const int n = static_cast<int>(ids.size());
  if (static_cast<int>(deps.size()) != n)
    throw std::invalid_argument("TopologicalSortNodes id/dependency array size mismatch");

  std::unordered_map<std::string, int> indexOf;
  indexOf.reserve(ids.size());
  for (int i = 0; i < n; ++i)
    indexOf.emplace(ids[static_cast<size_t>(i)], i);

  std::vector<std::vector<int>> outgoing(static_cast<size_t>(n));
  std::vector<int> indegree(static_cast<size_t>(n), 0);

  for (int i = 0; i < n; ++i)
  {
    std::unordered_set<int> seenDeps;
    for (const auto& depId : deps[static_cast<size_t>(i)])
    {
      const auto it = indexOf.find(depId);
      if (it == indexOf.end())
        throw std::invalid_argument("Missing mechanism dependency '" + depId + "' required by '" + ids[static_cast<size_t>(i)] + "'");
      const int depIdx = it->second;
      if (depIdx == i)
        throw std::invalid_argument("Self-dependency detected on mechanism node: " + ids[static_cast<size_t>(i)]);
      if (seenDeps.insert(depIdx).second)
      {
        outgoing[static_cast<size_t>(depIdx)].push_back(i);
        ++indegree[static_cast<size_t>(i)];
      }
    }
  }

  // Min-heap on registration index breaks ties deterministically in registration order.
  std::priority_queue<int, std::vector<int>, std::greater<int>> ready;
  for (int i = 0; i < n; ++i)
    if (indegree[static_cast<size_t>(i)] == 0)
      ready.push(i);

  std::vector<int> order;
  order.reserve(static_cast<size_t>(n));
  while (!ready.empty())
  {
    const int u = ready.top();
    ready.pop();
    order.push_back(u);
    for (int v : outgoing[static_cast<size_t>(u)])
      if (--indegree[static_cast<size_t>(v)] == 0)
        ready.push(v);
  }

  if (static_cast<int>(order.size()) != n)
    throw std::invalid_argument("Cycle detected in MechanismGraph");
  return order;
}
} // namespace Derivia::Geo
