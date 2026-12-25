#include "DeriviaCore/WorldGen/PlanetPostProcess.hpp"
#include "DeriviaCore/WorldGen/FloraDistribution.hpp"
#include "DeriviaCore/WorldGen/WorldProjection.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <numbers>
#include <queue>
#include <utility>

namespace Derivia::WorldGen
{
namespace
{
/// Deterministic salt channels separating per-cell geochemistry and placement draws.
constexpr int kSaltFe = 11;
constexpr int kSaltCu = 22;
constexpr int kSaltS = 33;
constexpr int kSaltMn = 44;
constexpr int kSaltAu = 55;
constexpr int kSaltAltBase = 100;
constexpr int kSaltWonderScore = 901;
constexpr int kSaltWonderFallback = 902;

/// Default planetary reference values when a cell has no computed history.
constexpr double kDefaultWeathering = 0.45;
constexpr double kDefaultFePpm = 35000.0;
constexpr double kDefaultCuPpm = 45.0;
constexpr double kDefaultSPpm = 280.0;
constexpr double kDefaultMnPpm = 650.0;
constexpr double kDefaultAuPpm = 0.004;
constexpr double kMinRadiusMeters = 1000.0;
} // namespace

HydrologyNetwork BuildHydrologyNetwork(const Math::SurfaceGrid& grid, const Geo::PlanetarySurface& surface, const HydrologyTuning* tuning)
{
  static const HydrologyTuning kDefaultHydro{};
  const HydrologyTuning& ht = tuning ? *tuning : kDefaultHydro;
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
      const double fe = std::max(sc[nb].elevationMeters, e + ht.breachStepM);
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
      accumQ[i] = std::max(ht.minCellRunoffM3S, sc[i].precipitationMetersYr * ht.precipToRunoffScale);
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
    const int ord = std::clamp(strahler[i], 1, ht.maxStrahlerOrder);
    const bool toOcean = (sc[to].waterDepthMeters > 0.0 || sc[to].elevationMeters <= 0.0);
    const bool isDelta = (ord >= ht.deltaMinOrder && (toOcean || c.elevationMeters < ht.deltaMaxElevM));
    if (accumQ[i] < ht.minKeepDischargeM3S && ord < 2)
      continue;
    if (ord == 1 && chainLen[i] < ht.minOrder1ChainCells)
      continue;
    // Suppress tiny frozen alpine headwater rills above snowline / deep sub-zero mountain peaks
    const double cellSnowM = std::clamp(c.elevationMeters + c.temperatureC / 0.0065, 0.0, 9000.0);
    if (ord <= 1 && c.temperatureC < -3.0 && c.elevationMeters > std::max(2400.0, cellSnowM + 150.0) && accumQ[i] < ht.minKeepDischargeM3S * 3.0)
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
    // Strictly monotonic Priority-Flood hydraulic elevation profile from headwater to ocean
    rl.elevFromM = std::max(0.0, filledElev[i]);
    rl.elevToM = toOcean ? 0.0 : std::min(rl.elevFromM, std::max(0.0, filledElev[to]));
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
    else if (hydro.continentalTrunks == 0 && ord >= 2 && c.elevationMeters > ht.trunkMinFallbackElevM && accumQ[i] > bestTrunkQ)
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
  // Scale river capacity cleanly with grid resolution (L4 keeps tuning defaults; L5-L7 preserve continental detail).
  // Preserve complete downstream chains to the ocean whenever a link is selected so no river ever truncates mid-continent.
  const int effMaxTerrain = std::max(ht.maxTerrainRivers, std::min(24000, nCells / 2));
  const int effMaxDisplay = std::max(ht.maxDisplayRivers, std::min(5500, nCells / 4));
  if (static_cast<int>(rawRivers.size()) > effMaxTerrain)
  {
    std::vector<int> linkByFrom(nCells, -1);
    for (int ri = 0; ri < static_cast<int>(rawRivers.size()); ++ri)
      linkByFrom[rawRivers[ri].fromCell] = ri;
    std::vector<uint8_t> keep(rawRivers.size(), 0);
    int keptCount = 0;
    for (int ri = 0; ri < static_cast<int>(rawRivers.size()) && keptCount < effMaxTerrain; ++ri)
    {
      if (keep[ri])
        continue;
      int cur = ri;
      int guard = 0;
      while (cur >= 0 && !keep[cur] && guard++ < nCells)
      {
        keep[cur] = 1;
        ++keptCount;
        const int nxtCell = rawRivers[cur].toCell;
        cur = (nxtCell >= 0 && nxtCell < nCells) ? linkByFrom[nxtCell] : -1;
      }
    }
    std::vector<RiverLink> filtered;
    filtered.reserve(static_cast<size_t>(keptCount));
    for (size_t ri = 0; ri < rawRivers.size(); ++ri)
      if (keep[ri])
        filtered.push_back(rawRivers[ri]);
    rawRivers = std::move(filtered);
  }
  hydro.terrainRivers = rawRivers;

  hydro.rivers.reserve(std::min<size_t>(static_cast<size_t>(effMaxDisplay), rawRivers.size()));
  for (const auto& rv : rawRivers)
  {
    if ((rv.strahlerOrder >= 2 || rv.discharge >= ht.displayMinDischargeM3S) && static_cast<int>(hydro.rivers.size()) < effMaxDisplay)
      hydro.rivers.push_back(rv);
  }

  // Extract persistent Great Lakes & endorheic basins from Priority-Flood depression fill depth.
  hydro.cellLakeSurfaceM.assign(nCells, -1.0e9);
  {
    std::vector<uint8_t> lakeSeen(nCells, 0);
    int nextLakeId = 1;
    const double cellAreaApproxKm2 = (4.0 * std::numbers::pi * 6371.0 * 6371.0) / static_cast<double>(std::max(1, nCells));
    for (int i = 0; i < nCells; ++i)
    {
      if (lakeSeen[i] || sc[i].waterDepthMeters > 0.0 || sc[i].elevationMeters <= 0.0)
        continue;
      if (sc[i].lakeDepthMeters < 22.0)
        continue;
      std::vector<int> cluster;
      std::queue<int> q;
      q.push(i);
      lakeSeen[i] = 1;
      double maxDepth = 0.0;
      double maxQ = 0.0;
      double sumSurf = 0.0;
      int bestAnchor = i;
      while (!q.empty())
      {
        const int u = q.front();
        q.pop();
        cluster.push_back(u);
        if (sc[u].lakeDepthMeters > maxDepth)
        {
          maxDepth = sc[u].lakeDepthMeters;
          bestAnchor = u;
        }
        maxQ = std::max(maxQ, accumQ[u]);
        sumSurf += sc[u].filledElevationMeters;
        for (int nb : grid.Neighbors(u))
        {
          if (nb < 0 || nb >= nCells || lakeSeen[nb])
            continue;
          if (sc[nb].waterDepthMeters <= 0.0 && sc[nb].elevationMeters > 0.0 && sc[nb].lakeDepthMeters >= 14.0)
          {
            lakeSeen[nb] = 1;
            q.push(nb);
          }
        }
      }
      // Keep lakes with genuine hydrological supply or deep tectonic/glacial basins
      if (maxDepth >= 40.0 || (maxDepth >= 22.0 && maxQ >= 25.0))
      {
        PlanetaryLake lk{};
        lk.id = nextLakeId++;
        lk.anchorCell = bestAnchor;
        lk.waterElevM = sumSurf / static_cast<double>(cluster.size());
        lk.maxDepthM = maxDepth;
        lk.areaKm2 = static_cast<double>(cluster.size()) * cellAreaApproxKm2;
        lk.isEndorheic = (sc[bestAnchor].precipitationMetersYr < 0.55 || maxDepth >= 120.0);
        lk.cells = std::move(cluster);
        for (int c : lk.cells)
          hydro.cellLakeSurfaceM[c] = lk.waterElevM;
        hydro.lakes.push_back(std::move(lk));
      }
    }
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

PlanetCellInputs BuildPlanetCellInputs(const Math::SurfaceGrid& grid, const Geo::PlanetarySurface& surface, const PlanetDerivedData& derived, const WorldGenCatalogs* wg)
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
  pi.sedimentIndex.resize(n);
  pi.snowlineM.resize(n);
  pi.snowlineExcessM.resize(n);
  pi.iceThicknessM.resize(n);
  pi.windSpeedMS.resize(n);
  pi.subsidenceMS.resize(n);
  pi.aridityIndex.resize(n);
  pi.continentality.resize(n);
  pi.oceanDepthM.resize(n);
  pi.divergentStrength.resize(n);
  pi.trenchStrength.resize(n);
  pi.convergentStrength.resize(n);
  pi.passiveMargin.resize(n);
  pi.landformId.resize(n);
  pi.landformTags.resize(n);
  pi.biomeId.resize(n);
  pi.biomeTags.resize(n);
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
    const double cellSnowM = std::clamp(cs.elevationMeters + cs.temperatureC / 0.0065, 0.0, 9000.0);
    pi.snowlineM[i] = cellSnowM;
    pi.snowlineExcessM[i] = cs.elevationMeters - cellSnowM;
    pi.iceThicknessM[i] = std::max(0.0, cs.iceThicknessMeters);
    pi.windSpeedMS[i] = cs.surfaceWindMS.norm();
    pi.subsidenceMS[i] = std::max(0.0, -cs.verticalWindMS);
    const double tPos = std::max(0.0, cs.temperatureC + 5.0);
    const double petM = std::max(0.18, 0.055 * tPos + 0.0022 * tPos * tPos);
    pi.aridityIndex[i] = std::clamp(cs.precipitationMetersYr / petM, 0.0, 6.0);
    const double midLatFactor = std::sin(std::clamp(pi.latitudeAbs[i] / 90.0, 0.0, 1.0) * std::numbers::pi);
    pi.continentality[i] = pi.isLand[i] ? std::clamp(pi.coastalDistNorm[i] * (0.45 + 0.55 * midLatFactor), 0.0, 1.0) : 0.0;
    pi.oceanDepthM[i] = pi.isLand[i] ? 0.0 : std::max(0.0, cs.waterDepthMeters > 0.0 ? cs.waterDepthMeters : -cs.elevationMeters);
    pi.divergentStrength[i] = std::clamp(cs.divergentStrength, 0.0, 1.0);
    pi.trenchStrength[i] = std::clamp(cs.trenchStrength, 0.0, 1.0);
    pi.convergentStrength[i] = std::clamp(cs.convergentStrength, 0.0, 1.0);
    pi.passiveMargin[i] = std::clamp(cs.passiveMarginScore, 0.0, 1.0);
    if (wg && i < static_cast<int>(derived.cellLandformPrimary.size()))
    {
      const int lfRule = derived.cellLandformPrimary[i];
      if (lfRule >= 0 && lfRule < static_cast<int>(wg->competition.rules.size()))
      {
        const std::string& lfId = wg->competition.rules[lfRule].landformId;
        pi.landformId[i] = lfId;
        if (const auto* lfDef = FindLandformById(*wg, lfId))
          pi.landformTags[i] = lfDef->tags;
      }
    }
    if (wg && i < static_cast<int>(derived.cellBiomePrimary.size()))
    {
      const int bioRule = derived.cellBiomePrimary[i];
      if (bioRule >= 0 && bioRule < static_cast<int>(wg->biomeCompetition.rules.size()))
      {
        const std::string& bioId = wg->biomeCompetition.rules[bioRule].landformId;
        pi.biomeId[i] = bioId;
        if (const auto* bioDef = FindBiomeById(*wg, bioId))
          pi.biomeTags[i] = bioDef->tags;
      }
    }
    if (pi.isLand[i] != 0)
    {
      const double drainSupply = std::clamp(std::log10(1.0 + std::max(0.0, cs.drainageAreaM2) / 1.0e8) / 4.0, 0.0, 1.0);
      const double dischSupply = std::clamp(std::log10(1.0 + std::max(0.0, pi.riverDischarge[i])) / 4.2, 0.0, 1.0);
      const double trap = std::clamp(0.55 - pi.tpi1Ring[i] / 750.0, 0.0, 1.0);
      const double regolith = 0.55 * pi.weathering01[i] + (pi.lithology[i] == "Sedimentary" ? 0.25 : 0.0) + std::clamp(cs.lakeDepthMeters / 25.0, 0.0, 0.20);
      pi.sedimentIndex[i] = std::clamp(0.45 * std::max(drainSupply, dischSupply) + 0.30 * trap + 0.25 * regolith, 0.0, 1.0);
    }
    else
    {
      pi.sedimentIndex[i] = 0.0;
    }
  }
  return pi;
}

void RecomputePlanetLandforms(const Math::SurfaceGrid& grid, const Geo::PlanetarySurface& surface, std::uint64_t seed, const WorldGenCatalogs& wg, PlanetDerivedData& derived)
{
  if (wg.competition.rules.empty())
    return;
  const auto pi = BuildPlanetCellInputs(grid, surface, derived, &wg);
  if (pi.nCells <= 0)
    return;
  auto field = ComputePlanetLandformField(wg.competition, pi, seed);
  derived.cellLandformPrimary = std::move(field.primaryRule);
  derived.cellLandformSecondary = std::move(field.secondaryRule);
  derived.cellLandformPrimaryWeight = std::move(field.primaryBlendWeight);
  RebuildPlanetGeoEdifices(grid, surface, 6371200.0, seed, wg, derived);
}

void RebuildPlanetGeoEdifices(const Math::SurfaceGrid& grid,
                              const Geo::PlanetarySurface& surface,
                              double radiusMeters,
                              std::uint64_t seed,
                              const WorldGenCatalogs& wg,
                              PlanetDerivedData& derived)
{
  derived.placedEdifices.clear();
  const int nCells = grid.Size();
  if (nCells <= 0 || static_cast<int>(surface.cells.size()) < nCells || static_cast<int>(derived.cellLandformPrimary.size()) < nCells || wg.competition.rules.empty())
  {
    RebuildPlanetSpatialIndices(derived);
    return;
  }

  constexpr double kDefaultHScale = 50.0;
  const double playableR = std::max(10000.0, std::max(kMinRadiusMeters, radiusMeters) / kDefaultHScale);
  const double cellAngRad = std::sqrt((4.0 * std::numbers::pi) / static_cast<double>(std::max(1, nCells)));

  auto safeTangent = [&](const Math::Vec& dirU, const Math::Vec& pref, int cid, int salt) -> Math::Vec
  {
    Math::Vec t = pref - dirU * pref.dot(dirU);
    if (t.squaredNorm() > 1.0e-6)
      return t.normalized();
    Math::Vec ref = (std::abs(dirU.z()) < 0.9) ? Math::Vec(0.0, 0.0, 1.0) : Math::Vec(1.0, 0.0, 0.0);
    Math::Vec e1 = ref.cross(dirU).normalized();
    Math::Vec e2 = dirU.cross(e1).normalized();
    const double ang = Hash01(seed ^ 0xED1F1CEULL, cid, salt) * 2.0 * std::numbers::pi;
    return (e1 * std::cos(ang) + e2 * std::sin(ang)).normalized();
  };

  auto advanceOnSphere = [&](const Math::Vec& dirU, const Math::Vec& tangU, double distPlayM) -> Math::Vec
  {
    const double theta = distPlayM / playableR;
    return (dirU * std::cos(theta) + tangU * std::sin(theta)).normalized();
  };

  struct CandCell
  {
    int cellId = 0;
    double score = 0.0;
    GeoEdificeKind kind = GeoEdificeKind::Stratovolcano;
  };
  std::vector<CandCell> cands;
  cands.reserve(static_cast<size_t>(nCells / 8));

  for (int i = 0; i < nCells; ++i)
  {
    const int rIdx = derived.cellLandformPrimary[i];
    if (rIdx < 0 || rIdx >= static_cast<int>(wg.competition.rules.size()))
      continue;
    const std::string& lfId = wg.competition.rules[rIdx].landformId;
    GeoEdificeKind kind{};
    if (lfId == "stratovolcano")
      kind = GeoEdificeKind::Stratovolcano;
    else if (lfId == "volcanic_caldera")
      kind = GeoEdificeKind::Caldera;
    else if (lfId == "shield_volcano")
      kind = GeoEdificeKind::ShieldVolcano;
    else if (lfId == "volcanic_island_arc")
      kind = GeoEdificeKind::IslandArcVolcano;
    else if (lfId == "seamount_guyot_chain")
      kind = GeoEdificeKind::SeamountGuyot;
    else if (lfId == "coral_atoll_reef")
      kind = GeoEdificeKind::CoralAtoll;
    else
      continue;

    const auto& cs = surface.cells[i];
    const double hJitter = Hash01(seed ^ 0x51A7E11FULL, i, 7);
    double score = hJitter;
    if (kind == GeoEdificeKind::Stratovolcano || kind == GeoEdificeKind::Caldera || kind == GeoEdificeKind::ShieldVolcano)
      score += std::clamp(cs.elevationMeters / 4000.0, 0.0, 1.5) + cs.convergentStrength * 0.6;
    else if (kind == GeoEdificeKind::IslandArcVolcano)
      score += cs.convergentStrength * 1.2 + std::clamp(1.0 - std::abs(cs.elevationMeters + 2200.0) / 3000.0, 0.0, 1.0) * 0.4;
    else if (kind == GeoEdificeKind::SeamountGuyot)
      score += std::clamp(cs.crustalAgeMyr / 180.0, 0.0, 1.0) * 0.5;
    else if (kind == GeoEdificeKind::CoralAtoll)
      score += std::clamp((cs.temperatureC - 20.0) / 10.0, 0.0, 1.0) * 0.8 + std::clamp(1.0 - cs.waterDepthMeters / 4000.0, 0.0, 1.0) * 0.6;
    cands.push_back({ i, score, kind });
  }

  std::sort(cands.begin(), cands.end(), [](const CandCell& a, const CandCell& b) { return a.score > b.score; });

  std::vector<std::pair<Math::Vec, double>> placedClusters;
  placedClusters.reserve(cands.size());

  auto clusterTooClose = [&](const Math::Vec& dirU, double minAngRad) -> bool
  {
    for (const auto& [pDir, pMin] : placedClusters)
    {
      const double req = std::min(minAngRad, pMin);
      const double ang = std::acos(std::clamp(dirU.dot(pDir), -1.0, 1.0));
      if (ang < req)
        return true;
    }
    return false;
  };

  for (const auto& cand : cands)
  {
    const int cid = cand.cellId;
    const auto& cs = surface.cells[cid];
    const Math::Vec baseDir = grid.Center(cid).normalized();
    const double u0 = Hash01(seed ^ 0xA1011ULL, cid, 11);
    const double u1 = Hash01(seed ^ 0xA1011ULL, cid, 17);
    const double u2 = Hash01(seed ^ 0xA1011ULL, cid, 23);
    const double u3 = Hash01(seed ^ 0xA1011ULL, cid, 31);
    const double u4 = Hash01(seed ^ 0xA1011ULL, cid, 41);
    const double u5 = Hash01(seed ^ 0xA1011ULL, cid, 53);

    double minSepPlayM = 7400.0;
    if (cand.kind == GeoEdificeKind::Stratovolcano)
      minSepPlayM = 7200.0;
    else if (cand.kind == GeoEdificeKind::Caldera)
      minSepPlayM = 8600.0;
    else if (cand.kind == GeoEdificeKind::ShieldVolcano)
      minSepPlayM = 9400.0;
    else if (cand.kind == GeoEdificeKind::IslandArcVolcano)
      minSepPlayM = 6800.0;
    else if (cand.kind == GeoEdificeKind::SeamountGuyot)
      minSepPlayM = 7600.0;
    else if (cand.kind == GeoEdificeKind::CoralAtoll)
      minSepPlayM = 6600.0;

    const double minAngRad = std::max(0.72 * cellAngRad, minSepPlayM / playableR);
    if (clusterTooClose(baseDir, minAngRad))
      continue;

    const Math::Vec prefDir = (cand.kind == GeoEdificeKind::SeamountGuyot) ? cs.tectonicMotionDir : cs.tectonicStrikeDir;
    const Math::Vec axisU = safeTangent(baseDir, prefDir, cid, 61);
    const Math::Vec perpU = baseDir.cross(axisU).normalized();

    // Organic offset inside the cell so edifices never sit on a regular hex grid
    const double jitterDistM = std::min(1600.0, cellAngRad * playableR * 0.22);
    const Math::Vec jitterTang = (axisU * std::cos(u0 * 2.0 * std::numbers::pi) + perpU * std::sin(u0 * 2.0 * std::numbers::pi)).normalized();
    const Math::Vec centerDir = advanceOnSphere(baseDir, jitterTang, jitterDistM * (0.25 + 0.75 * u1));
    const Math::Vec localAxis = safeTangent(centerDir, axisU, cid, 67);
    const Math::Vec localPerp = centerDir.cross(localAxis).normalized();
    placedClusters.push_back({ centerDir, minAngRad });

    const std::uint64_t edSeed = seed ^ (static_cast<std::uint64_t>(cid) * 0x9E3779B97F4A7C15ULL) ^ (static_cast<std::uint64_t>(cand.kind) << 48);

    if (cand.kind == GeoEdificeKind::Stratovolcano)
    {
      PlacedGeoEdifice mainEd{};
      mainEd.kind = GeoEdificeKind::Stratovolcano;
      mainEd.cellId = cid;
      mainEd.seed = edSeed;
      mainEd.sphereDir = centerDir;
      mainEd.axisDir = localAxis;
      mainEd.radiusM = 2800.0 + u2 * 1800.0;
      mainEd.heightM = 195.0 + u3 * 125.0;
      mainEd.elongation = 1.15 + u4 * 0.42;
      mainEd.craterRatio = 0.065 + u5 * 0.045;
      mainEd.craterDepthM = 22.0 + u2 * 24.0;
      mainEd.breachAngleRad = u0 * 2.0 * std::numbers::pi;
      mainEd.breachStrength = (u5 > 0.58) ? (0.28 + (u5 - 0.58) * 1.05) : 0.0;
      derived.placedEdifices.push_back(mainEd);

      // 45% chance of ONE smaller parasitic/twin cone offset along the volcanic rift axis (e.g. Kilimanjaro Kibo+Mawenzi)
      if (u4 > 0.55)
      {
        PlacedGeoEdifice sat = mainEd;
        sat.seed = edSeed ^ 0x5A7C01EULL;
        const double sign = (u1 > 0.5) ? 1.0 : -1.0;
        sat.sphereDir = advanceOnSphere(centerDir, localAxis, sign * mainEd.radiusM * (0.58 + 0.24 * u3));
        sat.axisDir = safeTangent(sat.sphereDir, localAxis, cid, 73);
        sat.radiusM = mainEd.radiusM * (0.36 + 0.14 * u2);
        sat.heightM = mainEd.heightM * (0.38 + 0.18 * u1);
        sat.craterDepthM = mainEd.craterDepthM * 0.5;
        sat.breachStrength = 0.0;
        derived.placedEdifices.push_back(sat);
      }
    }
    else if (cand.kind == GeoEdificeKind::Caldera)
    {
      PlacedGeoEdifice cal{};
      cal.kind = GeoEdificeKind::Caldera;
      cal.cellId = cid;
      cal.seed = edSeed;
      cal.sphereDir = centerDir;
      cal.axisDir = localAxis;
      cal.radiusM = 3400.0 + u2 * 2100.0;
      cal.heightM = 125.0 + u3 * 65.0;
      cal.elongation = 1.16 + u4 * 0.36;
      cal.craterRatio = 0.44 + u5 * 0.14;
      cal.craterDepthM = 78.0 + u1 * 48.0;
      cal.breachAngleRad = u0 * 2.0 * std::numbers::pi;
      cal.breachStrength = (u2 > 0.55) ? (0.35 + 0.45 * u4) : 0.0;
      cal.hasCalderaLake = (u3 > 0.30);
      cal.hasCentralIsland = (u5 > 0.42); // Resurgent dome (Wizard Island / Aso)
      derived.placedEdifices.push_back(cal);
    }
    else if (cand.kind == GeoEdificeKind::ShieldVolcano)
    {
      PlacedGeoEdifice sh{};
      sh.kind = GeoEdificeKind::ShieldVolcano;
      sh.cellId = cid;
      sh.seed = edSeed;
      sh.sphereDir = centerDir;
      sh.axisDir = localAxis;
      sh.radiusM = 4200.0 + u2 * 2200.0;
      sh.heightM = 115.0 + u3 * 62.0;
      sh.elongation = 1.48 + u4 * 0.78;
      sh.craterRatio = 0.08 + u5 * 0.06;
      sh.craterDepthM = 18.0 + u1 * 18.0;
      derived.placedEdifices.push_back(sh);
    }
    else if (cand.kind == GeoEdificeKind::IslandArcVolcano)
    {
      // 1D curving subduction island arc: ONLY 2..4 distinct organic islands along a single curved tectonic spine!
      const int nIslands = (u2 < 0.30) ? 2 : ((u2 < 0.78) ? 3 : 4);
      const double spacingM = 2200.0 + u3 * 900.0;
      const double arcCurv = ((u4 > 0.5) ? 1.0 : -1.0) * (0.14 + u5 * 0.16);
      const int mainIdx = static_cast<int>(u1 * static_cast<double>(nIslands)) % nIslands;
      std::vector<PlacedGeoEdifice> chain;
      chain.reserve(static_cast<size_t>(nIslands));
      for (int k = 0; k < nIslands; ++k)
      {
        const double s = (static_cast<double>(k) - 0.5 * static_cast<double>(nIslands - 1));
        const double kJit = (Hash01(edSeed, k, 101) - 0.5) * 0.34;
        const double alongM = (s + kJit) * spacingM;
        const double bendM = arcCurv * alongM * alongM / std::max(1200.0, spacingM * 2.2) + (Hash01(edSeed, k, 107) - 0.5) * 320.0;
        const Math::Vec p1 = advanceOnSphere(centerDir, localAxis, alongM);
        const Math::Vec p2 = advanceOnSphere(p1, localPerp, bendM);

        const bool isMain = (k == mainIdx);
        const double ku0 = Hash01(edSeed, k, 113);
        const double ku1 = Hash01(edSeed, k, 127);
        const double ku2 = Hash01(edSeed, k, 131);

        PlacedGeoEdifice isl{};
        isl.kind = GeoEdificeKind::IslandArcVolcano;
        isl.cellId = cid;
        isl.seed = edSeed ^ (static_cast<std::uint64_t>(k + 1) * 0x1F123BB5ULL);
        isl.sphereDir = p2;
        isl.axisDir = safeTangent(p2, localAxis, cid, 140 + k);
        isl.radiusM = isMain ? (1250.0 + ku0 * 650.0) : (640.0 + ku0 * 520.0);
        isl.heightM = isMain ? (34.0 + ku1 * 42.0) : (12.0 + ku1 * 24.0); // Target emergent peak above sea level (m)
        isl.elongation = 1.22 + ku2 * 0.72;
        isl.craterRatio = 0.08 + ku0 * 0.07;
        isl.craterDepthM = 8.0 + ku1 * 12.0;
        isl.breachAngleRad = ku2 * 2.0 * std::numbers::pi;
        isl.breachStrength = (ku0 > 0.55) ? 0.40 : 0.0;
        isl.ridgeLinkWidthM = 950.0 + ku1 * 350.0;
        chain.push_back(isl);
      }
      for (size_t k = 0; k + 1 < chain.size(); ++k)
      {
        chain[k].hasLinkNext = true;
        chain[k].linkNextDir = chain[k + 1].sphereDir;
      }
      for (auto& isl : chain)
        derived.placedEdifices.push_back(std::move(isl));
    }
    else if (cand.kind == GeoEdificeKind::SeamountGuyot)
    {
      // 1D linear hotspot track aligned with plate motion: 2..3 age-progressive seamounts -> flat-topped guyots
      const int nMounts = (u2 < 0.45) ? 2 : 3;
      const double spacingM = 2500.0 + u3 * 1100.0;
      std::vector<PlacedGeoEdifice> track;
      track.reserve(static_cast<size_t>(nMounts));
      for (int k = 0; k < nMounts; ++k)
      {
        const double s = (static_cast<double>(k) - 0.5 * static_cast<double>(nMounts - 1));
        const double alongM = s * spacingM + (Hash01(edSeed, k, 201) - 0.5) * 420.0;
        const double offM = (Hash01(edSeed, k, 207) - 0.5) * 380.0;
        const Math::Vec p1 = advanceOnSphere(centerDir, localAxis, alongM);
        const Math::Vec p2 = advanceOnSphere(p1, localPerp, offM);
        const double age01 = (nMounts > 1) ? (static_cast<double>(k) / static_cast<double>(nMounts - 1)) : u4;
        const double ku0 = Hash01(edSeed, k, 211);
        const double ku1 = Hash01(edSeed, k, 223);

        PlacedGeoEdifice sm{};
        sm.kind = GeoEdificeKind::SeamountGuyot;
        sm.cellId = cid;
        sm.seed = edSeed ^ (static_cast<std::uint64_t>(k + 1) * 0x5E4A007ULL);
        sm.sphereDir = p2;
        sm.axisDir = safeTangent(p2, localAxis, cid, 240 + k);
        sm.radiusM = 1450.0 + ku0 * 950.0;
        sm.heightM = 58.0 - age01 * 20.0 + ku1 * 14.0;
        sm.elongation = 1.15 + ku1 * 0.45;
        sm.ageProgress01 = std::clamp(0.12 + age01 * 0.82, 0.0, 1.0);
        sm.ridgeLinkWidthM = 850.0;
        track.push_back(sm);
      }
      for (size_t k = 0; k + 1 < track.size(); ++k)
      {
        track[k].hasLinkNext = true;
        track[k].linkNextDir = track[k + 1].sphereDir;
      }
      for (auto& sm : track)
        derived.placedEdifices.push_back(std::move(sm));
    }
    else if (cand.kind == GeoEdificeKind::CoralAtoll)
    {
      // Sparse Darwinian coral atolls & Bora-Bora barrier reefs: ONLY 1..2 large organic broken rings per cluster!
      const int nAtolls = (u2 < 0.58) ? 1 : 2;
      for (int k = 0; k < nAtolls; ++k)
      {
        const double s = (nAtolls == 1) ? 0.0 : (k == 0 ? -0.5 : 0.5);
        const double alongM = s * (3200.0 + u3 * 1200.0);
        const double offM = (Hash01(edSeed, k, 307) - 0.5) * 900.0;
        const Math::Vec p1 = advanceOnSphere(centerDir, localAxis, alongM);
        const Math::Vec p2 = advanceOnSphere(p1, localPerp, offM);
        const double ku0 = Hash01(edSeed, k, 311);
        const double ku1 = Hash01(edSeed, k, 317);
        const double ku2 = Hash01(edSeed, k, 331);

        PlacedGeoEdifice at{};
        at.kind = GeoEdificeKind::CoralAtoll;
        at.cellId = cid;
        at.seed = edSeed ^ (static_cast<std::uint64_t>(k + 1) * 0xC0AA7011ULL);
        at.sphereDir = p2;
        at.axisDir = safeTangent(p2, localAxis, cid, 340 + k);
        at.radiusM = 1350.0 + ku0 * 1250.0; // Large 2.7..5.2 km organic atoll ring!
        at.heightM = 2.4 + ku1 * 2.2;       // Emergent coral motu rim +2.4..+4.6 m above sea level
        at.elongation = 1.28 + ku2 * 0.78;  // Oblong / crescent / kidney silhouette, NEVER geometric circles!
        at.craterRatio = 0.62 + ku1 * 0.14; // Broad turquoise interior lagoon
        at.craterDepthM = 5.5 + ku0 * 4.5;  // Lagoon depth -5.5..-10.0 m
        at.breachAngleRad = ku2 * 2.0 * std::numbers::pi;
        at.breachStrength = 0.65 + ku0 * 0.30; // Deep tidal Hoa passes breaking the ring into crescent motus
        at.hasCentralIsland = (ku1 < 0.32);    // ~32% Bora-Bora barrier-reef stage with eroded central volcanic island!
        at.ageProgress01 = at.hasCentralIsland ? 0.35 : (0.75 + ku0 * 0.25);
        derived.placedEdifices.push_back(std::move(at));
      }
    }
  }

  RebuildPlanetSpatialIndices(derived);
}

void RecomputePlanetBiomes(const Math::SurfaceGrid& grid, const Geo::PlanetarySurface& surface, std::uint64_t seed, const WorldGenCatalogs& wg, PlanetDerivedData& derived)
{
  if (wg.biomeCompetition.rules.empty())
    return;
  const auto pi = BuildPlanetCellInputs(grid, surface, derived, &wg);
  if (pi.nCells <= 0)
    return;
  auto field = ComputePlanetLandformField(wg.biomeCompetition, pi, seed ^ 0x42494F4DULL);
  derived.cellBiomePrimary = std::move(field.primaryRule);
  derived.cellBiomeSecondary = std::move(field.secondaryRule);
  derived.cellBiomePrimaryWeight = std::move(field.primaryBlendWeight);
}

void RebuildPlanetSpatialIndices(PlanetDerivedData& derived)
{
  derived.maxWonderRadiusM = 0.0;
  if (derived.placedWonders.empty())
  {
    derived.wonderIndex.Clear();
  }
  else
  {
    std::vector<Eigen::Vector3d> pts;
    pts.reserve(derived.placedWonders.size());
    for (const auto& pw : derived.placedWonders)
    {
      pts.push_back(pw.sphereDir);
      if (pw.radiusM > derived.maxWonderRadiusM)
        derived.maxWonderRadiusM = pw.radiusM;
    }
    derived.wonderIndex.Build(pts, 4);
  }

  derived.maxSettlementOuterRadiusM = 0.0;
  if (derived.placedSettlements.empty())
  {
    derived.settlementIndex.Clear();
  }
  else
  {
    std::vector<Eigen::Vector3d> pts;
    pts.reserve(derived.placedSettlements.size());
    for (const auto& ps : derived.placedSettlements)
    {
      pts.push_back(ps.sphereDir);
      const double outerR = ps.padRadiusM + ps.blendSkirtM;
      if (outerR > derived.maxSettlementOuterRadiusM)
        derived.maxSettlementOuterRadiusM = outerR;
    }
    derived.settlementIndex.Build(pts, 4);
  }

  derived.maxEdificeRadiusM = 0.0;
  if (derived.placedEdifices.empty())
  {
    derived.edificeIndex.Clear();
  }
  else
  {
    std::vector<Eigen::Vector3d> pts;
    pts.reserve(derived.placedEdifices.size());
    for (const auto& ed : derived.placedEdifices)
    {
      pts.push_back(ed.sphereDir);
      double reach = ed.radiusM * std::max(1.0, ed.elongation) * 1.45;
      if (ed.hasLinkNext)
      {
        const double ang = std::acos(std::clamp(ed.sphereDir.dot(ed.linkNextDir), -1.0, 1.0));
        reach = std::max(reach, ang * 130000.0 + ed.ridgeLinkWidthM * 2.0);
      }
      if (reach > derived.maxEdificeRadiusM)
        derived.maxEdificeRadiusM = reach;
    }
    derived.edificeIndex.Build(pts, 4);
  }

  derived.maxStructureRadiusM = 0.0;
  if (derived.placedStructures.empty())
  {
    derived.structureIndex.Clear();
  }
  else
  {
    std::vector<Eigen::Vector3d> pts;
    pts.reserve(derived.placedStructures.size());
    for (const auto& ps : derived.placedStructures)
    {
      pts.push_back(ps.sphereDir);
      if (ps.boundingRadiusM > derived.maxStructureRadiusM)
        derived.maxStructureRadiusM = ps.boundingRadiusM;
    }
    derived.structureIndex.Build(pts, 4);
  }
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
                               PlanetDerivedData& derived,
                               double horizontalScale)
{
  const int nCells = grid.Size();
  if (nCells <= 0 || static_cast<int>(surface.cells.size()) < nCells)
    return;

  static const WorldGenTuning kDefaultTuning{};
  const WorldGenTuning& tn = wg ? wg->tuning : kDefaultTuning;
  const auto& geo = tn.geochemistry;
  const auto& sp = tn.settlementPads;

  derived.cellWeathering.assign(nCells, kDefaultWeathering);
  std::vector<RiverCellLink> riverLinks;
  riverLinks.reserve(derived.hydro.terrainRivers.size());
  for (const auto& rv : derived.hydro.terrainRivers)
    riverLinks.push_back({ rv.fromCell, rv.toCell, rv.strahlerOrder, rv.discharge });
  derived.topology = ComputePlanetTopology(grid, surface, riverLinks);

  derived.cellFePpm.assign(nCells, kDefaultFePpm);
  derived.cellCuPpm.assign(nCells, kDefaultCuPpm);
  derived.cellSPpm.assign(nCells, kDefaultSPpm);
  derived.cellMnPpm.assign(nCells, kDefaultMnPpm);
  derived.cellAuPpm.assign(nCells, kDefaultAuPpm);
  derived.cellAltId.assign(nCells, 0);
  derived.cellAltStrength.assign(nCells, 0.0f);
  derived.cellVeinId.assign(nCells, 0);
  derived.cellVeinStrength.assign(nCells, 0.0f);
  derived.cellSourceLith.assign(nCells, "Granitic");

  for (int i = 0; i < nCells; ++i)
  {
    const auto& cs = surface.cells[i];
    derived.cellSourceLith[i] = CellLithologyGuess(cs, &geo);
    const double w = geo.weatheringBase + std::clamp(cs.precipitationMetersYr / geo.weatheringPrecipNormM, 0.0, 1.0) * geo.weatheringPrecipWeight
                     + std::clamp((cs.temperatureC + geo.weatheringTempOffsetC) / geo.weatheringTempNormC, 0.0, 1.0) * geo.weatheringTempWeight
                     + std::clamp(cs.crustalAgeMyr / geo.weatheringAgeNormMyr, 0.0, 1.0) * geo.weatheringAgeWeight;
    derived.cellWeathering[i] = std::clamp(w, 0.05, 1.0);

    // Lightweight deterministic geochemistry estimate augmented by actual crust chunk masses on land.
    if (cs.waterDepthMeters <= 0.0)
    {
      const double elevN = std::clamp(cs.elevationMeters / 4000.0, 0.0, 1.2);
      derived.cellFePpm[i] = geo.feBasePpm + (derived.cellSourceLith[i] == "Basaltic" ? 36000.0 : 12000.0) * (0.4 + 0.6 * Hash01(seed, i, kSaltFe));
      derived.cellCuPpm[i] = 30.0 + 130.0 * elevN * Hash01(seed, i, kSaltCu);
      derived.cellSPpm[i] = 180.0 + 1100.0 * (cs.crustalAgeMyr < 180.0 ? 1.0 : 0.3) * Hash01(seed, i, kSaltS);
      derived.cellMnPpm[i] = 550.0 + 1400.0 * Hash01(seed, i, kSaltMn);
      derived.cellAuPpm[i] = (cs.elevationMeters > 1200.0 ? 0.04 : 0.006) * Hash01(seed, i, kSaltAu);
      if (derived.cellCuPpm[i] > geo.hydroCuThresholdPpm || derived.cellAuPpm[i] > geo.hydroAuThresholdPpm)
        derived.cellSourceLith[i] = "HydrothermalVein";

      // Top-2 extended alteration / vein signatures (ID 1..8) for shader encoding.
      const std::string& lth = derived.cellSourceLith[i];
      double scores[9] = { 0.0 };
      const bool mafic = (lth == "Basaltic" || lth == "Gabbroic");
      const bool felsic = (lth == "Granitic" || lth == "Gneiss");
      const bool sed = (lth == "Sedimentary" || lth == "Limestone");
      const bool hydro = (lth == "HydrothermalVein" || lth == "Breccia");
      scores[1] = (mafic ? 0.62 : 0.14) * Hash01(seed, i, kSaltAltBase + 1);
      scores[2] = (felsic ? 0.56 : 0.08) * (cs.crustalAgeMyr > 350.0 ? 1.0 : 0.45) * Hash01(seed, i, kSaltAltBase + 2);
      scores[3] = (sed ? 0.60 : 0.06) * Hash01(seed, i, kSaltAltBase + 3);
      scores[4] = (lth == "Limestone" ? 0.72 : (sed ? 0.38 : 0.18)) * Hash01(seed, i, kSaltAltBase + 4);
      scores[5] = (hydro ? 0.68 : 0.10) * (cs.crustalAgeMyr < 220.0 ? 1.0 : 0.4) * Hash01(seed, i, kSaltAltBase + 5);
      scores[6] = (felsic ? 0.58 : 0.10) * elevN * Hash01(seed, i, kSaltAltBase + 6);
      scores[7] = (hydro || sed ? 0.62 : 0.14) * Hash01(seed, i, kSaltAltBase + 7);
      scores[8] = (mafic ? 0.64 : 0.18) * Hash01(seed, i, kSaltAltBase + 8);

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
  {
    RecomputePlanetLandforms(grid, surface, seed, *wg, derived);
    RebuildPlanetGeoEdifices(grid, surface, radiusMeters, seed, *wg, derived);
  }
  if (wg && !wg->biomeCompetition.rules.empty())
    RecomputePlanetBiomes(grid, surface, seed, *wg, derived);
  if (wg && !wg->floraRules.empty())
    RecomputePlanetFloraSuitability(grid, surface, seed, *wg, derived);

  derived.placedWonders.clear();
  derived.wonderCandidateCounts.clear();
  if (!wg || wg->wonders.empty())
  {
    RebuildPlanetSpatialIndices(derived);
    PopulatePlanetStructures(grid, surface, radiusMeters, horizontalScale, verticalScale, seed, wg, derived);
    return;
  }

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
      const double score = cs.elevationMeters * 0.001 + cs.dischargeM3S * 0.0005 + Hash01(seed ^ wdHash, i, kSaltWonderScore) * 2.5;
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
        const double score = std::clamp(cs.elevationMeters / 3000.0, 0.0, 2.0) + Hash01(seed ^ wdHash, i, kSaltWonderFallback) * 1.5;
        cands.push_back({ score, i });
      }
    }

    std::sort(cands.begin(), cands.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    int placed = 0;
    const double minAng = (wd.minSpacingKm * 1000.0) / std::max(kMinRadiusMeters, radiusMeters);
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

  if (static_cast<int>(raws.size()) < sp.minFallbackCandidates)
  {
    for (int i = 0; i < nCells && static_cast<int>(raws.size()) < sp.maxFallbackCandidates; i += std::max(1, nCells / 24))
    {
      const auto& cs = surface.cells[i];
      if (cs.waterDepthMeters > 0.0 || cs.elevationMeters > sp.fallbackMaxElevM)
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
  int idxSeq = 0;
  for (const auto& rs : raws)
  {
    if (static_cast<int>(derived.placedSettlements.size()) >= sp.maxPlacedSettlements)
      break;
    const auto dir = grid.Center(rs.cellId).normalized();
    bool bad = false;
    for (const auto& pw : derived.placedWonders)
      if (std::acos(std::clamp(dir.dot(pw.sphereDir), -1.0, 1.0)) < sp.minWonderAngleRad)
      {
        bad = true;
        break;
      }
    if (bad)
      continue;
    for (const auto& prev : derived.placedSettlements)
      if (std::acos(std::clamp(dir.dot(prev.sphereDir), -1.0, 1.0)) < sp.minSettlementAngleRad)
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

    double padR = sp.villagePadRadiusM, skirtR = sp.villageSkirtM;
    if (stype == "port_city")
    {
      padR = sp.portPadRadiusM;
      skirtR = sp.portSkirtM;
    }
    else if (stype == "town")
    {
      padR = sp.townPadRadiusM;
      skirtR = sp.townSkirtM;
    }
    else if (stype == "village")
    {
      padR = sp.villagePadRadiusM;
      skirtR = sp.villageSkirtM;
    }
    else if (stype == "outpost")
    {
      padR = sp.outpostPadRadiusM;
      skirtR = sp.outpostSkirtM;
    }
    else if (stype == "tribe")
    {
      padR = sp.tribePadRadiusM;
      skirtR = sp.tribeSkirtM;
    }

    const auto& cs = surface.cells[rs.cellId];
    const double rawPlayY = cs.elevationMeters / vScaleSafe;
    const double targetY = std::clamp(rawPlayY, sp.minPlayableHeightM, sp.maxPlayableHeightM);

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

  RebuildPlanetSpatialIndices(derived);
  PopulatePlanetStructures(grid, surface, radiusMeters, horizontalScale, verticalScale, seed, wg, derived);
}
} // namespace Derivia::WorldGen
