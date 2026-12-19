#include "Civilization.hpp"
#include "DeriviaCore/Math/Noise.hpp"
#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>
#include <unordered_set>

namespace Derivia::Geo
{
namespace
{
CivEventType ParseCivEventTag(std::string_view tag, CivEventType fallback)
{
  if (tag == "Founding")
    return CivEventType::Founding;
  if (tag == "TechAdvance")
    return CivEventType::TechAdvance;
  if (tag == "TradeRoute")
    return CivEventType::TradeRoute;
  if (tag == "Migration")
    return CivEventType::Migration;
  if (tag == "WarDeclared")
    return CivEventType::WarDeclared;
  if (tag == "PeaceTreaty")
    return CivEventType::PeaceTreaty;
  if (tag == "Industrialization")
    return CivEventType::Industrialization;
  if (tag == "ClimateFamine")
    return CivEventType::ClimateFamine;
  return fallback;
}

const CivilizationCatalog& ActiveCivCatalog(const CivState& st)
{
  static const CivilizationCatalog kDefault = DefaultCivilizationCatalog();
  return st.catalog ? *st.catalog : kDefault;
}

MapConditionContext BuildSiteConditionContext(const CellSurface& surf, const BiosphereCellState& bio, double habitability, double mineralRichness, bool coastal)
{
  MapConditionContext ctx;
  ctx.metrics["elevation_m"] = surf.elevationMeters;
  ctx.metrics["temp_c"] = surf.temperatureC;
  ctx.metrics["precip_m_yr"] = surf.precipitationMetersYr;
  ctx.metrics["ocean_fraction"] = surf.oceanFraction;
  ctx.metrics["discharge_m3_s"] = surf.dischargeM3S;
  ctx.metrics["habitability"] = habitability;
  ctx.metrics["mineral_richness"] = mineralRichness;
  if (coastal)
    ctx.tags.insert("coastal");
  if (!bio.biomeId.empty())
    ctx.tags.insert("biome:" + bio.biomeId);
  ctx.tags.insert("biome:" + std::string(BiomeClassKey(bio.biome)));
  return ctx;
}

double FactionTechEconomyBonus(const FactionState& fac, const CivilizationCatalog& cat)
{
  double mult = 1.0;
  for (const auto& tId : fac.discoveredTechs)
  {
    for (const auto& node : cat.techTree)
    {
      if (node.id == tId)
      {
        mult *= node.economyBonus;
        break;
      }
    }
  }
  return mult;
}

double FactionTechExpansionBonus(const FactionState& fac, const CivilizationCatalog& cat)
{
  double mult = 1.0;
  for (const auto& tId : fac.discoveredTechs)
  {
    for (const auto& node : cat.techTree)
    {
      if (node.id == tId)
      {
        mult *= node.expansionBonus;
        break;
      }
    }
  }
  return mult;
}

bool FactionHasTech(const FactionState& fac, std::string_view techId)
{
  return std::find(fac.discoveredTechs.begin(), fac.discoveredTechs.end(), techId) != fac.discoveredTechs.end();
}

void UpdateFactionScale(FactionState& fac, int ownedCells)
{
  const int eraRank = static_cast<int>(fac.era);
  const int techCount = static_cast<int>(fac.discoveredTechs.size());
  if ((ownedCells >= 42 || fac.totalPopulation >= 220000.0) && eraRank >= 4 && techCount >= 7)
  {
    fac.scale = PolityScale::Empire;
    fac.controlRadiusRad = 1.35;
  }
  else if ((ownedCells >= 18 || fac.totalPopulation >= 65000.0) && eraRank >= 2 && techCount >= 4)
  {
    fac.scale = PolityScale::Kingdom;
    fac.controlRadiusRad = 0.85;
  }
  else if ((ownedCells >= 7 || fac.totalPopulation >= 18000.0) && eraRank >= 1)
  {
    fac.scale = PolityScale::CityState;
    fac.controlRadiusRad = 0.55;
  }
  else if (ownedCells >= 3 || fac.totalPopulation >= 4000.0)
  {
    fac.scale = PolityScale::Settlement;
    fac.controlRadiusRad = 0.38;
  }
  else
  {
    fac.scale = PolityScale::Tribe;
    fac.controlRadiusRad = 0.26;
  }
  fac.scaleId = std::string(PolityScaleKey(fac.scale));
}

void RecordHistoryFrame(CivState& st)
{
  CivHistoryFrame hf{};
  hf.year = st.elapsedYears;
  hf.stepIndex = st.stepIndex;
  hf.settledLandFraction = st.settledLandFraction;
  hf.ownerFaction = st.ownerFaction;
  hf.settlementCount = static_cast<int>(st.settlements.size());
  hf.roadCount = static_cast<int>(st.roads.size());
  for (const auto& f : st.factions)
  {
    hf.factionScales.push_back(f.scaleId);
    hf.factionEras.push_back(f.eraId);
    hf.factionPopulations.push_back(f.totalPopulation);
  }
  st.history.push_back(std::move(hf));
}
} // namespace

TechEra ParseTechEraKey(std::string_view key)
{
  if (key == "Neolithic")
    return TechEra::Neolithic;
  if (key == "Bronze")
    return TechEra::Bronze;
  if (key == "Iron")
    return TechEra::Iron;
  if (key == "Medieval")
    return TechEra::Medieval;
  if (key == "Industrial")
    return TechEra::Industrial;
  if (key == "EarlyModern1930s")
    return TechEra::EarlyModern1930s;
  throw std::invalid_argument("Unknown TechEra key: " + std::string(key));
}

std::string_view TechEraKey(TechEra era)
{
  switch (era)
  {
    case TechEra::Neolithic: return "Neolithic";
    case TechEra::Bronze: return "Bronze";
    case TechEra::Iron: return "Iron";
    case TechEra::Medieval: return "Medieval";
    case TechEra::Industrial: return "Industrial";
    case TechEra::EarlyModern1930s: return "EarlyModern1930s";
  }
  return "Neolithic";
}

PolityScale ParsePolityScaleKey(std::string_view key)
{
  if (key == "Tribe")
    return PolityScale::Tribe;
  if (key == "Settlement")
    return PolityScale::Settlement;
  if (key == "CityState")
    return PolityScale::CityState;
  if (key == "Kingdom")
    return PolityScale::Kingdom;
  if (key == "Empire")
    return PolityScale::Empire;
  throw std::invalid_argument("Unknown PolityScale key: " + std::string(key));
}

std::string_view PolityScaleKey(PolityScale scale)
{
  switch (scale)
  {
    case PolityScale::Tribe: return "Tribe";
    case PolityScale::Settlement: return "Settlement";
    case PolityScale::CityState: return "CityState";
    case PolityScale::Kingdom: return "Kingdom";
    case PolityScale::Empire: return "Empire";
  }
  return "Tribe";
}

DiplomacyRelation ParseDiplomacyKey(std::string_view key)
{
  if (key == "Unmet")
    return DiplomacyRelation::Unmet;
  if (key == "Neutral")
    return DiplomacyRelation::Neutral;
  if (key == "Allied")
    return DiplomacyRelation::Allied;
  if (key == "Rival")
    return DiplomacyRelation::Rival;
  if (key == "War")
    return DiplomacyRelation::War;
  throw std::invalid_argument("Unknown DiplomacyRelation key: " + std::string(key));
}

std::string_view DiplomacyKey(DiplomacyRelation rel)
{
  switch (rel)
  {
    case DiplomacyRelation::Unmet: return "Unmet";
    case DiplomacyRelation::Neutral: return "Neutral";
    case DiplomacyRelation::Allied: return "Allied";
    case DiplomacyRelation::Rival: return "Rival";
    case DiplomacyRelation::War: return "War";
  }
  return "Neutral";
}

CivArchetype ParseArchetypeKey(std::string_view key)
{
  if (key == "river_agrarian" || key == "RiverAgrarian")
    return CivArchetype::RiverAgrarian;
  if (key == "maritime_trade" || key == "MaritimeTrade")
    return CivArchetype::MaritimeTrade;
  if (key == "steppe_pastoral" || key == "SteppePastoral")
    return CivArchetype::SteppePastoral;
  if (key == "highland_terraced" || key == "HighlandTerraced")
    return CivArchetype::HighlandTerraced;
  if (key == "boreal_industrial" || key == "BorealIndustrial")
    return CivArchetype::BorealIndustrial;
  throw std::invalid_argument("Unknown CivArchetype key: " + std::string(key));
}

std::string_view ArchetypeKey(CivArchetype arch)
{
  switch (arch)
  {
    case CivArchetype::RiverAgrarian: return "river_agrarian";
    case CivArchetype::MaritimeTrade: return "maritime_trade";
    case CivArchetype::SteppePastoral: return "steppe_pastoral";
    case CivArchetype::HighlandTerraced: return "highland_terraced";
    case CivArchetype::BorealIndustrial: return "boreal_industrial";
  }
  return "river_agrarian";
}

void HabitabilityParams::Validate() const
{
  if (!std::isfinite(tempSigmaC) || tempSigmaC <= 0.0 || !std::isfinite(optimalPrecipMYr) || optimalPrecipMYr <= 0.0)
    throw std::invalid_argument("HabitabilityParams tempSigmaC and optimalPrecipMYr must be positive");
  if (!std::isfinite(minFoundingHabitability) || minFoundingHabitability < 0.0 || minFoundingHabitability > 1.0)
    throw std::invalid_argument("HabitabilityParams minFoundingHabitability must be in [0, 1]");
}

void ExpansionParams::Validate() const
{
  if (targetFactions < 1)
    throw std::invalid_argument("ExpansionParams targetFactions must be >= 1");
  if (!std::isfinite(maxGlobalSettledFraction) || maxGlobalSettledFraction <= 0.0 || maxGlobalSettledFraction > 1.0)
    throw std::invalid_argument("ExpansionParams maxGlobalSettledFraction must be in (0, 1]");
  if (!std::isfinite(stepStartYears) || stepStartYears <= 0.0 || !std::isfinite(stepEndYears) || stepEndYears <= 0.0)
    throw std::invalid_argument("ExpansionParams step durations must be positive");
}

void CivilizationCatalog::Validate() const
{
  habitability.Validate();
  expansion.Validate();
  if (archetypes.empty())
    throw std::invalid_argument("CivilizationCatalog must define at least one ArchetypeRule");
  std::unordered_set<std::string> seen;
  for (const auto& a : archetypes)
  {
    if (a.id.empty() || a.namePrefix.empty())
      throw std::invalid_argument("ArchetypeRule id and namePrefix must not be empty");
    if (!seen.insert(a.id).second)
      throw std::invalid_argument("Duplicate ArchetypeRule id: " + a.id);
    if (!std::isfinite(a.growthBonus) || a.growthBonus <= 0.0 || !std::isfinite(a.tradeBonus) || a.tradeBonus <= 0.0 || !std::isfinite(a.miningBonus) || a.miningBonus <= 0.0)
      throw std::invalid_argument("ArchetypeRule bonus multipliers must be positive for: " + a.id);
    a.when.Validate();
  }
  if (!techTree.empty())
  {
    std::vector<std::string> ids;
    std::vector<std::vector<std::string>> deps;
    std::unordered_set<std::string> tSeen;
    for (const auto& t : techTree)
    {
      if (t.id.empty() || t.name.empty())
        throw std::invalid_argument("TechNodeSpec id and name must not be empty");
      if (!tSeen.insert(t.id).second)
        throw std::invalid_argument("Duplicate TechNodeSpec id: " + t.id);
      ids.push_back(t.id);
      deps.push_back(t.prerequisites);
    }
    (void)TopologicalSortNodes(ids, deps);
  }
  if (!techProgression.states.empty())
    techProgression.Validate();
  if (!diplomacyMachine.states.empty())
    diplomacyMachine.Validate();
}

const ArchetypeRule* CivilizationCatalog::MatchArchetype(const ConditionContext& ctx) const
{
  std::vector<size_t> order(archetypes.size());
  std::iota(order.begin(), order.end(), 0);
  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return archetypes[a].priority > archetypes[b].priority; });

  for (size_t idx : order)
  {
    if (EvaluateCondition(archetypes[idx].when, ctx))
      return &archetypes[idx];
  }
  return archetypes.empty() ? nullptr : &archetypes.front();
}

