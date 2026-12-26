#include "DeriviaCore/LifeSim/LifeScorer.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace Derivia::LifeSim
{

EmergenceReport LifeScorer::EvaluateRun(const LifeEngine& engine)
{
  EmergenceReport r;
  r.days = std::max(1, engine.CurrentDay());
  const double days_d = static_cast<double>(r.days);
  const int hh_cnt = std::max(1, engine.HouseholdCount());

  std::map<std::string, int> cat_counts;
  int total_nonbasic = 0;
  int social_events = 0;
  int group_or_visitor_social = 0;

  for (const auto& ev : engine.Events())
  {
    if (ev.is_basic)
    {
      continue;
    }
    ++total_nonbasic;
    r.nonbasic_event_counts[ev.type] += 1;
    cat_counts[ev.category] += 1;
    if (ev.category == "social" || ev.category == "relationship")
    {
      ++social_events;
      if (ev.type == "GroupTeaSalon" || ev.type == "VisitorMovedIn" || ev.type == "SocialMentor" || ev.target_sim_id >= 4 || ev.actor_id >= 4)
      {
        ++group_or_visitor_social;
      }
    }
    if (ev.type == "RelationshipMilestone")
    {
      ++r.friendship_milestones;
    }
    if (ev.type == "RomanceMilestone")
    {
      ++r.romance_milestones;
    }
  }

  r.distinct_nonbasic_types = static_cast<int>(r.nonbasic_event_counts.size());
  for (const auto& [k, cnt] : r.nonbasic_event_counts)
  {
    if (cnt >= 2)
    {
      ++r.recurrent_nonbasic_types;
    }
  }

  // Shannon entropy across non-basic categories
  double entropy = 0.0;
  if (total_nonbasic > 0)
  {
    for (const auto& [k, cnt] : cat_counts)
    {
      const double p = static_cast<double>(cnt) / static_cast<double>(total_nonbasic);
      if (p > 0.0)
      {
        entropy -= p * std::log2(p);
      }
    }
  }
  r.category_entropy = entropy;

  // Sim-level stats & realism checks
  double total_meals = 0.0;
  double total_sleep_hrs = 0.0;
  int skills_above_3 = 0;
  int total_sk_lv = 0;
  double max_share = 0.0;
  std::array<bool, 10> skill_touched{};

  for (const auto& s : engine.Sims())
  {
    if (!s.is_household)
    {
      continue;
    }
    total_meals += static_cast<double>(s.meals_eaten);
    total_sleep_hrs += static_cast<double>(s.sleep_ticks) / static_cast<double>(kTicksPerHour);
    r.total_collapses += s.collapse_count;
    r.total_wishes_fulfilled += s.wishes_fulfilled;
    r.long_wishes_fulfilled += s.long_wishes_fulfilled;
    r.total_skill_levels_gained += s.skills_leveled;
    for (int k = 0; k < 10; ++k)
    {
      const int lv = static_cast<int>(std::floor(s.skills[k]));
      total_sk_lv += lv;
      if (lv >= 4)
      {
        ++skills_above_3;
      }
      if (lv >= 1)
      {
        skill_touched[k] = true;
      }
    }
    int tot_t = 0;
    for (const auto& [at, tv] : s.action_ticks)
    {
      tot_t += tv;
    }
    if (tot_t > 0)
    {
      for (const auto& [at, tv] : s.action_ticks)
      {
        if (at == "object_use" || at == "work")
        {
          continue;
        }
        max_share = std::max(max_share, static_cast<double>(tv) / static_cast<double>(tot_t));
      }
    }
  }

  int skill_breadth = 0;
  for (bool b : skill_touched)
  {
    if (b)
    {
      ++skill_breadth;
    }
  }

  r.avg_meals_per_sim_day = total_meals / (days_d * hh_cnt);
  r.avg_sleep_hrs_per_sim_day = total_sleep_hrs / (days_d * hh_cnt);
  r.social_per_day = static_cast<double>(social_events) / days_d;
  r.max_action_share = max_share;
  r.move_ins = engine.MoveIns();
  r.room_expansions = engine.RoomExpansions();

  // Relationship breadth & depth
  int pairs_dev = 0;
  int rel_pts = 0;
  for (const auto& [k, rel] : engine.Relationships())
  {
    if (rel.interaction_count >= 2)
    {
      ++pairs_dev;
    }
    if (rel.status_tier >= RelationTier::Friend)
    {
      rel_pts += 2;
    }
    if (rel.status_tier >= RelationTier::GoodFriend)
    {
      rel_pts += 2;
    }
    if (rel.status_tier >= RelationTier::BestFriend)
    {
      rel_pts += 3;
    }
    if (rel.romantic_tier >= RomanticTier::RomanticInterest)
    {
      rel_pts += 3;
    }
    if (rel.romantic_tier >= RomanticTier::Partner)
    {
      rel_pts += 4;
    }
    if (rel.status_tier <= RelationTier::Rival)
    {
      rel_pts += 2;
    }
  }
  r.developed_pairs = pairs_dev;

  // --- 6 Axis Scores [0..100] (discriminative scale leaving clear optimization headroom) ---
  const double gv_ratio = (social_events > 0) ? (static_cast<double>(group_or_visitor_social) / static_cast<double>(social_events)) : 0.0;
  r.interaction_score = std::clamp(std::min(68.0, r.social_per_day * 3.8) + std::min(32.0, gv_ratio * 85.0), 0.0, 100.0);

  r.event_richness_score = std::clamp(std::min(56.0, r.distinct_nonbasic_types * 1.65) + std::min(44.0, r.category_entropy * 14.5), 0.0, 100.0);

  const double wish_rate = static_cast<double>(r.total_wishes_fulfilled) / (days_d * hh_cnt);
  r.wish_score = std::clamp(std::min(64.0, wish_rate * 34.0) + std::min(36.0, r.long_wishes_fulfilled * 1.6), 0.0, 100.0);

  r.skill_score = std::clamp(std::min(46.0, r.total_skill_levels_gained * 0.28) + std::min(28.0, skill_breadth * 2.5) + std::min(26.0, skills_above_3 * 1.15), 0.0, 100.0);

  r.relationship_score = std::clamp(std::min(34.0, pairs_dev * 1.05) + std::min(50.0, rel_pts * 0.50) + std::min(16.0, r.move_ins * 7.5), 0.0, 100.0);

  r.recurrent_nonbasic_score = std::clamp(r.recurrent_nonbasic_types * 2.95, 0.0, 100.0);

  // --- Realism Guardrails Multiplier ---
  double rm = 1.0;
  if (r.avg_meals_per_sim_day < 1.2)
  {
    rm *= 0.72;
    r.warnings.push_back("Meals/Sim/day too low (<1.2)");
  }
  else if (r.avg_meals_per_sim_day > 5.0)
  {
    rm *= 0.85;
    r.warnings.push_back("Meals/Sim/day too high (>5.0)");
  }
  if (r.avg_sleep_hrs_per_sim_day < 4.0)
  {
    rm *= 0.70;
    r.warnings.push_back("Sleep hrs/Sim/day too low (<4.0)");
  }
  else if (r.avg_sleep_hrs_per_sim_day > 11.5)
  {
    rm *= 0.80;
    r.warnings.push_back("Sleep hrs/Sim/day too high (>11.5)");
  }
  if (r.total_collapses > 2)
  {
    rm *= std::max(0.50, 1.0 - (r.total_collapses - 2) * 0.08);
    r.warnings.push_back("Too many exhaustion/hunger collapses");
  }
  if (engine.Funds() < -50 || engine.UnpaidBills() > 400)
  {
    rm *= 0.85;
    r.warnings.push_back("Household insolvency");
  }
  if (r.max_action_share > 0.45)
  {
    rm *= 0.78;
    r.warnings.push_back("Single non-basic action dominates >45% of time");
  }
  r.realism_multiplier = std::clamp(rm, 0.2, 1.0);

  const double weighted =
    r.interaction_score * 0.16 + r.event_richness_score * 0.18 + r.wish_score * 0.18 + r.skill_score * 0.14 + r.relationship_score * 0.18 + r.recurrent_nonbasic_score * 0.16;

  r.composite_score = weighted * r.realism_multiplier;
  return r;
}

EmergenceReport LifeScorer::AverageReports(const std::vector<EmergenceReport>& reports)
{
  EmergenceReport avg;
  avg.realism_multiplier = 0.0; // FIX: default member init is 1.0!
  if (reports.empty())
  {
    avg.realism_multiplier = 1.0;
    return avg;
  }
  const double n = static_cast<double>(reports.size());
  for (const auto& r : reports)
  {
    avg.interaction_score += r.interaction_score;
    avg.event_richness_score += r.event_richness_score;
    avg.wish_score += r.wish_score;
    avg.skill_score += r.skill_score;
    avg.relationship_score += r.relationship_score;
    avg.recurrent_nonbasic_score += r.recurrent_nonbasic_score;
    avg.realism_multiplier += r.realism_multiplier;
    avg.composite_score += r.composite_score;
    avg.days += r.days;
    avg.avg_meals_per_sim_day += r.avg_meals_per_sim_day;
    avg.avg_sleep_hrs_per_sim_day += r.avg_sleep_hrs_per_sim_day;
    avg.social_per_day += r.social_per_day;
    avg.total_collapses += r.total_collapses;
    avg.distinct_nonbasic_types += r.distinct_nonbasic_types;
    avg.recurrent_nonbasic_types += r.recurrent_nonbasic_types;
    avg.total_wishes_fulfilled += r.total_wishes_fulfilled;
    avg.long_wishes_fulfilled += r.long_wishes_fulfilled;
    avg.total_skill_levels_gained += r.total_skill_levels_gained;
    avg.developed_pairs += r.developed_pairs;
    avg.friendship_milestones += r.friendship_milestones;
    avg.romance_milestones += r.romance_milestones;
    avg.move_ins += r.move_ins;
    avg.room_expansions += r.room_expansions;
    avg.max_action_share += r.max_action_share;
    avg.category_entropy += r.category_entropy;
    for (const auto& [k, cnt] : r.nonbasic_event_counts)
    {
      avg.nonbasic_event_counts[k] += cnt;
    }
    for (const auto& w : r.warnings)
    {
      if (std::find(avg.warnings.begin(), avg.warnings.end(), w) == avg.warnings.end())
      {
        avg.warnings.push_back(w);
      }
    }
  }
  avg.interaction_score /= n;
  avg.event_richness_score /= n;
  avg.wish_score /= n;
  avg.skill_score /= n;
  avg.relationship_score /= n;
  avg.recurrent_nonbasic_score /= n;
  avg.realism_multiplier /= n;
  avg.composite_score /= n;
  avg.days = static_cast<int>(std::round(avg.days / n));
  avg.avg_meals_per_sim_day /= n;
  avg.avg_sleep_hrs_per_sim_day /= n;
  avg.social_per_day /= n;
  avg.total_collapses = static_cast<int>(std::round(avg.total_collapses / n));
  avg.distinct_nonbasic_types = static_cast<int>(std::round(avg.distinct_nonbasic_types / n));
  avg.recurrent_nonbasic_types = static_cast<int>(std::round(avg.recurrent_nonbasic_types / n));
  avg.total_wishes_fulfilled = static_cast<int>(std::round(avg.total_wishes_fulfilled / n));
  avg.long_wishes_fulfilled = static_cast<int>(std::round(avg.long_wishes_fulfilled / n));
  avg.total_skill_levels_gained = static_cast<int>(std::round(avg.total_skill_levels_gained / n));
  avg.developed_pairs = static_cast<int>(std::round(avg.developed_pairs / n));
  avg.friendship_milestones = static_cast<int>(std::round(avg.friendship_milestones / n));
  avg.romance_milestones = static_cast<int>(std::round(avg.romance_milestones / n));
  avg.move_ins = static_cast<int>(std::round(avg.move_ins / n));
  avg.room_expansions = static_cast<int>(std::round(avg.room_expansions / n));
  avg.max_action_share /= n;
  avg.category_entropy /= n;
  for (auto& [k, cnt] : avg.nonbasic_event_counts)
  {
    cnt = static_cast<int>(std::round(cnt / n));
  }
  return avg;
}

std::string LifeScorer::FormatReport(const EmergenceReport& r)
{
  std::ostringstream oss;
  oss << std::fixed << std::setprecision(2);
  oss << "=== DeriviaLifeSim Emergence Report (" << r.days << " days) ===\n";
  oss << "  COMPOSITE SCORE       : " << r.composite_score << " / 100  (Realism Mul: " << r.realism_multiplier << ")\n";
  oss << "  1. Interaction        : " << r.interaction_score << "  (" << r.social_per_day << " social/day)\n";
  oss << "  2. Event Richness     : " << r.event_richness_score << "  (" << r.distinct_nonbasic_types << " types, H=" << r.category_entropy << ")\n";
  oss << "  3. Wishes Fulfilled   : " << r.wish_score << "  (" << r.total_wishes_fulfilled << " total, " << r.long_wishes_fulfilled << " long-term)\n";
  oss << "  4. Skill Practice     : " << r.skill_score << "  (" << r.total_skill_levels_gained << " levels gained)\n";
  oss << "  5. Relationships      : " << r.relationship_score << "  (" << r.developed_pairs << " pairs, " << r.friendship_milestones << " friend / " << r.romance_milestones
      << " romance, " << r.move_ins << " move-ins)\n";
  oss << "  6. Recurrent NonBasic : " << r.recurrent_nonbasic_score << "  (" << r.recurrent_nonbasic_types << " types >= 2x)\n";
  oss << "  Realism: meals/sim/day=" << r.avg_meals_per_sim_day << ", sleep_hrs/sim/day=" << r.avg_sleep_hrs_per_sim_day << ", collapses=" << r.total_collapses
      << ", room_expansions=" << r.room_expansions << "\n";
  if (!r.warnings.empty())
  {
    oss << "  WARNINGS:";
    for (const auto& w : r.warnings)
    {
      oss << " [" << w << "]";
    }
    oss << "\n";
  }
  oss << "  Event counts (avg/run):\n";
  std::vector<std::pair<int, std::string>> sorted;
  for (const auto& [k, v] : r.nonbasic_event_counts)
  {
    sorted.emplace_back(v, k);
  }
  std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
  for (const auto& [cnt, name] : sorted)
  {
    oss << "    - " << name << ": " << cnt << "\n";
  }
  return oss.str();
}

} // namespace Derivia::LifeSim
