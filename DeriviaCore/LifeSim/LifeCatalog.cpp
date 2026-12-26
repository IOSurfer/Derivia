#include "DeriviaCore/LifeSim/LifeCatalog.hpp"

#include <fstream>
#include <nlohmann/json.hpp>

namespace Derivia::LifeSim
{

LifeCatalog::LifeCatalog()
{
  BuildTraits();
  BuildObjects();
  BuildRecipes();
  BuildCareers();
  BuildSocialActions();
  BuildWishes();
  RebuildIndices();
}

void LifeCatalog::BuildTraits()
{
  traits_.resize(static_cast<size_t>(TraitId::Count));
  auto add = [&](TraitId id, const char* key, const char* name, CareerId pref_career) -> TraitDef&
  {
    auto& t = traits_[static_cast<size_t>(id)];
    t.id = id;
    t.key = key;
    t.name = name;
    t.preferred_career = pref_career;
    return t;
  };

  {
    auto& t = add(TraitId::Neat, "neat", "Neat", CareerId::Commerce);
    t.motive_decay_mul[static_cast<int>(MotiveId::Hygiene)] = 1.25;
  }
  {
    auto& t = add(TraitId::Slob, "slob", "Slob", CareerId::Unemployed);
    t.motive_decay_mul[static_cast<int>(MotiveId::Hygiene)] = 0.65;
  }
  {
    auto& t = add(TraitId::Ambitious, "ambitious", "Ambitious", CareerId::Commerce);
    t.career_weight = 1.45;
  }
  {
    auto& t = add(TraitId::CouchPotato, "couch_potato", "Couch Potato", CareerId::Unemployed);
    t.motive_decay_mul[static_cast<int>(MotiveId::Energy)] = 1.15;
    t.motive_decay_mul[static_cast<int>(MotiveId::Fun)] = 1.20;
  }
  {
    auto& t = add(TraitId::Genius, "genius", "Genius", CareerId::Science);
    t.skill_gain_mul[static_cast<int>(SkillId::Logic)] = 1.40;
    t.skill_gain_mul[static_cast<int>(SkillId::Writing)] = 1.20;
  }
  {
    auto& t = add(TraitId::Artistic, "artistic", "Artistic", CareerId::FineArts);
    t.skill_gain_mul[static_cast<int>(SkillId::Painting)] = 1.45;
    t.skill_gain_mul[static_cast<int>(SkillId::Music)] = 1.35;
    t.craft_weight = 1.30;
  }
  {
    auto& t = add(TraitId::Charismatic, "charismatic", "Charismatic", CareerId::Commerce);
    t.skill_gain_mul[static_cast<int>(SkillId::Charisma)] = 1.45;
    t.social_weight = 1.40;
    t.motive_decay_mul[static_cast<int>(MotiveId::Social)] = 1.25;
  }
  {
    auto& t = add(TraitId::Loner, "loner", "Loner", CareerId::Science);
    t.motive_decay_mul[static_cast<int>(MotiveId::Social)] = 0.45;
    t.social_weight = 0.65;
  }
  {
    auto& t = add(TraitId::NaturalCook, "natural_cook", "Natural Cook", CareerId::Culinary);
    t.skill_gain_mul[static_cast<int>(SkillId::Cooking)] = 1.45;
    t.craft_weight = 1.20;
  }
  {
    auto& t = add(TraitId::Handy, "handy", "Handy", CareerId::Engineering);
    t.skill_gain_mul[static_cast<int>(SkillId::Handiness)] = 1.45;
    t.skill_gain_mul[static_cast<int>(SkillId::Crafting)] = 1.35;
    t.craft_weight = 1.35;
  }
  {
    auto& t = add(TraitId::Bookworm, "bookworm", "Bookworm", CareerId::Journalism);
    t.skill_gain_mul[static_cast<int>(SkillId::Writing)] = 1.40;
    t.skill_gain_mul[static_cast<int>(SkillId::Logic)] = 1.20;
  }
  {
    auto& t = add(TraitId::Friendly, "friendly", "Friendly", CareerId::Commerce);
    t.social_weight = 1.40;
    t.mean_weight = 0.30;
  }
  {
    auto& t = add(TraitId::Flirty, "flirty", "Flirty", CareerId::FineArts);
    t.romance_weight = 1.65;
    t.social_weight = 1.20;
  }
  {
    auto& t = add(TraitId::HotHeaded, "hot_headed", "Hot-Headed", CareerId::Engineering);
    t.mean_weight = 2.10;
    t.skill_gain_mul[static_cast<int>(SkillId::Athletics)] = 1.25;
  }
  {
    auto& t = add(TraitId::Frugal, "frugal", "Frugal", CareerId::Commerce);
    t.frugal_bias = 1.35;
  }
  {
    auto& t = add(TraitId::Workaholic, "workaholic", "Workaholic", CareerId::Science);
    t.career_weight = 1.50;
  }
  {
    auto& t = add(TraitId::GreenThumb, "green_thumb", "Green Thumb", CareerId::Culinary);
    t.skill_gain_mul[static_cast<int>(SkillId::Gardening)] = 1.50;
    t.craft_weight = 1.25;
  }
  {
    auto& t = add(TraitId::Collector, "collector", "Collector", CareerId::Science);
    t.craft_weight = 1.30;
  }
  {
    auto& t = add(TraitId::FamilyOriented, "family_oriented", "Family-Oriented", CareerId::Culinary);
    t.social_weight = 1.35;
    t.romance_weight = 1.30;
    t.mean_weight = 0.45;
  }
  {
    auto& t = add(TraitId::Adventurous, "adventurous", "Adventurous", CareerId::Science);
    t.skill_gain_mul[static_cast<int>(SkillId::Athletics)] = 1.35;
    t.skill_gain_mul[static_cast<int>(SkillId::Gardening)] = 1.20;
    t.craft_weight = 1.20;
  }
}

void LifeCatalog::BuildObjects()
{
  auto add = [&](std::string id,
                 std::string name,
                 std::string cat,
                 int price,
                 double impact,
                 int cap,
                 bool brk,
                 bool drt,
                 bool grp,
                 int dur,
                 std::array<double, 6> m,
                 SkillId sk,
                 double xp,
                 std::string room)
  {
    ObjectCatalogDef d;
    d.id = std::move(id);
    d.name = std::move(name);
    d.category = std::move(cat);
    d.price = price;
    d.room_impact = impact;
    d.capacity = cap;
    d.breakable = brk;
    d.dirtyable = drt;
    d.supports_group = grp;
    d.duration_ticks = dur;
    d.motive_deltas = m;
    d.trained_skill = sk;
    d.skill_xp_per_use = xp;
    d.preferred_room = std::move(room);
    objects_.push_back(std::move(d));
  };

  add("cottage_bed", "Iron Cottage Bed", "bed", 240, 6.0, 1, false, false, false, 18, { 0, 0, 32, 0, 0, 0 }, SkillId::Count, 0.0, "Bedroom");
  add("brass_bed", "Brass Four-Poster Bed", "bed", 680, 16.0, 2, false, false, false, 16, { 0, 0, 42, 0, 0, 4 }, SkillId::Count, 0.0, "Bedroom");
  add("royal_bed", "Royal Canopy Bed", "bed", 1350, 28.0, 2, false, false, false, 14, { 0, 0, 52, 0, 0, 8 }, SkillId::Count, 0.0, "Bedroom");

  add("cast_iron_stove", "Cast-Iron Range", "stove", 420, 8.0, 1, true, true, false, 8, { 68, 0, -2, 0, -2, 4 }, SkillId::Cooking, 0.38, "Kitchen");
  add("copper_range", "Chef's Copper Range", "stove", 960, 18.0, 1, true, true, true, 7, { 84, 0, -1, 6, -1, 8 }, SkillId::Cooking, 0.52, "Kitchen");

  add("dining_table", "Mahogany Dining Table", "dining", 360, 12.0, 4, false, true, true, 6, { 52, 0, 0, 18, 0, 8 }, SkillId::Count, 0.0, "Kitchen");
  add("banquet_table", "Grand Banquet Table", "dining", 880, 24.0, 6, false, true, true, 6, { 62, 0, 0, 28, 0, 14 }, SkillId::Charisma, 0.18, "Parlor");

  add("water_closet", "Victorian Water Closet", "toilet", 260, 4.0, 1, true, true, false, 3, { 0, 92, 0, 0, -4, 0 }, SkillId::Count, 0.0, "Washroom");
  add("porcelain_washstand", "Porcelain Washstand", "bath", 240, 8.0, 1, true, true, false, 4, { 0, 0, 0, 0, 65, 2 }, SkillId::Count, 0.0, "Washroom");
  add("clawfoot_bathtub", "Clawfoot Porcelain Tub", "bath", 640, 16.0, 1, true, true, false, 6, { 0, 0, 8, 0, 92, 16 }, SkillId::Count, 0.0, "Washroom");

  add("chesterfield_sofa", "Chesterfield Leather Sofa", "sofa", 520, 16.0, 3, false, false, true, 6, { 0, 0, 16, 14, 0, 22 }, SkillId::Count, 0.0, "Parlor");
  add("reading_armchair", "Velvet Reading Armchair", "sofa", 280, 10.0, 1, false, false, false, 6, { 0, 0, 14, 0, 0, 24 }, SkillId::Logic, 0.16, "Study");

  add("easel", "Mahogany Artist Easel", "skill", 320, 10.0, 1, false, false, false, 10, { 0, 0, -3, 0, -2, 26 }, SkillId::Painting, 0.55, "Study");
  add("typewriter_desk", "Typewriter Writing Desk", "skill", 460, 14.0, 1, true, false, false, 10, { 0, 0, -3, 0, 0, 22 }, SkillId::Writing, 0.55, "Study");
  add("chess_table", "Inlaid Marble Chess Table", "social", 380, 14.0, 2, false, false, true, 8, { 0, 0, -2, 22, 0, 28 }, SkillId::Logic, 0.52, "Parlor");
  add("brass_telescope", "Refracting Brass Telescope", "skill", 620, 16.0, 1, true, false, false, 8, { 0, 0, -2, 0, 0, 28 }, SkillId::Logic, 0.60, "Courtyard");
  add("parlor_piano", "Upright Parlor Piano", "social", 840, 24.0, 3, true, false, true, 8, { 0, 0, -2, 20, 0, 38 }, SkillId::Music, 0.58, "Parlor");
  add("gramophone", "Brass Horn Gramophone", "social", 390, 16.0, 4, true, false, true, 6, { 0, 0, 0, 18, 0, 34 }, SkillId::Music, 0.25, "Parlor");
  add("clock_workbench", "Clockmaker's Workbench", "workbench", 540, 12.0, 1, true, true, false, 10, { 0, 0, -4, 0, -4, 18 }, SkillId::Crafting, 0.58, "Study");
  add("assay_bench", "Field Assay & Alchemy Bench", "workbench", 660, 16.0, 1, true, true, false, 10, { 0, 0, -3, 0, -3, 20 }, SkillId::Handiness, 0.52, "Study");
  add("planter_box", "Botanical Planter Box", "garden", 220, 12.0, 2, false, true, true, 7, { 0, 0, -3, 8, -5, 18 }, SkillId::Gardening, 0.56, "Courtyard");
  add("bookshelf", "Walnut Library Bookshelf", "skill", 360, 14.0, 2, false, false, false, 8, { 0, 0, 0, 0, 0, 24 }, SkillId::Logic, 0.44, "Study");
  add("tea_salon_table", "Belle Epoque Tea Salon Table", "social", 480, 18.0, 4, false, true, true, 7, { 18, 0, 6, 32, 0, 24 }, SkillId::Charisma, 0.42, "Parlor");
  add("fencing_rack", "Fencing & Exercise Rack", "skill", 420, 10.0, 2, false, false, true, 7, { -6, 0, -8, 10, -10, 26 }, SkillId::Athletics, 0.58, "Courtyard");
  add("telegraph_desk", "Telegraph & Social Desk", "utility", 340, 10.0, 1, true, false, false, 4, { 0, 0, 0, 22, 0, 10 }, SkillId::Charisma, 0.32, "Study");

  add("brass_chandelier", "Brass Gas Chandelier", "decor", 260, 22.0, 0, true, false, false, 2, { 0, 0, 0, 0, 0, 6 }, SkillId::Count, 0.0, "Parlor");
  add("oil_portrait", "Expedition Oil Portrait", "decor", 340, 24.0, 0, false, false, false, 2, { 0, 0, 0, 0, 0, 10 }, SkillId::Count, 0.0, "Parlor");
  add("persian_carpet", "Woven Persian Carpet", "decor", 420, 20.0, 0, false, false, false, 2, { 0, 0, 0, 0, 0, 4 }, SkillId::Count, 0.0, "Parlor");
  add("curio_cabinet", "Naturalist Curio Cabinet", "decor", 560, 28.0, 1, false, false, false, 3, { 0, 0, 0, 0, 0, 14 }, SkillId::Logic, 0.20, "Study");
  add("hearth_fireplace", "Marble Hearth Fireplace", "decor", 720, 30.0, 3, true, false, true, 5, { 0, 0, 6, 16, 0, 20 }, SkillId::Count, 0.0, "Parlor");
  add("handcrafted_chair", "Hand-Carved Oak Armchair", "sofa", 260, 14.0, 1, false, false, false, 5, { 0, 0, 12, 0, 0, 18 }, SkillId::Count, 0.0, "Parlor");
  add("silk_tapestry", "Fine Silk Wall Tapestry", "decor", 380, 26.0, 0, false, false, false, 2, { 0, 0, 0, 0, 0, 10 }, SkillId::Count, 0.0, "Parlor");
}

void LifeCatalog::BuildRecipes()
{
  auto add = [&](std::string id, std::string name, SkillId sk, int min_lv, int dur, int val, double royalty, std::string install_obj, std::vector<MaterialCost> ing, std::string ws)
  {
    RecipeDef r;
    r.id = std::move(id);
    r.name = std::move(name);
    r.skill = sk;
    r.min_skill_level = min_lv;
    r.duration_ticks = dur;
    r.base_value_gbp = val;
    r.daily_royalty_gbp = royalty;
    r.install_object_id = std::move(install_obj);
    r.ingredients = std::move(ing);
    r.workstation_cat = std::move(ws);
    recipes_.push_back(std::move(r));
  };

  add("gourmet_feast", "Gourmet Expedition Feast", SkillId::Cooking, 1, 8, 95, 0.0, "", { { MaterialId::FreshProduce, 1 }, { MaterialId::FineSpice, 1 } }, "stove");
  add("herbal_tonic", "Restorative Botanical Tonic", SkillId::Cooking, 1, 6, 85, 0.0, "", { { MaterialId::BotanicalHerb, 1 }, { MaterialId::CoffeeTea, 1 } }, "stove");
  add(
    "landscape_painting", "Alpine Landscape Canvas", SkillId::Painting, 1, 10, 150, 0.0, "oil_portrait", { { MaterialId::OilPigment, 1 }, { MaterialId::FineCloth, 1 } }, "skill");
  add("masterpiece_portrait",
      "Belle Epoque Masterpiece",
      SkillId::Painting,
      3,
      14,
      420,
      0.0,
      "oil_portrait",
      { { MaterialId::OilPigment, 2 }, { MaterialId::FineCloth, 1 } },
      "skill");
  add("field_monograph", "Expedition Field Monograph", SkillId::Writing, 1, 10, 140, 28.0, "", { { MaterialId::FinePaper, 2 } }, "skill");
  add("expedition_novel", "Serialized Adventure Novel", SkillId::Writing, 3, 14, 340, 65.0, "", { { MaterialId::FinePaper, 3 } }, "skill");
  add("oak_chair", "Hand-Carved Oak Armchair", SkillId::Crafting, 1, 10, 190, 0.0, "handcrafted_chair", { { MaterialId::Timber, 2 }, { MaterialId::FineCloth, 1 } }, "workbench");
  add("brass_chronometer", "Brass Pocket Chronometer", SkillId::Crafting, 2, 12, 340, 0.0, "", { { MaterialId::BrassIngot, 1 }, { MaterialId::ClockworkGear, 2 } }, "workbench");
  add("field_spyglass",
      "Achromatic Field Spyglass",
      SkillId::Crafting,
      4,
      14,
      520,
      0.0,
      "brass_telescope",
      { { MaterialId::BrassIngot, 2 }, { MaterialId::CrystalLens, 1 } },
      "workbench");
  add("curio_sculpture",
      "Naturalist Brass Sculpture",
      SkillId::Crafting,
      1,
      10,
      230,
      0.0,
      "curio_cabinet",
      { { MaterialId::BrassIngot, 1 }, { MaterialId::RareMineral, 1 } },
      "workbench");
  add("botanical_tea", "Artisanal Botanical Tea", SkillId::Gardening, 1, 6, 95, 0.0, "", { { MaterialId::BotanicalHerb, 1 }, { MaterialId::CoffeeTea, 1 } }, "garden");
  add("upgraded_lamp",
      "Mantle Gas Chandelier",
      SkillId::Handiness,
      2,
      10,
      260,
      0.0,
      "brass_chandelier",
      { { MaterialId::BrassIngot, 1 }, { MaterialId::CrystalLens, 1 } },
      "workbench");
  add("silk_tapestry_craft",
      "Woven Silk Tapestry",
      SkillId::Crafting,
      2,
      12,
      280,
      0.0,
      "silk_tapestry",
      { { MaterialId::FineCloth, 2 }, { MaterialId::OilPigment, 1 } },
      "workbench");
  add("waltz_score", "Parlor Waltz Sheet Music", SkillId::Music, 2, 10, 180, 42.0, "", { { MaterialId::FinePaper, 2 } }, "social");
  add("custom_chess_set", "Inlaid Brass Chess Set", SkillId::Crafting, 3, 12, 380, 0.0, "chess_table", { { MaterialId::Timber, 1 }, { MaterialId::BrassIngot, 1 } }, "workbench");
  add("restored_relic", "Restored Antique Astrolabe", SkillId::Handiness, 3, 12, 460, 0.0, "", { { MaterialId::RareMineral, 1 }, { MaterialId::ClockworkGear, 1 } }, "workbench");
}

void LifeCatalog::BuildCareers()
{
  careers_.resize(static_cast<size_t>(CareerId::Count));

  auto make_career = [&](CareerId id, const char* key, const char* name, SkillId sk, int shift_start, int shift_end, int base_wage, const std::array<const char*, 10>& titles)
  {
    auto& c = careers_[static_cast<size_t>(id)];
    c.id = id;
    c.key = key;
    c.name = name;
    c.primary_skill = sk;
    for (int i = 0; i < 10; ++i)
    {
      c.ranks[i].title = titles[i];
      c.ranks[i].shift_start_hour = shift_start;
      c.ranks[i].shift_end_hour = shift_end;
      c.ranks[i].daily_wage_gbp = base_wage + i * (base_wage / 2) + i * i * 3;
      c.ranks[i].required_skill = sk;
      c.ranks[i].required_skill_level = i;
    }
  };

  careers_[0].id = CareerId::Unemployed;
  careers_[0].key = "unemployed";
  careers_[0].name = "Independent";

  make_career(CareerId::Culinary,
              "culinary",
              "Culinary Guild",
              SkillId::Cooking,
              10,
              16,
              65,
              { "Scullery Apprentice",
                "Pastry Assistant",
                "Line Saucier",
                "Bistro Cook",
                "Patisserie Chef",
                "Head Rotisseur",
                "Sous Chef",
                "Grand Hotel Chef",
                "Royal Banquet Master",
                "Escoffier Laureate" });

  make_career(CareerId::Science,
              "science",
              "Royal Science Society",
              SkillId::Logic,
              9,
              15,
              72,
              { "Lab Assistant",
                "Specimen Cataloger",
                "Field Cartographer",
                "Naturalist",
                "Observatory Fellow",
                "Lead Geologist",
                "Chief Botanist",
                "Academy Professor",
                "Expedition Director",
                "President of the Society" });

  make_career(CareerId::FineArts,
              "fine_arts",
              "Academy of Fine Arts",
              SkillId::Painting,
              11,
              16,
              62,
              { "Studio Color-Grinder",
                "Sketch Artist",
                "Salon Exhibitor",
                "Portrait Painter",
                "Gallery Restorer",
                "Muralist",
                "Master Colorist",
                "Academy Curator",
                "Belle Epoque Virtuoso",
                "Grand Patron of Arts" });

  make_career(CareerId::Journalism,
              "journalism",
              "Chronicle Press",
              SkillId::Writing,
              9,
              15,
              66,
              { "Copy Runner",
                "Dispatch Clerk",
                "Feature Reporter",
                "Travel Correspondent",
                "Literary Critic",
                "Essayist",
                "Managing Editor",
                "Chief Columnist",
                "Publishing Magnate",
                "Laureate Chronicler" });

  make_career(CareerId::Engineering,
              "engineering",
              "Clockwork & Steam Works",
              SkillId::Handiness,
              8,
              15,
              74,
              { "Workshop Tinkerer",
                "Lathe Operator",
                "Horologist",
                "Boiler Draughtsman",
                "Steam Machinist",
                "Instrument Maker",
                "Chief Mechanic",
                "Bridge Engineer",
                "Master Inventor",
                "Grand Polytechnician" });

  make_career(CareerId::Commerce,
              "commerce",
              "Maritime Exchange",
              SkillId::Charisma,
              9,
              15,
              76,
              { "Ledger Clerk",
                "Shipping Agent",
                "Trade Broker",
                "Guild Negotiator",
                "Branch Factor",
                "Syndicate Partner",
                "Harbor Comptroller",
                "Merchant Prince",
                "Bank Governor",
                "Grand Financier" });
}

void LifeCatalog::BuildSocialActions()
{
  auto add = [&](std::string id,
                 std::string name,
                 SocialTone tone,
                 double min_f,
                 double min_r,
                 double df,
                 double dr,
                 double ms,
                 double mf,
                 int dur,
                 bool grp,
                 bool mnt,
                 bool mvi,
                 bool rec,
                 bool req_vis)
  {
    SocialActionDef s;
    s.id = std::move(id);
    s.name = std::move(name);
    s.tone = tone;
    s.min_friendship = min_f;
    s.min_romance = min_r;
    s.friendship_delta = df;
    s.romance_delta = dr;
    s.social_motive = ms;
    s.fun_motive = mf;
    s.duration_ticks = dur;
    s.is_group = grp;
    s.is_mentor = mnt;
    s.is_move_in = mvi;
    s.is_reconcile = rec;
    s.requires_visitor = req_vis;
    socials_.push_back(std::move(s));
  };

  add("chat", "Friendly Chat", SocialTone::Friendly, -100, -100, 7.5, 0.0, 20.0, 8.0, 4, false, false, false, false, false);
  add("deep_talk", "Deep Conversation", SocialTone::Friendly, 12, -100, 12.0, 1.5, 26.0, 10.0, 6, false, false, false, false, false);
  add("compliment", "Warm Compliment", SocialTone::Friendly, -10, -100, 9.5, 2.0, 16.0, 10.0, 3, false, false, false, false, false);
  add("discuss_interests", "Discuss Expedition Ideas", SocialTone::Friendly, 5, -100, 10.5, 0.0, 22.0, 14.0, 5, false, false, false, false, false);
  add("share_meal", "Share Dinner Table", SocialTone::Friendly, -20, -100, 11.0, 1.0, 28.0, 14.0, 6, true, false, false, false, false);
  add("chess_match", "Play Friendly Chess Match", SocialTone::Friendly, 0, -100, 10.0, 0.0, 24.0, 22.0, 7, true, false, false, false, false);
  add("give_gift", "Give Handmade Gift", SocialTone::Friendly, 10, -100, 18.0, 5.0, 20.0, 14.0, 3, false, false, false, false, false);
  add("ask_move_in", "Invite to Join Household", SocialTone::Special, 52, -100, 22.0, 8.0, 25.0, 20.0, 4, false, false, true, false, true);

  add("tell_joke", "Tell Witty Anecdote", SocialTone::Funny, -25, -100, 9.0, 1.0, 20.0, 18.0, 4, false, false, false, false, false);
  add("playful_banter", "Playful Parlor Banter", SocialTone::Funny, 8, -100, 11.0, 2.5, 22.0, 22.0, 4, true, false, false, false, false);

  add("flirt", "Charming Flirtation", SocialTone::Romantic, 16, -10, 6.0, 14.0, 22.0, 18.0, 4, false, false, false, false, false);
  add("hold_hands", "Walk Arm-in-Arm", SocialTone::Romantic, 22, 14, 8.0, 16.0, 24.0, 20.0, 5, false, false, false, false, false);
  add("first_kiss", "Share Romantic Kiss", SocialTone::Romantic, 28, 30, 12.0, 22.0, 28.0, 26.0, 4, false, false, false, false, false);

  add("argue", "Heated Argument", SocialTone::Mean, -100, -100, -16.0, -10.0, 10.0, -14.0, 4, false, false, false, false, false);
  add("apologize", "Apologize & Reconcile", SocialTone::Special, -100, -100, 24.0, 4.0, 18.0, 8.0, 4, false, false, false, true, false);
  add("mentor_skill", "Mentor Craft & Skill", SocialTone::Special, 10, -100, 13.0, 0.0, 24.0, 14.0, 7, false, true, false, false, false);
  add("host_tea_salon", "Host Parlor Tea Salon", SocialTone::Special, 0, -100, 14.0, 2.0, 34.0, 26.0, 8, true, false, false, false, false);
}

void LifeCatalog::BuildWishes()
{
  auto add_long = [&](std::string id, std::string title, std::string cat, int goal, int reward, SkillId sk, CareerId cr, std::string tag)
  {
    WishTemplate w;
    w.id = std::move(id);
    w.title = std::move(title);
    w.category = std::move(cat);
    w.is_long_term = true;
    w.goal = goal;
    w.reward_lth = reward;
    w.expiry_hours = 24 * 60;
    w.skill_hint = sk;
    w.career_hint = cr;
    w.action_tag = std::move(tag);
    long_wishes_.push_back(std::move(w));
  };

  add_long("lw_career_rank5", "Rise to Rank 5 in Career", "career", 4, 650, SkillId::Count, CareerId::Unemployed, "career_promo");
  add_long("lw_master_skill", "Master a Primary Skill to Level 7", "skill", 7, 650, SkillId::Count, CareerId::Unemployed, "skill_level");
  add_long("lw_craft_master", "Craft 8 Fine Works or Instruments", "craft", 8, 650, SkillId::Crafting, CareerId::Engineering, "craft");
  add_long("lw_social_circle", "Build 5 Friendships", "social", 5, 600, SkillId::Charisma, CareerId::Commerce, "make_friend");
  add_long("lw_true_romance", "Find a Romantic Partner", "romance", 1, 700, SkillId::Count, CareerId::FineArts, "romance_partner");
  add_long("lw_household_wealth", "Grow Household Savings to 3500 GBP", "economy", 3500, 700, SkillId::Count, CareerId::Commerce, "wealth");
  add_long("lw_grand_manor", "Remodel or Expand the Residence 5 Times", "room", 5, 650, SkillId::Handiness, CareerId::Engineering, "remodel");
  add_long("lw_published_author", "Publish 5 Royalty Works", "craft", 5, 650, SkillId::Writing, CareerId::Journalism, "royalty_work");
  add_long("lw_grow_family", "Welcome a Close Friend into Household", "household", 1, 700, SkillId::Charisma, CareerId::Unemployed, "move_in");
  add_long("lw_handy_tinkerer", "Repair or Upgrade 6 Appliances", "repair", 6, 600, SkillId::Handiness, CareerId::Engineering, "repair");
  add_long("lw_salon_host", "Host 5 Memorable Tea Salons", "social", 5, 600, SkillId::Charisma, CareerId::FineArts, "tea_salon");
  add_long("lw_renaissance", "Reach Combined Skill Sum of 24", "skill", 24, 750, SkillId::Logic, CareerId::Science, "skill_sum");

  auto add_short = [&](std::string id, std::string title, std::string cat, int goal, int reward, int exp_h, SkillId sk, CareerId cr, std::string tag)
  {
    WishTemplate w;
    w.id = std::move(id);
    w.title = std::move(title);
    w.category = std::move(cat);
    w.is_long_term = false;
    w.goal = goal;
    w.reward_lth = reward;
    w.expiry_hours = exp_h;
    w.skill_hint = sk;
    w.career_hint = cr;
    w.action_tag = std::move(tag);
    short_wishes_.push_back(std::move(w));
  };

  add_short("sw_cook_meal", "Prepare a Warm Meal", "skill", 1, 90, 24, SkillId::Cooking, CareerId::Culinary, "cook");
  add_short("sw_level_cooking", "Gain a Level in Cooking", "skill", 1, 160, 48, SkillId::Cooking, CareerId::Culinary, "skill_up_cooking");
  add_short("sw_level_logic", "Gain a Level in Logic", "skill", 1, 160, 48, SkillId::Logic, CareerId::Science, "skill_up_logic");
  add_short("sw_level_painting", "Gain a Level in Painting", "skill", 1, 160, 48, SkillId::Painting, CareerId::FineArts, "skill_up_painting");
  add_short("sw_level_writing", "Gain a Level in Writing", "skill", 1, 160, 48, SkillId::Writing, CareerId::Journalism, "skill_up_writing");
  add_short("sw_level_crafting", "Gain a Level in Crafting", "skill", 1, 160, 48, SkillId::Crafting, CareerId::Engineering, "skill_up_crafting");
  add_short("sw_level_handiness", "Gain a Level in Handiness", "skill", 1, 160, 48, SkillId::Handiness, CareerId::Engineering, "skill_up_handiness");
  add_short("sw_level_charisma", "Gain a Level in Charisma", "skill", 1, 160, 48, SkillId::Charisma, CareerId::Commerce, "skill_up_charisma");
  add_short("sw_level_gardening", "Gain a Level in Gardening", "skill", 1, 150, 48, SkillId::Gardening, CareerId::Culinary, "skill_up_gardening");
  add_short("sw_level_music", "Gain a Level in Music", "skill", 1, 150, 48, SkillId::Music, CareerId::FineArts, "skill_up_music");
  add_short("sw_level_athletics", "Gain a Level in Athletics", "skill", 1, 150, 48, SkillId::Athletics, CareerId::Unemployed, "skill_up_athletics");

  add_short("sw_chat_friend", "Have a Deep Conversation", "social", 1, 110, 24, SkillId::Charisma, CareerId::Unemployed, "social_deep");
  add_short("sw_tell_joke", "Make Someone Laugh", "social", 1, 100, 24, SkillId::Charisma, CareerId::Unemployed, "social_funny");
  add_short("sw_make_friend", "Make a New Friend", "social", 1, 200, 60, SkillId::Charisma, CareerId::Commerce, "make_friend");
  add_short("sw_flirt", "Share a Romantic Moment", "romance", 1, 160, 36, SkillId::Charisma, CareerId::Unemployed, "social_romance");
  add_short("sw_mentor", "Mentor a Household Member", "social", 1, 170, 48, SkillId::Logic, CareerId::Science, "social_mentor");
  add_short("sw_host_salon", "Host a Parlor Tea Salon", "social", 1, 190, 48, SkillId::Charisma, CareerId::FineArts, "tea_salon");
  add_short("sw_invite_visitor", "Invite a Neighbor to Visit", "social", 1, 130, 36, SkillId::Charisma, CareerId::Unemployed, "invite_visitor");
  add_short("sw_reconcile", "Apologize & Patch Up Rivalry", "social", 1, 180, 48, SkillId::Charisma, CareerId::Unemployed, "reconcile");
  add_short("sw_ask_move_in", "Invite Close Friend to Move In", "household", 1, 260, 72, SkillId::Charisma, CareerId::Unemployed, "move_in");

  add_short("sw_gather_materials", "Gather Raw Expedition Materials", "craft", 1, 120, 36, SkillId::Gardening, CareerId::Science, "gather");
  add_short("sw_craft_item", "Craft an Original Item", "craft", 1, 180, 48, SkillId::Crafting, CareerId::Engineering, "craft");
  add_short("sw_sell_item", "Sell a Crafted Creation", "economy", 1, 160, 48, SkillId::Charisma, CareerId::Commerce, "sell_item");
  add_short("sw_buy_object", "Buy a New Furnishing for the Home", "room", 1, 170, 48, SkillId::Count, CareerId::Commerce, "buy_object");
  add_short("sw_remodel_room", "Remodel or Decorate a Room", "room", 1, 200, 60, SkillId::Handiness, CareerId::FineArts, "remodel");
  add_short("sw_repair_broken", "Repair a Broken Appliance", "repair", 1, 160, 36, SkillId::Handiness, CareerId::Engineering, "repair");
  add_short("sw_upgrade_object", "Upgrade an Appliance to Unbreakable", "repair", 1, 190, 48, SkillId::Handiness, CareerId::Engineering, "upgrade");
  add_short("sw_get_promoted", "Earn a Career Promotion", "career", 1, 240, 72, SkillId::Count, CareerId::Unemployed, "career_promo");
  add_short("sw_switch_career", "Pursue a Better-Aligned Career", "career", 1, 210, 60, SkillId::Count, CareerId::Unemployed, "switch_career");
}

void LifeCatalog::RebuildIndices()
{
  obj_index_.clear();
  for (size_t i = 0; i < objects_.size(); ++i)
  {
    obj_index_[objects_[i].id] = i;
  }
  recipe_index_.clear();
  for (size_t i = 0; i < recipes_.size(); ++i)
  {
    recipe_index_[recipes_[i].id] = i;
  }
  social_index_.clear();
  for (size_t i = 0; i < socials_.size(); ++i)
  {
    social_index_[socials_[i].id] = i;
  }
  wish_index_.clear();
  for (size_t i = 0; i < long_wishes_.size(); ++i)
  {
    wish_index_[long_wishes_[i].id] = i;
  }
  for (size_t i = 0; i < short_wishes_.size(); ++i)
  {
    wish_index_[short_wishes_[i].id] = long_wishes_.size() + i;
  }
}

const TraitDef& LifeCatalog::GetTrait(TraitId id) const
{
  return traits_[static_cast<size_t>(id) % traits_.size()];
}

const ObjectCatalogDef* LifeCatalog::FindObject(const std::string& id) const
{
  auto it = obj_index_.find(id);
  return (it == obj_index_.end()) ? nullptr : &objects_[it->second];
}

const RecipeDef* LifeCatalog::FindRecipe(const std::string& id) const
{
  auto it = recipe_index_.find(id);
  return (it == recipe_index_.end()) ? nullptr : &recipes_[it->second];
}

const CareerDef& LifeCatalog::GetCareer(CareerId id) const
{
  return careers_[static_cast<size_t>(id) % careers_.size()];
}

const SocialActionDef* LifeCatalog::FindSocial(const std::string& id) const
{
  auto it = social_index_.find(id);
  return (it == social_index_.end()) ? nullptr : &socials_[it->second];
}

const WishTemplate* LifeCatalog::FindWish(const std::string& id) const
{
  auto it = wish_index_.find(id);
  if (it == wish_index_.end())
  {
    return nullptr;
  }
  if (it->second < long_wishes_.size())
  {
    return &long_wishes_[it->second];
  }
  return &short_wishes_[it->second - long_wishes_.size()];
}

bool LifeCatalog::ExportJson(const std::string& path) const
{
  nlohmann::json j;
  j["trait_count"] = traits_.size();
  j["object_count"] = objects_.size();
  j["recipe_count"] = recipes_.size();
  j["career_count"] = careers_.size() - 1;
  j["social_count"] = socials_.size();
  j["long_wish_count"] = long_wishes_.size();
  j["short_wish_count"] = short_wishes_.size();

  for (const auto& o : objects_)
  {
    j["objects"].push_back({ { "id", o.id }, { "name", o.name }, { "category", o.category }, { "price", o.price }, { "room_impact", o.room_impact } });
  }
  for (const auto& r : recipes_)
  {
    j["recipes"].push_back({ { "id", r.id }, { "name", r.name }, { "skill", SkillName(r.skill) }, { "min_level", r.min_skill_level }, { "value_gbp", r.base_value_gbp } });
  }

  std::ofstream out(path);
  if (!out)
  {
    return false;
  }
  out << j.dump(2);
  return true;
}

} // namespace Derivia::LifeSim