const ArchetypeRule* CivilizationCatalog::FindArchetype(std::string_view id) const
{
  for (const auto& a : archetypes)
    if (a.id == id)
      return &a;
  return nullptr;
}

CivilizationCatalog DefaultCivilizationCatalog()
{
  CivilizationCatalog cat{};
  cat.archetypes = {
    { "boreal_industrial",
      "Northern Ironworks",
      CivArchetype::BorealIndustrial,
      50,
      { { { "temp_c", CompareOp::Less, 10.0 }, { "mineral_richness", CompareOp::GreaterEqual, 0.35 } }, {}, {}, true },
      0.95,
      1.05,
      1.4,
      { 1.05, 1.0, 1.15, 1.25, 0.85, 0.85 } },
    { "highland_terraced",
      "Cordillera Principality",
      CivArchetype::HighlandTerraced,
      40,
      { { { "elevation_m", CompareOp::Greater, 1100.0 } }, {}, {}, true },
      0.92,
      0.90,
      1.25,
      { 0.90, 0.90, 1.10, 1.05, 0.70, 1.15 } },
    { "steppe_pastoral",
      "Steppe Confederation",
      CivArchetype::SteppePastoral,
      35,
      { {}, { { "biome:temperate_steppe", true }, { "biome:tropical_savanna", true } }, {}, false },
      1.08,
      1.05,
      0.90,
      { 1.30, 0.95, 1.30, 0.95, 0.65, 1.00 } },
    { "maritime_trade",
      "Thalassocratic League",
      CivArchetype::MaritimeTrade,
      25,
      { { { "temp_c", CompareOp::Greater, 8.0 } }, { { "coastal", true } }, {}, true },
      1.0,
      1.4,
      0.95,
      { 1.15, 1.40, 0.90, 1.15, 1.50, 0.90 } },
    { "river_agrarian", "Riverine Commonwealth", CivArchetype::RiverAgrarian, 0, {}, 1.25, 1.05, 1.0, { 1.10, 1.05, 0.95, 1.10, 0.95, 1.35 } },
  };

  cat.techTree = {
    { "agriculture", "Irrigated Agriculture", TechEra::Neolithic, {}, 1200.0, 0.0, "", 1.15, 0.0, 1.15 },
    { "pottery_trade", "Ceramics & Weights", TechEra::Neolithic, { "agriculture" }, 2800.0, 3.0, "", 1.05, 0.0, 1.10 },
    { "sailing", "Coastal Sailing", TechEra::Bronze, { "pottery_trade" }, 4500.0, 5.0, "coastal", 1.10, 0.45, 1.12 },
    { "bronze_smelting", "Bronze Metallurgy", TechEra::Bronze, { "agriculture" }, 5200.0, 6.0, "", 1.10, 0.0, 1.15 },
    { "iron_working", "Iron Forging", TechEra::Iron, { "bronze_smelting" }, 11000.0, 12.0, "", 1.15, 0.0, 1.18 },
    { "cartography", "Survey Cartography", TechEra::Iron, { "pottery_trade", "iron_working" }, 16000.0, 16.0, "", 1.15, 0.25, 1.10 },
    { "masonry_engineering", "Masonry & Roads", TechEra::Medieval, { "iron_working" }, 24000.0, 22.0, "", 1.12, 0.0, 1.15 },
    { "navigation", "Deep-Water Navigation", TechEra::Medieval, { "cartography" }, 30000.0, 28.0, "", 1.20, 0.95, 1.22 },
    { "steam_power", "Steam Engines & Rail", TechEra::Industrial, { "masonry_engineering", "iron_working" }, 50000.0, 38.0, "", 1.18, 0.35, 1.35 },
    { "aviation_1930s", "Combustion & Aviation", TechEra::EarlyModern1930s, { "steam_power", "navigation" }, 75000.0, 50.0, "", 1.10, 1.40, 1.25 },
  };

  cat.techProgression.id = "tech_progression";
  cat.techProgression.initialState = "Neolithic";
  cat.techProgression.states = { "Neolithic", "Bronze", "Iron", "Medieval", "Industrial", "EarlyModern1930s" };
  cat.techProgression.transitions = {
    { "to_bronze", "Neolithic", "Bronze", 10, 1.0, { { { "progress", CompareOp::GreaterEqual, 0.16 } }, {}, {}, true }, "TechAdvance" },
    { "to_iron", "Bronze", "Iron", 20, 1.0, { { { "progress", CompareOp::GreaterEqual, 0.32 } }, {}, {}, true }, "TechAdvance" },
    { "to_medieval", "Iron", "Medieval", 30, 1.0, { { { "progress", CompareOp::GreaterEqual, 0.50 } }, {}, {}, true }, "TechAdvance" },
    { "to_industrial", "Medieval", "Industrial", 40, 1.0, { { { "progress", CompareOp::GreaterEqual, 0.72 } }, {}, {}, true }, "Industrialization" },
    { "to_1930s", "Industrial", "EarlyModern1930s", 50, 1.0, { { { "progress", CompareOp::GreaterEqual, 0.88 } }, {}, {}, true }, "Industrialization" },
  };

  cat.diplomacyMachine.id = "polity_diplomacy";
  cat.diplomacyMachine.initialState = "Unmet";
  cat.diplomacyMachine.states = { "Unmet", "Neutral", "Allied", "Rival", "War" };
  cat.diplomacyMachine.transitions = {
    { "first_contact", "Unmet", "Neutral", 100, 1.0, { {}, { { "border_contact", true } }, {}, true }, "TradeRoute" },
    { "form_rivalry", "Neutral", "Rival", 20, 0.16, {}, "" },
    { "form_alliance", "Neutral", "Allied", 15, 0.15, {}, "" },
    { "declare_war", "Rival", "War", 30, 0.25, {}, "WarDeclared" },
    { "sign_peace", "War", "Neutral", 30, 0.42, {}, "PeaceTreaty" },
  };

  cat.Validate();
  return cat;
}

