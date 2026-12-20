#include "DeriviaCore/WorldGen/PlanetPostProcess.hpp"
#include "DeriviaCore/WorldGen/WorldProjection.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <queue>
#include <utility>

namespace Derivia::WorldGen
{
HydrologyNetwork BuildHydrologyNetwork(const Math::SurfaceGrid& grid, const Geo::PlanetarySurface& surface)
{
  HydrologyNetwork hydro{};
  const auto& sc = surface.cells;
  const int nCells = grid.Size();
  if (nCells <= 0 || static_cast<int>(sc.size()) < nCells)
    return hydro;

  std::vector<double> filledElev(nCells, 0.0);
  std::vector<int> flowDown(nCells, -1);
  std::vector<bool> visited(nCells, false);
  using PQItem = std::pair<double, int>;
  std::priority_queue<PQItem, std::vector<PQItem>, std::greater<PQItem>> pq;

  for (int i = 0; i < nCells; ++i)
  {
    const auto& c = sc[i];
    if (c.waterDepthMeters > 0.0 || c.elevationMeters <= 0.0)
    {
      visited[i] = true;
      filledElev[i] = c.elevationMeters;
      pq.push({ c.elevationMeters, i });
    }
  }
  if (pq.empty())
  {
    visited[0] = true;
    filledElev[0] = sc[0].elevationMeters;
    pq.push({ sc[0].elevationMeters, 0 });
  }

  std::vector<int> floodOrder;
  floodOrder.reserve(nCells);
  while (!pq.empty())
  {
    const auto [e, u] = pq.top();
    pq.pop();
    floodOrder.push_back(u);
    for (int nb : grid.Neighbors(u))
    {
      if (nb < 0 || nb >= nCells || visited[nb])
        continue;
      visited[nb] = true;
      flowDown[nb] = u;
      const double fe = std::max(sc[nb].elevationMeters, e + 0.05);
      filledElev[nb] = fe;
      pq.push({ fe, nb });
    }
  }

  // Accumulate runoff and Strahler order strictly top-down (reverse flood order).
  std::vector<double> accumQ(nCells, 0.0);
  std::vector<int> strahler(nCells, 1);
  std::vector<int> maxChildOrder(nCells, 0);
  std::vector<int> maxChildCount(nCells, 0);
  std::vector<int> dominantPrev(nCells, -1);
  std::vector<double> dominantPrevQ(nCells, -1.0);
  std::vector<int> chainLen(nCells, 1);

  for (int i = 0; i < nCells; ++i)
  {
    if (sc[i].waterDepthMeters <= 0.0 && sc[i].elevationMeters > 0.0)
      accumQ[i] = std::max(12.0, sc[i].precipitationMetersYr * 185.0);
  }

  for (int k = static_cast<int>(floodOrder.size()) - 1; k >= 0; --k)
  {
    const int u = floodOrder[k];
    if (maxChildOrder[u] > 0)
      strahler[u] = (maxChildCount[u] >= 2) ? (maxChildOrder[u] + 1) : maxChildOrder[u];
    const int d = flowDown[u];
    if (d < 0 || d >= nCells || d == u)
      continue;
    accumQ[d] += accumQ[u];
    if (strahler[u] > maxChildOrder[d])
    {
      maxChildOrder[d] = strahler[u];
      maxChildCount[d] = 1;
    }
    else if (strahler[u] == maxChildOrder[d])
    {
      maxChildCount[d] += 1;
    }
    if (accumQ[u] > dominantPrevQ[d])
    {
      dominantPrevQ[d] = accumQ[u];
      dominantPrev[d] = u;
      chainLen[d] = std::max(chainLen[d], chainLen[u] + 1);
    }
  }

  std::vector<RiverLink> rawRivers;
  rawRivers.reserve(static_cast<size_t>(nCells / 2));
  double bestTrunkQ = -1.0;
  double bestDeltaQ = -1.0;

  for (int i = 0; i < nCells; ++i)
  {
    const auto& c = sc[i];
    const int to = flowDown[i];
    if (c.waterDepthMeters > 0.0 || c.elevationMeters <= 0.0 || to < 0 || to == i)
      continue;
    const int ord = std::clamp(strahler[i], 1, 6);
    const bool toOcean = (sc[to].waterDepthMeters > 0.0 || sc[to].elevationMeters <= 0.0);
    const bool isDelta = (ord >= 3 && (toOcean || c.elevationMeters < 220.0));
    if (accumQ[i] < 40.0 && ord < 2)
      continue;
    if (ord == 1 && chainLen[i] < 2)
      continue;

    RiverLink rl{};
    rl.fromCell = i;
    rl.toCell = to;
    rl.discharge = accumQ[i];
    rl.strahlerOrder = ord;
    rl.prevCell = dominantPrev[i];
    rl.nextCell = (!toOcean) ? flowDown[to] : -1;
    rl.isDeltaMouth = isDelta;
    rl.isHeadwater = (dominantPrev[i] < 0);
    rl.elevFromM = c.elevationMeters;
    rl.elevToM = sc[to].elevationMeters;
    rawRivers.push_back(rl);

    hydro.orderCounts[ord] += 1;
    if (ord > hydro.maxStrahler)
      hydro.maxStrahler = ord;
    if (chainLen[i] > hydro.maxChainCells)
      hydro.maxChainCells = chainLen[i];
    if (ord >= 4)
    {
      hydro.continentalTrunks += 1;
      if (accumQ[i] > bestTrunkQ)
      {
        bestTrunkQ = accumQ[i];
        hydro.trunkSampleCell = i;
      }
    }
    else if (hydro.continentalTrunks == 0 && ord >= 2 && c.elevationMeters > 80.0 && accumQ[i] > bestTrunkQ)
    {
      bestTrunkQ = accumQ[i];
      hydro.trunkSampleCell = i;
    }
    if (isDelta)
    {
      hydro.deltaMouths += 1;
      if (toOcean && accumQ[i] > bestDeltaQ)
      {
        bestDeltaQ = accumQ[i];
        hydro.deltaSampleCell = i;
      }
    }
  }

  std::sort(rawRivers.begin(),
            rawRivers.end(),
            [](const RiverLink& a, const RiverLink& b)
            {
              if (a.strahlerOrder != b.strahlerOrder)
                return a.strahlerOrder > b.strahlerOrder;
              return a.discharge > b.discharge;
            });
  if (rawRivers.size() > 2400)
    rawRivers.resize(2400);
  hydro.terrainRivers = rawRivers;

  hydro.rivers.reserve(std::min<size_t>(550, rawRivers.size()));
  for (const auto& rv : rawRivers)
  {
    if ((rv.strahlerOrder >= 2 || rv.discharge >= 140.0) && hydro.rivers.size() < 550)
      hydro.rivers.push_back(rv);
  }

  // Deduplicated 2-ring incident river index for O(1) chunk lookup without edge clipping.
  hydro.cellRivers.assign(nCells, {});
  auto addRiverToCell = [&](int c, int ri)
  {
    if (c < 0 || c >= nCells)
      return;
    auto& lst = hydro.cellRivers[c];
    if (std::find(lst.begin(), lst.end(), ri) == lst.end())
      lst.push_back(ri);
  };
  auto addRiverTwoRing = [&](int center, int ri)
  {
    addRiverToCell(center, ri);
    for (int nb1 : grid.Neighbors(center))
    {
      addRiverToCell(nb1, ri);
      for (int nb2 : grid.Neighbors(nb1))
        addRiverToCell(nb2, ri);
    }
  };
  for (int ri = 0; ri < static_cast<int>(hydro.terrainRivers.size()); ++ri)
  {
    const auto& rv = hydro.terrainRivers[ri];
    addRiverTwoRing(rv.fromCell, ri);
    addRiverTwoRing(rv.toCell, ri);
  }
  return hydro;
}

std::vector<std::vector<int>> BuildRoadCellIndex(const Math::SurfaceGrid& grid, const std::vector<Geo::RoadLink>& roads)
{
  const int nCells = grid.Size();
  std::vector<std::vector<int>> cellRoads(std::max(0, nCells));
  if (nCells <= 0)
    return cellRoads;

  auto addRoadToCell = [&](int c, int rdi)
  {
    if (c < 0 || c >= nCells)
      return;
    auto& lst = cellRoads[c];
    if (std::find(lst.begin(), lst.end(), rdi) == lst.end())
      lst.push_back(rdi);
  };
  for (int rdi = 0; rdi < static_cast<int>(roads.size()); ++rdi)
  {
    const auto& rd = roads[rdi];
    if (rd.maritime)
      continue;
    addRoadToCell(rd.fromCell, rdi);
    addRoadToCell(rd.toCell, rdi);
    for (int nb : grid.Neighbors(rd.fromCell))
      addRoadToCell(nb, rdi);
    for (int nb : grid.Neighbors(rd.toCell))
      addRoadToCell(nb, rdi);
  }
  return cellRoads;
}

PlanetCellInputs BuildPlanetCellInputs(const Math::SurfaceGrid& grid, const Geo::PlanetarySurface& surface, const PlanetDerivedData& derived)
{
  PlanetCellInputs pi{};
  const int n = grid.Size();
  if (n <= 0 || static_cast<int>(surface.cells.size()) < n)
    return pi;
  pi.nCells = n;
  pi.neighbors.resize(n);
  pi.dirX.resize(n);
  pi.dirY.resize(n);
  pi.dirZ.resize(n);
  pi.isLand.resize(n);
  pi.elevM.resize(n);
  pi.tempC.resize(n);
  pi.precipM.resize(n);
  pi.weathering01.resize(n);
  pi.tectonicStrain.resize(n);
  pi.crustAgeNorm.resize(n);
  pi.coastalDistNorm.resize(n);
  pi.lithology.resize(n);
  pi.tpi1Ring.resize(n);
  pi.tpi3Ring.resize(n);
  pi.relief1Ring.resize(n);
  pi.basinEnclosure.resize(n);
  pi.riverOrder.resize(n);
  pi.riverDischarge.resize(n);
  pi.latitudeAbs.resize(n);
  pi.rainShadow.resize(n);
  for (int i = 0; i < n; ++i)
  {
    const auto& nbs = grid.Neighbors(i);
    pi.neighbors[i].assign(nbs.begin(), nbs.end());
    const Math::Vec d = grid.Center(i).normalized();
    pi.dirX[i] = d.x();
    pi.dirY[i] = d.y();
    pi.dirZ[i] = d.z();
    const auto& cs = surface.cells[i];
    pi.isLand[i] = (cs.waterDepthMeters <= 0.0 && cs.elevationMeters > 0.0) ? 1 : 0;
    pi.elevM[i] = cs.elevationMeters;
    pi.tempC[i] = cs.temperatureC;
    pi.precipM[i] = cs.precipitationMetersYr;
    pi.weathering01[i] = (i < static_cast<int>(derived.cellWeathering.size())) ? derived.cellWeathering[i] : 0.45;
    pi.tectonicStrain[i] = std::clamp((cs.elevationMeters / 3200.0) * 0.55 + 0.30, 0.15, 1.0);
    pi.crustAgeNorm[i] = std::clamp(cs.crustalAgeMyr / 1200.0, 0.0, 1.0);
    pi.coastalDistNorm[i] = (i < static_cast<int>(derived.topology.coastalDistNorm.size())) ? derived.topology.coastalDistNorm[i] : 0.50;
    pi.lithology[i] = (i < static_cast<int>(derived.cellSourceLith.size())) ? derived.cellSourceLith[i] : CellLithologyGuess(cs);
    pi.tpi1Ring[i] = (i < static_cast<int>(derived.topology.tpi1Ring.size())) ? derived.topology.tpi1Ring[i] : 0.0;
    pi.tpi3Ring[i] = (i < static_cast<int>(derived.topology.tpi3Ring.size())) ? derived.topology.tpi3Ring[i] : 0.0;
    pi.relief1Ring[i] = (i < static_cast<int>(derived.topology.relief1Ring.size())) ? derived.topology.relief1Ring[i] : 0.0;
    pi.basinEnclosure[i] = (i < static_cast<int>(derived.topology.basinEnclosure.size())) ? derived.topology.basinEnclosure[i] : 0.0;
    pi.riverOrder[i] = (i < static_cast<int>(derived.topology.riverOrder.size())) ? derived.topology.riverOrder[i] : 0.0;
    pi.riverDischarge[i] = (i < static_cast<int>(derived.topology.riverDischarge.size())) ? derived.topology.riverDischarge[i] : 0.0;
    pi.latitudeAbs[i] = (i < static_cast<int>(derived.topology.latitudeAbs.size())) ? derived.topology.latitudeAbs[i]
                                                                                    : std::abs(std::asin(std::clamp(d.z(), -1.0, 1.0)) * (180.0 / std::numbers::pi));
    pi.rainShadow[i] = (i < static_cast<int>(derived.topology.rainShadow.size())) ? derived.topology.rainShadow[i] : 0.0;
  }
  return pi;
}

void RecomputePlanetLandforms(const Math::SurfaceGrid& grid, const Geo::PlanetarySurface& surface, std::uint64_t seed, const WorldGenCatalogs& wg, PlanetDerivedData& derived)
{
  if (wg.competition.rules.empty())
    return;
  const auto pi = BuildPlanetCellInputs(grid, surface, derived);
  if (pi.nCells <= 0)
    return;
  auto field = ComputePlanetLandformField(wg.competition, pi, seed);
  derived.cellLandformPrimary = std::move(field.primaryRule);
  derived.cellLandformSecondary = std::move(field.secondaryRule);
  derived.cellLandformPrimaryWeight = std::move(field.primaryBlendWeight);
}

void PopulatePlanetDerivedData(const Math::SurfaceGrid& grid,
                               const Geo::PlanetarySurface& surface,
                               const Geo::CivState* civ,
                               bool hasEras,
                               int capitalCell,
                               double radiusMeters,
                               double verticalScale,
                               std::uint64_t seed,
                               const WorldGenCatalogs* wg,
                               PlanetDerivedData& derived)
{
  const int nCells = grid.Size();
  if (nCells <= 0 || static_cast<int>(surface.cells.size()) < nCells)
    return;

  derived.cellWeathering.assign(nCells, 0.45);
  std::vector<RiverCellLink> riverLinks;
  riverLinks.reserve(derived.hydro.terrainRivers.size());
  for (const auto& rv : derived.hydro.terrainRivers)
    riverLinks.push_back({ rv.fromCell, rv.toCell, rv.strahlerOrder, rv.discharge });
  derived.topology = ComputePlanetTopology(grid, surface, riverLinks);

  derived.cellFePpm.assign(nCells, 35000.0);
  derived.cellCuPpm.assign(nCells, 45.0);
  derived.cellSPpm.assign(nCells, 280.0);
  derived.cellMnPpm.assign(nCells, 650.0);
  derived.cellAuPpm.assign(nCells, 0.004);
  derived.cellAltId.assign(nCells, 0);
  derived.cellAltStrength.assign(nCells, 0.0f);
  derived.cellVeinId.assign(nCells, 0);
  derived.cellVeinStrength.assign(nCells, 0.0f);
  derived.cellSourceLith.assign(nCells, "Granitic");

  for (int i = 0; i < nCells; ++i)
  {
    const auto& cs = surface.cells[i];
    derived.cellSourceLith[i] = CellLithologyGuess(cs);
    const double w = 0.15 + std::clamp(cs.precipitationMetersYr / 3.0, 0.0, 1.0) * 0.30 + std::clamp((cs.temperatureC + 5.0) / 48.0, 0.0, 1.0) * 0.25
                     + std::clamp(cs.crustalAgeMyr / 1200.0, 0.0, 1.0) * 0.30;
    derived.cellWeathering[i] = std::clamp(w, 0.05, 1.0);

    // Lightweight deterministic geochemistry estimate augmented by actual crust chunk masses on land.
    if (cs.waterDepthMeters <= 0.0)
    {
      const double elevN = std::clamp(cs.elevationMeters / 4000.0, 0.0, 1.2);
      derived.cellFePpm[i] = 32000.0 + (derived.cellSourceLith[i] == "Basaltic" ? 36000.0 : 12000.0) * (0.4 + 0.6 * Hash01(seed, i, 11));
      derived.cellCuPpm[i] = 30.0 + 130.0 * elevN * Hash01(seed, i, 22);
      derived.cellSPpm[i] = 180.0 + 1100.0 * (cs.crustalAgeMyr < 180.0 ? 1.0 : 0.3) * Hash01(seed, i, 33);
      derived.cellMnPpm[i] = 550.0 + 1400.0 * Hash01(seed, i, 44);
      derived.cellAuPpm[i] = (cs.elevationMeters > 1200.0 ? 0.04 : 0.006) * Hash01(seed, i, 55);
      if (derived.cellCuPpm[i] > 105.0 || derived.cellAuPpm[i] > 0.028)
        derived.cellSourceLith[i] = "HydrothermalVein";

      // Top-2 extended alteration / vein signatures (ID 1..8) for shader encoding.
      const std::string& lth = derived.cellSourceLith[i];
      double scores[9] = { 0.0 };
      const bool mafic = (lth == "Basaltic" || lth == "Gabbroic");
      const bool felsic = (lth == "Granitic" || lth == "Gneiss");
      const bool sed = (lth == "Sedimentary" || lth == "Limestone");
      const bool hydro = (lth == "HydrothermalVein" || lth == "Breccia");
      scores[1] = (mafic ? 0.62 : 0.14) * Hash01(seed, i, 101);                                            // Ni/Cr/Co serpentinite
      scores[2] = (felsic ? 0.56 : 0.08) * (cs.crustalAgeMyr > 350.0 ? 1.0 : 0.45) * Hash01(seed, i, 102); // U/Th autunite
      scores[3] = (sed ? 0.60 : 0.06) * Hash01(seed, i, 103);                                              // C coal/graphite
      scores[4] = (lth == "Limestone" ? 0.72 : (sed ? 0.38 : 0.18)) * Hash01(seed, i, 104);                // Ca/Sr/Ba calcite-barite
      scores[5] = (hydro ? 0.68 : 0.10) * (cs.crustalAgeMyr < 220.0 ? 1.0 : 0.4) * Hash01(seed, i, 105);   // Hg/As/Sb cinnabar
      scores[6] = (felsic ? 0.58 : 0.10) * elevN * Hash01(seed, i, 106);                                   // Li/Be/B pegmatite
      scores[7] = (hydro || sed ? 0.62 : 0.14) * Hash01(seed, i, 107);                                     // Pb/Zn/Ag galena
      scores[8] = (mafic ? 0.64 : 0.18) * Hash01(seed, i, 108);                                            // Ti/V/Fe-Ox magnetite

      int best1 = 0, best2 = 0;
      for (int k = 1; k <= 8; ++k)
      {
        if (scores[k] > scores[best1])
        {
          best2 = best1;
          best1 = k;
        }
        else if (scores[k] > scores[best2])
        {
          best2 = k;
        }
      }
      derived.cellAltId[i] = best1;
      derived.cellAltStrength[i] = static_cast<float>(std::clamp(scores[best1] * 1.35, 0.0, 1.0));
      derived.cellVeinId[i] = best2;
      derived.cellVeinStrength[i] = static_cast<float>(std::clamp(scores[best2] * 1.15, 0.0, 1.0));
    }
  }

  if (wg && !wg->competition.rules.empty())
    RecomputePlanetLandforms(grid, surface, seed, *wg, derived);

  derived.placedWonders.clear();
  derived.wonderCandidateCounts.clear();
  if (!wg || wg->wonders.empty())
    return;

  for (const auto& wd : wg->wonders)
  {
    const std::uint64_t wdHash = HashString64(wd.id);
    std::vector<std::pair<double, int>> cands;
    for (int i = 0; i < nCells; ++i)
    {
      const auto& cs = surface.cells[i];
      if (wd.requireLand && cs.waterDepthMeters > 0.0)
        continue;
      if (wd.hasMinElev && cs.elevationMeters < wd.minElevM)
        continue;
      if (wd.hasMaxElev && cs.elevationMeters > wd.maxElevM)
        continue;
      if (wd.hasMinTemp && cs.temperatureC < wd.minTempC)
        continue;
      if (wd.hasMaxTemp && cs.temperatureC > wd.maxTempC)
        continue;
      if (wd.hasMinPrecip && cs.precipitationMetersYr < wd.minPrecipM)
        continue;
      if (wd.hasMaxPrecip && cs.precipitationMetersYr > wd.maxPrecipM)
        continue;
      if (wd.minDischargeM3S > 0.0 && cs.dischargeM3S < wd.minDischargeM3S)
        continue;
      if (wd.hasMaxCrustAge && cs.crustalAgeMyr > wd.maxCrustAgeMyr)
        continue;
      if (!wd.requiredLithologies.empty() && std::find(wd.requiredLithologies.begin(), wd.requiredLithologies.end(), derived.cellSourceLith[i]) == wd.requiredLithologies.end())
        continue;
      const double score = cs.elevationMeters * 0.001 + cs.dischargeM3S * 0.0005 + Hash01(seed ^ wdHash, i, 901) * 2.5;
      cands.push_back({ score, i });
    }
    derived.wonderCandidateCounts[wd.id] = static_cast<int>(cands.size());

    // Rare tectonic fallback: if strict filter found 0 cells on this seed, pick top-scoring land cells.
    bool usedFallback = false;
    if (cands.empty())
    {
      usedFallback = true;
      for (int i = 0; i < nCells; ++i)
      {
        const auto& cs = surface.cells[i];
        if (cs.waterDepthMeters > 0.0)
          continue;
        const double score = std::clamp(cs.elevationMeters / 3000.0, 0.0, 2.0) + Hash01(seed ^ wdHash, i, 902) * 1.5;
        cands.push_back({ score, i });
      }
    }

    std::sort(cands.begin(), cands.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    int placed = 0;
    const double minAng = (wd.minSpacingKm * 1000.0) / std::max(1000.0, radiusMeters);
    for (const auto& [score, cid] : cands)
    {
      if (placed >= wd.maxInstances)
        break;
      const auto dir = grid.Center(cid).normalized();
      bool tooClose = false;
      for (const auto& prev : derived.placedWonders)
      {
        const double ang = std::acos(std::clamp(dir.dot(prev.sphereDir), -1.0, 1.0));
        if (ang < minAng)
        {
          tooClose = true;
          break;
        }
      }
      if (tooClose)
        continue;
      PlacedWonder pw{};
      pw.wonderId = wd.id;
      pw.name = wd.name;
      pw.sdfStamp = wd.sdfStamp;
      pw.scaleTier = wd.scaleTier;
      pw.cellId = cid;
      pw.elevM = surface.cells[cid].elevationMeters;
      pw.radiusM = wd.radiusM;
      pw.reliefM = wd.reliefM;
      pw.biomeOverride = wd.biomeOverride;
      pw.hasSurfaceRgb = wd.hasSurfaceRgb;
      pw.surfaceR = wd.surfaceR;
      pw.surfaceG = wd.surfaceG;
      pw.surfaceB = wd.surfaceB;
      pw.hasCliffRgb = wd.hasCliffRgb;
      pw.cliffR = wd.cliffR;
      pw.cliffG = wd.cliffG;
      pw.cliffB = wd.cliffB;
      pw.poiLabel = wd.poiLabel;
      pw.sphereDir = dir;
      pw.reason = usedFallback ? "fallback_best_land_candidate" : "constraints_matched";
      pw.microTempOffsetC = wd.microTempOffsetC;
      pw.microPrecipMult = wd.microPrecipMult;
      pw.wonderShaderId = wd.wonderShaderId;
      pw.strataSummary = wd.strataSummary;
      pw.oreDensity = wd.oreDensity;
      pw.orePropKinds = wd.orePropKinds;
      pw.structureKinds = wd.structureKinds;
      pw.floraBoostTags = wd.floraBoostTags;
      pw.floraDensityMult = wd.floraDensityMult;
      pw.innerClearRadiusNorm = wd.innerClearRadiusNorm;
      pw.propKinds = wd.propKinds;
      derived.placedWonders.push_back(std::move(pw));
      ++placed;
    }
  }

  // Populate flattened settlement pads from simulated civilizations (plus fallback sites).
  derived.placedSettlements.clear();
  const double vScaleSafe = std::max(1.0, verticalScale);
  struct RawSettle
  {
    int cellId;
    std::string name;
    int tier;
    bool isCapital;
    bool isCoastal;
  };
  std::vector<RawSettle> raws;
  auto cellIsCoastal = [&](int cid) -> bool
  {
    if (cid < 0 || cid >= nCells)
      return false;
    for (int nb : grid.Neighbors(cid))
      if (nb >= 0 && nb < nCells && surface.cells[nb].waterDepthMeters > 0.0)
        return true;
    return false;
  };
  if (hasEras && civ && !civ->settlements.empty())
  {
    for (const auto& s : civ->settlements)
    {
      if (s.cell < 0 || s.cell >= nCells)
        continue;
      if (surface.cells[s.cell].waterDepthMeters > 0.0)
        continue;
      raws.push_back({ s.cell, s.name, s.tier, (s.cell == capitalCell), cellIsCoastal(s.cell) });
    }
  }
  std::sort(raws.begin(),
            raws.end(),
            [](const RawSettle& a, const RawSettle& b)
            {
              if (a.isCapital != b.isCapital)
                return a.isCapital;
              if (a.tier != b.tier)
                return a.tier > b.tier;
              return a.isCoastal && !b.isCoastal;
            });

  if (raws.size() < 6)
  {
    for (int i = 0; i < nCells && raws.size() < 12; i += std::max(1, nCells / 24))
    {
      const auto& cs = surface.cells[i];
      if (cs.waterDepthMeters > 0.0 || cs.elevationMeters > 2200.0)
        continue;
      bool dup = false;
      for (const auto& ex : raws)
        if (ex.cellId == i)
        {
          dup = true;
          break;
        }
      if (!dup)
        raws.push_back({ i, "Frontier Site " + std::to_string(i), 2, raws.empty(), cellIsCoastal(i) });
    }
  }

  auto pickType = [](int idx, int tier, bool isCap, bool coastal, bool hasPort, bool hasTown, bool hasOutpost, bool hasTribe) -> std::string
  {
    if (!hasPort && (isCap || (coastal && tier >= 2)))
      return "port_city";
    if (!hasTown && tier >= 2)
      return "town";
    if (!hasOutpost && idx >= 2)
      return "outpost";
    if (!hasTribe && idx >= 3)
      return "tribe";
    if (coastal && tier >= 3)
      return "port_city";
    if (tier >= 3)
      return "town";
    if (tier == 2)
      return "village";
    return (idx % 2 == 0) ? "outpost" : "tribe";
  };

  bool hasPort = false, hasTown = false, hasOutpost = false, hasTribe = false;
  constexpr double kMinSettleAng = 0.14;
  constexpr double kMinWonderAng = 0.05;
  int idxSeq = 0;
  for (const auto& rs : raws)
  {
    if (derived.placedSettlements.size() >= 32)
      break;
    const auto dir = grid.Center(rs.cellId).normalized();
    bool bad = false;
    for (const auto& pw : derived.placedWonders)
      if (std::acos(std::clamp(dir.dot(pw.sphereDir), -1.0, 1.0)) < kMinWonderAng)
      {
        bad = true;
        break;
      }
    if (bad)
      continue;
    for (const auto& prev : derived.placedSettlements)
      if (std::acos(std::clamp(dir.dot(prev.sphereDir), -1.0, 1.0)) < kMinSettleAng)
      {
        bad = true;
        break;
      }
    if (bad)
      continue;

    const std::string stype = pickType(idxSeq++, rs.tier, rs.isCapital, rs.isCoastal, hasPort, hasTown, hasOutpost, hasTribe);
    if (stype == "port_city")
      hasPort = true;
    else if (stype == "town")
      hasTown = true;
    else if (stype == "outpost")
      hasOutpost = true;
    else if (stype == "tribe")
      hasTribe = true;

    double padR = 96.0, skirtR = 46.0;
    if (stype == "port_city")
    {
      padR = 148.0;
      skirtR = 68.0;
    }
    else if (stype == "town")
    {
      padR = 126.0;
      skirtR = 58.0;
    }
    else if (stype == "village")
    {
      padR = 104.0;
      skirtR = 48.0;
    }
    else if (stype == "outpost")
    {
      padR = 84.0;
      skirtR = 42.0;
    }
    else if (stype == "tribe")
    {
      padR = 72.0;
      skirtR = 38.0;
    }

    const auto& cs = surface.cells[rs.cellId];
    const double rawPlayY = cs.elevationMeters / vScaleSafe;
    const double targetY = std::clamp(rawPlayY, 3.6, 520.0);

    std::string bId = "temperate_forest";
    if (wg)
      if (const auto* bm = MatchWorldgenBiome(*wg, cs))
        bId = bm->id;
    const std::string lId = (rs.cellId < static_cast<int>(derived.cellSourceLith.size())) ? derived.cellSourceLith[rs.cellId] : "Granitic";

    PlacedSettlementPad pad{};
    pad.settlementId = stype + "_" + std::to_string(rs.cellId);
    pad.name = rs.name.empty() ? pad.settlementId : rs.name;
    pad.settlementType = stype;
    pad.cellId = rs.cellId;
    pad.tier = rs.tier;
    pad.isCapital = rs.isCapital;
    pad.isCoastal = rs.isCoastal || (stype == "port_city");
    pad.sphereDir = dir;
    pad.padRadiusM = padR;
    pad.blendSkirtM = skirtR;
    pad.targetPlayY = targetY;
    pad.biomeId = bId;
    pad.lithologyId = lId;
    derived.placedSettlements.push_back(std::move(pad));
  }
}
} // namespace Derivia::WorldGen
