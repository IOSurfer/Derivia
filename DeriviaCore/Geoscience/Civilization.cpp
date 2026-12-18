#include "Civilization.hpp"
#include "DeriviaCore/Math/Noise.hpp"
#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

namespace Derivia::Geo
{
namespace
{
std::string ArchetypeFactionName(CivArchetype arch, int id)
{
  switch (arch)
  {
    case CivArchetype::RiverAgrarian: return "Riverine Commonwealth " + std::to_string(id + 1);
    case CivArchetype::MaritimeTrade: return "Thalassocratic League " + std::to_string(id + 1);
    case CivArchetype::SteppePastoral: return "Steppe Confederation " + std::to_string(id + 1);
    case CivArchetype::HighlandTerraced: return "Cordillera Principality " + std::to_string(id + 1);
    case CivArchetype::BorealIndustrial: return "Northern Ironworks " + std::to_string(id + 1);
  }
  return "Polity " + std::to_string(id + 1);
}

CivArchetype ChooseArchetype(const CellSurface& surf, const BiosphereCellState& bio, bool coastal)
{
  if (bio.biome == BiomeClass::BorealTaiga || (surf.temperatureC < 10.0 && surf.oceanFraction < 0.5))
    return CivArchetype::BorealIndustrial;
  if (surf.elevationMeters > 1200.0)
    return CivArchetype::HighlandTerraced;
  if (coastal && surf.temperatureC > 8.0)
    return CivArchetype::MaritimeTrade;
  if (bio.biome == BiomeClass::TemperateSteppe || bio.biome == BiomeClass::TropicalSavanna)
    return CivArchetype::SteppePastoral;
  return CivArchetype::RiverAgrarian;
}
} // namespace

double DynamicStepYears(double normalizedProgress)
{
  const double p = std::clamp(normalizedProgress, 0.0, 1.0);
  // Smooth exponential decay from 200 yr (Neolithic) down to 2 yr (1930s pre-computer).
  return 200.0 * std::pow(0.01, p);
}

double ComputeHabitability(const CellSurface& cellSurf, const BiosphereCellState& bio)
{
  if (cellSurf.waterDepthMeters > 0.0 || cellSurf.iceThicknessMeters > 5.0 || cellSurf.elevationMeters > 3600.0)
    return 0.0;
  if (bio.biome == BiomeClass::IceSheet || bio.biome == BiomeClass::DeepOcean || bio.biome == BiomeClass::CoastalShelf)
    return 0.0;

  const double tOpt = std::exp(-0.5 * std::pow((cellSurf.temperatureC - 15.0) / 11.0, 2));
  const double pOpt = std::clamp(cellSurf.precipitationMetersYr / 0.85, 0.08, 1.3);
  const double pScore = pOpt > 1.0 ? std::max(0.55, 1.35 - 0.25 * pOpt) : pOpt;
  const double elevPenalty = std::clamp(1.0 - std::max(0.0, cellSurf.elevationMeters - 400.0) / 3400.0, 0.05, 1.0);
  const double riverBonus = std::min(0.35, 0.06 * std::log10(1.0 + cellSurf.dischargeM3S));
  return std::clamp(0.75 * tOpt * pScore * elevPenalty + riverBonus, 0.0, 1.0);
}

CivilizationOperator ExpansionMigrationOperator()
{
  return [](CivState& st, double dtYears)
  {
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

    // Geographic cap prevents unrealistic total global saturation.
    constexpr double kMaxGlobalSettled = 0.72;
    for (auto& s : st.settlements)
    {
      const double h = st.habitability[s.cell];
      const auto& fac = st.factions[s.factionId];
      const double cap = (3000.0 + 40000.0 * (static_cast<int>(fac.era) + 1)) * std::max(0.2, h);
      const double growthRate = (0.004 + 0.003 * static_cast<int>(fac.era)) * std::max(0.15, h);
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
      double bestScore = 0.30;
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
        if (prob < 0.42 * bestScore)
        {
          st.ownerFaction[bestNb] = src.factionId;
          const bool coastal =
            std::any_of(st.grid->Neighbors(bestNb).begin(), st.grid->Neighbors(bestNb).end(), [&](int nb2) { return st.surface->cells[nb2].waterDepthMeters > 0.0; });
          const int newId = static_cast<int>(st.settlements.size());
          st.settlements.push_back({ newId, bestNb, src.factionId, 1, "Outpost #" + std::to_string(newId), st.factions[src.factionId].archetype, 1200.0, 100.0, coastal });
          st.roads.push_back({ src.cell, bestNb, src.factionId, false, 1.0 });
          const double a = st.grid->CellArea(bestNb, st.radiusMeters);
          if (totalLandArea > 0.0)
            st.settledLandFraction += a / totalLandArea;
          if (st.events.size() < 256)
            st.events.push_back({ st.elapsedYears, src.factionId, bestNb, CivEventType::Migration, "Frontier settlement founded along habitable corridor" });
        }
      }
    }
  };
}

