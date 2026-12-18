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
      { { { "temp_c", CompareOp::Less, 10.0 }, { "ocean_fraction", CompareOp::Less, 0.5 } }, {}, {}, true },
      0.95,
      1.05,
      1.35 },
    { "highland_terraced", "Cordillera Principality", CivArchetype::HighlandTerraced, 40, { { { "elevation_m", CompareOp::Greater, 1200.0 } }, {}, {}, true }, 0.9, 0.9, 1.2 },
    { "maritime_trade",
      "Thalassocratic League",
      CivArchetype::MaritimeTrade,
      30,
      { { { "temp_c", CompareOp::Greater, 8.0 } }, { { "coastal", true } }, {}, true },
      1.0,
      1.35,
      0.95 },
    { "steppe_pastoral",
      "Steppe Confederation",
      CivArchetype::SteppePastoral,
      20,
      { {}, { { "biome:temperate_steppe", true }, { "biome:tropical_savanna", true } }, {}, false },
      1.05,
      1.1,
      0.9 },
    { "river_agrarian", "Riverine Commonwealth", CivArchetype::RiverAgrarian, 0, {}, 1.2, 1.0, 1.0 },
  };

  cat.techProgression.id = "tech_progression";
  cat.techProgression.initialState = "Neolithic";
  cat.techProgression.states = { "Neolithic", "Bronze", "Iron", "Medieval", "Industrial", "EarlyModern1930s" };
  cat.techProgression.transitions = {
    { "to_bronze", "Neolithic", "Bronze", 10, 1.0, { { { "progress", CompareOp::GreaterEqual, 0.22 } }, {}, {}, true }, "TechAdvance" },
    { "to_iron", "Bronze", "Iron", 20, 1.0, { { { "progress", CompareOp::GreaterEqual, 0.42 } }, {}, {}, true }, "TechAdvance" },
    { "to_medieval", "Iron", "Medieval", 30, 1.0, { { { "progress", CompareOp::GreaterEqual, 0.62 } }, {}, {}, true }, "TechAdvance" },
    { "to_industrial", "Medieval", "Industrial", 40, 1.0, { { { "progress", CompareOp::GreaterEqual, 0.80 } }, {}, {}, true }, "Industrialization" },
    { "to_1930s", "Industrial", "EarlyModern1930s", 50, 1.0, { { { "progress", CompareOp::GreaterEqual, 0.92 } }, {}, {}, true }, "Industrialization" },
  };

  cat.diplomacyMachine.id = "polity_diplomacy";
  cat.diplomacyMachine.initialState = "Unmet";
  cat.diplomacyMachine.states = { "Unmet", "Neutral", "Allied", "Rival", "War" };
  cat.diplomacyMachine.transitions = {
    { "first_contact", "Unmet", "Neutral", 100, 1.0, { {}, { { "border_contact", true } }, {}, true }, "TradeRoute" },
    { "form_rivalry", "Neutral", "Rival", 20, 0.14, {}, "" },
    { "form_alliance", "Neutral", "Allied", 15, 0.12, {}, "" },
    { "declare_war", "Rival", "War", 30, 0.22, {}, "WarDeclared" },
    { "sign_peace", "War", "Neutral", 30, 0.40, {}, "PeaceTreaty" },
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
    const double growthMult = archRule ? archRule->growthBonus : 1.0;
    const double cap = (3000.0 + 40000.0 * (static_cast<int>(fac.era) + 1)) * std::max(0.2, h);
    const double growthRate = (0.004 + 0.003 * static_cast<int>(fac.era)) * std::max(0.15, h) * growthMult;
    s.population = std::clamp(s.population * std::exp(growthRate * std::min(50.0, dtYears) * 0.1), 500.0, cap);
    s.tier = s.population > 120000 ? 5 : (s.population > 45000 ? 4 : (s.population > 14000 ? 3 : (s.population > 3500 ? 2 : 1)));
  }

  if (st.settledLandFraction >= kMaxGlobalSettled)
    return;

  const size_t currentSettlements = st.settlements.size();
  for (size_t idx = 0; idx < currentSettlements; ++idx)
  {
    const auto& src = st.settlements[idx];
    if (src.population < 2500.0 || st.settledLandFraction >= kMaxGlobalSettled)
      continue;

    int bestNb = -1;
    double bestScore = cat.expansion.minExpansionHabitability;
    for (int nb : st.grid->Neighbors(src.cell))
    {
      if (st.ownerFaction[nb] >= 0)
        continue;
      if (st.habitability[nb] > bestScore)
      {
        bestScore = st.habitability[nb];
        bestNb = nb;
      }
    }
    if (bestNb >= 0)
    {
      const double prob = Math::Hash01(Math::Hash3D(bestNb, st.stepIndex, src.factionId, st.seed));
      if (prob < cat.expansion.expansionProbScale * bestScore)
      {
        st.ownerFaction[bestNb] = src.factionId;
        const bool coastal =
          std::any_of(st.grid->Neighbors(bestNb).begin(), st.grid->Neighbors(bestNb).end(), [&](int nb2) { return st.surface->cells[nb2].waterDepthMeters > 0.0; });
        const int newId = static_cast<int>(st.settlements.size());
        const auto& fac = st.factions[src.factionId];
        st.settlements.push_back({ newId, bestNb, src.factionId, 1, "Outpost #" + std::to_string(newId), fac.archetype, 1200.0, 100.0, coastal, fac.archetypeId });
        st.roads.push_back({ src.cell, bestNb, src.factionId, false, 1.0 });
        const double a = st.grid->CellArea(bestNb, st.radiusMeters);
        if (totalLandArea > 0.0)
          st.settledLandFraction += a / totalLandArea;
        if (st.events.size() < 256)
          st.events.push_back({ st.elapsedYears, src.factionId, bestNb, CivEventType::Migration, "Frontier settlement founded along habitable corridor" });
      }
    }
  }
}

