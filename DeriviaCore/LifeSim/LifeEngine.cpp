#include "DeriviaCore/LifeSim/LifeEngine.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <nlohmann/json.hpp>
#include <sstream>

namespace Derivia::LifeSim
{

namespace
{

double SurvivalUrgency(double motive_val)
{
  // Maps [-100, +100] -> steep concave urgency curve peaking when starving/exhausted
  const double norm = std::clamp((motive_val + 100.0) / 200.0, 0.0, 1.0);
  const double deficit = 1.0 - norm;
  return deficit * deficit * (1.4 + 3.2 * deficit);
}

std::pair<int, int> PairKey(int a, int b)
{
  return (a < b) ? std::make_pair(a, b) : std::make_pair(b, a);
}

int SkillInt(const SimAgent& s, SkillId sk)
{
  return static_cast<int>(std::floor(s.skills[static_cast<size_t>(sk)]));
}

} // namespace

LifeEngine::LifeEngine(uint64_t seed, SimConfig cfg)
  : seed_(seed)
  , rng_(seed)
  , cfg_(cfg)
{
  Reset(seed);
}

void LifeEngine::Reset(uint64_t seed)
{
  seed_ = seed;
  rng_.seed(seed);
  tick_ = 0;
  next_event_seq_ = 1;
  next_obj_id_ = 1;
  next_wish_uid_ = 1;
  next_crafted_id_ = 1;
  household_funds_ = 980;
  unpaid_bills_ = 0;
  room_expansions_ = 0;
  move_ins_ = 0;
  visitors_arrived_ = 0;
  rooms_.clear();
  objects_.clear();
  crafted_.clear();
  materials_.fill(2);
  sims_.clear();
  relationships_.clear();
  events_.clear();
  snapshots_.clear();

  // Start simulation at 07:30 on Day 1
  tick_ = 7 * kTicksPerHour + 6;
  SetupStarterHousehold();
  PopulateDefaultSims();
  UpdateRoomScores();
  for (auto& s : sims_)
  {
    if (s.is_household)
    {
      EnsureWishes(s);
    }
    UpdateMood(s);
  }
  CaptureSnapshot();
}

void LifeEngine::SetupStarterHousehold()
{
  rooms_.push_back({ 0, "Courtyard", 36, 1, 1, 6.0, 10.0, true, 0 });
  rooms_.push_back({ 1, "Grand Parlor", 28, 2, 2, 10.0, 20.0, false, 0 });
  rooms_.push_back({ 2, "Kitchen & Dining", 20, 2, 1, 4.0, 14.0, false, 0 });
  rooms_.push_back({ 3, "Study & Workshop", 18, 2, 1, 6.0, 16.0, false, 0 });
  rooms_.push_back({ 4, "Master Bedroom", 20, 2, 1, 6.0, 16.0, false, 0 });
  rooms_.push_back({ 5, "Washroom", 12, 2, 1, 2.0, 10.0, false, 0 });

  SpawnObject("brass_bed", 4);
  SpawnObject("brass_bed", 4);
  SpawnObject("cast_iron_stove", 2);
  SpawnObject("dining_table", 2);
  SpawnObject("water_closet", 5);
  SpawnObject("porcelain_washstand", 5);
  SpawnObject("chesterfield_sofa", 1);
  SpawnObject("gramophone", 1);
  SpawnObject("tea_salon_table", 1);
  SpawnObject("chess_table", 1);
  SpawnObject("easel", 3);
  SpawnObject("typewriter_desk", 3);
  SpawnObject("clock_workbench", 3);
  SpawnObject("bookshelf", 3);
  SpawnObject("planter_box", 0);
  SpawnObject("brass_chandelier", 1);
  SpawnObject("oil_portrait", 1);
  SpawnObject("brass_chandelier", 2);
  SpawnObject("brass_chandelier", 4);

  // Give starter expedition pantry & workshop supplies
  materials_[static_cast<size_t>(MaterialId::Timber)] = 4;
  materials_[static_cast<size_t>(MaterialId::BrassIngot)] = 3;
  materials_[static_cast<size_t>(MaterialId::OilPigment)] = 3;
  materials_[static_cast<size_t>(MaterialId::FineCloth)] = 3;
  materials_[static_cast<size_t>(MaterialId::BotanicalHerb)] = 3;
  materials_[static_cast<size_t>(MaterialId::FinePaper)] = 5;
  materials_[static_cast<size_t>(MaterialId::CoffeeTea)] = 4;
  materials_[static_cast<size_t>(MaterialId::FreshProduce)] = 4;
  materials_[static_cast<size_t>(MaterialId::FineSpice)] = 3;
  materials_[static_cast<size_t>(MaterialId::ClockworkGear)] = 2;
  materials_[static_cast<size_t>(MaterialId::RareMineral)] = 2;
  materials_[static_cast<size_t>(MaterialId::CrystalLens)] = 1;
}

void LifeEngine::PopulateDefaultSims()
{
  auto make_sim = [&](int id, const char* name, bool hh, int room, CareerId cr, std::vector<TraitId> traits, std::initializer_list<std::pair<SkillId, double>> init_sk)
  {
    SimAgent s;
    s.id = id;
    s.name = name;
    s.is_household = hh;
    s.room_id = room;
    s.career = cr;
    s.traits = std::move(traits);
    s.motives = { 52.0, 58.0, 74.0, 48.0, 66.0, 50.0 };
    for (const auto& [sk, v] : init_sk)
    {
      s.skills[static_cast<size_t>(sk)] = v;
    }
    sims_.push_back(std::move(s));
  };

  // 4 distinct 1890s household protagonists
  make_sim(0,
           "Dr. Eleanor Vance",
           true,
           3,
           CareerId::Science,
           { TraitId::Genius, TraitId::Bookworm, TraitId::Adventurous, TraitId::Friendly, TraitId::Collector },
           { { SkillId::Logic, 2.1 }, { SkillId::Writing, 1.4 }, { SkillId::Charisma, 1.0 } });

  make_sim(1,
           "Arthur Pendelton",
           true,
           3,
           CareerId::Engineering,
           { TraitId::Handy, TraitId::Ambitious, TraitId::HotHeaded, TraitId::Workaholic, TraitId::Frugal },
           { { SkillId::Handiness, 2.2 }, { SkillId::Crafting, 2.0 }, { SkillId::Athletics, 1.0 } });

  make_sim(2,
           "Clara Beaumont",
           true,
           1,
           CareerId::FineArts,
           { TraitId::Artistic, TraitId::Flirty, TraitId::Charismatic, TraitId::FamilyOriented, TraitId::Neat },
           { { SkillId::Painting, 2.1 }, { SkillId::Music, 1.5 }, { SkillId::Charisma, 1.8 } });

  make_sim(3,
           "Julian Mercer",
           true,
           2,
           CareerId::Culinary,
           { TraitId::NaturalCook, TraitId::GreenThumb, TraitId::Friendly, TraitId::Flirty, TraitId::CouchPotato },
           { { SkillId::Cooking, 2.3 }, { SkillId::Gardening, 1.8 }, { SkillId::Charisma, 1.0 } });

  // 6 neighborhood townies who visit, form friendships/romances, and can move in
  make_sim(4,
           "Lady Beatrice Shaw",
           false,
           0,
           CareerId::Commerce,
           { TraitId::Charismatic, TraitId::Ambitious, TraitId::Artistic, TraitId::Friendly, TraitId::Flirty },
           { { SkillId::Charisma, 2.4 }, { SkillId::Music, 1.2 } });
  make_sim(5,
           "Prof. Aldous Sterling",
           false,
           0,
           CareerId::Science,
           { TraitId::Genius, TraitId::Bookworm, TraitId::Loner, TraitId::Neat, TraitId::Collector },
           { { SkillId::Logic, 2.8 }, { SkillId::Writing, 2.0 } });
  make_sim(6,
           "Margaux Laurent",
           false,
           0,
           CareerId::FineArts,
           { TraitId::Artistic, TraitId::Flirty, TraitId::Friendly, TraitId::Adventurous, TraitId::Charismatic },
           { { SkillId::Painting, 2.2 }, { SkillId::Charisma, 1.6 } });
  make_sim(7,
           "Capt. Tobias Finch",
           false,
           0,
           CareerId::Engineering,
           { TraitId::Adventurous, TraitId::Handy, TraitId::HotHeaded, TraitId::Friendly, TraitId::Workaholic },
           { { SkillId::Athletics, 2.4 }, { SkillId::Handiness, 1.8 } });
  make_sim(8,
           "Dr. Lin Wei",
           false,
           0,
           CareerId::Journalism,
           { TraitId::Bookworm, TraitId::GreenThumb, TraitId::Friendly, TraitId::Genius, TraitId::Neat },
           { { SkillId::Writing, 2.2 }, { SkillId::Gardening, 2.0 } });
  make_sim(9,
           "Henrietta Croft",
           false,
           0,
           CareerId::Culinary,
           { TraitId::NaturalCook, TraitId::FamilyOriented, TraitId::Flirty, TraitId::Frugal, TraitId::Charismatic },
           { { SkillId::Cooking, 2.0 }, { SkillId::Charisma, 1.6 } });

  // Warm starter household acquaintance bonds so social life blossoms quickly
  for (int i = 0; i < 4; ++i)
  {
    for (int j = i + 1; j < 4; ++j)
    {
      auto& rel = MutableRel(i, j);
      rel.friendship = 24.0 + static_cast<double>((i + j) * 4);
      rel.status_tier = RelationTier::Acquaintance;
    }
  }
  // Light pre-existing chemistry between Eleanor & Arthur and Clara & Julian
  MutableRel(0, 1).romance = 10.0;
  MutableRel(2, 3).romance = 12.0;
  // Two townies already acquainted with the household
  MutableRel(2, 4).friendship = 28.0;
  MutableRel(2, 4).status_tier = RelationTier::Acquaintance;
  MutableRel(0, 5).friendship = 26.0;
  MutableRel(0, 5).status_tier = RelationTier::Acquaintance;
}

int LifeEngine::SpawnObject(const std::string& catalog_id, int room_id)
{
  const auto* def = catalog_.FindObject(catalog_id);
  if (!def)
  {
    return -1;
  }
  WorldObject o;
  o.instance_id = next_obj_id_++;
  o.catalog_id = catalog_id;
  o.room_id = room_id;
  o.capacity = def->capacity;
  o.price = def->price;
  o.room_impact = def->room_impact;
  o.durability = 100.0;
  o.dirty = 0.0;
  objects_.push_back(std::move(o));
  return next_obj_id_ - 1;
}

WorldObject* LifeEngine::FindObjectById(int obj_id)
{
  for (auto& o : objects_)
  {
    if (o.instance_id == obj_id)
    {
      return &o;
    }
  }
  return nullptr;
}

const WorldObject* LifeEngine::FindObjectById(int obj_id) const
{
  for (const auto& o : objects_)
  {
    if (o.instance_id == obj_id)
    {
      return &o;
    }
  }
  return nullptr;
}

WorldObject* LifeEngine::FindBestObjectInCategory(const std::string& cat, bool allow_broken)
{
  WorldObject* best = nullptr;
  double best_score = -1e9;
  for (auto& o : objects_)
  {
    const auto* def = catalog_.FindObject(o.catalog_id);
    if (!def || def->category != cat)
    {
      continue;
    }
    if (!allow_broken && o.broken)
    {
      continue;
    }
    if (def->capacity > 0 && static_cast<int>(o.occupants.size()) >= def->capacity)
    {
      continue;
    }
    const double s = def->room_impact + (o.upgraded ? 12.0 : 0.0) - o.dirty * 0.25 + o.quality * 5.0;
    if (s > best_score)
    {
      best_score = s;
      best = &o;
    }
  }
  return best;
}

SimAgent* LifeEngine::FindSimById(int sim_id)
{
  for (auto& s : sims_)
  {
    if (s.id == sim_id)
    {
      return &s;
    }
  }
  return nullptr;
}

const SimAgent* LifeEngine::FindSimById(int sim_id) const
{
  for (const auto& s : sims_)
  {
    if (s.id == sim_id)
    {
      return &s;
    }
  }
  return nullptr;
}

int LifeEngine::CountObjectsByCategory(const std::string& cat) const
{
  int cnt = 0;
  for (const auto& o : objects_)
  {
    const auto* def = catalog_.FindObject(o.catalog_id);
    if (def && def->category == cat)
    {
      ++cnt;
    }
  }
  return cnt;
}

Relationship& LifeEngine::MutableRel(int a, int b)
{
  return relationships_[PairKey(a, b)];
}

Relationship LifeEngine::GetRelationship(int a, int b) const
{
  auto it = relationships_.find(PairKey(a, b));
  return (it == relationships_.end()) ? Relationship{} : it->second;
}

int LifeEngine::HouseholdCount() const
{
  int cnt = 0;
  for (const auto& s : sims_)
  {
    if (s.is_household)
    {
      ++cnt;
    }
  }
  return cnt;
}

int LifeEngine::ActiveVisitorCount() const
{
  int cnt = 0;
  for (const auto& s : sims_)
  {
    if (!s.is_household && s.is_visiting)
    {
      ++cnt;
    }
  }
  return cnt;
}

double LifeEngine::AverageMood() const
{
  double sum = 0.0;
  int cnt = 0;
  for (const auto& s : sims_)
  {
    if (s.is_household)
    {
      sum += s.mood;
      ++cnt;
    }
  }
  return (cnt > 0) ? (sum / cnt) : 0.0;
}

bool LifeEngine::HasTrait(const SimAgent& sim, TraitId tr) const
{
  return std::find(sim.traits.begin(), sim.traits.end(), tr) != sim.traits.end();
}

double LifeEngine::TraitMotiveMul(const SimAgent& sim, MotiveId m) const
{
  double mul = 1.0;
  for (TraitId tr : sim.traits)
  {
    mul *= catalog_.GetTrait(tr).motive_decay_mul[static_cast<int>(m)];
  }
  return mul;
}

double LifeEngine::TraitSkillMul(const SimAgent& sim, SkillId sk) const
{
  double mul = 1.0;
  for (TraitId tr : sim.traits)
  {
    mul *= catalog_.GetTrait(tr).skill_gain_mul[static_cast<int>(sk)];
  }
  return mul;
}

double LifeEngine::TraitSocialWeight(const SimAgent& sim) const
{
  double mul = 1.0;
  for (TraitId tr : sim.traits)
  {
    mul *= catalog_.GetTrait(tr).social_weight;
  }
  return mul;
}

double LifeEngine::TraitRomanceWeight(const SimAgent& sim) const
{
  double mul = 1.0;
  for (TraitId tr : sim.traits)
  {
    mul *= catalog_.GetTrait(tr).romance_weight;
  }
  return mul;
}

double LifeEngine::TraitMeanWeight(const SimAgent& sim) const
{
  double mul = 1.0;
  for (TraitId tr : sim.traits)
  {
    mul *= catalog_.GetTrait(tr).mean_weight;
  }
  return mul;
}

double LifeEngine::TraitCraftWeight(const SimAgent& sim) const
{
  double mul = 1.0;
  for (TraitId tr : sim.traits)
  {
    mul *= catalog_.GetTrait(tr).craft_weight;
  }
  return mul;
}

double LifeEngine::TraitCareerWeight(const SimAgent& sim) const
{
  double mul = 1.0;
  for (TraitId tr : sim.traits)
  {
    mul *= catalog_.GetTrait(tr).career_weight;
  }
  return mul;
}

bool LifeEngine::CanAffordRecipe(const RecipeDef& r) const
{
  for (const auto& ing : r.ingredients)
  {
    if (materials_[static_cast<size_t>(ing.material)] < ing.count)
    {
      return false;
    }
  }
  return true;
}

void LifeEngine::ConsumeRecipeIngredients(const RecipeDef& r)
{
  for (const auto& ing : r.ingredients)
  {
    auto& slot = materials_[static_cast<size_t>(ing.material)];
    slot = std::max(0, slot - ing.count);
  }
}

void LifeEngine::AddMoodlet(SimAgent& sim, const std::string& id, const std::string& name, double delta, int minutes)
{
  for (auto& m : sim.moodlets)
  {
    if (m.id == id)
    {
      m.mood_delta = delta;
      m.remaining_minutes = std::max(m.remaining_minutes, minutes);
      return;
    }
  }
  sim.moodlets.push_back({ id, name, delta, minutes });
}

void LifeEngine::UpdateRoomScores()
{
  for (auto& r : rooms_)
  {
    double raw = r.decor_bonus + (r.floor_tier - 1) * 10.0 + (r.wall_tier - 1) * 10.0;
    for (const auto& o : objects_)
    {
      if (o.room_id != r.id)
      {
        continue;
      }
      raw += o.room_impact + o.quality * 4.0;
      if (o.broken)
      {
        raw -= 22.0;
      }
      if (o.dirty > 55.0)
      {
        raw -= 10.0;
      }
    }
    const double area_scale = r.is_outside ? 3.5 : std::max(1.0, static_cast<double>(r.area_tiles) / 14.0);
    r.room_score = std::clamp(raw / area_scale - (r.is_outside ? 4.0 : 8.0), -100.0, 100.0);
  }
}

void LifeEngine::UpdateMood(SimAgent& sim)
{
  double sum = 0.0;
  for (double m : sim.motives)
  {
    sum += m;
  }
  const double avg_motive = sum / 6.0;
  double room_bonus = 0.0;
  for (const auto& r : rooms_)
  {
    if (r.id == sim.room_id)
    {
      room_bonus = r.room_score * 0.25;
      break;
    }
  }
  double moodlet_sum = 0.0;
  for (const auto& md : sim.moodlets)
  {
    moodlet_sum += md.mood_delta;
  }
  sim.mood = std::clamp(avg_motive + room_bonus + moodlet_sum, -100.0, 100.0);
}

void LifeEngine::RecordEvent(const std::string& category,
                             const std::string& type,
                             bool is_basic,
                             int actor_id,
                             int target_sim_id,
                             int object_id,
                             int room_id,
                             int money_delta,
                             const std::string& summary)
{
  LifeEvent ev;
  ev.seq_id = next_event_seq_++;
  ev.tick = tick_;
  ev.day = CurrentDay();
  ev.hour = CurrentHour();
  ev.minute = CurrentMinute();
  ev.category = category;
  ev.type = type;
  ev.is_basic = is_basic;
  ev.actor_id = actor_id;
  ev.target_sim_id = target_sim_id;
  ev.object_id = object_id;
  ev.room_id = room_id;
  ev.money_delta = money_delta;
  ev.summary = summary;
  events_.push_back(std::move(ev));
}

void LifeEngine::RunTicks(int ticks)
{
  for (int i = 0; i < ticks; ++i)
  {
    StepTick();
  }
}

void LifeEngine::RunDays(int days)
{
  RunTicks(days * kTicksPerDay);
}

void LifeEngine::StepTick()
{
  ++tick_;

  if ((tick_ % kTicksPerDay) == 0)
  {
    TickDayBoundary();
  }
  if ((tick_ % kTicksPerHour) == 0)
  {
    UpdateRoomScores();
    CheckVisitorDepartures();
    // Periodic afternoon/evening chance for a neighbor visit or random household event
    if (CurrentHour() == 11 || CurrentHour() == 17)
    {
      TriggerDailyRandomEvents();
    }
  }

  for (auto& sim : sims_)
  {
    if (!sim.is_household && !sim.is_visiting)
    {
      continue;
    }

    // Cooldown tick-down
    for (auto it = sim.action_cooldowns.begin(); it != sim.action_cooldowns.end();)
    {
      if (--it->second <= 0)
      {
        it = sim.action_cooldowns.erase(it);
      }
      else
      {
        ++it;
      }
    }

    TickMoodlets(sim);
    TickMotives(sim);

    if (sim.is_household)
    {
      TickWorkShift(sim);
      EnsureWishes(sim);
      if ((tick_ % (kTicksPerHour * 2)) == 0)
      {
        CheckDynamicWishes(sim);
      }
    }

    if (sim.at_work)
    {
      sim.action_ticks["work"] += 1;
      UpdateMood(sim);
      continue;
    }

    if (sim.active_action.remaining_ticks > 0)
    {
      --sim.active_action.remaining_ticks;
      sim.action_ticks[sim.active_action.action_type] += 1;
      if (sim.active_action.action_type == "object_use" && sim.active_action.detail_id == "sleep")
      {
        sim.sleep_ticks += 1;
        // Stream sleep energy smoothly (~14.5 energy/hr -> ~7h full rest)
        sim.motives[static_cast<int>(MotiveId::Energy)] = std::clamp(sim.motives[static_cast<int>(MotiveId::Energy)] + 1.25, -100.0, 100.0);
        // Wake naturally once fully rested after at least 3 hours (unless still deep night & tired)
        if (sim.motives[static_cast<int>(MotiveId::Energy)] >= 96.0 && CurrentHour() >= 6 && CurrentHour() < 22)
        {
          sim.active_action.remaining_ticks = 0;
        }
      }
      if (sim.active_action.remaining_ticks == 0)
      {
        CompleteAction(sim);
      }
    }
    else
    {
      ChooseNextAction(sim);
    }

    UpdateMood(sim);
  }
}

void LifeEngine::TickMotives(SimAgent& sim)
{
  const double dt_hr = 1.0 / static_cast<double>(kTicksPerHour);
  const bool sleeping = (sim.active_action.action_type == "object_use" && sim.active_action.detail_id == "sleep");

  const std::array<double, 6> base = {
    cfg_.hunger_decay_per_hr, cfg_.bladder_decay_per_hr, cfg_.energy_decay_per_hr, cfg_.social_decay_per_hr, cfg_.hygiene_decay_per_hr, cfg_.fun_decay_per_hr,
  };

  for (int i = 0; i < 6; ++i)
  {
    double decay = base[i] * TraitMotiveMul(sim, static_cast<MotiveId>(i)) * dt_hr;
    if (sleeping)
    {
      if (i == static_cast<int>(MotiveId::Energy))
      {
        decay = 0.0;
      }
      else if (i == static_cast<int>(MotiveId::Fun) || i == static_cast<int>(MotiveId::Social))
      {
        decay *= 0.2;
      }
      else
      {
        decay *= 0.45;
      }
    }
    if (sim.at_work)
    {
      if (i == static_cast<int>(MotiveId::Fun))
      {
        decay *= 1.15;
      }
      else if (i == static_cast<int>(MotiveId::Social) && sim.work_tone == WorkTone::MeetCoworkers)
      {
        decay = -6.0 * dt_hr; // meets coworkers -> restores social
      }
    }
    sim.motives[i] = std::clamp(sim.motives[i] - decay, -100.0, 100.0);
  }

  // Hunger -> Bladder physiological coupling
  if (sim.motives[static_cast<int>(MotiveId::Hunger)] > 40.0 && !sleeping)
  {
    sim.motives[static_cast<int>(MotiveId::Bladder)] = std::clamp(sim.motives[static_cast<int>(MotiveId::Bladder)] - 0.12, -100.0, 100.0);
  }

  // Guardrail collapse event if severely depleted
  if (sim.is_household && sim.motives[static_cast<int>(MotiveId::Energy)] <= -97.0 && !sleeping)
  {
    sim.collapse_count += 1;
    sim.motives[static_cast<int>(MotiveId::Energy)] = -35.0;
    AddMoodlet(sim, "exhausted", "Collapsed from Exhaustion", -22.0, 240);
    RecordEvent("random", "ExhaustionCollapse", false, sim.id, -1, -1, sim.room_id, 0, sim.name + " collapsed from exhaustion and caught a hasty nap.");
  }
  if (sim.is_household && sim.motives[static_cast<int>(MotiveId::Hunger)] <= -98.0)
  {
    sim.collapse_count += 1;
    sim.motives[static_cast<int>(MotiveId::Hunger)] = -30.0;
    household_funds_ = std::max(0, household_funds_ - 15);
    RecordEvent("random", "EmergencySnack", false, sim.id, -1, -1, sim.room_id, -15, sim.name + " bought an emergency street pie to avoid fainting.");
  }
}

void LifeEngine::TickMoodlets(SimAgent& sim)
{
  for (auto it = sim.moodlets.begin(); it != sim.moodlets.end();)
  {
    it->remaining_minutes -= kMinutesPerTick;
    if (it->remaining_minutes <= 0)
    {
      it = sim.moodlets.erase(it);
    }
    else
    {
      ++it;
    }
  }
}

void LifeEngine::TickWorkShift(SimAgent& sim)
{
  if (sim.career == CareerId::Unemployed)
  {
    sim.at_work = false;
    return;
  }
  const auto& cdef = catalog_.GetCareer(sim.career);
  const auto& rank = cdef.ranks[std::clamp(sim.career_level, 0, 9)];
  const int hr = CurrentHour();
  const int day = CurrentDay();
  const bool is_weekday = ((day % 7) != 0); // Sunday off for family & salons!

  const bool in_shift = is_weekday && (hr >= rank.shift_start_hour && hr < rank.shift_end_hour);
  if (in_shift && !sim.at_work)
  {
    // Leave for work unless dangerously exhausted
    if (sim.motives[static_cast<int>(MotiveId::Energy)] > -78.0)
    {
      // CRITICAL: Release any occupied object slot (e.g. bed!) before clearing active action!
      if (auto* occ_obj = FindObjectById(sim.active_action.target_object_id))
      {
        occ_obj->occupants.erase(std::remove(occ_obj->occupants.begin(), occ_obj->occupants.end(), sim.id), occ_obj->occupants.end());
      }
      sim.at_work = true;
      sim.active_action = {};
      // Pick tone adaptively from traits & motives
      if (sim.motives[static_cast<int>(MotiveId::Social)] < -10.0)
      {
        sim.work_tone = WorkTone::MeetCoworkers;
      }
      else if (HasTrait(sim, TraitId::Ambitious) || HasTrait(sim, TraitId::Workaholic))
      {
        sim.work_tone = WorkTone::WorkHard;
      }
      else if (sim.motives[static_cast<int>(MotiveId::Fun)] < -20.0)
      {
        sim.work_tone = WorkTone::TakeItEasy;
      }
      else
      {
        sim.work_tone = WorkTone::Normal;
      }
      RecordEvent("basic", "GoToWork", true, sim.id, -1, -1, -1, 0, sim.name + " left for a shift as " + rank.title + ".");
    }
  }
  else if (sim.at_work && !in_shift)
  {
    sim.at_work = false;
    const double mood_factor = 0.75 + 0.50 * std::clamp((sim.mood + 100.0) / 200.0, 0.0, 1.0);
    const int wage = static_cast<int>(std::round(rank.daily_wage_gbp * (0.92 + 0.16 * mood_factor)));
    household_funds_ += wage;

    double perf_gain = 14.5 * mood_factor * TraitCareerWeight(sim);
    if (sim.work_tone == WorkTone::WorkHard)
    {
      perf_gain *= 1.38;
      AddMoodlet(sim, "stressed", "Overworked", -8.0, 180);
    }
    else if (sim.work_tone == WorkTone::TakeItEasy)
    {
      perf_gain *= 0.72;
      sim.motives[static_cast<int>(MotiveId::Fun)] = std::clamp(sim.motives[static_cast<int>(MotiveId::Fun)] + 16.0, -100.0, 100.0);
    }
    sim.career_perf += perf_gain;

    // Slight work-linked skill practice
    GrantSkillXp(sim, rank.required_skill, 0.18);

    // Random career chance card (22% per shift)
    std::uniform_real_distribution<double> u01(0.0, 1.0);
    if (u01(rng_) < 0.22)
    {
      const bool good = (u01(rng_) < 0.68);
      if (good)
      {
        const int bonus = 65 + sim.career_level * 25;
        household_funds_ += bonus;
        sim.career_perf += 24.0;
        AddMoodlet(sim, "work_praise", "Commended by Guild", 14.0, 360);
        RecordEvent(
          "career", "CareerChanceCard", false, sim.id, -1, -1, -1, bonus, sim.name + " handled a guild crisis brilliantly and earned a GBP " + std::to_string(bonus) + " bonus.");
      }
      else
      {
        sim.career_perf = std::max(0.0, sim.career_perf - 14.0);
        AddMoodlet(sim, "work_scold", "Tense Workplace Review", -10.0, 240);
        RecordEvent("career", "CareerChanceCard", false, sim.id, -1, -1, -1, 0, sim.name + " faced a tough workplace review during today's shift.");
      }
    }

    // Check promotion!
    const int cur_sk = SkillInt(sim, rank.required_skill);
    if (sim.career_level < 9 && sim.career_perf >= 100.0 && cur_sk >= rank.required_skill_level)
    {
      sim.career_level += 1;
      sim.career_perf = 15.0;
      const auto& nr = cdef.ranks[sim.career_level];
      const int promo_bonus = nr.daily_wage_gbp;
      household_funds_ += promo_bonus;
      AddMoodlet(sim, "promoted", "Promoted!", 24.0, 720);
      RecordEvent("career",
                  "CareerPromoted",
                  false,
                  sim.id,
                  -1,
                  -1,
                  -1,
                  promo_bonus,
                  sim.name + " was promoted to " + nr.title + " (" + cdef.name + ") with GBP " + std::to_string(promo_bonus) + " bonus!");
      AdvanceWishProgress(sim, "career_promo", SkillId::Count, 1);
    }
    else
    {
      RecordEvent("basic", "WorkShiftPaid", true, sim.id, -1, -1, -1, wage, sim.name + " returned from work (+GBP " + std::to_string(wage) + ").");
    }
  }
}

void LifeEngine::TickDayBoundary()
{
  const int day = CurrentDay();

  // Pay daily royalties from published novels, monographs & sheet music
  int total_royalty = 0;
  for (const auto& s : sims_)
  {
    if (s.is_household && s.royalties_per_day > 0.5)
    {
      const int r = static_cast<int>(std::round(s.royalties_per_day));
      total_royalty += r;
      RecordEvent("economy", "RoyaltyPaid", false, s.id, -1, -1, -1, r, s.name + " collected GBP " + std::to_string(r) + " in publishing royalties.");
    }
  }
  household_funds_ += total_royalty;

  // Bills every N days
  if (day > 1 && (day % cfg_.bills_interval_days) == 0)
  {
    const int bill = 65 + static_cast<int>(objects_.size()) * 6 + static_cast<int>(rooms_.size()) * 14;
    if (household_funds_ >= bill)
    {
      household_funds_ -= bill;
      RecordEvent("economy", "BillsPaid", false, -1, -1, -1, -1, -bill, "Household paid municipal & lamp-gas bills (GBP " + std::to_string(bill) + ").");
    }
    else
    {
      unpaid_bills_ += bill;
      for (auto& s : sims_)
      {
        if (s.is_household)
        {
          AddMoodlet(s, "unpaid_bills", "Unpaid Bills Anxiety", -14.0, 720);
        }
      }
      RecordEvent("economy", "BillsOverdue", false, -1, -1, -1, -1, 0, "Household lacked funds for bills (GBP " + std::to_string(bill) + " overdue).");
    }
  }

  // Slight organic decay of relationship context momentum
  for (auto& [k, rel] : relationships_)
  {
    rel.context_momentum *= 0.4;
    if (rel.context_momentum < 0.2)
    {
      rel.context_tone = SocialTone::Neutral;
    }
  }

  CaptureSnapshot();
}

void LifeEngine::TriggerDailyRandomEvents()
{
  std::uniform_real_distribution<double> u01(0.0, 1.0);

  // 1. Visitor arrival
  if (ActiveVisitorCount() < 2 && u01(rng_) < cfg_.visitor_daily_prob * 0.58)
  {
    std::vector<SimAgent*> candidates;
    for (auto& s : sims_)
    {
      if (!s.is_household && !s.is_visiting)
      {
        candidates.push_back(&s);
      }
    }
    if (!candidates.empty())
    {
      SimAgent* vis = candidates[static_cast<size_t>(u01(rng_) * candidates.size()) % candidates.size()];
      vis->is_visiting = true;
      vis->room_id = 1;
      vis->visit_end_tick = tick_ + kTicksPerHour * (4 + static_cast<int>(u01(rng_) * 3.0));
      vis->motives = { 55.0, 65.0, 72.0, 42.0, 72.0, 58.0 };
      visitors_arrived_ += 1;
      RecordEvent("random", "VisitorArrived", false, vis->id, -1, -1, 1, 0, vis->name + " arrived at the Belle Epoque lodge for a visit.");
    }
  }

  // 2. Household random event roll
  if (u01(rng_) >= cfg_.random_event_daily_prob * 0.55)
  {
    return;
  }

  const double roll = u01(rng_);
  if (roll < 0.24)
  {
    // Appliance malfunction event
    std::vector<WorldObject*> breakables;
    for (auto& o : objects_)
    {
      const auto* def = catalog_.FindObject(o.catalog_id);
      if (def && def->breakable && !o.broken && !o.upgraded)
      {
        breakables.push_back(&o);
      }
    }
    if (!breakables.empty())
    {
      WorldObject* obj = breakables[static_cast<size_t>(u01(rng_) * breakables.size()) % breakables.size()];
      obj->broken = true;
      obj->durability = 0.0;
      const auto* def = catalog_.FindObject(obj->catalog_id);
      RecordEvent("random", "ApplianceBroken", false, -1, -1, obj->instance_id, obj->room_id, 0, "A " + (def ? def->name : obj->catalog_id) + " broke down and needs repair!");
    }
  }
  else if (roll < 0.42)
  {
    // Inspiration surge for a household Sim
    SimAgent* hh = &sims_[static_cast<size_t>(u01(rng_) * sims_.size()) % sims_.size()];
    if (!hh->is_household)
    {
      hh = &sims_[0];
    }
    AddMoodlet(*hh, "inspired", "Inspired Surge", 20.0, 480);
    hh->motives[static_cast<int>(MotiveId::Fun)] = std::clamp(hh->motives[static_cast<int>(MotiveId::Fun)] + 24.0, -100.0, 100.0);
    RecordEvent("random", "InspirationSurge", false, hh->id, -1, -1, hh->room_id, 0, hh->name + " felt a brilliant surge of Belle Epoque inspiration!");
  }
  else if (roll < 0.58)
  {
    // Small windfall / grant / heirloom sale
    const int amt = 90 + static_cast<int>(u01(rng_) * 180.0);
    household_funds_ += amt;
    RecordEvent("random", "Windfall", false, 0, -1, -1, 1, amt, "A Royal Society stipend / modest windfall arrived (+GBP " + std::to_string(amt) + ").");
  }
  else if (roll < 0.72)
  {
    // Minor kitchen fire scare -> fun/drama + temporary stress
    WorldObject* stove = FindBestObjectInCategory("stove", true);
    if (stove)
    {
      stove->dirty = std::min(100.0, stove->dirty + 45.0);
      AddMoodlet(sims_[0], "fire_scare", "Kitchen Fire Scare", -14.0, 240);
      RecordEvent("random", "KitchenFireScare", false, 0, -1, stove->instance_id, stove->room_id, -20, "A brief chimney flare-up startled the kitchen (-GBP 20 soot cleanup).");
      household_funds_ = std::max(0, household_funds_ - 20);
    }
  }
  else if (roll < 0.86)
  {
    // Traveling art & curiosity dealer buys an unsold crafted item at bonus price!
    for (auto& ci : crafted_)
    {
      if (!ci.sold && !ci.installed)
      {
        const int payout = static_cast<int>(std::round(ci.value_gbp * 1.35));
        ci.sold = true;
        household_funds_ += payout;
        RecordEvent("economy",
                    "ArtDealerPurchase",
                    false,
                    ci.creator_id,
                    -1,
                    -1,
                    1,
                    payout,
                    "A traveling dealer purchased \"" + ci.name + "\" at a premium (+GBP " + std::to_string(payout) + ")!");
        return;
      }
    }
    // Otherwise drop rare materials bundle
    const int mid = static_cast<int>(u01(rng_) * static_cast<double>(MaterialId::Count)) % static_cast<int>(MaterialId::Count);
    materials_[mid] += 2;
    RecordEvent("craft", "MaterialShipment", false, 0, -1, -1, 0, 0, std::string("An expedition crate delivered 2 ") + MaterialName(static_cast<MaterialId>(mid)) + ".");
  }
  else
  {
    // Mild seasonal flu moodlet
    SimAgent* hh = &sims_[static_cast<size_t>(u01(rng_) * 4)];
    AddMoodlet(*hh, "seasonal_flu", "Seasonal Chill", -12.0, 480);
    hh->motives[static_cast<int>(MotiveId::Energy)] = std::clamp(hh->motives[static_cast<int>(MotiveId::Energy)] - 18.0, -100.0, 100.0);
    RecordEvent("random", "SeasonalFlu", false, hh->id, -1, -1, hh->room_id, 0, hh->name + " caught a mild seasonal chill and needs extra rest.");
  }
}

void LifeEngine::CheckVisitorDepartures()
{
  for (auto& s : sims_)
  {
    if (!s.is_household && s.is_visiting && tick_ >= s.visit_end_tick)
    {
      if (auto* occ_obj = FindObjectById(s.active_action.target_object_id))
      {
        occ_obj->occupants.erase(std::remove(occ_obj->occupants.begin(), occ_obj->occupants.end(), s.id), occ_obj->occupants.end());
      }
      s.is_visiting = false;
      s.active_action = {};
      RecordEvent("random", "VisitorDeparted", false, s.id, -1, -1, 0, 0, s.name + " bid farewell and returned home.");
    }
  }
}

void LifeEngine::EnsureWishes(SimAgent& sim)
{
  // Expire overdue short-term wishes
  for (auto it = sim.short_term_wishes.begin(); it != sim.short_term_wishes.end();)
  {
    if (tick_ >= it->expiry_tick)
    {
      sim.wish_cooldowns[it->template_id] = tick_ + static_cast<int>(cfg_.wish_cooldown_hours * kTicksPerHour * 0.5);
      it = sim.short_term_wishes.erase(it);
    }
    else
    {
      ++it;
    }
  }

  const int target_long = std::clamp(cfg_.long_wish_slots, 1, 3);
  const int target_short = std::clamp(cfg_.short_wish_slots, 3, 5);

  if (static_cast<int>(sim.long_term_wishes.size()) < target_long && tick_ >= sim.next_long_wish_tick)
  {
    GenerateWishForSim(sim, true);
    sim.next_long_wish_tick = tick_ + static_cast<int>(cfg_.wish_regen_delay_hours * kTicksPerHour * 1.5);
  }
  if (static_cast<int>(sim.short_term_wishes.size()) < target_short && tick_ >= sim.next_short_wish_tick)
  {
    GenerateWishForSim(sim, false);
    sim.next_short_wish_tick = tick_ + static_cast<int>(cfg_.wish_regen_delay_hours * kTicksPerHour);
  }
}

void LifeEngine::GenerateWishForSim(SimAgent& sim, bool is_long_term)
{
  const auto& pool = is_long_term ? catalog_.LongTermWishes() : catalog_.ShortTermWishes();
  const auto& active = is_long_term ? sim.long_term_wishes : sim.short_term_wishes;

  std::vector<const WishTemplate*> eligible;
  std::vector<double> weights;

  for (const auto& wt : pool)
  {
    // Skip duplicates already active
    bool dup = false;
    for (const auto& aw : active)
    {
      if (aw.template_id == wt.id)
      {
        dup = true;
        break;
      }
    }
    if (dup)
    {
      continue;
    }
    // Enforce per-template cooldown!
    auto cd = sim.wish_cooldowns.find(wt.id);
    if (cd != sim.wish_cooldowns.end() && tick_ < cd->second)
    {
      continue;
    }

    double w = 1.0;
    if (wt.skill_hint != SkillId::Count)
    {
      w *= TraitSkillMul(sim, wt.skill_hint);
    }
    if (wt.category == "social" || wt.category == "household")
    {
      w *= TraitSocialWeight(sim);
    }
    if (wt.category == "romance")
    {
      w *= TraitRomanceWeight(sim);
    }
    if (wt.category == "craft")
    {
      w *= TraitCraftWeight(sim);
    }
    if (wt.category == "career")
    {
      w *= TraitCareerWeight(sim);
    }
    // Boost context-appropriate wishes (e.g., repair when something is broken, reconcile when rival exists)
    if (wt.action_tag == "repair")
    {
      bool any_broken = false;
      for (const auto& o : objects_)
      {
        if (o.broken)
        {
          any_broken = true;
          break;
        }
      }
      w *= any_broken ? 3.5 : 0.45;
    }
    if (wt.action_tag == "sell_item")
    {
      bool any_unsold = false;
      for (const auto& ci : crafted_)
      {
        if (!ci.sold && !ci.installed)
        {
          any_unsold = true;
          break;
        }
      }
      w *= any_unsold ? 3.2 : 0.40;
    }
    eligible.push_back(&wt);
    weights.push_back(std::max(0.1, w));
  }

  if (eligible.empty())
  {
    return;
  }

  double total = 0.0;
  for (double w : weights)
  {
    total += w;
  }
  std::uniform_real_distribution<double> u(0.0, total);
  double pick = u(rng_);
  size_t idx = 0;
  for (size_t i = 0; i < weights.size(); ++i)
  {
    pick -= weights[i];
    if (pick <= 0.0)
    {
      idx = i;
      break;
    }
  }

  const WishTemplate* tpl = eligible[idx];
  WishInstance inst;
  inst.uid = next_wish_uid_++;
  inst.template_id = tpl->id;
  inst.title = tpl->title;
  inst.category = tpl->category;
  inst.action_tag = tpl->action_tag;
  inst.is_long_term = tpl->is_long_term;
  inst.target_skill = tpl->skill_hint;
  inst.target_career = tpl->career_hint;
  inst.progress = 0;
  inst.goal = tpl->goal;
  inst.reward_lth = tpl->reward_lth;
  inst.created_tick = tick_;
  inst.expiry_tick = tick_ + tpl->expiry_hours * kTicksPerHour;

  if (is_long_term)
  {
    sim.long_term_wishes.push_back(inst);
  }
  else
  {
    sim.short_term_wishes.push_back(inst);
  }
  RecordEvent("wish", "WishGenerated", true, sim.id, -1, -1, sim.room_id, 0, sim.name + " formed a " + (is_long_term ? "long-term" : "new") + " wish: " + inst.title + ".");
}

void LifeEngine::AdvanceWishProgress(SimAgent& sim, const std::string& tag, SkillId sk, int amount)
{
  auto process_list = [&](std::vector<WishInstance>& list)
  {
    for (auto it = list.begin(); it != list.end();)
    {
      bool hit = (it->action_tag == tag);
      if (tag == "skill_up" && sk != SkillId::Count)
      {
        const std::string sk_tag = std::string("skill_up_") + SkillName(sk);
        std::string low_tag = sk_tag;
        std::transform(low_tag.begin(), low_tag.end(), low_tag.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (it->action_tag == low_tag)
        {
          hit = true;
        }
      }
      if (hit)
      {
        it->progress += amount;
        if (it->progress >= it->goal)
        {
          WishInstance done = *it;
          it = list.erase(it);
          FulfillWish(sim, done);
          continue;
        }
      }
      ++it;
    }
  };

  process_list(sim.short_term_wishes);
  process_list(sim.long_term_wishes);
}

void LifeEngine::CheckDynamicWishes(SimAgent& sim)
{
  int max_sk = 0;
  int sum_sk = 0;
  for (double v : sim.skills)
  {
    const int lv = static_cast<int>(std::floor(v));
    max_sk = std::max(max_sk, lv);
    sum_sk += lv;
  }
  int friends = 0;
  int partners = 0;
  for (const auto& [k, rel] : relationships_)
  {
    if (k.first != sim.id && k.second != sim.id)
    {
      continue;
    }
    if (rel.status_tier >= RelationTier::Friend)
    {
      ++friends;
    }
    if (rel.romantic_tier >= RomanticTier::Partner)
    {
      ++partners;
    }
  }

  for (auto it = sim.long_term_wishes.begin(); it != sim.long_term_wishes.end();)
  {
    if (it->action_tag == "skill_level")
    {
      it->progress = max_sk;
    }
    else if (it->action_tag == "skill_sum")
    {
      it->progress = sum_sk;
    }
    else if (it->action_tag == "wealth")
    {
      it->progress = household_funds_;
    }
    else if (it->action_tag == "make_friend")
    {
      it->progress = friends;
    }
    else if (it->action_tag == "romance_partner")
    {
      it->progress = partners;
    }

    if (it->progress >= it->goal)
    {
      WishInstance done = *it;
      it = sim.long_term_wishes.erase(it);
      FulfillWish(sim, done);
    }
    else
    {
      ++it;
    }
  }
}

void LifeEngine::FulfillWish(SimAgent& sim, WishInstance& wish)
{
  sim.lifetime_happiness += wish.reward_lth;
  sim.wishes_fulfilled += 1;
  sim.wish_cooldowns[wish.template_id] = tick_ + static_cast<int>(cfg_.wish_cooldown_hours * kTicksPerHour * (wish.is_long_term ? 3.0 : 1.0));
  if (wish.is_long_term)
  {
    sim.long_wishes_fulfilled += 1;
    sim.next_long_wish_tick = tick_ + static_cast<int>(cfg_.wish_regen_delay_hours * kTicksPerHour * 2.5);
    AddMoodlet(sim, "lifetime_wish", "Long-Term Aspiration Fulfilled!", 34.0, 1440);
    RecordEvent("wish",
                "LongWishFulfilled",
                false,
                sim.id,
                -1,
                -1,
                sim.room_id,
                0,
                sim.name + " achieved long-term aspiration: " + wish.title + " (+" + std::to_string(wish.reward_lth) + " LTH)!");
  }
  else
  {
    sim.next_short_wish_tick = tick_ + static_cast<int>(cfg_.wish_regen_delay_hours * kTicksPerHour);
    AddMoodlet(sim, "wish_done", "Wish Fulfilled", 15.0, 240);
    RecordEvent(
      "wish", "ShortWishFulfilled", false, sim.id, -1, -1, sim.room_id, 0, sim.name + " fulfilled wish: " + wish.title + " (+" + std::to_string(wish.reward_lth) + " LTH).");
  }
}

void LifeEngine::GrantSkillXp(SimAgent& sim, SkillId sk, double xp)
{
  if (sk == SkillId::Count)
  {
    return;
  }
  const size_t idx = static_cast<size_t>(sk);
  const int before = static_cast<int>(std::floor(sim.skills[idx]));
  // Realistic multi-week Sims-3 skill progression curve
  const double cur_lv_damp = 1.0 / (1.0 + 0.14 * sim.skills[idx]);
  sim.skills[idx] = std::min(10.0, sim.skills[idx] + xp * 0.42 * cur_lv_damp * TraitSkillMul(sim, sk));
  const int after = static_cast<int>(std::floor(sim.skills[idx]));
  if (after > before)
  {
    sim.skills_leveled += 1;
    AddMoodlet(sim, "skill_up", std::string("Improved ") + SkillName(sk), 10.0, 180);
    RecordEvent("skill", "SkillLevelUp", false, sim.id, -1, -1, sim.room_id, 0, sim.name + " reached Level " + std::to_string(after) + " in " + SkillName(sk) + "!");
    AdvanceWishProgress(sim, "skill_up", sk, 1);
  }
}

std::array<float, LifePolicyNet::kOutputDim> LifeEngine::EvalPolicyForSim(const SimAgent& sim) const
{
  std::array<float, LifePolicyNet::kOutputDim> neutral{};
  if (!cfg_.use_policy_net || policy_ == nullptr)
  {
    return neutral;
  }
  std::array<float, LifePolicyNet::kInputDim> feat{};
  for (int i = 0; i < 6; ++i)
  {
    feat[i] = static_cast<float>(sim.motives[i] / 100.0);
  }
  feat[6] = static_cast<float>(sim.mood / 100.0);
  feat[7] = static_cast<float>(std::clamp(household_funds_ / 2500.0, 0.0, 1.0));
  feat[8] = static_cast<float>(CurrentHour()) / 24.0f;
  feat[9] = static_cast<float>(ActiveVisitorCount() > 0 ? 1.0f : 0.0f);
  int broken_cnt = 0;
  for (const auto& o : objects_)
  {
    if (o.broken)
    {
      ++broken_cnt;
    }
  }
  feat[10] = static_cast<float>(std::min(1.0, broken_cnt / 3.0));
  feat[11] = static_cast<float>(std::min(1.0, sim.short_term_wishes.size() / 5.0));
  feat[12] = static_cast<float>(std::min(1.0, sim.long_term_wishes.size() / 3.0));
  int unsold = 0;
  for (const auto& c : crafted_)
  {
    if (!c.sold && !c.installed)
    {
      ++unsold;
    }
  }
  feat[13] = static_cast<float>(std::min(1.0, unsold / 4.0));
  int mats_sum = 0;
  for (int m : materials_)
  {
    mats_sum += m;
  }
  feat[14] = static_cast<float>(std::min(1.0, mats_sum / 24.0));
  feat[15] = static_cast<float>(sim.career_level) / 9.0f;
  return policy_->Evaluate(feat);
}

void LifeEngine::ChooseNextAction(SimAgent& sim)
{
  const auto p_out = EvalPolicyForSim(sim);
  auto p_mul = [&](int idx) -> double
  {
    if (!cfg_.use_policy_net || policy_ == nullptr)
    {
      return 1.0;
    }
    return std::max(0.25, 1.0 + cfg_.policy_blend * static_cast<double>(p_out[idx]));
  };

  auto wish_bonus = [&](const std::string& tag, SkillId sk = SkillId::Count) -> double
  {
    double b = 0.0;
    auto check_list = [&](const std::vector<WishInstance>& list, double mult)
    {
      for (const auto& w : list)
      {
        if (w.action_tag == tag)
        {
          b += 1.65 * mult * cfg_.wish_autonomy_weight;
        }
        else if (tag == "skill_up" && sk != SkillId::Count)
        {
          std::string low = std::string("skill_up_") + SkillName(sk);
          std::transform(low.begin(), low.end(), low.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
          if (w.action_tag == low)
          {
            b += 1.55 * mult * cfg_.wish_autonomy_weight;
          }
        }
      }
    };
    check_list(sim.short_term_wishes, 1.0);
    check_list(sim.long_term_wishes, 0.72);
    return b * p_mul(6);
  };

  std::vector<CandidateAction> cands;
  auto push_cand = [&](std::string type, std::string label, std::string detail, int oid, int tsid, int dur, double score, bool is_basic)
  {
    if (score <= 0.05)
    {
      return;
    }
    const std::string cd_key = type + ":" + detail;
    if (sim.action_cooldowns.count(cd_key) && score < 3.6)
    {
      return;
    }
    cands.push_back({ std::move(type), std::move(label), std::move(detail), oid, tsid, std::max(2, dur), score, is_basic });
  };

  const int hr = CurrentHour();
  const bool night_sleep_window = (hr >= 22 || hr < 7);

  // 1. Survival & Basic Motive Actions (hard physiological priority matching Sims 3 & reality)
  if (auto* wc = FindBestObjectInCategory("toilet"))
  {
    const double bv = sim.motives[static_cast<int>(MotiveId::Bladder)];
    if (bv < 15.0)
    {
      const double b_urg = (bv < -25.0) ? (22.0 + SurvivalUrgency(bv) * 6.0) : (6.0 + SurvivalUrgency(bv) * 4.0);
      push_cand("object_use", "Use Lavatory", "toilet", wc->instance_id, -1, 3, b_urg, true);
    }
  }
  const double ev = sim.motives[static_cast<int>(MotiveId::Energy)];
  const bool should_sleep = (ev < -15.0) || (night_sleep_window && ev < 42.0);
  if (should_sleep)
  {
    const int sleep_ticks = std::clamp(static_cast<int>(std::round((100.0 - ev) / 1.25)), 36, 102);
    const double e_urg = (ev < -35.0) ? (20.0 + SurvivalUrgency(ev) * 5.0) : (night_sleep_window ? 14.5 : 8.5 + SurvivalUrgency(ev) * 4.0);
    if (auto* bed = FindBestObjectInCategory("bed"))
    {
      push_cand("object_use", "Sleep", "sleep", bed->instance_id, -1, sleep_ticks, e_urg, true);
    }
    else
    {
      // Fallback: nap on sofa if all beds temporarily occupied
      if (auto* sofa = FindBestObjectInCategory("sofa"))
      {
        push_cand("object_use", "Sleep", "sleep", sofa->instance_id, -1, 36, e_urg * 0.85, true);
      }
    }
  }
  const double hv = sim.motives[static_cast<int>(MotiveId::Hunger)];
  if (hv < 12.0)
  {
    const double h_urg = (hv < -20.0) ? (19.0 + SurvivalUrgency(hv) * 5.5) : (7.5 + SurvivalUrgency(hv) * 4.5);
    if (auto* stove = FindBestObjectInCategory("stove"))
    {
      push_cand("object_use", "Cook Meal", "cook", stove->instance_id, -1, 8, h_urg + wish_bonus("cook"), true);
    }
    else
    {
      // Broken/busy stove fallback: quick cold pantry meal (never starve!)
      push_cand("object_use", "Cold Pantry Meal", "quick_meal", -1, -1, 4, h_urg * 0.92, true);
    }
  }
  const double hyv = sim.motives[static_cast<int>(MotiveId::Hygiene)];
  if (hyv < 0.0)
  {
    if (auto* bath = FindBestObjectInCategory("bath"))
    {
      const double hy_urg = (hyv < -35.0) ? (15.0 + SurvivalUrgency(hyv) * 4.0) : (5.5 + SurvivalUrgency(hyv) * 3.5);
      push_cand("object_use", "Wash & Bathe", "bath", bath->instance_id, -1, 6, hy_urg, true);
    }
  }
  if (auto* sofa = FindBestObjectInCategory("sofa"))
  {
    const double fv = sim.motives[static_cast<int>(MotiveId::Fun)];
    if (fv < 15.0)
    {
      push_cand("object_use", "Relax on Sofa", "relax", sofa->instance_id, -1, 7, 1.8 + SurvivalUrgency(fv) * 2.0, true);
    }
  }

  // Visiting townies prioritize socializing & relaxing with the household
  if (!sim.is_household)
  {
    for (const auto& hh : sims_)
    {
      if (!hh.is_household || hh.at_work)
      {
        continue;
      }
      const auto rel = GetRelationship(sim.id, hh.id);
      push_cand("social", "Friendly Chat", "chat", -1, hh.id, 10, 2.2 + (rel.friendship < 20 ? 0.5 : 0.2), false);
    }
  }
  else
  {
    // 2. Social, Group Salon, Romance, Mentoring, Rivalry & Move-In
    for (const auto& other : sims_)
    {
      if (other.id == sim.id || other.at_work || (!other.is_household && !other.is_visiting))
      {
        continue;
      }
      const auto rel = GetRelationship(sim.id, other.id);
      const bool recent_pair = ((tick_ - rel.last_interaction_tick) < kTicksPerHour * 2);
      const double pair_damp = recent_pair ? 0.45 : 1.0;
      const double soc_base =
        (0.65 + SurvivalUrgency(sim.motives[static_cast<int>(MotiveId::Social)]) * 1.35) * cfg_.social_autonomy_weight * TraitSocialWeight(sim) * p_mul(0) * pair_damp;
      const double vis_boost = other.is_visiting ? 1.15 : 0.0;

      // Move-in offer when visiting friend has high friendship & household has space
      if (!other.is_household && other.is_visiting && rel.friendship >= 52.0 && HouseholdCount() < cfg_.max_household_size)
      {
        push_cand("social", "Invite to Join Household", "ask_move_in", -1, other.id, 8, 5.2 + wish_bonus("move_in"), false);
      }
      // Reconciliation arc for rivals/enemies
      if (rel.friendship <= -8.0)
      {
        push_cand("social", "Apologize & Reconcile", "apologize", -1, other.id, 9, 2.8 + wish_bonus("reconcile"), false);
      }
      // Romantic ladder (only meaningfully weighted once acquainted & not spammed back-to-back)
      if (!recent_pair && ((rel.friendship >= 22.0 && other.is_household) || (other.is_visiting && rel.friendship >= 24.0)))
      {
        const double rom_s = (0.65 + (rel.romance > 15.0 ? 0.45 : 0.0)) * cfg_.romance_autonomy_weight * TraitRomanceWeight(sim) * p_mul(1) + wish_bonus("social_romance") * 0.7;
        if (rel.romance >= 30.0)
        {
          push_cand("social", "Share Romantic Kiss", "first_kiss", -1, other.id, 8, rom_s * 1.05, false);
        }
        else if (rel.romance >= 14.0)
        {
          push_cand("social", "Walk Arm-in-Arm", "hold_hands", -1, other.id, 10, rom_s * 1.0, false);
        }
        else
        {
          push_cand("social", "Charming Flirtation", "flirt", -1, other.id, 8, rom_s * 0.90, false);
        }
      }
      // Deep talk, witty anecdote, chess, tea salon, mentor (realistic 45-90 min durations)
      push_cand("social", "Deep Conversation", "deep_talk", -1, other.id, 11, soc_base * 0.95 + vis_boost + wish_bonus("social_deep") * 0.75, false);
      push_cand("social", "Tell Witty Anecdote", "tell_joke", -1, other.id, 8, soc_base * 0.85 + vis_boost + wish_bonus("social_funny") * 0.75, false);
      if (rel.friendship >= 12.0)
      {
        push_cand("social", "Mentor Craft & Skill", "mentor_skill", -1, other.id, 16, soc_base * 0.92 + wish_bonus("social_mentor") * 0.85, false);
      }
      if (CountObjectsByCategory("social") > 0)
      {
        push_cand("social", "Host Parlor Tea Salon", "host_tea_salon", -1, other.id, 16, soc_base * 0.95 + vis_boost + wish_bonus("tea_salon") * 0.85, false);
        push_cand("social", "Play Friendly Chess Match", "chess_match", -1, other.id, 14, soc_base * 0.85, false);
      }
      if (HasTrait(sim, TraitId::HotHeaded) && rel.romance < 10.0)
      {
        push_cand("social", "Heated Argument", "argue", -1, other.id, 8, 1.45 * TraitMeanWeight(sim) * p_mul(7) * pair_damp, false);
      }
      else if (rel.friendship < 35.0)
      {
        push_cand("social", "Heated Argument", "argue", -1, other.id, 8, 0.55 * TraitMeanWeight(sim) * p_mul(7) * pair_damp, false);
      }
    }

    // 3. Invite neighbor if no visitor is currently home (moderate realistic rate)
    if (ActiveVisitorCount() == 0 && !sim.action_cooldowns.count("invite_visitor:invite_visitor"))
    {
      push_cand("invite_visitor", "Invite Neighbor", "invite_visitor", -1, -1, 4, 1.35 * TraitSocialWeight(sim) * p_mul(0) + wish_bonus("invite_visitor") * 0.8, false);
    }

    // 4. Repair, Upgrade & Clean broken/dirty objects
    for (const auto& o : objects_)
    {
      const auto* def = catalog_.FindObject(o.catalog_id);
      if (!def)
      {
        continue;
      }
      if (o.broken)
      {
        const double r_score = (HasTrait(sim, TraitId::Handy) ? 4.4 : 3.2) + wish_bonus("repair");
        push_cand("repair", "Repair " + def->name, o.catalog_id, o.instance_id, -1, 14, r_score, false);
      }
      else if (def->breakable && !o.upgraded && SkillInt(sim, SkillId::Handiness) >= 2)
      {
        push_cand("upgrade", "Upgrade " + def->name, o.catalog_id, o.instance_id, -1, 18, 1.45 * TraitCraftWeight(sim) + wish_bonus("upgrade"), false);
      }
      else if (o.dirty >= 55.0)
      {
        const double c_score = HasTrait(sim, TraitId::Neat) ? 2.4 : (HasTrait(sim, TraitId::Slob) ? 0.45 : 1.25);
        push_cand("clean", "Clean " + def->name, o.catalog_id, o.instance_id, -1, 6, c_score, true);
      }
    }

    // 5. Gather raw materials & Craft recipes (realistic 1.5 - 3 hr durations)
    int low_mats = 0;
    for (int m : materials_)
    {
      if (m <= 1)
      {
        ++low_mats;
      }
    }
    if (low_mats >= 3 || (low_mats >= 1 && HasTrait(sim, TraitId::Collector)))
    {
      push_cand("gather", "Gather Raw Materials", "gather", -1, -1, 18, (1.55 + 0.14 * low_mats) * cfg_.craft_autonomy_weight * p_mul(3) + wish_bonus("gather") * 0.8, false);
    }

    for (const auto& rec : catalog_.Recipes())
    {
      if (SkillInt(sim, rec.skill) < rec.min_skill_level || !CanAffordRecipe(rec))
      {
        continue;
      }
      const double sk_fit = 1.0 + 0.10 * sim.skills[static_cast<size_t>(rec.skill)];
      const double cr_score = (1.30 * sk_fit) * cfg_.craft_autonomy_weight * TraitCraftWeight(sim) * p_mul(2) + wish_bonus("craft") * 0.75
                              + (rec.daily_royalty_gbp > 0.0 ? wish_bonus("royalty_work") * 0.85 : 0.0);
      push_cand("craft", "Craft " + rec.name, rec.id, -1, -1, rec.duration_ticks * 2 + 4, cr_score, false);
    }

    // 6. Sell unsold crafted items
    for (const auto& ci : crafted_)
    {
      if (!ci.sold && !ci.installed)
      {
        const double need_cash = (household_funds_ < cfg_.household_reserve_gbp + 200) ? 1.25 : 0.0;
        push_cand("sell", "Sell " + ci.name, ci.recipe_id, ci.id, -1, 6, (1.65 + need_cash) * p_mul(3) + wish_bonus("sell_item") * 0.8, false);
        break;
      }
    }

    // 7. Skill practice objects (1.5 - 2 hr study sessions)
    for (const auto& o : objects_)
    {
      if (o.broken)
      {
        continue;
      }
      const auto* def = catalog_.FindObject(o.catalog_id);
      if (!def || def->trained_skill == SkillId::Count || def->category == "bed" || def->category == "stove")
      {
        continue;
      }
      if (def->capacity > 0 && static_cast<int>(o.occupants.size()) >= def->capacity)
      {
        continue;
      }
      const double sk_s = 1.15 * cfg_.skill_autonomy_weight * TraitSkillMul(sim, def->trained_skill) * p_mul(2) + wish_bonus("skill_up", def->trained_skill) * 0.75;
      push_cand("object_use", "Practice " + std::string(SkillName(def->trained_skill)), def->id, o.instance_id, -1, def->duration_ticks * 2, sk_s, false);
    }

    // 8. Autonomous Buy, Remodel / Expand, and Career Switch (high-level autonomy)
    if (household_funds_ > cfg_.household_reserve_gbp + 320)
    {
      // Buy missing high-value Sims 3 items
      static const char* kDesired[] = { "parlor_piano", "brass_telescope",  "fencing_rack",  "clawfoot_bathtub", "copper_range",
                                        "assay_bench",  "hearth_fireplace", "curio_cabinet", "banquet_table" };
      for (const char* oid : kDesired)
      {
        bool owned = false;
        for (const auto& o : objects_)
        {
          if (o.catalog_id == oid)
          {
            owned = true;
            break;
          }
        }
        if (owned)
        {
          continue;
        }
        const auto* def = catalog_.FindObject(oid);
        if (def && household_funds_ >= def->price + cfg_.household_reserve_gbp)
        {
          push_cand("buy", "Buy " + def->name, oid, -1, -1, 3, 1.45 * cfg_.buy_remodel_weight * p_mul(5) + wish_bonus("buy_object"), false);
          break;
        }
      }

      // Remodel room or expand wing
      if (household_funds_ >= 420 + cfg_.household_reserve_gbp)
      {
        RoomState* lowest_r = &rooms_[1];
        for (auto& r : rooms_)
        {
          if (!r.is_outside && r.room_score < lowest_r->room_score)
          {
            lowest_r = &r;
          }
        }
        push_cand(
          "remodel", "Remodel " + lowest_r->name, std::to_string(lowest_r->id), -1, lowest_r->id, 6, 1.25 * cfg_.buy_remodel_weight * p_mul(5) + wish_bonus("remodel"), false);
      }
    }

    // Autonomous career switch if a preferred career strongly outmatches current career
    if ((CurrentDay() - sim.last_career_switch_day) >= 8 && sim.career_level <= 2)
    {
      CareerId best_c = sim.career;
      double best_lv = (sim.career == CareerId::Unemployed) ? -1.0 : sim.skills[static_cast<size_t>(catalog_.GetCareer(sim.career).primary_skill)];
      for (int ci = 1; ci < static_cast<int>(CareerId::Count); ++ci)
      {
        const auto cid = static_cast<CareerId>(ci);
        if (cid == sim.career)
        {
          continue;
        }
        const double lv = sim.skills[static_cast<size_t>(catalog_.GetCareer(cid).primary_skill)];
        if (lv > best_lv + 1.8)
        {
          best_lv = lv;
          best_c = cid;
        }
      }
      if (best_c != sim.career)
      {
        push_cand("switch_career",
                  std::string("Switch to ") + CareerName(best_c),
                  std::to_string(static_cast<int>(best_c)),
                  -1,
                  -1,
                  3,
                  1.45 * p_mul(4) + wish_bonus("switch_career"),
                  false);
      }
    }
  }

  if (cands.empty())
  {
    sim.active_action = { "idle", "Daydream", "idle", -1, -1, 3, 3, true };
    return;
  }

  std::sort(cands.begin(), cands.end(), [](const CandidateAction& a, const CandidateAction& b) { return a.score > b.score; });

  // Deterministic pick for urgent physiological survival needs (never gamble sleep/food vs flirt!)
  size_t pick = 0;
  if (cands[0].score < 10.0)
  {
    // Top-4 weighted random pick (matching FreeSO VMFindBestAction)
    const size_t top_n = std::min<size_t>(4, cands.size());
    double total_w = 0.0;
    for (size_t i = 0; i < top_n; ++i)
    {
      total_w += cands[i].score;
    }
    std::uniform_real_distribution<double> u(0.0, total_w);
    double r = u(rng_);
    for (size_t i = 0; i < top_n; ++i)
    {
      r -= cands[i].score;
      if (r <= 0.0)
      {
        pick = i;
        break;
      }
    }
  }

  const auto& chosen = cands[pick];
  sim.active_action = { chosen.action_type,   chosen.label,          chosen.detail_id,      chosen.target_object_id,
                        chosen.target_sim_id, chosen.duration_ticks, chosen.duration_ticks, chosen.is_basic };
  if (auto* obj = FindObjectById(chosen.target_object_id))
  {
    if (obj->capacity > 0 && std::find(obj->occupants.begin(), obj->occupants.end(), sim.id) == obj->occupants.end())
    {
      obj->occupants.push_back(sim.id);
    }
  }
}

void LifeEngine::CompleteAction(SimAgent& sim)
{
  const ActiveAction act = sim.active_action;
  sim.active_action = {};

  if (auto* obj = FindObjectById(act.target_object_id))
  {
    obj->occupants.erase(std::remove(obj->occupants.begin(), obj->occupants.end(), sim.id), obj->occupants.end());
  }

  // Short repeat cooldown on non-basic actions to keep daily life varied
  if (!act.is_basic && !act.detail_id.empty())
  {
    const int cd_hrs = (act.action_type == "invite_visitor") ? 18 : 3;
    sim.action_cooldowns[act.action_type + ":" + act.detail_id] = kTicksPerHour * cd_hrs;
  }

  if (act.action_type == "object_use")
  {
    CompleteObjectUse(sim, act);
  }
  else if (act.action_type == "social")
  {
    CompleteSocial(sim, act);
  }
  else if (act.action_type == "craft")
  {
    CompleteCraft(sim, act);
  }
  else if (act.action_type == "gather")
  {
    CompleteGather(sim);
  }
  else if (act.action_type == "repair")
  {
    CompleteRepairOrUpgrade(sim, act, false);
  }
  else if (act.action_type == "upgrade")
  {
    CompleteRepairOrUpgrade(sim, act, true);
  }
  else if (act.action_type == "clean")
  {
    CompleteClean(sim, act);
  }
  else if (act.action_type == "buy")
  {
    CompleteBuy(sim, act);
  }
  else if (act.action_type == "remodel")
  {
    CompleteRemodel(sim, act);
  }
  else if (act.action_type == "sell")
  {
    CompleteSell(sim, act);
  }
  else if (act.action_type == "switch_career")
  {
    CompleteSwitchCareer(sim, act);
  }
  else if (act.action_type == "invite_visitor")
  {
    CompleteInviteVisitor(sim);
  }
}

void LifeEngine::CompleteObjectUse(SimAgent& sim, const ActiveAction& act)
{
  if (act.detail_id == "quick_meal")
  {
    sim.meals_eaten += 1;
    sim.motives[static_cast<int>(MotiveId::Hunger)] = std::clamp(sim.motives[static_cast<int>(MotiveId::Hunger)] + 58.0, -100.0, 100.0);
    household_funds_ = std::max(0, household_funds_ - 4);
    AddMoodlet(sim, "cold_meal", "Quick Cold Meal", -4.0, 120);
    RecordEvent("basic", "QuickMeal", true, sim.id, -1, -1, 2, -4, sim.name + " grabbed a quick pantry meal (-GBP 4).");
    return;
  }

  WorldObject* obj = FindObjectById(act.target_object_id);
  if (!obj)
  {
    return;
  }
  const auto* def = catalog_.FindObject(obj->catalog_id);
  if (!def)
  {
    return;
  }
  sim.room_id = obj->room_id;

  // Apply motive deltas
  for (int i = 0; i < 6; ++i)
  {
    sim.motives[i] = std::clamp(sim.motives[i] + def->motive_deltas[i], -100.0, 100.0);
  }

  // Wear & dirtiness
  if (def->breakable && !obj->upgraded)
  {
    std::uniform_real_distribution<double> u01(0.0, 1.0);
    obj->durability = std::max(0.0, obj->durability - (5.5 + u01(rng_) * 5.0) * cfg_.breakage_wear_scale);
    if (obj->durability <= 0.0)
    {
      obj->broken = true;
      RecordEvent("random", "ApplianceBroken", false, sim.id, -1, obj->instance_id, obj->room_id, 0, def->name + " broke down while " + sim.name + " was using it!");
    }
  }
  if (def->dirtyable)
  {
    obj->dirty = std::min(100.0, obj->dirty + 14.0);
  }

  if (act.detail_id == "sleep")
  {
    if (sim.motives[static_cast<int>(MotiveId::Energy)] > 72.0)
    {
      AddMoodlet(sim, "well_rested", "Well Rested", 16.0, 480);
    }
    RecordEvent("basic", "SleepFinished", true, sim.id, -1, obj->instance_id, obj->room_id, 0, sim.name + " woke up refreshed.");
  }
  else if (act.detail_id == "cook")
  {
    sim.meals_eaten += 1;
    const int cook_lv = SkillInt(sim, SkillId::Cooking);
    if (cook_lv >= 2)
    {
      AddMoodlet(sim, "great_meal", "Delicious Home-Cooked Meal", 14.0, 240);
    }
    AdvanceWishProgress(sim, "cook", SkillId::Cooking, 1);
    RecordEvent("basic", "CookMeal", true, sim.id, -1, obj->instance_id, obj->room_id, 0, sim.name + " prepared and enjoyed a warm meal.");
  }
  else if (act.detail_id == "toilet" || act.detail_id == "bath" || act.detail_id == "relax")
  {
    RecordEvent("basic", "BasicNeed", true, sim.id, -1, obj->instance_id, obj->room_id, 0, sim.name + " finished " + act.label + ".");
  }

  if (def->trained_skill != SkillId::Count && def->skill_xp_per_use > 0.0)
  {
    GrantSkillXp(sim, def->trained_skill, def->skill_xp_per_use);
  }
}

void LifeEngine::UpdateRelationshipTiers(SimAgent& a, SimAgent& b, Relationship& rel)
{
  const RelationTier old_f = rel.status_tier;
  if (rel.friendship >= 82.0)
  {
    rel.status_tier = RelationTier::BestFriend;
  }
  else if (rel.friendship >= 62.0)
  {
    rel.status_tier = RelationTier::GoodFriend;
  }
  else if (rel.friendship >= 40.0)
  {
    rel.status_tier = RelationTier::Friend;
  }
  else if (rel.friendship >= 12.0)
  {
    rel.status_tier = RelationTier::Acquaintance;
  }
  else if (rel.friendship <= -45.0)
  {
    rel.status_tier = RelationTier::Enemy;
  }
  else if (rel.friendship <= -18.0)
  {
    rel.status_tier = RelationTier::Rival;
  }
  else
  {
    rel.status_tier = RelationTier::Stranger;
  }

  if (rel.status_tier != old_f
      && (rel.status_tier == RelationTier::Friend || rel.status_tier == RelationTier::GoodFriend || rel.status_tier == RelationTier::BestFriend
          || rel.status_tier == RelationTier::Rival || rel.status_tier == RelationTier::Enemy))
  {
    RecordEvent("relationship", "RelationshipMilestone", false, a.id, b.id, -1, a.room_id, 0, a.name + " and " + b.name + " became " + RelationTierName(rel.status_tier) + "s!");
    if (rel.status_tier >= RelationTier::Friend)
    {
      AddMoodlet(a, "new_friend", "Warm Friendship", 14.0, 360);
      AddMoodlet(b, "new_friend", "Warm Friendship", 14.0, 360);
      AdvanceWishProgress(a, "make_friend", SkillId::Charisma, 1);
      AdvanceWishProgress(b, "make_friend", SkillId::Charisma, 1);
    }
  }

  const RomanticTier old_r = rel.romantic_tier;
  if (rel.romance >= 76.0)
  {
    rel.romantic_tier = RomanticTier::Engaged;
  }
  else if (rel.romance >= 52.0)
  {
    rel.romantic_tier = RomanticTier::Partner;
  }
  else if (rel.romance >= 22.0)
  {
    rel.romantic_tier = RomanticTier::RomanticInterest;
  }
  if (rel.romantic_tier != old_r && rel.romantic_tier > old_r)
  {
    RecordEvent(
      "relationship", "RomanceMilestone", false, a.id, b.id, -1, a.room_id, 0, a.name + " and " + b.name + " reached romantic stage: " + RomanticTierName(rel.romantic_tier) + "!");
    AddMoodlet(a, "romance_bloom", "Heart Aflutter", 22.0, 480);
    AddMoodlet(b, "romance_bloom", "Heart Aflutter", 22.0, 480);
  }
}

void LifeEngine::CompleteSocial(SimAgent& sim, const ActiveAction& act)
{
  SimAgent* other = FindSimById(act.target_sim_id);
  const SocialActionDef* sdef = catalog_.FindSocial(act.detail_id);
  if (!other || !sdef)
  {
    return;
  }

  Relationship& rel = MutableRel(sim.id, other->id);
  rel.interaction_count += 1;
  rel.last_interaction_tick = tick_;
  rel.shared_memories += 1;
  sim.social_actions += 1;

  // Contextual tone momentum bonus
  const double tone_bonus = (rel.context_tone == sdef->tone && sdef->tone != SocialTone::Mean) ? 1.25 : 1.0;
  rel.context_tone = sdef->tone;
  rel.context_momentum = std::min(5.0, rel.context_momentum + 1.0);

  rel.friendship = std::clamp(rel.friendship + sdef->friendship_delta * tone_bonus, -100.0, 100.0);
  rel.romance = std::clamp(rel.romance + sdef->romance_delta * tone_bonus, -100.0, 100.0);

  sim.motives[static_cast<int>(MotiveId::Social)] = std::clamp(sim.motives[static_cast<int>(MotiveId::Social)] + sdef->social_motive, -100.0, 100.0);
  sim.motives[static_cast<int>(MotiveId::Fun)] = std::clamp(sim.motives[static_cast<int>(MotiveId::Fun)] + sdef->fun_motive, -100.0, 100.0);
  other->motives[static_cast<int>(MotiveId::Social)] = std::clamp(other->motives[static_cast<int>(MotiveId::Social)] + sdef->social_motive * 0.85, -100.0, 100.0);
  other->motives[static_cast<int>(MotiveId::Fun)] = std::clamp(other->motives[static_cast<int>(MotiveId::Fun)] + sdef->fun_motive * 0.85, -100.0, 100.0);

  GrantSkillXp(sim, SkillId::Charisma, 0.22);

  if (sdef->is_move_in && !other->is_household && HouseholdCount() < cfg_.max_household_size)
  {
    other->is_household = true;
    other->is_visiting = false;
    other->room_id = 1;
    // Ensure growing household has enough bed capacity
    int bed_cap = 0;
    for (const auto& o : objects_)
    {
      const auto* bd = catalog_.FindObject(o.catalog_id);
      if (bd && bd->category == "bed")
      {
        bed_cap += bd->capacity;
      }
    }
    if (bed_cap < HouseholdCount())
    {
      SpawnObject("cottage_bed", 4);
    }
    EnsureWishes(*other);
    move_ins_ += 1;
    AddMoodlet(sim, "family_grew", "New Household Member!", 25.0, 720);
    AddMoodlet(*other, "welcome_home", "Welcomed into Household", 28.0, 720);
    RecordEvent("relationship", "VisitorMovedIn", false, sim.id, other->id, -1, 1, 0, sim.name + " invited " + other->name + " to move into the household!");
    AdvanceWishProgress(sim, "move_in", SkillId::Charisma, 1);
  }
  else if (sdef->is_mentor)
  {
    SkillId best_sk = SkillId::Logic;
    double best_v = -1.0;
    for (int k = 0; k < 10; ++k)
    {
      if (sim.skills[k] > best_v)
      {
        best_v = sim.skills[k];
        best_sk = static_cast<SkillId>(k);
      }
    }
    GrantSkillXp(*other, best_sk, 0.55);
    GrantSkillXp(sim, SkillId::Charisma, 0.25);
    RecordEvent("social", "SocialMentor", false, sim.id, other->id, -1, sim.room_id, 0, sim.name + " mentored " + other->name + " in " + SkillName(best_sk) + ".");
    AdvanceWishProgress(sim, "social_mentor", best_sk, 1);
  }
  else if (sdef->id == "host_tea_salon")
  {
    // Boost all present household Sims & visitors!
    for (auto& guest : sims_)
    {
      if (guest.id == sim.id || guest.at_work || (!guest.is_household && !guest.is_visiting))
      {
        continue;
      }
      auto& grel = MutableRel(sim.id, guest.id);
      grel.friendship = std::clamp(grel.friendship + 6.0, -100.0, 100.0);
      guest.motives[static_cast<int>(MotiveId::Social)] = std::clamp(guest.motives[static_cast<int>(MotiveId::Social)] + 18.0, -100.0, 100.0);
      guest.motives[static_cast<int>(MotiveId::Fun)] = std::clamp(guest.motives[static_cast<int>(MotiveId::Fun)] + 12.0, -100.0, 100.0);
      AddMoodlet(guest, "great_salon", "Memorable Tea Salon", 14.0, 300);
    }
    RecordEvent("social", "GroupTeaSalon", false, sim.id, other->id, -1, 1, 0, sim.name + " hosted a lively Belle Epoque parlor tea salon!");
    AdvanceWishProgress(sim, "tea_salon", SkillId::Charisma, 1);
  }
  else if (sdef->is_reconcile)
  {
    RecordEvent("social", "SocialReconcile", false, sim.id, other->id, -1, sim.room_id, 0, sim.name + " apologized and reconciled with " + other->name + ".");
    AdvanceWishProgress(sim, "reconcile", SkillId::Charisma, 1);
  }
  else if (sdef->tone == SocialTone::Mean)
  {
    AddMoodlet(*other, "insulted", "Hurt Feelings", -14.0, 240);
    RecordEvent("social", "SocialArgue", false, sim.id, other->id, -1, sim.room_id, 0, sim.name + " and " + other->name + " had a heated argument.");
  }
  else if (sdef->tone == SocialTone::Romantic)
  {
    AddMoodlet(sim, "flirty_sparks", "Flirty Sparks", 14.0, 240);
    RecordEvent("social", "SocialFlirt", false, sim.id, other->id, -1, sim.room_id, 0, sim.name + " shared a romantic moment (" + sdef->name + ") with " + other->name + ".");
    AdvanceWishProgress(sim, "social_romance", SkillId::Charisma, 1);
  }
  else if (sdef->tone == SocialTone::Funny)
  {
    RecordEvent("social", "SocialFunny", false, sim.id, other->id, -1, sim.room_id, 0, sim.name + " entertained " + other->name + " with a witty anecdote.");
    AdvanceWishProgress(sim, "social_funny", SkillId::Charisma, 1);
  }
  else
  {
    RecordEvent("social", "SocialDeep", false, sim.id, other->id, -1, sim.room_id, 0, sim.name + " enjoyed " + sdef->name + " with " + other->name + ".");
    AdvanceWishProgress(sim, "social_deep", SkillId::Charisma, 1);
  }

  UpdateRelationshipTiers(sim, *other, rel);
}

void LifeEngine::CompleteCraft(SimAgent& sim, const ActiveAction& act)
{
  const RecipeDef* rec = catalog_.FindRecipe(act.detail_id);
  if (!rec || !CanAffordRecipe(*rec))
  {
    return;
  }
  ConsumeRecipeIngredients(*rec);
  GrantSkillXp(sim, rec->skill, 0.72);

  const int lv = SkillInt(sim, rec->skill);
  std::uniform_real_distribution<double> u01(0.0, 1.0);
  int quality = 1;
  if (lv >= 5 || u01(rng_) < 0.25 + 0.08 * lv)
  {
    quality = (lv >= 6 && u01(rng_) < 0.45) ? 3 : 2;
  }
  const int val = static_cast<int>(std::round(rec->base_value_gbp * (0.85 + quality * 0.35)));

  CraftedItem ci;
  ci.id = next_crafted_id_++;
  ci.recipe_id = rec->id;
  ci.name = rec->name;
  ci.creator_id = sim.id;
  ci.quality = quality;
  ci.value_gbp = val;

  // Install into house if it's high-quality decor/furniture and not saturated
  bool installed_now = false;
  if (!rec->install_object_id.empty() && quality >= 2 && CountObjectsByCategory("decor") < 12 && u01(rng_) < 0.42)
  {
    const int oid = SpawnObject(rec->install_object_id, 1);
    if (auto* obj = FindObjectById(oid))
    {
      obj->quality = quality;
    }
    ci.installed = true;
    installed_now = true;
  }

  if (rec->daily_royalty_gbp > 0.0)
  {
    sim.royalties_per_day += rec->daily_royalty_gbp * (0.8 + quality * 0.25);
    AdvanceWishProgress(sim, "royalty_work", rec->skill, 1);
  }

  crafted_.push_back(ci);
  sim.items_crafted += 1;
  if (quality == 3)
  {
    AddMoodlet(sim, "masterpiece", "Created a Masterpiece!", 26.0, 600);
  }
  RecordEvent("craft",
              "ItemCrafted",
              false,
              sim.id,
              -1,
              -1,
              3,
              0,
              sim.name + " crafted \"" + rec->name + "\" (Q" + std::to_string(quality) + (installed_now ? ", installed in Parlor)" : ", est. GBP " + std::to_string(val) + ")."));
  AdvanceWishProgress(sim, "craft", rec->skill, 1);
}

void LifeEngine::CompleteGather(SimAgent& sim)
{
  std::uniform_int_distribution<int> d_mat(0, static_cast<int>(MaterialId::Count) - 1);
  const MaterialId m1 = static_cast<MaterialId>(d_mat(rng_));
  const MaterialId m2 = static_cast<MaterialId>(d_mat(rng_));
  materials_[static_cast<size_t>(m1)] += 2;
  materials_[static_cast<size_t>(m2)] += 2;
  GrantSkillXp(sim, SkillId::Gardening, 0.35);
  GrantSkillXp(sim, SkillId::Athletics, 0.20);
  RecordEvent("craft", "MaterialGathered", false, sim.id, -1, -1, 0, 0, sim.name + " gathered 2 " + MaterialName(m1) + " and 2 " + MaterialName(m2) + ".");
  AdvanceWishProgress(sim, "gather", SkillId::Gardening, 1);
}

void LifeEngine::CompleteRepairOrUpgrade(SimAgent& sim, const ActiveAction& act, bool is_upgrade)
{
  WorldObject* obj = FindObjectById(act.target_object_id);
  if (!obj)
  {
    return;
  }
  const auto* def = catalog_.FindObject(obj->catalog_id);
  GrantSkillXp(sim, SkillId::Handiness, is_upgrade ? 0.70 : 0.55);
  if (is_upgrade)
  {
    if (obj->upgraded)
    {
      return;
    }
    obj->upgraded = true;
    obj->durability = 100.0;
    obj->room_impact += 6.0;
    AddMoodlet(sim, "upgraded_item", "Ingenious Upgrade!", 15.0, 300);
    RecordEvent(
      "craft", "ApplianceUpgraded", false, sim.id, -1, obj->instance_id, obj->room_id, 0, sim.name + " upgraded " + (def ? def->name : obj->catalog_id) + " to unbreakable!");
    AdvanceWishProgress(sim, "upgrade", SkillId::Handiness, 1);
    AdvanceWishProgress(sim, "repair", SkillId::Handiness, 1);
  }
  else
  {
    if (!obj->broken)
    {
      return;
    }
    obj->broken = false;
    obj->durability = 100.0;
    AddMoodlet(sim, "repaired_it", "Repaired It Myself!", 16.0, 300);
    RecordEvent("craft", "ApplianceRepaired", false, sim.id, -1, obj->instance_id, obj->room_id, 0, sim.name + " repaired the broken " + (def ? def->name : obj->catalog_id) + ".");
    AdvanceWishProgress(sim, "repair", SkillId::Handiness, 1);
  }
}

void LifeEngine::CompleteClean(SimAgent& sim, const ActiveAction& act)
{
  if (auto* obj = FindObjectById(act.target_object_id))
  {
    obj->dirty = 0.0;
    RecordEvent("basic", "CleanedObject", true, sim.id, -1, obj->instance_id, obj->room_id, 0, sim.name + " tidied up an appliance.");
  }
}

void LifeEngine::CompleteBuy(SimAgent& sim, const ActiveAction& act)
{
  const auto* def = catalog_.FindObject(act.detail_id);
  if (!def || household_funds_ < def->price)
  {
    return;
  }
  household_funds_ -= def->price;
  int room_id = 1;
  for (const auto& r : rooms_)
  {
    if (r.name.find(def->preferred_room) != std::string::npos)
    {
      room_id = r.id;
      break;
    }
  }
  const int oid = SpawnObject(def->id, room_id);
  UpdateRoomScores();
  AddMoodlet(sim, "new_purchase", "Delightful New Furnishing", 14.0, 300);
  RecordEvent("economy", "ObjectPurchased", false, sim.id, -1, oid, room_id, -def->price, sim.name + " purchased a " + def->name + " (-GBP " + std::to_string(def->price) + ").");
  AdvanceWishProgress(sim, "buy_object", SkillId::Count, 1);
}

void LifeEngine::CompleteRemodel(SimAgent& sim, const ActiveAction& act)
{
  const int cost = 360;
  if (household_funds_ < cost)
  {
    return;
  }
  household_funds_ -= cost;
  sim.room_remodels += 1;

  // Every 2nd remodel expands the house with a brand new wing!
  if ((room_expansions_ == 0 && household_funds_ > 250) || (rooms_.size() < 8 && (sim.room_remodels % 2) == 0))
  {
    const int new_id = static_cast<int>(rooms_.size());
    const char* wing_names[] = { "Conservatory Sunroom", "Private Library", "Music Gallery" };
    const char* nm = wing_names[room_expansions_ % 3];
    rooms_.push_back({ new_id, nm, 18, 3, 2, 16.0, 26.0, false, 1 });
    room_expansions_ += 1;
    UpdateRoomScores();
    AddMoodlet(sim, "new_room", "Expanded Residence!", 22.0, 480);
    RecordEvent("architecture", "RoomExpanded", false, sim.id, -1, -1, new_id, -cost, sim.name + " built a new wing: " + nm + " (-GBP " + std::to_string(cost) + ")!");
  }
  else
  {
    int rid = act.target_sim_id;
    for (auto& r : rooms_)
    {
      if (r.id == rid)
      {
        r.floor_tier = std::min(4, r.floor_tier + 1);
        r.wall_tier = std::min(3, r.wall_tier + 1);
        r.decor_bonus += 8.0;
        r.remodel_count += 1;
        UpdateRoomScores();
        AddMoodlet(sim, "remodeled", "Refreshed Room!", 18.0, 420);
        RecordEvent("architecture",
                    "RoomRemodeled",
                    false,
                    sim.id,
                    -1,
                    -1,
                    r.id,
                    -cost,
                    sim.name + " remodeled " + r.name + " with finer wallpaper and parquet (-GBP " + std::to_string(cost) + ").");
        break;
      }
    }
  }
  AdvanceWishProgress(sim, "remodel", SkillId::Handiness, 1);
}

void LifeEngine::CompleteSell(SimAgent& sim, const ActiveAction& act)
{
  for (auto& ci : crafted_)
  {
    if (ci.id == act.target_object_id && !ci.sold)
    {
      const double ch_bonus = 1.0 + 0.05 * sim.skills[static_cast<size_t>(SkillId::Charisma)];
      const int payout = static_cast<int>(std::round(ci.value_gbp * ch_bonus));
      ci.sold = true;
      household_funds_ += payout;
      sim.items_sold += 1;
      RecordEvent("economy", "ItemSold", false, sim.id, -1, -1, 1, payout, sim.name + " sold \"" + ci.name + "\" at the exchange (+GBP " + std::to_string(payout) + ").");
      AdvanceWishProgress(sim, "sell_item", SkillId::Charisma, 1);
      return;
    }
  }
}

void LifeEngine::CompleteSwitchCareer(SimAgent& sim, const ActiveAction& act)
{
  const int c_int = std::stoi(act.detail_id);
  const auto new_c = static_cast<CareerId>(std::clamp(c_int, 1, static_cast<int>(CareerId::Count) - 1));
  const auto old_c = sim.career;
  if (new_c == old_c)
  {
    return;
  }
  sim.career = new_c;
  sim.career_level = std::max(0, std::min(2, SkillInt(sim, catalog_.GetCareer(new_c).primary_skill) / 2));
  sim.career_perf = 20.0;
  sim.last_career_switch_day = CurrentDay();
  sim.career_switches += 1;
  AddMoodlet(sim, "new_career", "Fresh Calling!", 16.0, 480);
  RecordEvent("career", "CareerSwitched", false, sim.id, -1, -1, -1, 0, sim.name + " switched career from " + CareerName(old_c) + " to " + CareerName(new_c) + "!");
  AdvanceWishProgress(sim, "switch_career", SkillId::Count, 1);
}

void LifeEngine::CompleteInviteVisitor(SimAgent& sim)
{
  std::vector<SimAgent*> townies;
  for (auto& s : sims_)
  {
    if (!s.is_household && !s.is_visiting)
    {
      townies.push_back(&s);
    }
  }
  if (townies.empty())
  {
    return;
  }
  // Prefer highest existing friendship so repeat friends deepen toward Move-In!
  std::sort(townies.begin(), townies.end(), [&](SimAgent* a, SimAgent* b) { return GetRelationship(sim.id, a->id).friendship > GetRelationship(sim.id, b->id).friendship; });
  SimAgent* guest = townies[0];
  guest->is_visiting = true;
  guest->room_id = 1;
  guest->visit_end_tick = tick_ + kTicksPerHour * 5;
  guest->motives = { 58.0, 68.0, 74.0, 42.0, 74.0, 58.0 };
  visitors_arrived_ += 1;
  RecordEvent("random", "VisitorArrived", false, sim.id, guest->id, -1, 1, 0, sim.name + " invited " + guest->name + " over for an afternoon call.");
  AdvanceWishProgress(sim, "invite_visitor", SkillId::Charisma, 1);
}

void LifeEngine::CaptureSnapshot()
{
  DailySnapshot sn;
  sn.day = CurrentDay();
  sn.household_funds = household_funds_;
  sn.household_size = HouseholdCount();
  sn.room_count = static_cast<int>(rooms_.size());
  sn.object_count = static_cast<int>(objects_.size());
  sn.avg_mood = AverageMood();
  for (const auto& s : sims_)
  {
    if (!s.is_household)
    {
      continue;
    }
    sn.total_wishes_fulfilled += s.wishes_fulfilled;
    for (double v : s.skills)
    {
      sn.total_skill_levels += static_cast<int>(std::floor(v));
    }
  }
  for (const auto& [k, rel] : relationships_)
  {
    if (rel.status_tier >= RelationTier::Friend)
    {
      ++sn.active_friendships;
    }
    if (rel.romantic_tier >= RomanticTier::RomanticInterest)
    {
      ++sn.active_romances;
    }
  }
  snapshots_.push_back(sn);
}

bool LifeEngine::ExportReplayJson(const std::string& path) const
{
  nlohmann::json j;
  j["seed"] = seed_;
  j["days"] = CurrentDay();
  j["final_funds_gbp"] = household_funds_;
  j["household_size"] = HouseholdCount();
  j["room_count"] = rooms_.size();
  j["object_count"] = objects_.size();
  j["event_count"] = events_.size();

  for (const auto& sn : snapshots_)
  {
    j["snapshots"].push_back({ { "day", sn.day },
                               { "funds", sn.household_funds },
                               { "household_size", sn.household_size },
                               { "rooms", sn.room_count },
                               { "objects", sn.object_count },
                               { "avg_mood", sn.avg_mood },
                               { "wishes", sn.total_wishes_fulfilled },
                               { "skill_levels", sn.total_skill_levels },
                               { "friendships", sn.active_friendships },
                               { "romances", sn.active_romances } });
  }

  for (const auto& ev : events_)
  {
    j["events"].push_back({ { "seq", ev.seq_id },
                            { "tick", ev.tick },
                            { "day", ev.day },
                            { "hour", ev.hour },
                            { "minute", ev.minute },
                            { "category", ev.category },
                            { "type", ev.type },
                            { "is_basic", ev.is_basic },
                            { "actor_id", ev.actor_id },
                            { "target_sim_id", ev.target_sim_id },
                            { "object_id", ev.object_id },
                            { "room_id", ev.room_id },
                            { "money_delta", ev.money_delta },
                            { "summary", ev.summary } });
  }

  std::ofstream out(path);
  if (!out)
  {
    return false;
  }
  out << j.dump(2);
  return true;
}

bool LifeEngine::ExportChronicleMarkdown(const std::string& path) const
{
  std::ofstream out(path);
  if (!out)
  {
    return false;
  }
  out << "# Household Life Chronicle (Seed " << seed_ << ")\n\n";
  out << "- **Duration**: " << CurrentDay() << " days\n";
  out << "- **Final Funds**: GBP " << household_funds_ << "\n";
  out << "- **Household Size**: " << HouseholdCount() << "\n";
  out << "- **Rooms**: " << rooms_.size() << " | **Objects**: " << objects_.size() << "\n";
  out << "- **Total Events Recorded**: " << events_.size() << "\n\n";

  out << "## Household Roster\n\n";
  for (const auto& s : sims_)
  {
    if (!s.is_household)
    {
      continue;
    }
    out << "- **" << s.name << "** - " << CareerName(s.career) << " Rank " << (s.career_level + 1) << ", LTH " << s.lifetime_happiness << ", Wishes " << s.wishes_fulfilled
        << " (Long " << s.long_wishes_fulfilled << "), Crafted " << s.items_crafted << "\n";
  }
  out << "\n## Key Emergent Timeline (Non-Basic Events)\n\n";

  int cur_day = -1;
  for (const auto& ev : events_)
  {
    if (ev.is_basic)
    {
      continue;
    }
    if (ev.day != cur_day)
    {
      cur_day = ev.day;
      out << "\n### Day " << cur_day << "\n\n";
    }
    out << "- `" << std::setw(2) << std::setfill('0') << ev.hour << ":" << std::setw(2) << std::setfill('0') << ev.minute << "` **[" << ev.type << "]** " << ev.summary << "\n";
  }
  return true;
}

} // namespace Derivia::LifeSim