double DynamicStepYears(double normalizedProgress, double startYears, double endYears)
{
  const double p = std::clamp(normalizedProgress, 0.0, 1.0);
  const double ratio = std::max(1.0e-6, endYears / std::max(1.0e-6, startYears));
  return startYears * std::pow(ratio, p);
}

double ComputeHabitability(const CellSurface& cellSurf, const BiosphereCellState& bio, const HabitabilityParams& params)
{
  if (cellSurf.waterDepthMeters > 0.0 || cellSurf.iceThicknessMeters > params.maxIceM || cellSurf.elevationMeters > params.maxElevationM)
    return 0.0;
  if (bio.biome == BiomeClass::IceSheet || bio.biome == BiomeClass::DeepOcean || bio.biome == BiomeClass::CoastalShelf)
    return 0.0;

  const double tOpt = std::exp(-0.5 * std::pow((cellSurf.temperatureC - params.optimalTempC) / params.tempSigmaC, 2));
  const double pOpt = std::clamp(cellSurf.precipitationMetersYr / params.optimalPrecipMYr, 0.08, 1.3);
  const double pScore = pOpt > 1.0 ? std::max(0.55, 1.35 - 0.25 * pOpt) : pOpt;
  const double elevPenalty = std::clamp(1.0 - std::max(0.0, cellSurf.elevationMeters - 400.0) / 3400.0, 0.05, 1.0);
  const double riverBonus = std::min(params.riverBonusCap, 0.06 * std::log10(1.0 + cellSurf.dischargeM3S));
  return std::clamp(0.75 * tOpt * pScore * elevPenalty + riverBonus, 0.0, 1.0);
}

