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

void EventEffect::Validate() const
{
  if (!std::isfinite(tempDeltaC) || !std::isfinite(precipScale) || precipScale < 0.0 || !std::isfinite(treasuryDelta) || !std::isfinite(cultureDelta)
      || !std::isfinite(customMetricDelta))
    throw std::invalid_argument("EventEffect values must be finite and precipScale >= 0");
}

void EventCatalog::Validate() const
{
  std::unordered_set<std::string> seenIds;
  for (const auto& r : rules)
  {
    if (r.id.empty() || r.era.empty() || r.category.empty())
      throw std::invalid_argument("EventRule id, era and category must not be empty");
    if (!seenIds.insert(r.id).second)
      throw std::invalid_argument("Duplicate EventRule id: " + r.id);
    if (r.era != "*" && r.era != "biosphere" && r.era != "civilization" && r.era != "equilibrium")
      throw std::invalid_argument("Unsupported EventRule era '" + r.era + "' on rule: " + r.id);
    if (r.cooldownSteps < 0)
      throw std::invalid_argument("EventRule cooldownSteps must be >= 0 for: " + r.id);
    if (!std::isfinite(r.probability) || r.probability <= 0.0 || r.probability > 1.0)
      throw std::invalid_argument("EventRule probability must be in (0, 1] for: " + r.id);
    r.when.Validate();
    r.effect.Validate();
  }
}

std::vector<FiredEvent> EvaluateEventRules(const EventCatalog& catalog,
                                           std::string_view era,
                                           double timeValue,
                                           int stepIndex,
                                           int cell,
                                           int factionId,
                                           const ConditionContext& ctx,
                                           std::unordered_map<std::string, int>& lastFiredStep,
                                           double randomUnit01)
{
  std::vector<size_t> order(catalog.rules.size());
  std::iota(order.begin(), order.end(), 0);
  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return catalog.rules[a].priority > catalog.rules[b].priority; });

  const double unit = std::clamp(randomUnit01, 0.0, 0.999999999999);
  std::vector<FiredEvent> fired;
  for (size_t idx : order)
  {
    const auto& r = catalog.rules[idx];
    if (r.era != "*" && r.era != era)
      continue;
    if (const auto it = lastFiredStep.find(r.id); it != lastFiredStep.end())
    {
      if ((stepIndex - it->second) < r.cooldownSteps)
        continue;
    }
    if (!EvaluateCondition(r.when, ctx))
      continue;
    if (r.probability < 1.0 && unit >= r.probability)
      continue;
    lastFiredStep[r.id] = stepIndex;
    fired.push_back({ r.id, std::string(era), r.category, timeValue, cell, factionId, r.summary.empty() ? r.id : r.summary });
  }
  return fired;
}

EventCatalog DefaultEventCatalog()
{
  EventCatalog cat;
  cat.rules = {
    { "bio_volcanic_cooling",
      "biosphere",
      "VolcanicWinter",
      30,
      6,
      0.55,
      { { { "mean_temp_c", CompareOp::Greater, 9.0 } }, {}, {}, true },
      "Large igneous province sulfur pulse cools surface briefly",
      { -0.9, 1.04, 0.0, 0.0, "aerosol_pulses", 1.0 } },
    { "bio_pluvial_surge",
      "biosphere",
      "MegaFlood",
      20,
      5,
      0.65,
      { { { "mean_precip_m_yr", CompareOp::GreaterEqual, 0.72 } }, {}, {}, true },
      "Orbital monsoon surge drives basin-scale megaflooding",
      { 0.0, 1.08, 0.0, 0.0, "pluvial_surges", 1.0 } },
    { "civ_arid_famine",
      "civilization",
      "ClimateFamine",
      25,
      6,
      0.65,
      { { { "min_precip_m_yr", CompareOp::Less, 0.45 }, { "settled_fraction", CompareOp::Greater, 0.03 } }, {}, {}, true },
      "Prolonged dry spell strains regional granaries",
      { 0.0, 1.0, -25.0, 0.0, "famine_shocks", 1.0 } },
    { "civ_industrial_boom",
      "civilization",
      "Industrialization",
      20,
      10,
      1.0,
      { { { "progress", CompareOp::GreaterEqual, 0.72 }, { "settled_fraction", CompareOp::Greater, 0.08 } }, {}, {}, true },
      "Rail and coal metallurgy network sparks industrial expansion",
      { 0.0, 1.0, 120.0, 15.0, "industrial_booms", 1.0 } },
    { "eq_harvest_shock",
      "equilibrium",
      "TradeShock",
      20,
      18,
      0.75,
      { { { "mean_land_soil_moisture", CompareOp::Less, 0.65 } }, {}, {}, true },
      "Dry-season soil moisture deficit tightens commodity trade balance",
      { 0.0, 1.0, 0.0, 0.0, "trade_shocks", 1.0 } },
  };
  cat.Validate();
  return cat;
}
} // namespace Derivia::Geo