void StepTechCultureEconomy(CivState& st, double dtYears)
{
  const CivilizationCatalog& cat = ActiveCivCatalog(st);
  const double progress = static_cast<double>(st.stepIndex + 1) / static_cast<double>(std::max(1, st.totalSteps));

  for (auto& fac : st.factions)
  {
    fac.totalPopulation = 0.0;
    fac.cultureScore += 0.02 * dtYears;
  }

  // Accumulate population and wealth first so tech progression conditions can inspect current faction scale.
  for (auto& s : st.settlements)
  {
    const ArchetypeRule* archRule = cat.FindArchetype(s.archetypeId);
    const double tradeMult = archRule ? archRule->tradeBonus : 1.0;
    const double miningMult = archRule ? archRule->miningBonus : 1.0;
    const double farmYield = 0.8 * st.habitability[s.cell];
    const double oreYield = (0.4 + 0.35 * static_cast<int>(st.factions[s.factionId].era)) * st.mineralRichness[s.cell] * miningMult;
    const double coastalBonus = s.coastal ? 0.35 * tradeMult : 0.0;
    const double surplus = (farmYield + oreYield + coastalBonus) * (s.population * 0.001) * std::min(25.0, dtYears);
    s.wealth += surplus;
    st.factions[s.factionId].treasury += 0.2 * surplus;
    st.factions[s.factionId].totalPopulation += s.population;
  }

  if (!cat.techProgression.states.empty())
  {
    for (auto& fac : st.factions)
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
        fac.eraId = res.nextState;
        try
        {
          fac.era = ParseTechEraKey(fac.eraId);
        }
        catch (const std::invalid_argument&)
        {
        }
        if (st.events.size() < 256)
        {
          const CivEventType fallback = (fac.era == TechEra::Industrial || fac.era == TechEra::EarlyModern1930s) ? CivEventType::Industrialization : CivEventType::TechAdvance;
          st.events.push_back({ st.elapsedYears, fac.id, fac.capitalCell, ParseCivEventTag(res.eventTag, fallback), fac.name + " advances to " + fac.eraId });
        }
      }
    }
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
          const std::string msg = et == CivEventType::TradeRoute    ? "Inter-polity border contact established"
                                  : et == CivEventType::WarDeclared ? st.factions[a].name + " enters armed conflict"
                                                                    : st.factions[a].name + " signs peace settlement";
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
    "expansion_migration",
    {},
    { "habitability", "settlements" },
    { "settlements", "roads", "territory", "events" },
    true,
    {},
    [](CivState& st, double dtYears) { StepExpansionMigration(st, dtYears); },
  });
  graph.Register({
    "tech_culture_economy",
    { "expansion_migration" },
    { "settlements", "mineral_richness" },
    { "factions", "tech", "economy", "roads", "events" },
    true,
    {},
    [](CivState& st, double dtYears) { StepTechCultureEconomy(st, dtYears); },
  });
  graph.Register({
    "diplomacy_warfare",
    { "expansion_migration", "tech_culture_economy" },
    { "territory", "factions" },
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
    "event_rules",
    { "diplomacy_warfare", "artifact_precompute" },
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
    const int fId = static_cast<int>(st.factions.size());
    const bool coastal = std::any_of(grid.Neighbors(c).begin(), grid.Neighbors(c).end(), [&](int nb) { return surface.cells[nb].waterDepthMeters > 0.0; });
    const MapConditionContext siteCtx = BuildSiteConditionContext(surface.cells[c], biosphere.cells[c], st.habitability[c], st.mineralRichness[c], coastal);
    const ArchetypeRule* matched = activeCat.MatchArchetype(siteCtx.View());
    const CivArchetype arch = matched ? matched->legacyArchetype : CivArchetype::RiverAgrarian;
    const std::string archId = matched ? matched->id : "river_agrarian";
    const std::string fName = (matched ? matched->namePrefix : std::string("Polity")) + " " + std::to_string(fId + 1);
    const std::string initEraId = activeCat.techProgression.initialState.empty() ? std::string("Neolithic") : activeCat.techProgression.initialState;
    const TechEra initEra = activeCat.techProgression.initialState.empty() ? TechEra::Neolithic : ParseTechEraKey(initEraId);

    st.factions.push_back({ fId, fName, arch, initEra, c, 250.0, 2000.0, 1.0, archId, initEraId });
    st.ownerFaction[c] = fId;
    st.settlements.push_back({ fId, c, fId, 2, fName + " Capital", arch, 2000.0, 250.0, coastal, archId });
    st.events.push_back({ 0.0, fId, c, CivEventType::Founding, st.factions.back().name + " established" });
  }
  if (st.factions.empty() && !ranked.empty())
  {
    const int c = ranked.front();
    st.factions.push_back({ 0, "Highland Refuge 1", CivArchetype::HighlandTerraced, TechEra::Neolithic, c, 250.0, 1500.0, 1.0, "highland_terraced", "Neolithic" });
    st.ownerFaction[c] = 0;
    st.settlements.push_back({ 0, c, 0, 2, "Refuge Capital", CivArchetype::HighlandTerraced, 1500.0, 250.0, false, "highland_terraced" });
  }

  const int F = static_cast<int>(st.factions.size());
  st.diplomacy.assign(F, std::vector<DiplomacyRelation>(F, DiplomacyRelation::Unmet));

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