namespace
{
void StepAgentPerception(CivState& st, double)
{
  const int n = st.grid->Size();
  const int F = static_cast<int>(st.factions.size());
  if (static_cast<int>(st.agentExplored.size()) != F)
    st.agentExplored.assign(F, std::vector<std::uint8_t>(n, 0));
  if (static_cast<int>(st.maxExplorationTier.size()) != n)
    st.maxExplorationTier.assign(n, 0);
  if (st.coastalCells.empty())
  {
    for (int i = 0; i < n; ++i)
    {
      if (st.surface->cells[i].waterDepthMeters > 0.0)
        continue;
      const bool isCoast = std::any_of(st.grid->Neighbors(i).begin(), st.grid->Neighbors(i).end(), [&](int nb) { return st.surface->cells[nb].waterDepthMeters > 0.0; });
      if (isCoast)
        st.coastalCells.push_back(i);
    }
  }

  constexpr auto kUnknown = static_cast<std::uint8_t>(ExplorationTier::Unknown);
  constexpr auto kRumored = static_cast<std::uint8_t>(ExplorationTier::Rumored);
  constexpr auto kSurveyed = static_cast<std::uint8_t>(ExplorationTier::Surveyed);
  constexpr auto kDetailed = static_cast<std::uint8_t>(ExplorationTier::Detailed);

  auto isHarsh = [&](int cell)
  {
    const auto& cs = st.surface->cells[cell];
    const double wild = cell < static_cast<int>(st.wildnessIndex.size()) ? st.wildnessIndex[cell] : 0.8;
    return cs.iceThicknessMeters > 50.0 || cs.elevationMeters > 2400.0 || (cs.waterDepthMeters == 0.0 && st.habitability[cell] < 0.12 && wild > 0.82);
  };

  for (int f = 0; f < F; ++f)
  {
    auto& exp = st.agentExplored[f];
    const auto& fac = st.factions[f];
    std::vector<int> newlySeen;
    std::vector<int> nextSurveyed;
    std::vector<int> nextRumored;
    const bool hasNav = fac.maritimeRangeRad >= 0.85;
    const bool hasAir = fac.era >= TechEra::EarlyModern1930s;
    const double curiosityBoost = std::clamp(fac.traits.scientificCuriosity, 0.7, 1.5);

    // Owned cells and immediate neighbors gain Detailed knowledge (tier 3).
    std::vector<int> coastalHubs;
    for (const auto& s : st.settlements)
    {
      if (s.factionId != f)
        continue;
      if (exp[s.cell] < kDetailed)
      {
        exp[s.cell] = kDetailed;
        newlySeen.push_back(s.cell);
      }
      for (int nb : st.grid->Neighbors(s.cell))
      {
        if (exp[nb] < kDetailed)
        {
          if (st.surface->cells[nb].waterDepthMeters == 0.0 || fac.maritimeRangeRad > 0.0 || !isHarsh(nb))
            exp[nb] = kDetailed;
          else
            exp[nb] = std::max(exp[nb], kSurveyed);
          newlySeen.push_back(nb);
        }
      }
      if (s.coastal && coastalHubs.size() < 6)
        coastalHubs.push_back(s.cell);
    }

    // Frontier ring expansion: passable land upgrades to Surveyed (2), harsh wilderness resists at Rumored (1).
    std::vector<int> frontier;
    for (int i = 0; i < n; ++i)
    {
      if (exp[i] >= kSurveyed)
        frontier.push_back(i);
    }
    const int maxNewSurvey = static_cast<int>(10.0 * curiosityBoost + (hasAir ? 8.0 : 0.0));
    int surveyedThisStep = 0;
    for (int c : frontier)
    {
      if (surveyedThisStep >= maxNewSurvey && st.stepIndex > 0)
        break;
      const auto& cSurf = st.surface->cells[c];
      for (int nb : st.grid->Neighbors(c))
      {
        if (exp[nb] >= kSurveyed)
          continue;
        const auto& ns = st.surface->cells[nb];
        if (ns.waterDepthMeters > 1500.0 && !hasNav)
        {
          if (exp[nb] < kRumored && cSurf.waterDepthMeters == 0.0)
            exp[nb] = kRumored;
          continue;
        }
        const bool harsh = isHarsh(nb);
        if (harsh && !hasAir)
        {
          // Polar ice, high plateaus, and deep deserts resist detailed surveying until late-era aviation.
          if (exp[nb] < kRumored)
          {
            const double roll = Math::Hash01(Math::Hash3D(nb, st.stepIndex, f, st.seed ^ 0x5c07u));
            if (roll < 0.22 * curiosityBoost)
              exp[nb] = kRumored;
          }
          continue;
        }
        const double maxArc = fac.controlRadiusRad + (hasNav ? 0.35 : 0.0) + (hasAir ? 0.50 : 0.0);
        if (st.grid->Center(fac.capitalCell).dot(st.grid->Center(nb)) < std::cos(std::min(2.6, maxArc)))
        {
          if (exp[nb] < kRumored)
            exp[nb] = kRumored;
          continue;
        }
        exp[nb] = kSurveyed;
        nextSurveyed.push_back(nb);
        newlySeen.push_back(nb);
        ++surveyedThisStep;
      }
    }

    // Propagate Rumored (1) knowledge 1 hop outward from newly surveyed cells.
    for (int c : nextSurveyed)
    {
      for (int nb : st.grid->Neighbors(c))
      {
        if (exp[nb] == kUnknown)
        {
          const auto& ns = st.surface->cells[nb];
          if (ns.waterDepthMeters <= 1500.0 || hasNav)
          {
            exp[nb] = kRumored;
            nextRumored.push_back(nb);
          }
        }
      }
    }

    // Maritime coastal hopping over precomputed coastalCells (O(coastal) instead of O(S * N)).
    if (fac.maritimeRangeRad > 0.0 && !coastalHubs.empty())
    {
      const double minDot = std::cos(std::min(1.65, fac.maritimeRangeRad));
      int maritimeHits = 0;
      const int maritimeCap = hasNav ? 24 : 10;
      for (int hub : coastalHubs)
      {
        const Math::Vec pS = st.grid->Center(hub);
        for (int c : st.coastalCells)
        {
          if (exp[c] >= kSurveyed)
            continue;
          if (pS.dot(st.grid->Center(c)) >= minDot)
          {
            if (isHarsh(c) && !hasAir)
            {
              exp[c] = std::max(exp[c], kRumored);
            }
            else if (maritimeHits < maritimeCap)
            {
              exp[c] = kSurveyed;
              newlySeen.push_back(c);
              ++maritimeHits;
            }
            else
            {
              exp[c] = std::max(exp[c], kRumored);
            }
          }
        }
      }
    }

    // Share Rumored hints across friendly diplomatic partners without scanning the full world needlessly.
    if (st.stepIndex % 4 == 0 && static_cast<int>(st.diplomacy.size()) == F)
    {
      for (int other = 0; other < F; ++other)
      {
        if (other == f)
          continue;
        const auto rel = st.diplomacy[f][other];
        if (rel != DiplomacyRelation::Allied)
          continue;
        const auto& otherExp = st.agentExplored[other];
        for (const auto& s : st.settlements)
        {
          if (s.factionId == other && exp[s.cell] < kRumored && otherExp[s.cell] >= kSurveyed)
            exp[s.cell] = kRumored;
        }
      }
    }

    int det = 0, surv = 0, rum = 0;
    for (int i = 0; i < n; ++i)
    {
      const auto tier = exp[i];
      if (tier > st.maxExplorationTier[i])
        st.maxExplorationTier[i] = tier;
      if (tier >= kDetailed)
        ++det;
      else if (tier == kSurveyed)
        ++surv;
      else if (tier == kRumored)
        ++rum;
    }
    st.factions[f].detailedCount = det;
    st.factions[f].surveyedCount = surv;
    st.factions[f].rumoredCount = rum;
    st.factions[f].exploredCount = det + surv + rum;

    for (int c : newlySeen)
    {
      if (st.discoveries.size() >= 128)
        break;
      const auto& cs = st.surface->cells[c];
      std::string catStr;
      std::string desc;
      if (cs.waterDepthMeters == 0.0 && cs.dischargeM3S > 600.0)
      {
        catStr = "MajorRiverBasin";
        desc = fac.name + " surveys major alluvial river valley";
      }
      else if (cs.waterDepthMeters == 0.0 && st.mineralRichness[c] > 0.72)
      {
        catStr = "HighGradeOreProvince";
        desc = fac.name + " scouts rich metallogenic belt";
      }
      else if (cs.waterDepthMeters == 0.0 && cs.elevationMeters > 2400.0)
      {
        catStr = "AlpinePass";
        desc = fac.name + " charts high mountain corridor";
      }
      if (!catStr.empty())
      {
        const bool dup = std::any_of(st.discoveries.begin(), st.discoveries.end(), [&](const NaturalDiscovery& d) { return d.factionId == f && d.category == catStr; });
        if (!dup)
          st.discoveries.push_back({ st.elapsedYears, f, c, catStr, desc });
      }
    }
  }
}

void StepExpansionMigration(CivState& st, double dtYears)
{
  const CivilizationCatalog& cat = ActiveCivCatalog(st);
  const int n = st.grid->Size();
  double totalLandArea = 0.0;
  double settledArea = 0.0;
  for (int i = 0; i < n; ++i)
  {
    if (st.surface->cells[i].waterDepthMeters == 0.0)
    {
      const double a = st.grid->CellArea(i, st.radiusMeters);
      totalLandArea += a;
      if (st.ownerFaction[i] >= 0)
        settledArea += a;
    }
  }
  st.settledLandFraction = totalLandArea > 0.0 ? settledArea / totalLandArea : 0.0;

  const double kMaxGlobalSettled = cat.expansion.maxGlobalSettledFraction;
  for (auto& s : st.settlements)
  {
    const double h = st.habitability[s.cell];
    const auto& fac = st.factions[s.factionId];
    const ArchetypeRule* archRule = cat.FindArchetype(s.archetypeId);
    const double growthMult = (archRule ? archRule->growthBonus : 1.0) * fac.traits.agrarianFocus;
    const double cap = (4500.0 + 48000.0 * (static_cast<int>(fac.era) + 1)) * std::max(0.25, h);
    const double growthRate = (0.008 + 0.004 * static_cast<int>(fac.era)) * std::max(0.2, h) * growthMult;
    s.population = std::clamp(s.population * std::exp(growthRate * std::min(60.0, dtYears) * 0.1), 800.0, cap);
    s.tier = s.population > 120000 ? 5 : (s.population > 45000 ? 4 : (s.population > 14000 ? 3 : (s.population > 3500 ? 2 : 1)));
  }

  if (st.settledLandFraction >= kMaxGlobalSettled)
    return;

  const size_t currentSettlements = st.settlements.size();
  for (size_t idx = 0; idx < currentSettlements; ++idx)
  {
    const auto& src = st.settlements[idx];
    const auto& fac = st.factions[src.factionId];
    if (src.population < 1800.0 || st.settledLandFraction >= kMaxGlobalSettled)
      continue;

    const double expBonus = fac.traits.expansionism * FactionTechExpansionBonus(fac, cat);
    const double minDot = std::cos(std::min(3.1, fac.controlRadiusRad));
    const Math::Vec capVec = st.grid->Center(fac.capitalCell);

    int bestNb = -1;
    bool bestMaritime = false;
    double bestScore = cat.expansion.minExpansionHabitability;

    for (int nb : st.grid->Neighbors(src.cell))
    {
      if (st.ownerFaction[nb] >= 0)
        continue;
      if (!st.agentExplored.empty() && st.agentExplored[src.factionId][nb] < static_cast<std::uint8_t>(ExplorationTier::Surveyed))
        continue;
      if (capVec.dot(st.grid->Center(nb)) < minDot && fac.scale < PolityScale::Kingdom)
        continue;
      const double util = st.habitability[nb] * (1.0 + 0.15 * fac.traits.agrarianFocus);
      if (util > bestScore)
      {
        bestScore = util;
        bestNb = nb;
      }
    }

    // Coastal agents with maritime range can found overseas colonies within range.
    if (bestNb < 0 && src.coastal && fac.maritimeRangeRad > 0.0 && fac.traits.maritimeAffinity >= 0.8)
    {
      const double seaMinDot = std::cos(std::min(2.2, fac.maritimeRangeRad));
      const Math::Vec srcVec = st.grid->Center(src.cell);
      for (int c : st.coastalCells)
      {
        if (st.ownerFaction[c] >= 0)
          continue;
        if (!st.agentExplored.empty() && st.agentExplored[src.factionId][c] < static_cast<std::uint8_t>(ExplorationTier::Surveyed))
          continue;
        if (srcVec.dot(st.grid->Center(c)) < seaMinDot)
          continue;
        const double util = st.habitability[c] * fac.traits.maritimeAffinity;
        if (util > bestScore)
        {
          bestScore = util;
          bestNb = c;
          bestMaritime = true;
        }
      }
    }

    if (bestNb >= 0)
    {
      const double prob = Math::Hash01(Math::Hash3D(bestNb, st.stepIndex, src.factionId, st.seed));
      if (prob < std::min(0.95, cat.expansion.expansionProbScale * bestScore * expBonus))
      {
        st.ownerFaction[bestNb] = src.factionId;
        const bool coastal =
          std::any_of(st.grid->Neighbors(bestNb).begin(), st.grid->Neighbors(bestNb).end(), [&](int nb2) { return st.surface->cells[nb2].waterDepthMeters > 0.0; });
        const int newId = static_cast<int>(st.settlements.size());
        st.settlements.push_back({ newId, bestNb, src.factionId, 1, "Outpost #" + std::to_string(newId), fac.archetype, 1200.0, 100.0, coastal, fac.archetypeId });
        st.roads.push_back({ src.cell, bestNb, src.factionId, bestMaritime, 1.0 });
        const double a = st.grid->CellArea(bestNb, st.radiusMeters);
        if (totalLandArea > 0.0)
          st.settledLandFraction += a / totalLandArea;
        if (st.events.size() < 256)
          st.events.push_back({ st.elapsedYears,
                                src.factionId,
                                bestNb,
                                bestMaritime ? CivEventType::TradeRoute : CivEventType::Migration,
                                bestMaritime ? fac.name + " establishes maritime outpost" : "Frontier settlement founded along habitable corridor" });
      }
    }
  }
}

void StepTechCultureEconomy(CivState& st, double dtYears)
{
  const CivilizationCatalog& cat = ActiveCivCatalog(st);
  const double progress = static_cast<double>(st.stepIndex + 1) / static_cast<double>(std::max(1, st.totalSteps));

  std::vector<int> ownedCounts(st.factions.size(), 0);
  std::vector<bool> hasCoastal(st.factions.size(), false);
  for (int c : st.ownerFaction)
    if (c >= 0 && static_cast<size_t>(c) < ownedCounts.size())
      ++ownedCounts[static_cast<size_t>(c)];

  for (auto& fac : st.factions)
  {
    fac.totalPopulation = 0.0;
    fac.cultureScore += 0.03 * fac.traits.scientificCuriosity * dtYears;
  }

  for (auto& s : st.settlements)
  {
    const auto& fac = st.factions[s.factionId];
    if (s.coastal)
      hasCoastal[s.factionId] = true;
    const ArchetypeRule* archRule = cat.FindArchetype(s.archetypeId);
    const double tradeMult = (archRule ? archRule->tradeBonus : 1.0) * fac.traits.mercantilism;
    const double miningMult = archRule ? archRule->miningBonus : 1.0;
    const double techEco = FactionTechEconomyBonus(fac, cat);
    const double farmYield = 0.85 * st.habitability[s.cell] * fac.traits.agrarianFocus;
    const double oreYield = (0.45 + 0.35 * static_cast<int>(fac.era)) * st.mineralRichness[s.cell] * miningMult;
    const double coastalBonus = s.coastal ? 0.45 * tradeMult : 0.0;
    const double surplus = (farmYield + oreYield + coastalBonus) * techEco * (s.population * 0.001) * std::min(25.0, dtYears);
    s.wealth += surplus;
    st.factions[s.factionId].treasury += 0.25 * surplus;
    st.factions[s.factionId].totalPopulation += s.population;
  }

  for (size_t f = 0; f < st.factions.size(); ++f)
  {
    auto& fac = st.factions[f];
    // Evaluate multi-condition tech tree DAG first.
    double maxMaritime = 0.0;
    for (const auto& node : cat.techTree)
    {
      if (FactionHasTech(fac, node.id))
      {
        maxMaritime = std::max(maxMaritime, node.maritimeRangeRad);
        continue;
      }
      bool prereqOk = true;
      for (const auto& req : node.prerequisites)
      {
        if (!FactionHasTech(fac, req))
        {
          prereqOk = false;
          break;
        }
      }
      if (!prereqOk)
        continue;
      if (fac.totalPopulation * fac.traits.scientificCuriosity < node.minPopulation)
        continue;
      if (fac.cultureScore * fac.traits.scientificCuriosity < node.minCulture)
        continue;
      if (node.requiredTag == "coastal" && !hasCoastal[f])
        continue;

      fac.discoveredTechs.push_back(node.id);
      maxMaritime = std::max(maxMaritime, node.maritimeRangeRad);
      if (node.unlocksEra > fac.era)
      {
        fac.era = node.unlocksEra;
        fac.eraId = std::string(TechEraKey(fac.era));
        if (st.events.size() < 256)
        {
          const CivEventType et = (fac.era >= TechEra::Industrial) ? CivEventType::Industrialization : CivEventType::TechAdvance;
          st.events.push_back({ st.elapsedYears, fac.id, fac.capitalCell, et, fac.name + " discovers " + node.name + " (" + fac.eraId + ")" });
        }
      }
      if (st.discoveries.size() < 128)
        st.discoveries.push_back({ st.elapsedYears, fac.id, fac.capitalCell, "TechDiscovery", fac.name + " unlocked " + node.name });
    }
    fac.maritimeRangeRad = maxMaritime;

    // Preserve compatibility with custom techProgression state machines when techTree has not capped or overridden them.
    if (!cat.techProgression.states.empty())
    {
      if (fac.eraId.empty())
        fac.eraId = std::string(TechEraKey(fac.era));
      MapConditionContext ctx;
      ctx.metrics = st.customMetrics;
      ctx.metrics["progress"] = progress;
      ctx.metrics["culture"] = fac.cultureScore;
      ctx.metrics["population"] = fac.totalPopulation;
      ctx.metrics["treasury"] = fac.treasury;
      ctx.metrics["mineral_richness"] = st.mineralRichness[fac.capitalCell];
      ctx.tags.insert(fac.archetypeId);
      const ConditionContext view = ctx.View();

      for (size_t guard = 0; guard < cat.techProgression.states.size(); ++guard)
      {
        const auto res = StepStateMachine(cat.techProgression, fac.eraId, view, 0.0);
        if (!res.transitioned || res.nextState == fac.eraId)
          break;
        try
        {
          const TechEra targetEra = ParseTechEraKey(res.nextState);
          // Only advance beyond techTree unlocks when population & culture scale justify it.
          if (static_cast<int>(targetEra) >= 4 && fac.totalPopulation < 18000.0 && progress < 0.96)
            break;
          fac.era = targetEra;
        }
        catch (const std::invalid_argument&)
        {
        }
        fac.eraId = res.nextState;
        if (st.events.size() < 256)
        {
          const CivEventType fallback = (fac.era == TechEra::Industrial || fac.era == TechEra::EarlyModern1930s) ? CivEventType::Industrialization : CivEventType::TechAdvance;
          st.events.push_back({ st.elapsedYears, fac.id, fac.capitalCell, ParseCivEventTag(res.eventTag, fallback), fac.name + " advances to " + fac.eraId });
        }
      }
    }

    UpdateFactionScale(fac, ownedCounts[f]);
  }

  for (auto& road : st.roads)
    road.traffic += 0.05 * dtYears;
}

void StepDiplomacyWarfare(CivState& st, double dtYears)
{
  const CivilizationCatalog& cat = ActiveCivCatalog(st);
  const int F = static_cast<int>(st.factions.size());
  if (F < 2)
    return;

  std::vector<std::vector<bool>> borderContact(F, std::vector<bool>(F, false));
  std::vector<std::vector<int>> contactCell(F, std::vector<int>(F, -1));
  for (int i = 0; i < st.grid->Size(); ++i)
  {
    const int fA = st.ownerFaction[i];
    if (fA < 0)
      continue;
    for (int nb : st.grid->Neighbors(i))
    {
      const int fB = st.ownerFaction[nb];
      if (fB >= 0 && fB != fA)
      {
        borderContact[fA][fB] = borderContact[fB][fA] = true;
        if (contactCell[fA][fB] < 0)
          contactCell[fA][fB] = contactCell[fB][fA] = i;
      }
    }
  }
  // Explored settlements of another polity or maritime exploration also initiate diplomatic contact.
  if (!st.agentExplored.empty())
  {
    for (int a = 0; a < F; ++a)
    {
      for (const auto& s : st.settlements)
      {
        if (s.factionId != a && st.agentExplored[a][s.cell])
        {
          borderContact[a][s.factionId] = borderContact[s.factionId][a] = true;
          if (contactCell[a][s.factionId] < 0)
            contactCell[a][s.factionId] = contactCell[s.factionId][a] = s.cell;
        }
      }
    }
  }

  for (int a = 0; a < F; ++a)
  {
    for (int b = a + 1; b < F; ++b)
    {
      if (st.diplomacy[a][b] == DiplomacyRelation::War)
      {
        st.factions[a].treasury = std::max(0.0, st.factions[a].treasury - 15.0 * dtYears);
        st.factions[b].treasury = std::max(0.0, st.factions[b].treasury - 15.0 * dtYears);
      }

      if (st.diplomacy[a][b] == DiplomacyRelation::Unmet && !borderContact[a][b])
        continue;

      MapConditionContext pairCtx;
      pairCtx.metrics = st.customMetrics;
      pairCtx.metrics["treasury_a"] = st.factions[a].treasury;
      pairCtx.metrics["treasury_b"] = st.factions[b].treasury;
      pairCtx.metrics["min_treasury"] = std::min(st.factions[a].treasury, st.factions[b].treasury);
      pairCtx.metrics["militarism"] = 0.5 * (st.factions[a].traits.militarism + st.factions[b].traits.militarism);
      pairCtx.metrics["mercantilism"] = 0.5 * (st.factions[a].traits.mercantilism + st.factions[b].traits.mercantilism);
      pairCtx.metrics["progress"] = static_cast<double>(st.stepIndex + 1) / static_cast<double>(std::max(1, st.totalSteps));
      if (borderContact[a][b])
        pairCtx.tags.insert("border_contact");

      const double roll = Math::Hash01(Math::Hash3D(a, b, st.stepIndex, st.seed ^ 0x517cc1b727220a95ULL));
      const auto res = StepStateMachine(cat.diplomacyMachine, DiplomacyKey(st.diplomacy[a][b]), pairCtx.View(), roll);
      if (res.transitioned)
      {
        const DiplomacyRelation nextRel = ParseDiplomacyKey(res.nextState);
        st.diplomacy[a][b] = st.diplomacy[b][a] = nextRel;
        if (!res.eventTag.empty() && st.events.size() < 256)
        {
          const int evCell = contactCell[a][b] >= 0 ? contactCell[a][b] : st.factions[a].capitalCell;
          const CivEventType et = ParseCivEventTag(res.eventTag, CivEventType::TradeRoute);
          const std::string msg = et == CivEventType::TradeRoute    ? st.factions[a].name + " contacts " + st.factions[b].name
                                  : et == CivEventType::WarDeclared ? st.factions[a].name + " declares war on " + st.factions[b].name
                                                                    : st.factions[a].name + " and " + st.factions[b].name + " sign peace";
          st.events.push_back({ st.elapsedYears, a, evCell, et, msg });
        }
      }
    }
  }

  if (st.stepIndex % 9 == 4 && !st.settlements.empty())
  {
    const auto& target = st.settlements[static_cast<size_t>(st.stepIndex) % st.settlements.size()];
    if (st.surface->cells[target.cell].precipitationMetersYr < 0.35 && st.events.size() < 256)
      st.events.push_back({ st.elapsedYears, target.factionId, target.cell, CivEventType::ClimateFamine, "Multi-year drought strains regional harvest" });
  }
}

void StepArtifactPrecompute(CivState& st, double dtYears)
{
  const int n = st.grid->Size();
  for (const auto& s : st.settlements)
  {
    auto& af = st.artifactField[s.cell];
    const double aridPreservation = std::clamp(1.2 - 0.35 * st.surface->cells[s.cell].precipitationMetersYr, 0.2, 1.0);
    const double sedimentBurial = st.surface->cells[s.cell].lakeDepthMeters > 0.0 || st.surface->cells[s.cell].dischargeM3S > 100.0 ? 0.25 : 0.0;
    af.preservationScore = std::clamp(0.75 * aridPreservation + sedimentBurial, 0.1, 1.0);
    af.culturalDepthYears += dtYears;
    af.dominantEra = static_cast<int>(st.factions[s.factionId].era);
    af.density += (s.tier * 0.08 + s.wealth * 1.0e-5) * (dtYears / 100.0) * af.preservationScore;
  }
  for (int i = 0; i < n; ++i)
    st.artifactField[i].cell = i;
}

void StepWildnessAndHistory(CivState& st, double)
{
  const int n = st.grid->Size();
  if (static_cast<int>(st.wildnessIndex.size()) != n)
    st.wildnessIndex.assign(n, 1.0);
  if (static_cast<int>(st.civilizationIndex.size()) != n)
    st.civilizationIndex.assign(n, 0.0);

  std::vector<double> cellInfra(n, 0.0);
  for (const auto& s : st.settlements)
    cellInfra[s.cell] = std::max(cellInfra[s.cell], std::clamp(0.25 + 0.15 * s.tier, 0.0, 1.0));
  for (const auto& r : st.roads)
  {
    cellInfra[r.fromCell] = std::max(cellInfra[r.fromCell], 0.25);
    cellInfra[r.toCell] = std::max(cellInfra[r.toCell], 0.25);
  }

  for (int i = 0; i < n; ++i)
  {
    if (st.surface->cells[i].waterDepthMeters > 0.0)
    {
      st.civilizationIndex[i] = 0.0;
      st.wildnessIndex[i] = 1.0;
      continue;
    }
    double nbInfra = 0.0;
    int nbCount = 0;
    for (int nb : st.grid->Neighbors(i))
    {
      nbInfra += cellInfra[nb];
      ++nbCount;
    }
    const double localNb = nbCount > 0 ? nbInfra / static_cast<double>(nbCount) : 0.0;
    const double ownerBoost = st.ownerFaction[i] >= 0 ? 0.20 + 0.06 * static_cast<int>(st.factions[st.ownerFaction[i]].scale) : 0.0;
    const double harshPenalty = std::clamp(st.surface->cells[i].elevationMeters / 4500.0, 0.0, 0.4);
    const double civScore = std::clamp(0.65 * cellInfra[i] + 0.35 * localNb + ownerBoost - 0.3 * harshPenalty, 0.0, 1.0);
    st.civilizationIndex[i] = civScore;
    st.wildnessIndex[i] = 1.0 - civScore;
  }

  if (st.stepIndex == 0 || st.stepIndex == st.totalSteps - 1 || st.stepIndex % 3 == 0)
    RecordHistoryFrame(st);
}
} // namespace

