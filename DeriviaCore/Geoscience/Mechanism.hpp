#pragma once
#include <algorithm>
#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace Derivia::Geo
{
/// Comparison operator used by declarative metric predicates.
enum class CompareOp
{
  Less,
  LessEqual,
  Greater,
  GreaterEqual,
  Equal,
  NotEqual,
  InRange
};

/// Predicate comparing a named numeric metric against threshold(s).
struct MetricPredicate
{
  std::string metric;
  CompareOp op = CompareOp::GreaterEqual;
  double value = 0.0;
  double maxValue = 0.0;
};

/// Predicate testing presence or absence of a named discrete tag.
struct TagPredicate
{
  std::string tag;
  bool expected = true;
};

/// Composable multi-condition rule supporting AND/OR groups of metrics, tags and child specs.
struct ConditionSpec
{
  std::vector<MetricPredicate> metrics;
  std::vector<TagPredicate> tags;
  std::vector<ConditionSpec> children;
  bool matchAll = true;

  /// Validate finite thresholds and non-empty predicate keys recursively.
  void Validate() const;
};

/// Read-only lookup interface supplying runtime metrics and tags to conditions and state machines.
struct ConditionContext
{
  std::function<bool(std::string_view, double&)> lookupMetric;
  std::function<bool(std::string_view)> hasTag;
};

/// Convenience map-backed ConditionContext owner for callers and tests.
struct MapConditionContext
{
  std::unordered_map<std::string, double> metrics;
  std::unordered_set<std::string> tags;

  /// Return a non-owning ConditionContext view bound to this container's lifetime.
  ConditionContext View() const;
};

/// Evaluate a ConditionSpec against ctx; an empty ConditionSpec always evaluates to true.
bool EvaluateCondition(const ConditionSpec& spec, const ConditionContext& ctx);

/// Declarative transition rule inside a finite state machine.
struct StateTransitionRule
{
  std::string id;
  std::string fromState; ///< Empty string or "*" matches any current state.
  std::string toState;
  int priority = 0;         ///< Higher priority evaluates earlier; ties preserve order.
  double probability = 1.0; ///< Fire probability in (0.0, 1.0] once condition passes.
  ConditionSpec when;
  std::string eventTag;
};

/// Data-driven finite state machine specification.
struct StateMachineSpec
{
  std::string id;
  std::string initialState;
  std::vector<std::string> states;
  std::vector<StateTransitionRule> transitions;

  /// Validate non-empty id, valid state membership, unique rule ids and finite transition predicates.
  void Validate() const;
};

/// Outcome returned by StepStateMachine.
struct TransitionResult
{
  bool transitioned = false;
  std::string nextState;
  std::string ruleId;
  std::string eventTag;
};

/// Evaluate matching rules by descending priority and return the next state and triggered rule metadata.
TransitionResult StepStateMachine(const StateMachineSpec& sm, std::string_view currentState, const ConditionContext& ctx, double randomUnit01 = 0.0);

/// Non-templated deterministic topological sort (Kahn algorithm preserving registration tie-break order).
std::vector<int> TopologicalSortNodes(const std::vector<std::string>& ids, const std::vector<std::vector<std::string>>& deps);

/// Additive/multiplicative state mutation applied when an EventRule triggers.
struct EventEffect
{
  double tempDeltaC = 0.0;
  double precipScale = 1.0;
  double treasuryDelta = 0.0;
  double cultureDelta = 0.0;
  std::string customMetricKey;
  double customMetricDelta = 0.0;

  /// Validate finite parameters and non-negative precipitation multiplier.
  void Validate() const;
};

/// Data- and condition-driven custom simulation event rule evaluated across multi-era pipelines.
struct EventRule
{
  std::string id;
  std::string era = "*"; ///< Target era ("biosphere", "civilization", "equilibrium") or "*" for any.
  std::string category = "Custom";
  int priority = 0;         ///< Higher priority evaluates earlier; ties preserve declaration order.
  int cooldownSteps = 1;    ///< Minimum step gap before the same rule may trigger again.
  double probability = 1.0; ///< Fire probability in (0.0, 1.0] once condition and cooldown pass.
  ConditionSpec when;
  std::string summary;
  EventEffect effect;
};

/// Validated collection of declarative EventRule triggers.
struct EventCatalog
{
  std::vector<EventRule> rules;

  /// Validate unique rule ids, eras, cooldowns, probabilities, conditions and effects.
  void Validate() const;
};

/// Emitted event instance recorded when an EventRule fires during an era step.
struct FiredEvent
{
  std::string ruleId;
  std::string era;
  std::string category;
  double timeValue = 0.0;
  int cell = 0;
  int factionId = -1;
  std::string summary;
};

/// Evaluate all enabled EventRule entries for an era step against ctx and update cooldown tracking.
std::vector<FiredEvent> EvaluateEventRules(const EventCatalog& catalog,
                                           std::string_view era,
                                           double timeValue,
                                           int stepIndex,
                                           int cell,
                                           int factionId,
                                           const ConditionContext& ctx,
                                           std::unordered_map<std::string, int>& lastFiredStep,
                                           double randomUnit01 = 0.0);

/// Built-in cross-era event catalog matching Data/events.json.
EventCatalog DefaultEventCatalog();

/// Decoupled simulation mechanism node scheduled inside MechanismGraph<StateT>.
template <typename StateT>
struct MechanismNode
{
  std::string id;
  std::vector<std::string> dependsOn;
  std::vector<std::string> reads;
  std::vector<std::string> writes;
  bool enabled = true;
  std::function<bool(const StateT&, double dt)> guard;
  std::function<void(StateT&, double dt)> execute;
};

/// Topological DAG scheduler executing registered MechanismNode<StateT> instances cleanly in dependency order.
template <typename StateT>
class MechanismGraph
{
public:
  /// Register a new mechanism node; rejects empty/duplicate ids or empty execute callbacks.
  void Register(MechanismNode<StateT> node)
  {
    if (node.id.empty())
      throw std::invalid_argument("MechanismNode id must not be empty");
    if (!node.execute)
      throw std::invalid_argument("MechanismNode execute callback must not be empty: " + node.id);
    if (Has(node.id))
      throw std::invalid_argument("Duplicate MechanismNode id: " + node.id);
    nodes_.push_back(std::move(node));
  }

  /// Replace an existing node sharing the same id, or throw if not found.
  void Replace(MechanismNode<StateT> node)
  {
    if (node.id.empty())
      throw std::invalid_argument("MechanismNode id must not be empty");
    if (!node.execute)
      throw std::invalid_argument("MechanismNode execute callback must not be empty: " + node.id);
    for (auto& existing : nodes_)
    {
      if (existing.id == node.id)
      {
        existing = std::move(node);
        return;
      }
    }
    throw std::invalid_argument("Unknown MechanismNode id for Replace: " + node.id);
  }

  /// Remove a registered node by id, or throw if not found.
  void Remove(std::string_view id)
  {
    for (auto it = nodes_.begin(); it != nodes_.end(); ++it)
    {
      if (it->id == id)
      {
        nodes_.erase(it);
        return;
      }
    }
    throw std::invalid_argument("Unknown MechanismNode id for Remove: " + std::string(id));
  }

  /// Enable or disable an existing node by id.
  void SetEnabled(std::string_view id, bool enabled)
  {
    for (auto& n : nodes_)
    {
      if (n.id == id)
      {
        n.enabled = enabled;
        return;
      }
    }
    throw std::invalid_argument("Unknown MechanismNode id for SetEnabled: " + std::string(id));
  }

  /// Return true if a node with id is registered.
  bool Has(std::string_view id) const
  {
    for (const auto& n : nodes_)
      if (n.id == id)
        return true;
    return false;
  }

  /// Return all registered node pointers in registration order.
  const std::vector<MechanismNode<StateT>>& Nodes() const { return nodes_; }

  /// Compute deterministic topological execution order, throwing on missing dependencies or cycles.
  std::vector<std::string> ExecutionOrder() const
  {
    const std::vector<int> order = ComputeOrderIndices();
    std::vector<std::string> ids;
    ids.reserve(order.size());
    for (int idx : order)
      ids.push_back(nodes_[static_cast<size_t>(idx)].id);
    return ids;
  }

  /// Validate that all dependencies exist and the dependency graph is acyclic.
  void Validate() const { (void)ComputeOrderIndices(); }

  /// Execute enabled nodes whose optional guard passes in deterministic topological order.
  void Execute(StateT& state, double dt) const
  {
    const std::vector<int> order = ComputeOrderIndices();
    for (int idx : order)
    {
      const auto& n = nodes_[static_cast<size_t>(idx)];
      if (!n.enabled)
        continue;
      if (n.guard && !n.guard(state, dt))
        continue;
      n.execute(state, dt);
    }
  }

private:
  std::vector<int> ComputeOrderIndices() const
  {
    std::vector<std::string> ids;
    std::vector<std::vector<std::string>> deps;
    ids.reserve(nodes_.size());
    deps.reserve(nodes_.size());
    for (const auto& n : nodes_)
    {
      ids.push_back(n.id);
      deps.push_back(n.dependsOn);
    }
    return TopologicalSortNodes(ids, deps);
  }

  std::vector<MechanismNode<StateT>> nodes_;
};
} // namespace Derivia::Geo
