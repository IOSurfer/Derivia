#pragma once

#include "DeriviaCore/LifeSim/LifeEngine.hpp"

#include <map>
#include <string>
#include <vector>

namespace Derivia::LifeSim
{

struct EmergenceReport
{
  double interaction_score = 0.0;
  double event_richness_score = 0.0;
  double wish_score = 0.0;
  double skill_score = 0.0;
  double relationship_score = 0.0;
  double recurrent_nonbasic_score = 0.0;

  double realism_multiplier = 1.0;
  double composite_score = 0.0;

  // Diagnostic telemetry
  int days = 0;
  double avg_meals_per_sim_day = 0.0;
  double avg_sleep_hrs_per_sim_day = 0.0;
  double social_per_day = 0.0;
  int total_collapses = 0;
  int distinct_nonbasic_types = 0;
  int recurrent_nonbasic_types = 0;
  int total_wishes_fulfilled = 0;
  int long_wishes_fulfilled = 0;
  int total_skill_levels_gained = 0;
  int developed_pairs = 0;
  int friendship_milestones = 0;
  int romance_milestones = 0;
  int move_ins = 0;
  int room_expansions = 0;
  double max_action_share = 0.0;
  double category_entropy = 0.0;

  std::map<std::string, int> nonbasic_event_counts;
  std::vector<std::string> warnings;
};

class LifeScorer
{
public:
  static EmergenceReport EvaluateRun(const LifeEngine& engine);
  static EmergenceReport AverageReports(const std::vector<EmergenceReport>& reports);
  static std::string FormatReport(const EmergenceReport& report);
};

} // namespace Derivia::LifeSim