CivilizationOperator ExpansionMigrationOperator()
{
  return [](CivState& st, double dtYears) { StepExpansionMigration(st, dtYears); };
}

CivilizationOperator TechCultureEconomyOperator()
{
  return [](CivState& st, double dtYears) { StepTechCultureEconomy(st, dtYears); };
}

CivilizationOperator DiplomacyWarfareOperator()
{
  return [](CivState& st, double dtYears) { StepDiplomacyWarfare(st, dtYears); };
}

CivilizationOperator ArtifactPrecomputeOperator()
{
  return [](CivState& st, double dtYears) { StepArtifactPrecompute(st, dtYears); };
}

MechanismGraph<CivState> DefaultCivilizationPipeline()
{
  MechanismGraph<CivState> graph;
  graph.Register({
    "agent_perception",
    {},
    { "settlements", "surface" },
    { "explored", "discoveries", "events" },
    true,
    {},
    [](CivState& st, double dtYears) { StepAgentPerception(st, dtYears); },
  });
  graph.Register({
    "expansion_migration",
    { "agent_perception" },
    { "habitability", "settlements", "explored" },
    { "settlements", "roads", "territory", "events" },
    true,
    {},
    [](CivState& st, double dtYears) { StepExpansionMigration(st, dtYears); },
  });
  graph.Register({
    "tech_culture_economy",
    { "expansion_migration" },
    { "settlements", "mineral_richness" },
    { "factions", "tech", "economy", "roads", "events", "discoveries" },
    true,
    {},
    [](CivState& st, double dtYears) { StepTechCultureEconomy(st, dtYears); },
  });
  graph.Register({
    "diplomacy_warfare",
    { "agent_perception", "tech_culture_economy" },
    { "territory", "factions", "explored" },
    { "diplomacy", "events" },
    true,
    {},
    [](CivState& st, double dtYears) { StepDiplomacyWarfare(st, dtYears); },
  });
  graph.Register({
    "artifact_precompute",
    { "tech_culture_economy" },
    { "settlements", "factions", "surface" },
    { "artifacts" },
    true,
    {},
    [](CivState& st, double dtYears) { StepArtifactPrecompute(st, dtYears); },
  });
  graph.Register({
    "wildness_history",
    { "expansion_migration", "tech_culture_economy", "diplomacy_warfare" },
    { "settlements", "roads", "factions" },
    { "wildness", "history" },
    true,
    {},
    [](CivState& st, double dtYears) { StepWildnessAndHistory(st, dtYears); },
  });
  graph.Register({
    "event_rules",
    { "wildness_history", "artifact_precompute" },
    { "factions", "settlements", "custom_metrics" },
    { "factions", "custom_events", "custom_metrics" },
    true,
    {},
    [](CivState& st, double)
    {
      if (!st.eventCatalog || st.settlements.empty() || st.factions.empty())
        return;
      double minP = 1e9;
      for (const auto& s : st.settlements)
        minP = std::min(minP, st.surface->cells[s.cell].precipitationMetersYr);
      double sumTreas = 0.0;
      for (const auto& f : st.factions)
        sumTreas += f.treasury;

      const double progress = static_cast<double>(st.stepIndex + 1) / static_cast<double>(std::max(1, st.totalSteps));
      MapConditionContext ctx;
      ctx.metrics = st.customMetrics;
      ctx.metrics["progress"] = progress;
      ctx.metrics["settled_fraction"] = st.settledLandFraction;
      ctx.metrics["min_precip_m_yr"] = minP;
      ctx.metrics["mean_treasury"] = sumTreas / static_cast<double>(st.factions.size());

      const size_t sIdx = static_cast<size_t>(Math::Hash2D(st.stepIndex, 131, st.seed)) % st.settlements.size();
      const auto& target = st.settlements[sIdx];
      const double roll = Math::Hash01(Math::Hash2D(st.stepIndex, 59, st.seed));
      for (auto& fe : EvaluateEventRules(*st.eventCatalog, "civilization", st.elapsedYears, st.stepIndex, target.cell, target.factionId, ctx.View(), st.ruleCooldowns, roll))
      {
        for (const auto& r : st.eventCatalog->rules)
        {
          if (r.id == fe.ruleId)
          {
            auto& fac = st.factions[static_cast<size_t>(target.factionId)];
            if (r.effect.treasuryDelta != 0.0)
              fac.treasury = std::max(0.0, fac.treasury + r.effect.treasuryDelta);
            if (r.effect.cultureDelta != 0.0)
              fac.cultureScore = std::max(0.0, fac.cultureScore + r.effect.cultureDelta);
            if (!r.effect.customMetricKey.empty())
              st.customMetrics[r.effect.customMetricKey] += r.effect.customMetricDelta;
            break;
          }
        }
        st.customEvents.push_back(std::move(fe));
      }
    },
  });
  graph.Validate();
  return graph;
}

