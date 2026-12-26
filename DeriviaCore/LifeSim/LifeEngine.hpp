#pragma once

#include "DeriviaCore/LifeSim/LifeCatalog.hpp"
#include "DeriviaCore/LifeSim/LifePolicyNet.hpp"
#include "DeriviaCore/LifeSim/LifeTypes.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <random>
#include <string>
#include <vector>

namespace Derivia::LifeSim
{

class LifeEngine
{
public:
  explicit LifeEngine(uint64_t seed = 101ULL, SimConfig cfg = {});

  void Reset(uint64_t seed);
  void SetConfig(const SimConfig& cfg) { cfg_ = cfg; }
  void SetPolicy(const LifePolicyNet* policy) { policy_ = policy; }

  void RunTicks(int ticks);
  void RunDays(int days);
  void StepTick();

  // Read-only accessors for scoring, tests, and replay inspection
  uint64_t Seed() const { return seed_; }
  int CurrentTick() const { return tick_; }
  int CurrentDay() const { return 1 + (tick_ / kTicksPerDay); }
  int CurrentHour() const { return (tick_ % kTicksPerDay) / kTicksPerHour; }
  int CurrentMinute() const { return (tick_ % kTicksPerHour) * kMinutesPerTick; }
  int Funds() const { return household_funds_; }
  int UnpaidBills() const { return unpaid_bills_; }
  int RoomExpansions() const { return room_expansions_; }
  int MoveIns() const { return move_ins_; }
  int VisitorsArrived() const { return visitors_arrived_; }

  const SimConfig& Config() const { return cfg_; }
  const LifeCatalog& Catalog() const { return catalog_; }
  const std::vector<RoomState>& Rooms() const { return rooms_; }
  const std::vector<WorldObject>& Objects() const { return objects_; }
  const std::vector<CraftedItem>& CraftedItems() const { return crafted_; }
  const std::array<int, static_cast<size_t>(MaterialId::Count)>& Materials() const { return materials_; }
  const std::vector<SimAgent>& Sims() const { return sims_; }
  const std::map<std::pair<int, int>, Relationship>& Relationships() const { return relationships_; }
  const std::vector<LifeEvent>& Events() const { return events_; }
  const std::vector<DailySnapshot>& Snapshots() const { return snapshots_; }

  Relationship GetRelationship(int a, int b) const;
  int HouseholdCount() const;
  int ActiveVisitorCount() const;
  double AverageMood() const;

  bool ExportReplayJson(const std::string& path) const;
  bool ExportChronicleMarkdown(const std::string& path) const;

private:
  struct CandidateAction
  {
    std::string action_type;
    std::string label;
    std::string detail_id;
    int target_object_id = -1;
    int target_sim_id = -1;
    int duration_ticks = 4;
    double score = 0.0;
    bool is_basic = false;
  };

  void SetupStarterHousehold();
  void PopulateDefaultSims();
  void EnsureWishes(SimAgent& sim);
  void GenerateWishForSim(SimAgent& sim, bool is_long_term);
  void AddMoodlet(SimAgent& sim, const std::string& id, const std::string& name, double delta, int minutes);
  void UpdateRoomScores();
  void UpdateMood(SimAgent& sim);
  void TickMotives(SimAgent& sim);
  void TickMoodlets(SimAgent& sim);
  void TickWorkShift(SimAgent& sim);
  void TickDayBoundary();
  void TriggerDailyRandomEvents();
  void CheckVisitorDepartures();
  void CompleteAction(SimAgent& sim);
  void ChooseNextAction(SimAgent& sim);

  void CompleteObjectUse(SimAgent& sim, const ActiveAction& act);
  void CompleteSocial(SimAgent& sim, const ActiveAction& act);
  void CompleteCraft(SimAgent& sim, const ActiveAction& act);
  void CompleteGather(SimAgent& sim);
  void CompleteRepairOrUpgrade(SimAgent& sim, const ActiveAction& act, bool is_upgrade);
  void CompleteClean(SimAgent& sim, const ActiveAction& act);
  void CompleteBuy(SimAgent& sim, const ActiveAction& act);
  void CompleteRemodel(SimAgent& sim, const ActiveAction& act);
  void CompleteSell(SimAgent& sim, const ActiveAction& act);
  void CompleteSwitchCareer(SimAgent& sim, const ActiveAction& act);
  void CompleteInviteVisitor(SimAgent& sim);

  void GrantSkillXp(SimAgent& sim, SkillId sk, double xp);
  void AdvanceWishProgress(SimAgent& sim, const std::string& tag, SkillId sk = SkillId::Count, int amount = 1);
  void CheckDynamicWishes(SimAgent& sim);
  void FulfillWish(SimAgent& sim, WishInstance& wish);
  void UpdateRelationshipTiers(SimAgent& a, SimAgent& b, Relationship& rel);
  Relationship& MutableRel(int a, int b);
  double TraitMotiveMul(const SimAgent& sim, MotiveId m) const;
  double TraitSkillMul(const SimAgent& sim, SkillId sk) const;
  double TraitSocialWeight(const SimAgent& sim) const;
  double TraitRomanceWeight(const SimAgent& sim) const;
  double TraitMeanWeight(const SimAgent& sim) const;
  double TraitCraftWeight(const SimAgent& sim) const;
  double TraitCareerWeight(const SimAgent& sim) const;
  bool HasTrait(const SimAgent& sim, TraitId tr) const;
  bool CanAffordRecipe(const RecipeDef& r) const;
  void ConsumeRecipeIngredients(const RecipeDef& r);
  std::array<float, LifePolicyNet::kOutputDim> EvalPolicyForSim(const SimAgent& sim) const;
  WorldObject* FindObjectById(int obj_id);
  const WorldObject* FindObjectById(int obj_id) const;
  WorldObject* FindBestObjectInCategory(const std::string& cat, bool allow_broken = false);
  SimAgent* FindSimById(int sim_id);
  const SimAgent* FindSimById(int sim_id) const;
  int CountObjectsByCategory(const std::string& cat) const;
  int SpawnObject(const std::string& catalog_id, int room_id);
  void RecordEvent(const std::string& category,
                   const std::string& type,
                   bool is_basic,
                   int actor_id,
                   int target_sim_id,
                   int object_id,
                   int room_id,
                   int money_delta,
                   const std::string& summary);
  void CaptureSnapshot();

  uint64_t seed_ = 101ULL;
  std::mt19937_64 rng_;
  SimConfig cfg_;
  LifeCatalog catalog_;
  const LifePolicyNet* policy_ = nullptr;

  int tick_ = 0;
  int next_event_seq_ = 1;
  int next_obj_id_ = 1;
  int next_wish_uid_ = 1;
  int next_crafted_id_ = 1;

  int household_funds_ = 950;
  int unpaid_bills_ = 0;
  int room_expansions_ = 0;
  int move_ins_ = 0;
  int visitors_arrived_ = 0;

  std::vector<RoomState> rooms_;
  std::vector<WorldObject> objects_;
  std::vector<CraftedItem> crafted_;
  std::array<int, static_cast<size_t>(MaterialId::Count)> materials_{};
  std::vector<SimAgent> sims_;
  std::map<std::pair<int, int>, Relationship> relationships_;
  std::vector<LifeEvent> events_;
  std::vector<DailySnapshot> snapshots_;
};

} // namespace Derivia::LifeSim
