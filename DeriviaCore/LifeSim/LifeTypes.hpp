#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace Derivia::LifeSim
{

static constexpr int kMinutesPerTick = 5;
static constexpr int kTicksPerHour = 60 / kMinutesPerTick;
static constexpr int kTicksPerDay = 24 * kTicksPerHour; // 288 ticks/day

enum class MotiveId : int
{
  Hunger = 0,
  Bladder = 1,
  Energy = 2,
  Social = 3,
  Hygiene = 4,
  Fun = 5,
  Count = 6,
};

enum class TraitId : int
{
  Neat = 0,
  Slob = 1,
  Ambitious = 2,
  CouchPotato = 3,
  Genius = 4,
  Artistic = 5,
  Charismatic = 6,
  Loner = 7,
  NaturalCook = 8,
  Handy = 9,
  Bookworm = 10,
  Friendly = 11,
  Flirty = 12,
  HotHeaded = 13,
  Frugal = 14,
  Workaholic = 15,
  GreenThumb = 16,
  Collector = 17,
  FamilyOriented = 18,
  Adventurous = 19,
  Count = 20,
};

enum class SkillId : int
{
  Cooking = 0,
  Handiness = 1,
  Logic = 2,
  Painting = 3,
  Charisma = 4,
  Writing = 5,
  Gardening = 6,
  Crafting = 7,
  Music = 8,
  Athletics = 9,
  Count = 10,
};

enum class MaterialId : int
{
  Timber = 0,
  BrassIngot = 1,
  OilPigment = 2,
  FineCloth = 3,
  BotanicalHerb = 4,
  RareMineral = 5,
  FinePaper = 6,
  CoffeeTea = 7,
  FreshProduce = 8,
  ClockworkGear = 9,
  CrystalLens = 10,
  FineSpice = 11,
  Count = 12,
};

enum class CareerId : int
{
  Unemployed = 0,
  Culinary = 1,
  Science = 2,
  FineArts = 3,
  Journalism = 4,
  Engineering = 5,
  Commerce = 6,
  Count = 7,
};

enum class WorkTone : int
{
  Normal = 0,
  WorkHard = 1,
  MeetCoworkers = 2,
  TakeItEasy = 3,
};

enum class SocialTone : int
{
  Neutral = 0,
  Friendly = 1,
  Funny = 2,
  Romantic = 3,
  Mean = 4,
  Special = 5,
};

enum class RelationTier : int
{
  Enemy = -2,
  Rival = -1,
  Stranger = 0,
  Acquaintance = 1,
  Friend = 2,
  GoodFriend = 3,
  BestFriend = 4,
};

enum class RomanticTier : int
{
  None = 0,
  RomanticInterest = 1,
  Partner = 2,
  Engaged = 3,
};

struct MoodletInstance
{
  std::string id;
  std::string name;
  double mood_delta = 0.0;
  int remaining_minutes = 0;
};

struct TraitDef
{
  TraitId id = TraitId::Friendly;
  std::string key;
  std::string name;
  std::array<double, 6> motive_decay_mul = { 1.0, 1.0, 1.0, 1.0, 1.0, 1.0 };
  std::array<double, 10> skill_gain_mul = { 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0 };
  double social_weight = 1.0;
  double romance_weight = 1.0;
  double mean_weight = 1.0;
  double craft_weight = 1.0;
  double career_weight = 1.0;
  double frugal_bias = 1.0;
  CareerId preferred_career = CareerId::Unemployed;
};

struct ObjectCatalogDef
{
  std::string id;
  std::string name;
  std::string category; // bed, stove, dining, toilet, bath, sofa, skill, workbench, garden, social, decor, utility
  int price = 100;
  double room_impact = 8.0;
  int capacity = 1;
  bool breakable = false;
  bool dirtyable = false;
  bool supports_group = false;
  int duration_ticks = 6;
  std::array<double, 6> motive_deltas = { 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 };
  SkillId trained_skill = SkillId::Count;
  double skill_xp_per_use = 0.0;
  std::string preferred_room = "Parlor";
};

struct MaterialCost
{
  MaterialId material = MaterialId::Timber;
  int count = 1;
};

struct RecipeDef
{
  std::string id;
  std::string name;
  SkillId skill = SkillId::Crafting;
  int min_skill_level = 1;
  int duration_ticks = 10;
  int base_value_gbp = 120;
  double daily_royalty_gbp = 0.0;
  std::string install_object_id;
  std::vector<MaterialCost> ingredients;
  std::string workstation_cat = "workbench";
};

struct CareerRankDef
{
  std::string title;
  int shift_start_hour = 9;
  int shift_end_hour = 16;
  int daily_wage_gbp = 60;
  SkillId required_skill = SkillId::Logic;
  int required_skill_level = 0;
};

struct CareerDef
{
  CareerId id = CareerId::Science;
  std::string key;
  std::string name;
  SkillId primary_skill = SkillId::Logic;
  std::array<CareerRankDef, 10> ranks;
};

struct SocialActionDef
{
  std::string id;
  std::string name;
  SocialTone tone = SocialTone::Friendly;
  double min_friendship = -100.0;
  double min_romance = -100.0;
  double friendship_delta = 6.0;
  double romance_delta = 0.0;
  double social_motive = 18.0;
  double fun_motive = 8.0;
  int duration_ticks = 4;
  bool is_group = false;
  bool is_mentor = false;
  bool is_move_in = false;
  bool is_reconcile = false;
  bool requires_visitor = false;
};

struct WishTemplate
{
  std::string id;
  std::string title;
  std::string category;
  bool is_long_term = false;
  int goal = 1;
  int reward_lth = 150;
  int expiry_hours = 48;
  SkillId skill_hint = SkillId::Count;
  CareerId career_hint = CareerId::Unemployed;
  std::string action_tag;
};

struct WishInstance
{
  int uid = 0;
  std::string template_id;
  std::string title;
  std::string category;
  std::string action_tag;
  bool is_long_term = false;
  int target_sim_id = -1;
  SkillId target_skill = SkillId::Count;
  CareerId target_career = CareerId::Unemployed;
  std::string target_object_cat;
  int progress = 0;
  int goal = 1;
  int reward_lth = 150;
  int created_tick = 0;
  int expiry_tick = 0;
};

struct RoomState
{
  int id = 0;
  std::string name;
  int area_tiles = 20;
  int floor_tier = 1;
  int wall_tier = 1;
  double decor_bonus = 0.0;
  double room_score = 10.0;
  bool is_outside = false;
  int remodel_count = 0;
};

struct WorldObject
{
  int instance_id = 0;
  std::string catalog_id;
  int room_id = 0;
  double durability = 100.0;
  double dirty = 0.0;
  bool broken = false;
  bool upgraded = false;
  int quality = 1;
  int capacity = 1;
  int price = 100;
  double room_impact = 8.0;
  std::vector<int> occupants;
};

struct CraftedItem
{
  int id = 0;
  std::string recipe_id;
  std::string name;
  int creator_id = -1;
  int quality = 1;
  int value_gbp = 100;
  bool sold = false;
  bool installed = false;
};

struct Relationship
{
  double friendship = 0.0;
  double romance = 0.0;
  SocialTone context_tone = SocialTone::Neutral;
  double context_momentum = 0.0;
  RelationTier status_tier = RelationTier::Stranger;
  RomanticTier romantic_tier = RomanticTier::None;
  int shared_memories = 0;
  int interaction_count = 0;
  int last_interaction_tick = -1000;
};

struct ActiveAction
{
  std::string action_type;
  std::string label;
  std::string detail_id;
  int target_object_id = -1;
  int target_sim_id = -1;
  int remaining_ticks = 0;
  int total_ticks = 0;
  bool is_basic = false;
};

struct SimAgent
{
  int id = 0;
  std::string name;
  bool is_household = true;
  bool is_visiting = false;
  int visit_end_tick = 0;
  int room_id = 0;

  std::array<double, 6> motives = { 60.0, 65.0, 75.0, 50.0, 70.0, 55.0 };
  double mood = 40.0;
  std::vector<MoodletInstance> moodlets;
  std::vector<TraitId> traits;
  std::array<double, 10> skills = {};

  CareerId career = CareerId::Unemployed;
  int career_level = 0;
  double career_perf = 0.0;
  bool at_work = false;
  WorkTone work_tone = WorkTone::Normal;
  double royalties_per_day = 0.0;
  int last_career_switch_day = -10;

  int lifetime_happiness = 0;
  std::vector<WishInstance> long_term_wishes;
  std::vector<WishInstance> short_term_wishes;
  std::map<std::string, int> wish_cooldowns;
  int next_short_wish_tick = 0;
  int next_long_wish_tick = 0;

  ActiveAction active_action;
  std::map<std::string, int> action_cooldowns;

  int meals_eaten = 0;
  int sleep_ticks = 0;
  int collapse_count = 0;
  int wishes_fulfilled = 0;
  int long_wishes_fulfilled = 0;
  int skills_leveled = 0;
  int items_crafted = 0;
  int items_sold = 0;
  int career_switches = 0;
  int room_remodels = 0;
  int social_actions = 0;
  std::map<std::string, int> action_ticks;
};

struct LifeEvent
{
  int seq_id = 0;
  int tick = 0;
  int day = 1;
  int hour = 8;
  int minute = 0;
  std::string category;
  std::string type;
  bool is_basic = false;
  int actor_id = -1;
  int target_sim_id = -1;
  int object_id = -1;
  int room_id = -1;
  int money_delta = 0;
  std::string summary;
};

struct DailySnapshot
{
  int day = 1;
  int household_funds = 0;
  int household_size = 0;
  int room_count = 0;
  int object_count = 0;
  double avg_mood = 0.0;
  int total_wishes_fulfilled = 0;
  int total_skill_levels = 0;
  int active_friendships = 0;
  int active_romances = 0;
};

struct SimConfig
{
  // Realistic human-scale motive decay per in-game hour (24h rhythm)
  double hunger_decay_per_hr = 8.4;  // ~3 meals/day (~200 pts/day / ~68 per meal)
  double bladder_decay_per_hr = 6.2; // ~3-4 visits/day
  double energy_decay_per_hr = 6.4;  // ~16h awake -> ~102 pts drained, ~7.5h sleep refills
  double social_decay_per_hr = 3.8;
  double hygiene_decay_per_hr = 2.8;
  double fun_decay_per_hr = 4.2;

  // Wishes & high-level autonomy controls
  int long_wish_slots = 2;  // 1..3
  int short_wish_slots = 4; // 3..5
  double wish_cooldown_hours = 48.0;
  double wish_regen_delay_hours = 4.5;
  double wish_autonomy_weight = 1.45;
  int high_level_autonomy_interval_ticks = 24;

  // Activity weights
  double social_autonomy_weight = 1.15;
  double romance_autonomy_weight = 1.05;
  double skill_autonomy_weight = 1.10;
  double craft_autonomy_weight = 1.10;
  double buy_remodel_weight = 1.10;

  // Living world & economy pacing
  double random_event_daily_prob = 0.55;
  double visitor_daily_prob = 0.48;
  double breakage_wear_scale = 1.05;
  int household_reserve_gbp = 240;
  int max_household_size = 6;
  int bills_interval_days = 3;

  // RL Policy Net modulation
  bool use_policy_net = false;
  double policy_blend = 0.55;
};

inline const char* MotiveName(MotiveId id)
{
  static constexpr const char* kNames[6] = { "Hunger", "Bladder", "Energy", "Social", "Hygiene", "Fun" };
  return kNames[static_cast<int>(id) % 6];
}

inline const char* SkillName(SkillId id)
{
  static constexpr const char* kNames[10] = { "Cooking", "Handiness", "Logic", "Painting", "Charisma", "Writing", "Gardening", "Crafting", "Music", "Athletics" };
  return kNames[static_cast<int>(id) % 10];
}

inline const char* MaterialName(MaterialId id)
{
  static constexpr const char* kNames[12] = { "Timber",     "Brass Ingot",  "Oil Pigment",   "Fine Cloth",     "Botanical Herb", "Rare Mineral",
                                              "Fine Paper", "Coffee & Tea", "Fresh Produce", "Clockwork Gear", "Crystal Lens",   "Fine Spice" };
  return kNames[static_cast<int>(id) % 12];
}

inline const char* CareerName(CareerId id)
{
  static constexpr const char* kNames[7] = { "Unemployed", "Culinary", "Science", "Fine Arts", "Journalism", "Engineering", "Commerce" };
  return kNames[static_cast<int>(id) % 7];
}

inline const char* RelationTierName(RelationTier t)
{
  switch (t)
  {
    case RelationTier::Enemy: return "Enemy";
    case RelationTier::Rival: return "Rival";
    case RelationTier::Stranger: return "Stranger";
    case RelationTier::Acquaintance: return "Acquaintance";
    case RelationTier::Friend: return "Friend";
    case RelationTier::GoodFriend: return "Good Friend";
    case RelationTier::BestFriend: return "Best Friend";
  }
  return "Stranger";
}

inline const char* RomanticTierName(RomanticTier t)
{
  switch (t)
  {
    case RomanticTier::None: return "None";
    case RomanticTier::RomanticInterest: return "Romantic Interest";
    case RomanticTier::Partner: return "Partner";
    case RomanticTier::Engaged: return "Engaged";
  }
  return "None";
}

} // namespace Derivia::LifeSim
