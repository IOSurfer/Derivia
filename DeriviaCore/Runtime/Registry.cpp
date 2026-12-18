#include "Registry.hpp"
#include <nlohmann/json.hpp>
#include <cmath>
#include <stdexcept>

namespace Derivia::Runtime
{
namespace
{
using Json = nlohmann::json;

Geo::CompareOp ParseCompareOp(const std::string& key)
{
  if (key == "lt" || key == "less" || key == "<")
    return Geo::CompareOp::Less;
  if (key == "le" || key == "less_equal" || key == "<=")
    return Geo::CompareOp::LessEqual;
  if (key == "gt" || key == "greater" || key == ">")
    return Geo::CompareOp::Greater;
  if (key == "ge" || key == "greater_equal" || key == ">=")
    return Geo::CompareOp::GreaterEqual;
  if (key == "eq" || key == "equal" || key == "==")
    return Geo::CompareOp::Equal;
  if (key == "ne" || key == "not_equal" || key == "!=")
    return Geo::CompareOp::NotEqual;
  if (key == "in_range" || key == "range")
    return Geo::CompareOp::InRange;
  throw std::invalid_argument("Unknown comparison operator: " + key);
}

Geo::ConditionSpec ParseCondition(const Json& j)
{
  if (!j.is_object())
    throw std::invalid_argument("Condition specification must be a JSON object");
  Geo::ConditionSpec spec;
  spec.matchAll = j.value("match_all", true);
  if (j.contains("metrics"))
  {
    for (const auto& m : j.at("metrics"))
    {
      Geo::MetricPredicate pred;
      pred.metric = m.at("metric").get<std::string>();
      pred.op = ParseCompareOp(m.value("op", std::string("ge")));
      pred.value = m.at("value").get<double>();
      pred.maxValue = m.value("max_value", 0.0);
      spec.metrics.push_back(std::move(pred));
    }
  }
  if (j.contains("tags"))
  {
    for (const auto& t : j.at("tags"))
    {
      Geo::TagPredicate pred;
      pred.tag = t.at("tag").get<std::string>();
      pred.expected = t.value("expected", true);
      spec.tags.push_back(std::move(pred));
    }
  }
  if (j.contains("children"))
  {
    for (const auto& ch : j.at("children"))
      spec.children.push_back(ParseCondition(ch));
  }
  spec.Validate();
  return spec;
}

Geo::StateTransitionRule ParseTransitionRule(const Json& j)
{
  Geo::StateTransitionRule r;
  r.id = j.at("id").get<std::string>();
  r.fromState = j.value("from", std::string("*"));
  r.toState = j.at("to").get<std::string>();
  r.priority = j.value("priority", 0);
  r.probability = j.value("probability", 1.0);
  r.eventTag = j.value("event_tag", std::string{});
  if (j.contains("when"))
    r.when = ParseCondition(j.at("when"));
  return r;
}

Geo::StateMachineSpec ParseStateMachine(const Json& j)
{
  if (!j.is_object())
    throw std::invalid_argument("State machine specification must be a JSON object");
  Geo::StateMachineSpec sm;
  sm.id = j.at("id").get<std::string>();
  sm.initialState = j.at("initial_state").get<std::string>();
  sm.states = j.at("states").get<std::vector<std::string>>();
  if (j.contains("transitions"))
    for (const auto& tr : j.at("transitions"))
      sm.transitions.push_back(ParseTransitionRule(tr));
  sm.Validate();
  return sm;
}

Geo::BiomeClass ResolveLegacyBiomeClass(const Json& item, const std::string& id)
{
  if (item.contains("legacy_class"))
    return Geo::ParseBiomeClassKey(item.at("legacy_class").get<std::string>());
  try
  {
    return Geo::ParseBiomeClassKey(id);
  }
  catch (const std::invalid_argument&)
  {
    return Geo::BiomeClass::TemperateForest;
  }
}

Geo::BiomeRule ParseBiomeRule(const Json& item)
{
  Geo::BiomeRule b;
  b.id = item.at("id").get<std::string>();
  b.name = item.at("name").get<std::string>();
  b.legacyClass = ResolveLegacyBiomeClass(item, b.id);
  b.priority = item.value("priority", 0);
  b.minTempC = item.at("min_temp_c").get<double>();
  b.maxTempC = item.at("max_temp_c").get<double>();
  b.minPrecipMYr = item.at("min_precip_m_yr").get<double>();
  b.maxPrecipMYr = item.at("max_precip_m_yr").get<double>();
  b.minElevM = item.at("min_elev_m").get<double>();
  b.maxElevM = item.at("max_elev_m").get<double>();
  b.maxSlopeRad = item.value("max_slope_rad", 1.6);
  if (item.contains("extra_conditions"))
    b.extraConditions = ParseCondition(item.at("extra_conditions"));
  b.soilDepthM = item.at("soil_depth_m").get<double>();
  b.canopy = item.at("canopy").get<double>();
  b.shrub = item.at("shrub").get<double>();
  b.grass = item.at("grass").get<double>();
  b.nppScale = item.value("npp_scale", 1.0);
  const auto& rgb = item.at("rgb");
  if (!rgb.is_array() || rgb.size() != 3)
    throw std::invalid_argument("Invalid biome rgb");
  for (size_t k = 0; k < 3; ++k)
    b.rgb[k] = rgb.at(k).get<int>();
  return b;
}

Geo::ArchetypeRule ParseArchetypeRule(const Json& entry)
{
  Geo::ArchetypeRule a;
  a.id = entry.at("id").get<std::string>();
  a.namePrefix = entry.at("name_prefix").get<std::string>();
  if (entry.contains("legacy_archetype"))
  {
    a.legacyArchetype = Geo::ParseArchetypeKey(entry.at("legacy_archetype").get<std::string>());
  }
  else
  {
    try
    {
      a.legacyArchetype = Geo::ParseArchetypeKey(a.id);
    }
    catch (const std::invalid_argument&)
    {
      a.legacyArchetype = Geo::CivArchetype::RiverAgrarian;
    }
  }
  a.priority = entry.value("priority", 0);
  a.growthBonus = entry.value("growth_bonus", 1.0);
  a.tradeBonus = entry.value("trade_bonus", 1.0);
  a.miningBonus = entry.value("mining_bonus", 1.0);
  if (entry.contains("traits") && entry.at("traits").is_object())
  {
    const auto& tr = entry.at("traits");
    a.traits.expansionism = tr.value("expansionism", a.traits.expansionism);
    a.traits.mercantilism = tr.value("mercantilism", a.traits.mercantilism);
    a.traits.militarism = tr.value("militarism", a.traits.militarism);
    a.traits.scientificCuriosity = tr.value("scientific_curiosity", a.traits.scientificCuriosity);
    a.traits.maritimeAffinity = tr.value("maritime_affinity", a.traits.maritimeAffinity);
    a.traits.agrarianFocus = tr.value("agrarian_focus", a.traits.agrarianFocus);
  }
  if (entry.contains("when"))
    a.when = ParseCondition(entry.at("when"));
  return a;
}

Geo::TechNodeSpec ParseTechNodeJson(const Json& entry)
{
  Geo::TechNodeSpec node;
  node.id = entry.at("id").get<std::string>();
  node.name = entry.value("name", node.id);
  node.unlocksEra = Geo::ParseTechEraKey(entry.value("unlocks_era", std::string("Neolithic")));
  if (entry.contains("requires") && entry.at("requires").is_array())
    for (const auto& req : entry.at("requires"))
      node.prerequisites.push_back(req.get<std::string>());
  node.minPopulation = entry.value("min_population", 0.0);
  node.minCulture = entry.value("min_culture", 0.0);
  node.requiredTag = entry.value("required_tag", std::string());
  node.expansionBonus = entry.value("expansion_bonus", 1.0);
  node.maritimeRangeRad = entry.value("maritime_range_rad", 0.0);
  node.economyBonus = entry.value("economy_bonus", 1.0);
  return node;
}

void ApplyHabitabilityJson(const Json& h, Geo::HabitabilityParams& out)
{
  out.maxElevationM = h.value("max_elevation_m", out.maxElevationM);
  out.maxIceM = h.value("max_ice_m", out.maxIceM);
  out.optimalTempC = h.value("optimal_temp_c", out.optimalTempC);
  out.tempSigmaC = h.value("temp_sigma_c", out.tempSigmaC);
  out.optimalPrecipMYr = h.value("optimal_precip_m_yr", out.optimalPrecipMYr);
  out.riverBonusCap = h.value("river_bonus_cap", out.riverBonusCap);
  out.minFoundingHabitability = h.value("min_founding_habitability", out.minFoundingHabitability);
}

void ApplyExpansionJson(const Json& e, Geo::ExpansionParams& out)
{
  out.targetFactions = e.value("target_factions", out.targetFactions);
  out.minCapitalDot = e.value("min_capital_dot", out.minCapitalDot);
  out.maxGlobalSettledFraction = e.value("max_global_settled_fraction", out.maxGlobalSettledFraction);
  out.minExpansionHabitability = e.value("min_expansion_habitability", out.minExpansionHabitability);
  out.expansionProbScale = e.value("expansion_prob_scale", out.expansionProbScale);
  out.stepStartYears = e.value("step_start_years", out.stepStartYears);
  out.stepEndYears = e.value("step_end_years", out.stepEndYears);
}

Geo::EventRule ParseEventRuleJson(const Json& entry)
{
  Geo::EventRule r;
  r.id = entry.at("id").get<std::string>();
  r.era = entry.value("era", std::string("*"));
  r.category = entry.value("category", std::string("Custom"));
  r.priority = entry.value("priority", 0);
  r.cooldownSteps = entry.value("cooldown_steps", 1);
  r.probability = entry.value("probability", 1.0);
  r.summary = entry.value("summary", r.id);
  if (entry.contains("when"))
    r.when = ParseCondition(entry.at("when"));
  if (entry.contains("effect"))
  {
    const auto& ef = entry.at("effect");
    r.effect.tempDeltaC = ef.value("temp_delta_c", 0.0);
    r.effect.precipScale = ef.value("precip_scale", 1.0);
    r.effect.treasuryDelta = ef.value("treasury_delta", 0.0);
    r.effect.cultureDelta = ef.value("culture_delta", 0.0);
    r.effect.customMetricKey = ef.value("custom_metric", std::string{});
    r.effect.customMetricDelta = ef.value("custom_delta", 0.0);
  }
  return r;
}

Geo::DepositClass ParseDepositKey(const std::string& key)
{
  if (key == "unenriched")
    return Geo::DepositClass::UnenrichedHost;
  if (key == "porphyry_cu")
    return Geo::DepositClass::PorphyryCu;
  if (key == "hydrothermal_vein")
    return Geo::DepositClass::HydrothermalVein;
  if (key == "magmatic_ni_cu")
    return Geo::DepositClass::MagmaticNiCu;
  if (key == "pegmatite_rare_metal")
    return Geo::DepositClass::PegmatiteRareMetal;
  if (key == "placer")
    return Geo::DepositClass::PlacerConcentration;
  throw std::invalid_argument("Unknown deposit_class: " + key);
}

std::vector<ItemTemplate> ParseItems(std::string_view jsonText)
{
  const auto j = Json::parse(jsonText);
  if (!j.is_object() || !j.contains("items") || !j.at("items").is_array())
    throw std::invalid_argument("Expected items array");
  std::vector<ItemTemplate> out;
  for (const auto& entry : j.at("items"))
  {
    ItemTemplate t;
    t.itemId = entry.at("item_id").get<std::string>();
    t.displayName = entry.at("display_name").get<std::string>();
    t.depositClass = ParseDepositKey(entry.at("deposit_class").get<std::string>());
    t.hardnessMohs = entry.at("hardness_mohs").get<double>();
    t.metallurgyTags = entry.at("metallurgy_tags").get<std::vector<std::string>>();
    if (t.itemId.empty() || t.displayName.empty() || !std::isfinite(t.hardnessMohs) || t.hardnessMohs <= 0.0 || t.hardnessMohs > 10.0)
      throw std::invalid_argument("Invalid item template: " + t.itemId);
    out.push_back(std::move(t));
  }
  return out;
}

template <typename RuleT>
void UpsertRuleById(std::vector<RuleT>& rules, RuleT rule)
{
  for (auto& existing : rules)
  {
    if (existing.id == rule.id)
    {
      existing = std::move(rule);
      return;
    }
  }
  rules.push_back(std::move(rule));
}
} // namespace

Geo::BiomeCatalog ParseBiomeCatalog(std::string_view jsonText)
{
  const auto j = Json::parse(jsonText);
  if (!j.is_object() || !j.contains("biomes") || !j.at("biomes").is_array())
    throw std::invalid_argument("Expected biomes array");
  Geo::BiomeCatalog cat;
  for (const auto& item : j.at("biomes"))
    cat.biomes.push_back(ParseBiomeRule(item));
  if (j.contains("succession"))
    cat.succession = ParseStateMachine(j.at("succession"));
  cat.Validate();
  return cat;
}

Geo::EcologyCatalog ParseEcologyCatalog(std::string_view jsonText)
{
  const auto j = Json::parse(jsonText);
  if (!j.is_object())
    throw std::invalid_argument("Expected ecology catalog JSON object");
  Geo::EcologyCatalog eco = Geo::DefaultEcologyCatalog();
  eco.orbitalSubstepsPerKyr = j.value("orbital_substeps_per_kyr", eco.orbitalSubstepsPerKyr);
  eco.tempRelaxation = j.value("temp_relaxation", eco.tempRelaxation);
  eco.precipRelaxation = j.value("precip_relaxation", eco.precipRelaxation);
  eco.vegAlbedoFeedbackC = j.value("veg_albedo_feedback_c", eco.vegAlbedoFeedbackC);
  eco.monsoonAmplitude = j.value("monsoon_amplitude", eco.monsoonAmplitude);
  eco.monsoonPeriodKyr = j.value("monsoon_period_kyr", eco.monsoonPeriodKyr);
  eco.nppMaxKgCM2Yr = j.value("npp_max_kg_c_m2_yr", eco.nppMaxKgCM2Yr);
  eco.biomassTurnoverYr = j.value("biomass_turnover_yr", eco.biomassTurnoverYr);
  eco.successionRatePerKyr = j.value("succession_rate_per_kyr", eco.successionRatePerKyr);
  eco.soilRelaxationScale = j.value("soil_relaxation_scale", eco.soilRelaxationScale);
  eco.volcanicCoolingC = j.value("volcanic_cooling_c", eco.volcanicCoolingC);
  eco.pulseIntervalKyr = j.value("pulse_interval_kyr", eco.pulseIntervalKyr);
  eco.pulseVolcanicDropC = j.value("pulse_volcanic_drop_c", eco.pulseVolcanicDropC);
  if (j.contains("regime_machine"))
    eco.regimeMachine = ParseStateMachine(j.at("regime_machine"));
  eco.Validate();
  return eco;
}

Geo::CivilizationCatalog ParseCivilizationCatalog(std::string_view jsonText)
{
  const auto j = Json::parse(jsonText);
  if (!j.is_object())
    throw std::invalid_argument("Expected civilization catalog JSON object");
  Geo::CivilizationCatalog cat = Geo::DefaultCivilizationCatalog();

  if (j.contains("habitability"))
    ApplyHabitabilityJson(j.at("habitability"), cat.habitability);
  if (j.contains("expansion"))
    ApplyExpansionJson(j.at("expansion"), cat.expansion);
  if (j.contains("archetypes") && j.at("archetypes").is_array())
  {
    cat.archetypes.clear();
    for (const auto& entry : j.at("archetypes"))
      cat.archetypes.push_back(ParseArchetypeRule(entry));
  }
  if (j.contains("tech_tree") && j.at("tech_tree").is_array())
  {
    cat.techTree.clear();
    for (const auto& entry : j.at("tech_tree"))
      cat.techTree.push_back(ParseTechNodeJson(entry));
  }
  if (j.contains("tech_progression"))
    cat.techProgression = ParseStateMachine(j.at("tech_progression"));
  if (j.contains("diplomacy_machine"))
    cat.diplomacyMachine = ParseStateMachine(j.at("diplomacy_machine"));
  cat.Validate();
  return cat;
}

Geo::PlanetProfile ParsePlanetProfile(std::string_view jsonText)
{
  const auto j = Json::parse(jsonText);
  if (!j.is_object())
    throw std::invalid_argument("Expected planet profile JSON object");
  Geo::PlanetProfile p = Geo::DefaultPlanetProfile();
  if (j.contains("orbit"))
  {
    const auto& o = j.at("orbit");
    p.orbit.muAU3Yr2 = o.value("mu_au3_yr2", p.orbit.muAU3Yr2);
    if (o.contains("position_au") && o.at("position_au").is_array() && o.at("position_au").size() == 3)
      p.orbit.positionAU = Math::Vec(o.at("position_au").at(0).get<double>(), o.at("position_au").at(1).get<double>(), o.at("position_au").at(2).get<double>());
    if (o.contains("velocity_au_yr") && o.at("velocity_au_yr").is_array() && o.at("velocity_au_yr").size() == 3)
      p.orbit.velocityAUYr = Math::Vec(o.at("velocity_au_yr").at(0).get<double>(), o.at("velocity_au_yr").at(1).get<double>(), o.at("velocity_au_yr").at(2).get<double>());
    p.orbit.meanObliquityDeg = o.value("mean_obliquity_deg", p.orbit.meanObliquityDeg);
    p.orbit.obliquityAmpDeg = o.value("obliquity_amp_deg", p.orbit.obliquityAmpDeg);
    p.orbit.obliquityPeriodYr = o.value("obliquity_period_yr", p.orbit.obliquityPeriodYr);
    p.orbit.precessionPeriodYr = o.value("precession_period_yr", p.orbit.precessionPeriodYr);
    p.orbit.moonPeriodDays = o.value("moon_period_days", p.orbit.moonPeriodDays);
    p.orbit.solarConstantWM2 = o.value("solar_constant_w_m2", p.orbit.solarConstantWM2);
  }
  if (j.contains("climate"))
  {
    const auto& c = j.at("climate");
    p.baseTempEquatorC = c.value("base_temp_equator_c", p.baseTempEquatorC);
    p.baseTempPoleC = c.value("base_temp_pole_c", p.baseTempPoleC);
    p.basePrecipMYr = c.value("base_precip_m_yr", p.basePrecipMYr);
    p.meanOceanDepthMeters = c.value("mean_ocean_depth_m", p.meanOceanDepthMeters);
  }
  if (j.contains("eras"))
  {
    const auto& e = j.at("eras");
    p.biosphereSteps = e.value("biosphere_steps", p.biosphereSteps);
    p.biosphereDtKyr = e.value("biosphere_dt_kyr", p.biosphereDtKyr);
    p.civilizationSteps = e.value("civilization_steps", p.civilizationSteps);
    p.equilibriumMonths = e.value("equilibrium_months", p.equilibriumMonths);
  }
  p.Validate();
  return p;
}

Geo::EventCatalog ParseEventCatalog(std::string_view jsonText)
{
  const auto j = Json::parse(jsonText);
  if (!j.is_object() || !j.contains("rules") || !j.at("rules").is_array())
    throw std::invalid_argument("Expected event rules array");
  Geo::EventCatalog cat;
  for (const auto& entry : j.at("rules"))
    cat.rules.push_back(ParseEventRuleJson(entry));
  cat.Validate();
  return cat;
}

void DataRegistry::Load(std::string_view configJson,
                        std::string_view compositionsJson,
                        std::string_view referenceJson,
                        std::string_view petrologyJson,
                        std::string_view biomesJson,
                        std::string_view itemsJson)
{
  cachedConfig_ = std::string(configJson);
  cachedCompositions_ = std::string(compositionsJson);
  cachedReference_ = std::string(referenceJson);
  cachedPetrology_ = std::string(petrologyJson);
  baseScenario = Parse(cachedConfig_, cachedCompositions_, cachedReference_);
  petrology = ParsePetrologyCatalog(cachedPetrology_);
  biomeCatalog = ParseBiomeCatalog(biomesJson);
  biomes = biomeCatalog.biomes;
  items = ParseItems(itemsJson);
  ecology = Geo::DefaultEcologyCatalog();
  civilization = Geo::DefaultCivilizationCatalog();
  planet = Geo::DefaultPlanetProfile();
  events = Geo::DefaultEventCatalog();
}

void DataRegistry::LoadEraCatalogs(std::string_view ecologyJson, std::string_view civilizationJson, std::string_view planetJson, std::string_view eventsJson)
{
  if (!ecologyJson.empty())
    ecology = ParseEcologyCatalog(ecologyJson);
  if (!civilizationJson.empty())
    civilization = ParseCivilizationCatalog(civilizationJson);
  if (!planetJson.empty())
    planet = ParsePlanetProfile(planetJson);
  if (!eventsJson.empty())
    events = ParseEventCatalog(eventsJson);
}

void DataRegistry::MergeOverride(std::string_view configOverrideJson, std::string_view petrologyOverrideJson)
{
  if (cachedConfig_.empty())
    throw std::logic_error("DataRegistry::Load must be called before MergeOverride");
  if (!configOverrideJson.empty())
  {
    cachedConfig_ = Configure(cachedConfig_, configOverrideJson);
    baseScenario = Parse(cachedConfig_, cachedCompositions_, cachedReference_);
  }
  if (!petrologyOverrideJson.empty())
  {
    auto basePet = Json::parse(cachedPetrology_);
    const auto patchPet = Json::parse(petrologyOverrideJson);
    if (!patchPet.is_object())
      throw std::invalid_argument("Petrology override must be a JSON object");
    if (patchPet.contains("rocks") && patchPet.at("rocks").is_array())
      for (const auto& r : patchPet.at("rocks"))
        basePet["rocks"].push_back(r);
    if (patchPet.contains("deposits") && patchPet.at("deposits").is_array())
      for (const auto& d : patchPet.at("deposits"))
        basePet["deposits"].push_back(d);
    cachedPetrology_ = basePet.dump();
    petrology = ParsePetrologyCatalog(cachedPetrology_);
  }
}

void DataRegistry::MergeBiomeOverride(std::string_view biomeOverrideJson)
{
  const auto patch = Json::parse(biomeOverrideJson);
  if (!patch.is_object())
    throw std::invalid_argument("Biome override must be a JSON object");
  Geo::BiomeCatalog updated = biomeCatalog;
  if (patch.contains("biomes") && patch.at("biomes").is_array())
    for (const auto& item : patch.at("biomes"))
      UpsertRuleById(updated.biomes, ParseBiomeRule(item));
  if (patch.contains("succession"))
    updated.succession = ParseStateMachine(patch.at("succession"));
  updated.Validate();
  biomeCatalog = std::move(updated);
  biomes = biomeCatalog.biomes;
}

void DataRegistry::MergeCivilizationOverride(std::string_view civilizationOverrideJson)
{
  const auto patch = Json::parse(civilizationOverrideJson);
  if (!patch.is_object())
    throw std::invalid_argument("Civilization override must be a JSON object");
  Geo::CivilizationCatalog updated = civilization;
  if (patch.contains("habitability"))
    ApplyHabitabilityJson(patch.at("habitability"), updated.habitability);
  if (patch.contains("expansion"))
    ApplyExpansionJson(patch.at("expansion"), updated.expansion);
  if (patch.contains("archetypes") && patch.at("archetypes").is_array())
    for (const auto& entry : patch.at("archetypes"))
      UpsertRuleById(updated.archetypes, ParseArchetypeRule(entry));
  if (patch.contains("tech_tree") && patch.at("tech_tree").is_array())
    for (const auto& entry : patch.at("tech_tree"))
      UpsertRuleById(updated.techTree, ParseTechNodeJson(entry));
  if (patch.contains("tech_progression"))
    updated.techProgression = ParseStateMachine(patch.at("tech_progression"));
  if (patch.contains("diplomacy_machine"))
    updated.diplomacyMachine = ParseStateMachine(patch.at("diplomacy_machine"));
  updated.Validate();
  civilization = std::move(updated);
}

void DataRegistry::RegisterBiomeRule(Geo::BiomeRule rule)
{
  Geo::BiomeCatalog updated = biomeCatalog;
  UpsertRuleById(updated.biomes, std::move(rule));
  updated.Validate();
  biomeCatalog = std::move(updated);
  biomes = biomeCatalog.biomes;
}

void DataRegistry::RegisterArchetypeRule(Geo::ArchetypeRule rule)
{
  Geo::CivilizationCatalog updated = civilization;
  UpsertRuleById(updated.archetypes, std::move(rule));
  updated.Validate();
  civilization = std::move(updated);
}

void DataRegistry::MergeEventOverride(std::string_view eventsOverrideJson)
{
  const auto patch = Json::parse(eventsOverrideJson);
  if (!patch.is_object() || !patch.contains("rules") || !patch.at("rules").is_array())
    throw std::invalid_argument("Event override must be a JSON object with a rules array");
  Geo::EventCatalog updated = events;
  for (const auto& entry : patch.at("rules"))
    UpsertRuleById(updated.rules, ParseEventRuleJson(entry));
  updated.Validate();
  events = std::move(updated);
}

void DataRegistry::RegisterEventRule(Geo::EventRule rule)
{
  Geo::EventCatalog updated = events;
  UpsertRuleById(updated.rules, std::move(rule));
  updated.Validate();
  events = std::move(updated);
}

const ItemTemplate* DataRegistry::FindItemForDeposit(Geo::DepositClass dep) const
{
  for (const auto& item : items)
    if (item.depositClass == dep)
      return &item;
  return nullptr;
}
} // namespace Derivia::Runtime