CivilizationOperator TechCultureEconomyOperator()
{
  return [](CivState& st, double dtYears)
  {
    const double progress = static_cast<double>(st.stepIndex + 1) / static_cast<double>(std::max(1, st.totalSteps));
    const TechEra maxEraForTime =
      progress < 0.22
        ? TechEra::Neolithic
        : (progress < 0.42 ? TechEra::Bronze
                           : (progress < 0.62 ? TechEra::Iron : (progress < 0.80 ? TechEra::Medieval : (progress < 0.92 ? TechEra::Industrial : TechEra::EarlyModern1930s))));

    for (auto& fac : st.factions)
    {
      fac.totalPopulation = 0.0;
      fac.cultureScore += 0.02 * dtYears;
      if (fac.era < maxEraForTime)
      {
        fac.era = maxEraForTime;
        if (st.events.size() < 256)
        {
          const CivEventType et = fac.era == TechEra::Industrial || fac.era == TechEra::EarlyModern1930s ? CivEventType::Industrialization : CivEventType::TechAdvance;
          st.events.push_back({ st.elapsedYears, fac.id, fac.capitalCell, et, fac.name + " advances technological era" });
        }
      }
    }

    for (auto& s : st.settlements)
    {
      const double farmYield = 0.8 * st.habitability[s.cell];
      const double oreYield = (0.4 + 0.35 * static_cast<int>(st.factions[s.factionId].era)) * st.mineralRichness[s.cell];
      const double coastalBonus = s.coastal ? 0.35 : 0.0;
      const double surplus = (farmYield + oreYield + coastalBonus) * (s.population * 0.001) * std::min(25.0, dtYears);
      s.wealth += surplus;
      st.factions[s.factionId].treasury += 0.2 * surplus;
      st.factions[s.factionId].totalPopulation += s.population;
    }

    for (auto& road : st.roads)
      road.traffic += 0.05 * dtYears;
  };
}

CivilizationOperator DiplomacyWarfareOperator()
{
  return [](CivState& st, double dtYears)
  {
    const int F = static_cast<int>(st.factions.size());
    if (F < 2)
      return;

    for (int i = 0; i < st.grid->Size(); ++i)
    {
      const int fA = st.ownerFaction[i];
      if (fA < 0)
        continue;
      for (int nb : st.grid->Neighbors(i))
      {
        const int fB = st.ownerFaction[nb];
        if (fB >= 0 && fB != fA && st.diplomacy[fA][fB] == DiplomacyRelation::Unmet)
        {
          st.diplomacy[fA][fB] = st.diplomacy[fB][fA] = DiplomacyRelation::Neutral;
          if (st.events.size() < 256)
            st.events.push_back({ st.elapsedYears, fA, i, CivEventType::TradeRoute, "Inter-polity border contact established" });
        }
      }
    }

    for (int a = 0; a < F; ++a)
    {
      for (int b = a + 1; b < F; ++b)
      {
        if (st.diplomacy[a][b] == DiplomacyRelation::Unmet)
          continue;
        const double roll = Math::Hash01(Math::Hash3D(a, b, st.stepIndex, st.seed ^ 0x517cc1b727220a95ULL));
        if (st.diplomacy[a][b] == DiplomacyRelation::Neutral)
        {
          if (roll < 0.14)
          {
            st.diplomacy[a][b] = st.diplomacy[b][a] = DiplomacyRelation::Rival;
          }
          else if (roll > 0.88)
          {
            st.diplomacy[a][b] = st.diplomacy[b][a] = DiplomacyRelation::Allied;
          }
        }
        else if (st.diplomacy[a][b] == DiplomacyRelation::Rival && roll < 0.22)
        {
          st.diplomacy[a][b] = st.diplomacy[b][a] = DiplomacyRelation::War;
          if (st.events.size() < 256)
            st.events.push_back({ st.elapsedYears, a, st.factions[a].capitalCell, CivEventType::WarDeclared, st.factions[a].name + " enters armed conflict" });
        }
        else if (st.diplomacy[a][b] == DiplomacyRelation::War)
        {
          st.factions[a].treasury = std::max(0.0, st.factions[a].treasury - 15.0 * dtYears);
          st.factions[b].treasury = std::max(0.0, st.factions[b].treasury - 15.0 * dtYears);
          if (roll > 0.60)
          {
            st.diplomacy[a][b] = st.diplomacy[b][a] = DiplomacyRelation::Neutral;
            if (st.events.size() < 256)
              st.events.push_back({ st.elapsedYears, a, st.factions[a].capitalCell, CivEventType::PeaceTreaty, st.factions[a].name + " signs peace settlement" });
          }
        }
      }
    }

    // Couple regional climate shocks (subtropical drought / volcanic cool spike) into famine alerts.
    if (st.stepIndex % 9 == 4 && !st.settlements.empty())
    {
      const auto& target = st.settlements[static_cast<size_t>(st.stepIndex) % st.settlements.size()];
      if (st.surface->cells[target.cell].precipitationMetersYr < 0.35 && st.events.size() < 256)
        st.events.push_back({ st.elapsedYears, target.factionId, target.cell, CivEventType::ClimateFamine, "Multi-year drought strains regional harvest" });
    }
  };
}