CivState RunCivilizationEra(const Math::SurfaceGrid& grid,
                            const ChunkIndex& chunks,
                            const PlanetarySurface& surface,
                            const BiosphereResult& biosphere,
                            int steps,
                            std::uint64_t seed,
                            const MechanismGraph<CivState>& pipeline,
                            const CivilizationCatalog* catalog,
                            const EventCatalog* eventCatalog)
{
  const int n = grid.Size();
  if (static_cast<int>(surface.cells.size()) != n || static_cast<int>(biosphere.cells.size()) != n)
    throw std::invalid_argument("Grid size mismatch in RunCivilizationEra");
  if (steps < 1)
    throw std::invalid_argument("Invalid civilization steps");
  pipeline.Validate();
  if (catalog)
    catalog->Validate();
  if (eventCatalog)
    eventCatalog->Validate();

  const CivilizationCatalog defaultCat = DefaultCivilizationCatalog();
  const CivilizationCatalog& activeCat = catalog ? *catalog : defaultCat;

  CivState st{};
  st.radiusMeters = chunks.RadiusMeters();
  st.seed = seed;
  st.totalSteps = steps;
  st.grid = &grid;
  st.surface = &surface;
  st.biosphere = &biosphere;
  st.catalog = &activeCat;
  st.eventCatalog = eventCatalog;
  st.landFraction = surface.landFraction;
  st.habitability.resize(n, 0.0);
  st.mineralRichness.resize(n, 0.0);
  st.ownerFaction.assign(n, -1);
  st.wildnessIndex.assign(n, 1.0);
  st.civilizationIndex.assign(n, 0.0);
  st.artifactField.resize(n);

  std::vector<int> ranked;
  ranked.reserve(n);
  for (int i = 0; i < n; ++i)
  {
    st.artifactField[i].cell = i;
    st.habitability[i] = ComputeHabitability(surface.cells[i], biosphere.cells[i], activeCat.habitability);
    const auto chunk = chunks.Generate(i);
    double diffShare = 0.0, totalKg = 0.0;
    for (const auto& col : chunk.columns)
      for (const auto& layer : col.crust)
      {
        const double m = layer.kg.sum();
        totalKg += m;
        if (layer.elements.size() > 0)
          diffShare += m;
      }
    st.mineralRichness[i] = std::clamp(0.25 + (totalKg > 0.0 ? 0.75 * diffShare / totalKg : 0.0) + 0.1 * (1.0 - surface.cells[i].oceanFraction), 0.1, 1.0);
    if (st.habitability[i] > activeCat.habitability.minFoundingHabitability)
      ranked.push_back(i);
  }

  std::sort(ranked.begin(), ranked.end(), [&](int a, int b) { return st.habitability[a] > st.habitability[b]; });
  const int targetFactions = activeCat.expansion.targetFactions;
  std::unordered_set<std::string> usedArchetypes;
  for (int pass = 0; pass < 2 && static_cast<int>(st.factions.size()) < targetFactions; ++pass)
  {
    for (int c : ranked)
    {
      if (static_cast<int>(st.factions.size()) >= targetFactions)
        break;
      bool wellSeparated = true;
      for (const auto& fac : st.factions)
      {
        if (grid.Center(c).dot(grid.Center(fac.capitalCell)) > activeCat.expansion.minCapitalDot)
        {
          wellSeparated = false;
          break;
        }
      }
      if (!wellSeparated)
        continue;
      const bool coastal = std::any_of(grid.Neighbors(c).begin(), grid.Neighbors(c).end(), [&](int nb) { return surface.cells[nb].waterDepthMeters > 0.0; });
      const MapConditionContext siteCtx = BuildSiteConditionContext(surface.cells[c], biosphere.cells[c], st.habitability[c], st.mineralRichness[c], coastal);
      const ArchetypeRule* matched = activeCat.MatchArchetype(siteCtx.View());
      const std::string archId = matched ? matched->id : "river_agrarian";
      // Pass 0 seeks distinct archetypes across continents; pass 1 fills any remaining capitals.
      if (pass == 0 && usedArchetypes.count(archId) > 0)
        continue;
      usedArchetypes.insert(archId);

      const int fId = static_cast<int>(st.factions.size());
      const CivArchetype arch = matched ? matched->legacyArchetype : CivArchetype::RiverAgrarian;
      const CivTraits traits = matched ? matched->traits : CivTraits{};
      const std::string fName = (matched ? matched->namePrefix : std::string("Polity")) + " " + std::to_string(fId + 1);
      const std::string initEraId = activeCat.techProgression.initialState.empty() ? std::string("Neolithic") : activeCat.techProgression.initialState;
      const TechEra initEra = activeCat.techProgression.initialState.empty() ? TechEra::Neolithic : ParseTechEraKey(initEraId);

      st.factions.push_back({ fId, fName, arch, initEra, c, 250.0, 2000.0, 1.0, archId, initEraId, PolityScale::Tribe, "Tribe", traits, 0.26, 0.0, 1, 1, 0, 0, {} });
      st.ownerFaction[c] = fId;
      st.settlements.push_back({ fId, c, fId, 2, fName + " Capital", arch, 2000.0, 250.0, coastal, archId });
      st.events.push_back({ 0.0, fId, c, CivEventType::Founding, st.factions.back().name + " established" });
    }
  }
  if (st.factions.empty() && !ranked.empty())
  {
    const int c = ranked.front();
    st.factions.push_back({ 0,
                            "Highland Refuge 1",
                            CivArchetype::HighlandTerraced,
                            TechEra::Neolithic,
                            c,
                            250.0,
                            1500.0,
                            1.0,
                            "highland_terraced",
                            "Neolithic",
                            PolityScale::Tribe,
                            "Tribe",
                            {},
                            0.26,
                            0.0,
                            1,
                            1,
                            0,
                            0,
                            {} });
    st.ownerFaction[c] = 0;
    st.settlements.push_back({ 0, c, 0, 2, "Refuge Capital", CivArchetype::HighlandTerraced, 1500.0, 250.0, false, "highland_terraced" });
  }

  const int F = static_cast<int>(st.factions.size());
  st.diplomacy.assign(F, std::vector<DiplomacyRelation>(F, DiplomacyRelation::Unmet));
  st.agentExplored.assign(F, std::vector<std::uint8_t>(n, 0));
  st.maxExplorationTier.assign(n, 0);
  st.coastalCells.clear();
  for (int i = 0; i < n; ++i)
  {
    if (surface.cells[i].waterDepthMeters > 0.0)
      continue;
    const bool isCoast = std::any_of(grid.Neighbors(i).begin(), grid.Neighbors(i).end(), [&](int nb) { return surface.cells[nb].waterDepthMeters > 0.0; });
    if (isCoast)
      st.coastalCells.push_back(i);
  }
  for (int f = 0; f < F; ++f)
  {
    st.agentExplored[f][st.factions[f].capitalCell] = static_cast<std::uint8_t>(ExplorationTier::Detailed);
    st.maxExplorationTier[st.factions[f].capitalCell] = static_cast<std::uint8_t>(ExplorationTier::Detailed);
  }

  for (int k = 0; k < steps; ++k)
  {
    st.stepIndex = k;
    const double progress = steps > 1 ? static_cast<double>(k) / static_cast<double>(steps - 1) : 1.0;
    const double dtYr = DynamicStepYears(progress, activeCat.expansion.stepStartYears, activeCat.expansion.stepEndYears);
    st.elapsedYears += dtYr;
    pipeline.Execute(st, dtYr);
  }
  return st;
}

CivState RunCivilizationEra(const Math::SurfaceGrid& grid,
                            const ChunkIndex& chunks,
                            const PlanetarySurface& surface,
                            const BiosphereResult& biosphere,
                            int steps,
                            std::uint64_t seed,
                            std::span<const CivilizationOperator> extraOps)
{
  const CivilizationCatalog defaultCat = DefaultCivilizationCatalog();
  MechanismGraph<CivState> graph = DefaultCivilizationPipeline();
  for (size_t idx = 0; idx < extraOps.size(); ++idx)
  {
    const std::string nodeId = "custom_civ_op_" + std::to_string(idx);
    const CivilizationOperator op = extraOps[idx];
    graph.Register({ nodeId, { "event_rules" }, {}, {}, true, {}, op });
  }
  return RunCivilizationEra(grid, chunks, surface, biosphere, steps, seed, graph, &defaultCat);
}
} // namespace Derivia::Geo