CivilizationOperator ArtifactPrecomputeOperator()
{
  return [](CivState& st, double dtYears)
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
  };
}

CivState RunCivilizationEra(const Math::SurfaceGrid& grid,
                            const ChunkIndex& chunks,
                            const PlanetarySurface& surface,
                            const BiosphereResult& biosphere,
                            int steps,
                            std::uint64_t seed,
                            std::span<const CivilizationOperator> extraOps)
{
  const int n = grid.Size();
  if (static_cast<int>(surface.cells.size()) != n || static_cast<int>(biosphere.cells.size()) != n)
    throw std::invalid_argument("Grid size mismatch in RunCivilizationEra");
  if (steps < 1)
    throw std::invalid_argument("Invalid civilization steps");

  CivState st{};
  st.radiusMeters = chunks.RadiusMeters();
  st.seed = seed;
  st.totalSteps = steps;
  st.grid = &grid;
  st.surface = &surface;
  st.biosphere = &biosphere;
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
    st.habitability[i] = ComputeHabitability(surface.cells[i], biosphere.cells[i]);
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
    if (st.habitability[i] > 0.25)
      ranked.push_back(i);
  }

  std::sort(ranked.begin(), ranked.end(), [&](int a, int b) { return st.habitability[a] > st.habitability[b]; });
  constexpr int kTargetFactions = 5;
  for (int c : ranked)
  {
    if (static_cast<int>(st.factions.size()) >= kTargetFactions)
      break;
    bool wellSeparated = true;
    for (const auto& fac : st.factions)
    {
      if (grid.Center(c).dot(grid.Center(fac.capitalCell)) > 0.65)
      {
        wellSeparated = false;
        break;
      }
    }
    if (!wellSeparated)
      continue;
    const int fId = static_cast<int>(st.factions.size());
    const bool coastal = std::any_of(grid.Neighbors(c).begin(), grid.Neighbors(c).end(), [&](int nb) { return surface.cells[nb].waterDepthMeters > 0.0; });
    const CivArchetype arch = ChooseArchetype(surface.cells[c], biosphere.cells[c], coastal);
    st.factions.push_back({ fId, ArchetypeFactionName(arch, fId), arch, TechEra::Neolithic, c, 250.0, 2000.0, 1.0 });
    st.ownerFaction[c] = fId;
    st.settlements.push_back({ fId, c, fId, 2, ArchetypeFactionName(arch, fId) + " Capital", arch, 2000.0, 250.0, coastal });
    st.events.push_back({ 0.0, fId, c, CivEventType::Founding, st.factions.back().name + " established" });
  }
  if (st.factions.empty() && !ranked.empty())
  {
    const int c = ranked.front();
    st.factions.push_back({ 0, "Highland Refuge 1", CivArchetype::HighlandTerraced, TechEra::Neolithic, c, 250.0, 1500.0, 1.0 });
    st.ownerFaction[c] = 0;
    st.settlements.push_back({ 0, c, 0, 2, "Refuge Capital", CivArchetype::HighlandTerraced, 1500.0, 250.0, false });
  }

  const int F = static_cast<int>(st.factions.size());
  st.diplomacy.assign(F, std::vector<DiplomacyRelation>(F, DiplomacyRelation::Unmet));

  std::vector<CivilizationOperator> ops{ ExpansionMigrationOperator(), TechCultureEconomyOperator(), DiplomacyWarfareOperator(), ArtifactPrecomputeOperator() };
  ops.insert(ops.end(), extraOps.begin(), extraOps.end());

  for (int k = 0; k < steps; ++k)
  {
    st.stepIndex = k;
    const double progress = steps > 1 ? static_cast<double>(k) / static_cast<double>(steps - 1) : 1.0;
    const double dtYr = DynamicStepYears(progress);
    st.elapsedYears += dtYr;
    for (const auto& op : ops)
      op(st, dtYr);
  }
  return st;
}
} // namespace Derivia::Geo
