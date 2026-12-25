#include "DeriviaCore/WorldGen/ChunkSampler.hpp"
#include "DeriviaCore/Geoscience/Terrain.hpp"
#include "DeriviaCore/Math/Noise.hpp"
#include "DeriviaCore/Math/Spatial/SpatialHashGrid.hpp"
#include "DeriviaCore/WorldGen/FloraDistribution.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numbers>
#include <utility>

namespace Derivia::WorldGen
{
namespace
{
constexpr double kGlobalWaterY = 0.0;
constexpr double kTwoPi = 2.0 * std::numbers::pi;
constexpr double kRadToDeg = 180.0 / std::numbers::pi;

/// Independent RNG salt masks separating terrain, hydrology, flora, outcrop, and wonder streams.
constexpr std::uint64_t kSaltRidge = 131ULL;
constexpr std::uint64_t kSaltBroad = 419ULL;
constexpr std::uint64_t kSaltKarst = 613ULL;
constexpr std::uint64_t kSaltMicro = 991ULL;
constexpr std::uint64_t kSaltRiverWarpX = 0x51A7ULL;
constexpr std::uint64_t kSaltRiverWarpZ = 0x9C3DULL;
constexpr std::uint64_t kSaltStandNoise = 503ULL;
constexpr std::uint64_t kSaltRoadSegment = 0x9E3779B97F4A7C15ULL;
constexpr std::uint64_t kSaltOutcropPick = 0x51A7ULL;
constexpr std::uint64_t kSaltOutcropAlt = 0x9E37ULL;
constexpr std::uint64_t kSaltOutcropCluster = 0xB7E15162ULL;
constexpr std::uint64_t kSaltWonderStruct = 0xA5A51234ULL;
constexpr std::uint64_t kSaltWonderOre = 0xB7B75678ULL;
constexpr std::uint64_t kSaltWonderProp = 0xC9C99012ULL;
constexpr std::uint64_t kSaltClusterHashX = 83492791ULL;
constexpr std::uint64_t kSaltClusterHashZ = 2971215073ULL;
constexpr double kMinSnowlineWeightDist = 0.0025;
constexpr double kSnowlineWeightEpsilon = 1.0e-4;
constexpr double kSnowlineRefTempC = 0.5;
constexpr double kMaxValidEqSnowlineM = 12000.0;

const WorldGenTuning& DefaultTuning()
{
  static const WorldGenTuning kDefault{};
  return kDefault;
}

bool IsClutteredRandomProp(const std::string& pid, const ChunkSpawnTuning& cs)
{
  for (const auto& sub : cs.clutteredPropSubstrings)
  {
    if (pid.find(sub) != std::string::npos)
      return true;
  }
  return false;
}
} // namespace

BlendedStrategy EvaluateBlendedStrategy(const Math::SurfaceGrid& grid,
                                        const Geo::PlanetarySurface& surface,
                                        const std::vector<Geo::BiosphereCellState>* bioCells,
                                        const std::vector<TerrainRule>& rules,
                                        const Math::Vec& dirUnit,
                                        int* outCell)
{
  const int centerCell = grid.Locate(dirUnit);
  if (outCell)
    *outCell = centerCell;

  std::vector<std::pair<int, double>> weights;
  double sumW = 0.0;
  auto pushCell = [&](int c)
  {
    const double d = std::max(0.0025, (grid.Center(c) - dirUnit).norm());
    const double w = 1.0 / (d * d * d + 1e-4);
    weights.push_back({ c, w });
    sumW += w;
  };
  pushCell(centerCell);
  for (int nb : grid.Neighbors(centerCell))
    pushCell(nb);

  BlendedStrategy out{};
  out.ridgeWeight = 0;
  out.ridgePower = 0;
  out.terraceStrength = 0;
  out.terraceStepM = 0;
  out.mesaPower = 0;
  out.canyonDepthM = 0;
  out.karstWeight = 0;
  out.glacierCarve = 0;
  out.valleyFlatness = 0;
  out.reliefAmpM = 0;
  out.snowlineM = 0;
  out.surfaceR = out.surfaceG = out.surfaceB = 0;
  out.rockR = out.rockG = out.rockB = 0;
  out.cliffR = out.cliffG = out.cliffB = 0;
  out.snowR = out.snowG = out.snowB = 0;
  out.shoreR = out.shoreG = out.shoreB = 0;
  out.pineDensity = out.broadleafDensity = out.boulderDensity = out.crystalDensity = 0;

  double bestW = -1.0;
  for (const auto& [c, rawW] : weights)
  {
    const double w = rawW / std::max(1e-9, sumW);
    const auto& cs = surface.cells[c];
    const std::string bioId = (bioCells && c < static_cast<int>(bioCells->size())) ? (*bioCells)[c].biomeId : "";
    const auto& r = MatchTerrainRule(rules, cs, bioId, CellLithologyGuess(cs));
    if (c == centerCell || w > bestW)
    {
      bestW = (c == centerCell) ? 10.0 : w;
      out.id = r.id;
      out.name = r.name;
      out.crystalKind = r.crystalKind;
    }
    out.ridgeWeight += w * r.ridgeWeight;
    out.ridgePower += w * r.ridgePower;
    out.terraceStrength += w * r.terraceStrength;
    out.terraceStepM += w * r.terraceStepM;
    out.mesaPower += w * r.mesaPower;
    out.canyonDepthM += w * r.canyonDepthM;
    out.karstWeight += w * r.karstWeight;
    out.glacierCarve += w * r.glacierCarve;
    out.valleyFlatness += w * r.valleyFlatness;
    out.reliefAmpM += w * r.reliefAmpM;
    out.snowlineM += w * r.snowlineM;

    out.surfaceR += static_cast<float>(w * r.surfaceR);
    out.surfaceG += static_cast<float>(w * r.surfaceG);
    out.surfaceB += static_cast<float>(w * r.surfaceB);
    out.rockR += static_cast<float>(w * r.rockR);
    out.rockG += static_cast<float>(w * r.rockG);
    out.rockB += static_cast<float>(w * r.rockB);
    out.cliffR += static_cast<float>(w * r.cliffR);
    out.cliffG += static_cast<float>(w * r.cliffG);
    out.cliffB += static_cast<float>(w * r.cliffB);
    out.snowR += static_cast<float>(w * r.snowR);
    out.snowG += static_cast<float>(w * r.snowG);
    out.snowB += static_cast<float>(w * r.snowB);
    out.shoreR += static_cast<float>(w * r.shoreR);
    out.shoreG += static_cast<float>(w * r.shoreG);
    out.shoreB += static_cast<float>(w * r.shoreB);

    out.pineDensity += w * r.pineDensity;
    out.broadleafDensity += w * r.broadleafDensity;
    out.boulderDensity += w * r.boulderDensity;
    out.crystalDensity += w * r.crystalDensity;
  }
  return out;
}

double ComputeBlendedSnowlineM(const WorldTerrainContext& ctx, const Math::Vec& dirUnit, int centerCell)
{
  const auto& grid = *ctx.grid;
  const auto& surface = *ctx.surface;
  const auto& ts = (ctx.worldgen ? ctx.worldgen->tuning : DefaultTuning()).terrainSynthesis;
  double sumW = 0.0;
  double sumSnow = 0.0;
  auto pushCell = [&](int c)
  {
    if (c < 0 || c >= static_cast<int>(surface.cells.size()))
      return;
    const double d = std::max(kMinSnowlineWeightDist, (grid.Center(c) - dirUnit).norm());
    const double w = 1.0 / (d * d * d + kSnowlineWeightEpsilon);
    const auto& cs = surface.cells[c];
    double cellSnowM = cs.elevationMeters + (cs.temperatureC - kSnowlineRefTempC) / ts.troposphericLapseRateCPerM;
    if (ctx.eqSnowlineM && c < static_cast<int>(ctx.eqSnowlineM->size()))
    {
      const double eqVal = (*ctx.eqSnowlineM)[c];
      if (std::isfinite(eqVal) && eqVal > 0.0 && eqVal < kMaxValidEqSnowlineM)
        cellSnowM = eqVal;
    }
    cellSnowM = std::clamp(cellSnowM, 0.0, ts.snowlineMaxM);
    sumW += w;
    sumSnow += w * cellSnowM;
  };
  pushCell(centerCell);
  for (int nb : grid.Neighbors(centerCell))
    pushCell(nb);
  return sumW > 0.0 ? (sumSnow / sumW) : ts.snowlineFallbackM;
}

namespace
{
struct SmoothCellWeight
{
  int cell = 0;
  double weight = 0.0;
};

struct SmoothCellBlendSet
{
  int dominantCell = 0;
  int count = 0;
  std::array<SmoothCellWeight, 24> entries{};
};

/// Compute C1-smooth, compactly supported 2-ring spherical Soft-Voronoi weights with subtle organic 3D ecotone warp.
SmoothCellBlendSet ComputeSmoothCellWeights(const Math::SurfaceGrid& grid, const Math::Vec& dirUnit, double playableRadiusM, std::uint64_t seed)
{
  SmoothCellBlendSet out{};
  const int nCells = grid.Size();
  if (nCells <= 0)
    return out;

  const double safeR = std::max(1000.0, playableRadiusM);
  const double meanSpacingRad = std::sqrt(4.0 * std::numbers::pi / static_cast<double>(nCells));
  // Characteristic Soft-Voronoi decay scale (~165 m on playable world -> ~680 m smooth foothill/ecotone transition belt).
  const double tauRad = std::clamp(165.0 / safeR, meanSpacingRad * 0.014, meanSpacingRad * 0.11);

  // Continuous 3D spherical FBM domain warp (~90 m) so landform/biome borders follow organic terrain contours instead of straight polygons.
  Math::FractalParameters warpFp{};
  warpFp.octaves = 2;
  warpFp.frequency = 1.0;
  warpFp.lacunarity = 2.05;
  warpFp.gain = 0.5;
  const double warpAmp = tauRad * 0.55;
  const Math::Vec p3 = dirUnit * 34.0;
  const Math::Vec warpVec(Math::Fbm3D(p3 + Math::Vec(11.3, -7.1, 5.9), seed ^ 0x51A7ULL, warpFp),
                          Math::Fbm3D(p3 + Math::Vec(-19.7, 13.4, -8.3), seed ^ 0x73B9ULL, warpFp),
                          Math::Fbm3D(p3 + Math::Vec(6.1, 23.8, -15.2), seed ^ 0x95C3ULL, warpFp));
  const Math::Vec uWarp = (dirUnit + warpVec * warpAmp).normalized();

  const int home = std::clamp(grid.Locate(uWarp), 0, nCells - 1);
  out.dominantCell = home;

  std::array<int, 32> cands{};
  int nCands = 0;
  auto pushCand = [&](int c)
  {
    if (c < 0 || c >= nCells || nCands >= static_cast<int>(cands.size()))
      return;
    for (int i = 0; i < nCands; ++i)
      if (cands[i] == c)
        return;
    cands[nCands++] = c;
  };
  pushCand(home);
  for (int nb1 : grid.Neighbors(home))
    pushCand(nb1);
  const int oneRingEnd = nCands;
  for (int i = 1; i < oneRingEnd; ++i)
    for (int nb2 : grid.Neighbors(cands[i]))
      pushCand(nb2);

  std::array<double, 32> arcs{};
  double minArc = 1.0e9;
  for (int i = 0; i < nCands; ++i)
  {
    const double d = std::acos(std::clamp(uWarp.dot(grid.Center(cands[i]).normalized()), -1.0, 1.0));
    arcs[i] = d;
    if (d < minArc)
      minArc = d;
  }

  std::array<double, 32> rawExp{};
  double expSum = 0.0;
  for (int i = 0; i < nCands; ++i)
  {
    const double rel = (arcs[i] - minArc) / std::max(1.0e-7, tauRad);
    const double e = (rel < 14.0) ? std::exp(-rel) : 0.0;
    rawExp[i] = e;
    expSum += e;
  }
  if (expSum <= 1.0e-12)
  {
    out.count = 1;
    out.entries[0] = { home, 1.0 };
    return out;
  }

  // Smooth C1 cubic truncation on [0.015, 0.985]: exact 0 outside transition belt, exact 1 in cell interiors, C1 everywhere.
  constexpr double kCut = 0.015;
  constexpr double kSpan = 1.0 - 2.0 * kCut;
  double smoothSum = 0.0;
  int bestCell = home;
  double bestW = -1.0;
  for (int i = 0; i < nCands; ++i)
  {
    const double p = rawExp[i] / expSum;
    if (p <= kCut)
      continue;
    const double t = std::clamp((p - kCut) / kSpan, 0.0, 1.0);
    const double g = t * t * (3.0 - 2.0 * t);
    if (g <= 1.0e-6 || out.count >= static_cast<int>(out.entries.size()))
      continue;
    out.entries[out.count++] = { cands[i], g };
    smoothSum += g;
    if (g > bestW)
    {
      bestW = g;
      bestCell = cands[i];
    }
  }
  if (out.count == 0 || smoothSum <= 1.0e-12)
  {
    out.count = 1;
    out.entries[0] = { home, 1.0 };
    out.dominantCell = home;
    return out;
  }
  for (int i = 0; i < out.count; ++i)
    out.entries[i].weight /= smoothSum;
  out.dominantCell = bestCell;
  return out;
}

int ResolveCellPrimaryLandformRule(const Math::SurfaceGrid& grid,
                                   const Geo::PlanetarySurface& surface,
                                   const WorldGenCatalogs& wg,
                                   const PlanetDerivedData* drv,
                                   const Geo::CellSurface& cs,
                                   const std::string& srcLith,
                                   double cellWeathering01,
                                   double coastalDist01,
                                   int cell,
                                   const Math::Vec& dirUnit,
                                   std::uint64_t regionSeed)
{
  const int nRules = static_cast<int>(wg.competition.rules.size());
  if (nRules <= 0)
    return -1;
  int pIdx = -1;
  if (drv && cell >= 0 && cell < static_cast<int>(drv->cellLandformPrimary.size()))
  {
    pIdx = drv->cellLandformPrimary[cell];
    if (pIdx < 0)
    {
      // Nearshore ocean cell: inherit closest 1-ring coastal land neighbor's landform so shoreline/stacks stay continuous.
      double bestDot = -2.0;
      int bestLandNb = -1;
      for (int nb : grid.Neighbors(cell))
      {
        if (nb >= 0 && nb < static_cast<int>(drv->cellLandformPrimary.size()) && drv->cellLandformPrimary[nb] >= 0)
        {
          const double dDot = dirUnit.dot(grid.Center(nb).normalized());
          if (dDot > bestDot)
          {
            bestDot = dDot;
            bestLandNb = nb;
          }
        }
      }
      if (bestLandNb >= 0)
        pIdx = drv->cellLandformPrimary[bestLandNb];
    }
  }
  if (pIdx < 0 || pIdx >= nRules)
  {
    const auto comp = ComputeSingleCellCompetition(
      wg.competition, cs.temperatureC, cs.precipitationMetersYr, cs.elevationMeters, srcLith, cellWeathering01, coastalDist01, dirUnit, regionSeed, false);
    pIdx = comp.primaryRuleIdx;
  }
  return (pIdx >= 0 && pIdx < nRules) ? pIdx : -1;
}

const BiomeDef* ResolveCellPrimaryBiome(const WorldGenCatalogs& wg, const PlanetDerivedData* drv, const Geo::CellSurface& cs, int cell)
{
  if (drv && cell >= 0 && cell < static_cast<int>(drv->cellBiomePrimary.size()))
  {
    const int bRule = drv->cellBiomePrimary[cell];
    if (bRule >= 0 && bRule < static_cast<int>(wg.biomeCompetition.rules.size()))
    {
      if (const auto* bm = FindBiomeById(wg, wg.biomeCompetition.rules[bRule].landformId))
        return bm;
    }
  }
  return MatchWorldgenBiome(wg, cs);
}

/// Compute chunk-invariant cross-channel valley-floor datum H_floor(wx, wz) over an anisotropic elliptical
/// neighborhood aligned with river flow (R_cross <= 60 m across banks, R_along <= 44 m along channel).
/// Clamps each sample to hydraulicCapY first and applies a bounded-dynamic-range soft-min (floor 0.12 -> max
/// weight ratio 8.3x) over C1-smooth radial weights (reaching exact 0 at the stencil edge):
///   - Locks onto the true valley / canyon / floodplain floor (NEVER dragged up onto high dry canyon rims!)
///   - Strictly <= surrounding dry plains & lowered basins (ZERO floating aqueduct water!)
///   - Smooth across 42 m vertical fault scarps & confluences (ZERO step discontinuity!)
///   - Bit-exact 0.000000 m continuity across chunk boundaries!
double ComputeLocalBankFloorY(const std::vector<double>& preHydroHeights,
                              const std::vector<SampleDetail>& pDets,
                              int pStride,
                              int pRes,
                              int ixP,
                              int izP,
                              double step,
                              double vScale,
                              int bankRadCells,
                              double hydraulicCapY)
{
  const SampleDetail& centerDet = pDets[static_cast<size_t>(izP * pStride + ixP)];
  double fx = static_cast<double>(centerDet.riverFlowX);
  double fz = static_cast<double>(centerDet.riverFlowZ);
  const double fLen = std::hypot(fx, fz);
  if (fLen > 1.0e-4)
  {
    fx /= fLen;
    fz /= fLen;
  }
  else
  {
    fx = 1.0;
    fz = 0.0;
  }
  const double nx = -fz;
  const double nz = fx;
  const double vNorm = 5.0 / std::max(1.0, vScale);
  const int rad = std::max(1, bankRadCells);
  const double maxSpanR = static_cast<double>(rad) * step;
  const double effCrossR = std::max(step * 1.05, std::min(60.0, maxSpanR));
  const double effAlongR = std::max(step * 1.05, std::min(44.0, maxSpanR));

  double minAllH = 1.0e18;
  bool hasAny = false;
  for (int oz = -rad; oz <= rad; ++oz)
  {
    const int nzP = izP + oz;
    if (nzP < 0 || nzP > pRes)
      continue;
    const double dz = static_cast<double>(oz) * step;
    for (int ox = -rad; ox <= rad; ++ox)
    {
      const int nxP = ixP + ox;
      if (nxP < 0 || nxP > pRes)
        continue;
      const double dx = static_cast<double>(ox) * step;
      const double uAlong = (dx * fx + dz * fz) / effAlongR;
      const double uCross = (dx * nx + dz * nz) / effCrossR;
      if (uAlong * uAlong + uCross * uCross >= 1.0)
        continue;
      const size_t nbIdx = static_cast<size_t>(nzP * pStride + nxP);
      const double nbH = std::min(std::max(0.0, preHydroHeights[nbIdx]), hydraulicCapY);
      minAllH = std::min(minAllH, nbH);
      hasAny = true;
    }
  }
  if (!hasAny)
    return 1.0e9;
  // Fast-path: if every neighbor in the valley stencil is >= hydraulicCapY (hills, Rift cliffs, gorges),
  // the capped average is identically hydraulicCapY — skip the 2nd Boltzmann pass completely!
  if (minAllH >= hydraulicCapY - 1.0e-4)
    return hydraulicCapY;

  // Bounded-dynamic-range soft-min (floor 0.30 -> max weight ratio 3.3x) locks cleanly onto lowered
  // valley floors & lower banks while keeping cascades C1-smooth across 42 m vertical fault scarps!
  const double tauAll = 8.0 * vNorm;
  double allSumW = 0.0;
  double allSumH = 0.0;
  for (int oz = -rad; oz <= rad; ++oz)
  {
    const int nzP = izP + oz;
    if (nzP < 0 || nzP > pRes)
      continue;
    const double dz = static_cast<double>(oz) * step;
    for (int ox = -rad; ox <= rad; ++ox)
    {
      const int nxP = ixP + ox;
      if (nxP < 0 || nxP > pRes)
        continue;
      const double dx = static_cast<double>(ox) * step;
      const double uAlong = (dx * fx + dz * fz) / effAlongR;
      const double uCross = (dx * nx + dz * nz) / effCrossR;
      const double r2 = uAlong * uAlong + uCross * uCross;
      if (r2 >= 1.0)
        continue;
      const double radW = (1.0 - r2) * (1.0 - r2);
      const size_t nbIdx = static_cast<size_t>(nzP * pStride + nxP);
      const double nbH = std::min(std::max(0.0, preHydroHeights[nbIdx]), hydraulicCapY);
      const double wA = radW * (0.30 + 0.70 * std::exp(-std::clamp((nbH - minAllH) / tauAll, 0.0, 10.0)));
      allSumW += wA;
      allSumH += wA * nbH;
    }
  }
  return (allSumW > 1.0e-9) ? (allSumH / allSumW) : minAllH;
}

/// Authoritative post-terrain hydrology carving (Great Lakes + forced monotonic coastal rivers/estuaries)
/// and physical cryosphere freezing pass shared bit-for-bit by BuildChunkData and SampleAuthoritativeSurface.
void ApplyPostTerrainHydrologyAndCryosphere(SampleDetail& det,
                                            const HydrologyTuning& hydroT,
                                            double vScale,
                                            double wx,
                                            double wz,
                                            std::uint64_t regionSeed,
                                            float microPondMask,
                                            double localSlopeDeg,
                                            double& ioHeight,
                                            float& ioRiverMask,
                                            float& outIceMask,
                                            float& outLocalTempC,
                                            double localBankFloorY = 1.0e9,
                                            double localMinNbH = 1.0e9)
{
  const double vNorm = 5.0 / std::max(1.0, vScale);
  double hCur = ioHeight;

  // Altitude-lapsed local temperature at the actual synthesized terrain height
  const double actualElevM = hCur * vScale;
  const double extraAltM = std::max(0.0, actualElevM - std::max(0.0, det.macroElevM));
  const double localTempC = static_cast<double>(det.localTempC) - 0.0065 * extraAltM + det.microTempOffsetC;
  outLocalTempC = static_cast<float>(localTempC);

  // Suppress tiny high-altitude frozen headwater streams above snowline/sub-zero alpine summits
  const bool suppressHighRiver = (localTempC < -2.2 && actualElevM > std::max(2200.0, det.snowlineSimM + 100.0) && det.riverOrder <= 2 && det.riverDischargeM3S < 350.0f);

  constexpr double kNoWaterY = -1.0e9;
  double wSurface = kNoWaterY;
  WaterBodyType wType = WaterBodyType::None;
  float flowVX = 0.0f;
  float flowVZ = 0.0f;
  float salinity = 0.0f;
  float turbidity = 0.22f;

  // Track lake/pond coverage BEFORE rivers so rivers entering lakes merge seamlessly with ZERO parallel levee dikes!
  double lakePondBlend = 0.0;
  double lakePondY = kNoWaterY;

  // 1) Lakes, Great Lakes & Caldera Lakes: strictly horizontal W = lakeWaterY intersecting 3D basin walls (0.00% bank climb!)
  if (!det.isOcean && det.wonderBlend <= 0.35f && det.settlementPadBlend <= 0.65f && det.lakeWaterY > -1.0e5 && det.lakeMask > 0.14f)
  {
    const double lakeEnvRaw = std::clamp((static_cast<double>(det.lakeMask) - 0.14) / 0.44, 0.0, 1.0);
    const double lakeEnv = lakeEnvRaw * lakeEnvRaw * (3.0 - 2.0 * lakeEnvRaw);
    // Gently deepen interior lake basin while preserving steep natural shorelines above lakeWaterY
    if (hCur < det.lakeWaterY + 2.5 * vNorm)
    {
      const double bedTarget = std::min(hCur, det.lakeWaterY - (2.4 + 2.0 * lakeEnv) * vNorm);
      const double inLake = std::clamp((det.lakeWaterY - hCur + 1.5 * vNorm) / (4.5 * vNorm), 0.0, 1.0) * lakeEnv;
      const double s = inLake * inLake * (3.0 - 2.0 * inLake);
      hCur = hCur * (1.0 - s) + bedTarget * s;
    }
    if (det.lakeWaterY > wSurface)
    {
      wSurface = det.lakeWaterY;
      wType = WaterBodyType::Lake;
      salinity = 0.0f;
      turbidity = 0.16f;
    }
    lakePondBlend = std::max(lakePondBlend, lakeEnv);
    lakePondY = std::max(lakePondY, det.lakeWaterY);
  }

  // 1b) Endorheic basin lakes run BEFORE rivers so trunk rivers entering an endorheic lake merge seamlessly
  //     without parallel Suez-Canal dikes. Small local ponds / marshes / braided creeks run AFTER valley carving
  //     (Step 3 below) so they never disable gorgeCeil and never stick up on +5 m pedestals above a carved valley!
  const double rawRiverMaskPre = suppressHighRiver ? 0.0 : static_cast<double>(det.riverMask);
  const double estDropPre = 1.0 - std::clamp((det.macroElevM - 8.0) / 210.0, 0.0, 1.0);
  const double estSmoothPre = estDropPre * estDropPre * (3.0 - 2.0 * estDropPre);
  const double macroPlayYPre = std::max(0.0, det.macroElevM / vScale);
  double effRiverYPre = std::max(0.0, std::min(det.riverWaterY, macroPlayYPre * (1.0 - estSmoothPre)) * (1.0 - estSmoothPre * 0.96));
  if (localBankFloorY < 1.0e8 && !det.isOcean)
    effRiverYPre = std::max(0.0, std::min(effRiverYPre, localBankFloorY - 0.55 * vNorm));
  const bool canyonFloorMismatch = (det.valleyMask > 0.08f && std::abs(hCur - effRiverYPre) > 6.0 * vNorm);
  const bool isEndorheicLake = (det.landformId == "endorheic_lake_basin" && microPondMask > 0.65f);
  if (!suppressHighRiver && !det.isOcean && isEndorheicLake && !canyonFloorMismatch && localSlopeDeg < 7.5 && hCur > 0.35 * vNorm && det.macroElevM > 25.0
      && det.wonderBlend <= 0.35f && det.settlementPadBlend <= 0.65f)
  {
    const double slopeFade = 1.0 - std::clamp((localSlopeDeg - 4.0) / 3.5, 0.0, 1.0);
    const double pT = std::clamp((static_cast<double>(microPondMask) - 0.62) / 0.28, 0.0, 1.0) * slopeFade;
    const double smoothP = pT * pT * (3.0 - 2.0 * pT);
    if (smoothP > 0.02)
    {
      const double pondBedDrop = (1.15 * vNorm) * smoothP;
      const double pondSurfY = std::max(hCur + 0.20 * vNorm, effRiverYPre - 0.35 * vNorm);
      hCur -= pondBedDrop;
      if (wSurface <= kNoWaterY + 1.0)
      {
        wSurface = pondSurfY;
        wType = WaterBodyType::Lake;
        salinity = 0.0f;
        turbidity = 0.22f;
      }
      lakePondBlend = std::max(lakePondBlend, smoothP);
      if (lakePondY <= kNoWaterY + 1.0)
        lakePondY = pondSurfY;
    }
  }

  // 2) Dual-Surface Volumetric Hydrology (DSVH) for Trunk & Tributary Rivers:
  //    Obstacle-proof Rosgen U/V bed conditioning + strictly cross-sectionally horizontal free-surface W(s)
  //    (W NEVER depends on pointwise terrain height hCur, making cliff-climbing water curtains impossible!).
  const double rawRiverMask = suppressHighRiver ? 0.0 : static_cast<double>(det.riverMask);
  double estSmooth = 0.0;
  if (!suppressHighRiver && (det.valleyMask > 0.03f || rawRiverMask > 0.02) && det.wonderBlend <= 0.35f && det.settlementPadBlend <= 0.65f && det.macroElevM > -110.0)
  {
    const double dischBoost = std::clamp(std::log10(std::max(10.0, static_cast<double>(det.riverDischargeM3S))) / 4.5, 0.35, 1.35);
    const double orderDepthBoost = 0.80 + 0.18 * static_cast<double>(std::clamp(det.riverOrder, 1, 6));
    const double channelDepth = (hydroT.channelBaseDepthM + hydroT.channelDischargeDepthM * dischBoost) * vNorm * orderDepthBoost;
    const double estDrop = 1.0 - std::clamp((det.macroElevM - 8.0) / 210.0, 0.0, 1.0);
    estSmooth = estDrop * estDrop * (3.0 - 2.0 * estDrop);
    // Flat sea-level coastal plains (deltas, lagoons, tidal flats) blend C1-smoothly across Soft-Voronoi borders!
    double coastalFlatW = 0.0;
    for (int m = 0; m < det.landformBlendCount; ++m)
    {
      const std::string& lfIdB = det.landformBlends[m].landformId;
      if (lfIdB == "river_delta" || lfIdB == "barrier_lagoon" || lfIdB == "tidal_flat_mangrove")
        coastalFlatW += det.landformBlends[m].weight;
    }
    coastalFlatW = std::clamp(coastalFlatW, 0.0, 1.0);
    const double sCoastFlat = coastalFlatW * coastalFlatW * (3.0 - 2.0 * coastalFlatW);
    estSmooth = std::max(estSmooth, 0.96 * sCoastFlat);
    const double macroPlayY = std::max(0.0, det.macroElevM / vScale);
    // Monotonic hydraulic grade line clamped strictly below the cross-channel dry-bank datum H_bank(s)
    // and tapering smoothly to 0.0 m at the ocean mouth:
    //   - On lowered plains/canyons/wetlands/peneplains: water sits cleanly incised BELOW both banks (ZERO floating water!)
    //   - On Rift cliffs / Yardang ridges / mountain gorges: hydraulic grade wins and carves obstacle-proof canyons (0% bank climb!)
    const double hydraulicWaterY = std::max(0.0, std::min(det.riverWaterY, macroPlayY * (1.0 - estSmooth)) * (1.0 - estSmooth * 0.96));
    const double bankCappedY = (localBankFloorY < 1.0e8 && !det.isOcean) ? std::max(0.0, localBankFloorY - 0.55 * vNorm) : hydraulicWaterY;
    const double effWaterY = std::min(hydraulicWaterY, bankCappedY);
    const double dryLandGate = 1.0 - std::clamp(lakePondBlend * 1.4, 0.0, 1.0);

    // 2a) Gorge / valley flare OUTSIDE wetted channel: carves authentic canyon walls through Rift cliffs, Yardang ridges,
    //     AND coastal beach dunes/spits sticking above sea level (hCur > -0.2), while never raising dikes inside lakes!
    if ((!det.isOcean || hCur > -0.2) && det.valleyMask > 0.03f && dryLandGate > 0.02)
    {
      const double vT = std::clamp((static_cast<double>(det.valleyMask) - 0.03) / 0.55, 0.0, 1.0);
      const double smoothV = vT * vT * (3.0 - 2.0 * vT) * dryLandGate;
      const double uOut = 1.0 - vT * vT * (3.0 - 2.0 * vT);
      // Canyon rim ceiling rises gently near floodplain and flares up to +58 m on outer rift/yardang walls
      const double gorgeCeil = effWaterY + (0.45 * vNorm) * (1.0 - estSmooth * 0.85) + std::pow(uOut, 1.65) * (54.0 * vNorm);
      if (hCur > gorgeCeil)
        hCur = hCur * (1.0 - smoothV) + gorgeCeil * smoothV;
    }

    // 2b) Purely-incising obstacle-proof Rosgen U/V parabolic channel bed STRICTLY BELOW effWaterY:
    //     NEVER raises artificial Roman-aqueduct embankments or lifted bed walls above lower floodplains!
    constexpr double kChannelEdgeMask = 0.20;
    if (rawRiverMask > 0.04)
    {
      const double targetRiverW = (lakePondBlend > 0.10 && lakePondY > kNoWaterY + 1.0) ? (effWaterY * (1.0 - lakePondBlend) + lakePondY * lakePondBlend) : effWaterY;
      const double chanT = std::clamp((rawRiverMask - kChannelEdgeMask) / (1.0 - kChannelEdgeMask), 0.0, 1.0);
      if (chanT > 0.0)
      {
        // rn = 0 at thalweg centerline, rn = 1 at wetted bank edge
        const double rn = 1.0 - chanT;
        const double rosgenProf = std::pow(std::clamp(1.0 - rn * rn, 0.0, 1.0), 1.10);
        const double targetDepth = std::max(1.35 * vNorm, channelDepth) * rosgenProf;
        const double inlandBed = targetRiverW - targetDepth;
        const double coastBed = -(2.8 * vNorm) * rosgenProf - 0.45 * vNorm;
        // C1-smooth transition from inland bed to submarine estuary bed (no hard ternary snap at 0.6 m or isOcean!)
        const double lowWaterBlend = 1.0 - std::clamp(targetRiverW / (1.4 * vNorm), 0.0, 1.0);
        const double oceanFade = std::clamp((-det.macroElevM) / 24.0, 0.0, 1.0);
        const double coastBlend = std::clamp(std::max(estSmooth, std::max(lowWaterBlend * lowWaterBlend * (3.0 - 2.0 * lowWaterBlend), oceanFade)), 0.0, 1.0);
        const double bedCeil = inlandBed * (1.0 - coastBlend) + coastBed * coastBlend;
        // Purely downward incision guarantees no Rift wall, Yardang bump, or beach dune can dam the river,
        // while NEVER lifting a lowered riverbed up into an elevated aqueduct!
        hCur = std::min(hCur, bedCeil);
      }
      else if (lakePondBlend >= 0.12 && lakePondY > kNoWaterY + 1.0)
      {
        // Inside a lake/pond: NEVER build a dry bank shoulder / Suez-Canal dike! Keep underwater bed smoothly submerged.
        const double subBed = std::min(lakePondY, targetRiverW) - (0.95 * vNorm);
        hCur = std::min(hCur, subBed);
      }
      else
      {
        // Purely downward dry-land bank bevel tapering from rising terrain into channel edge (NEVER lifts low plains!)
        const double shT = std::clamp((rawRiverMask - 0.04) / (kChannelEdgeMask - 0.04), 0.0, 1.0);
        const double smoothSh = shT * shT * (3.0 - 2.0 * shT);
        const double bankCeil = effWaterY + (1.35 - 1.15 * smoothSh) * vNorm * (1.0 - estSmooth * 0.88);
        if (hCur > bankCeil)
          hCur = hCur * (1.0 - smoothSh * 0.78) + bankCeil * (smoothSh * 0.78);
      }

      // Estuary micro-speckle & coastal sandbar clearance: force clean sub-sea-level mouth all the way into ocean!
      if (estSmooth > 0.35 && rawRiverMask > 0.14 && hCur < 1.8 * vNorm && hCur > -1.8 * vNorm)
      {
        const double clearT = std::clamp((estSmooth - 0.35) / 0.45, 0.0, 1.0) * std::clamp((rawRiverMask - 0.14) / 0.22, 0.0, 1.0);
        const double sC = clearT * clearT * (3.0 - 2.0 * clearT);
        hCur = hCur * (1.0 - sC) + (-1.85 * vNorm) * sC;
      }

      // Assign strictly horizontal cross-channel free-surface W_river (aligned cleanly to kChannelEdgeMask!)
      if (rawRiverMask >= kChannelEdgeMask)
      {
        const double finalRiverW = (lakePondBlend > 0.10 && lakePondY > kNoWaterY + 1.0) ? targetRiverW : effWaterY;
        if (finalRiverW > wSurface || lakePondBlend > 0.10)
        {
          wSurface = (wSurface > kNoWaterY + 1.0 && lakePondBlend > 0.10) ? (finalRiverW * (1.0 - lakePondBlend) + wSurface * lakePondBlend) : finalRiverW;
          if (lakePondBlend < 0.45)
            wType = WaterBodyType::River;
          // Manning-inspired flow speed along river tangent (slower in calm estuaries & lakes, faster in mountain gorges)
          const double flowSpd = std::clamp((0.65 + 0.42 * dischBoost) * (1.0 - 0.62 * estSmooth) * (1.0 - 0.72 * lakePondBlend), 0.12, 2.8);
          flowVX = det.riverFlowX * static_cast<float>(flowSpd);
          flowVZ = det.riverFlowZ * static_cast<float>(flowSpd);
          salinity = static_cast<float>(std::clamp(estSmooth * 0.88, 0.0, 0.92));
          turbidity = static_cast<float>(std::clamp((0.42 + 0.34 * dischBoost * (1.0 - 0.35 * estSmooth)) * (1.0 - 0.45 * lakePondBlend) + 0.20 * lakePondBlend, 0.16, 0.88));
        }
      }
    }
  }

  // 3) Local flat depression ponds, wetland marshes, glacial tarns & braided creeks (POST valley-carving!):
  //    Running AFTER gorgeCeil ensures ponds/creeks inside river valleys sit AT the carved valley floor elevation
  //    (never disabling gorgeCeil to leave +5 m floating pedestals!), and the convexity guard prevents hilltop ponds.
  if (!suppressHighRiver && !det.isOcean && !isEndorheicLake && wSurface <= kNoWaterY + 1.0 && microPondMask > 0.62f && rawRiverMask < 0.14 && localSlopeDeg < 7.5
      && hCur > 0.35 * vNorm && det.macroElevM > 25.0 && det.wonderBlend <= 0.35f && det.settlementPadBlend <= 0.65f)
  {
    const bool postValleyMismatch = (det.valleyMask > 0.08f && std::abs(hCur - effRiverYPre) > 6.0 * vNorm);
    const bool isConvexHilltop = (localMinNbH < 1.0e8 && hCur > localMinNbH + 0.35 * vNorm);
    const double riverPondGate = 1.0 - std::clamp((rawRiverMask - 0.04) / 0.10, 0.0, 1.0);
    if (!postValleyMismatch && !isConvexHilltop && riverPondGate > 0.02)
    {
      const double slopeFade = 1.0 - std::clamp((localSlopeDeg - 4.0) / 3.5, 0.0, 1.0);
      const double pT = std::clamp((static_cast<double>(microPondMask) - 0.62) / 0.28, 0.0, 1.0) * slopeFade * riverPondGate;
      const double smoothP = pT * pT * (3.0 - 2.0 * pT);
      if (smoothP > 0.02)
      {
        const double pondBedDrop = (1.15 * vNorm) * smoothP;
        const double rawPondSurfY = hCur + 0.20 * vNorm;
        const double pondSurfY = (localMinNbH < 1.0e8) ? std::min(rawPondSurfY, std::min(hCur, localMinNbH) + 0.12 * vNorm) : rawPondSurfY;
        hCur -= pondBedDrop;
        wSurface = pondSurfY;
        wType = (det.landformId.find("wetland") != std::string::npos || det.landformId.find("marsh") != std::string::npos || det.landformId.find("delta") != std::string::npos)
                  ? WaterBodyType::Marsh
                  : (det.landformId.find("lake") != std::string::npos ? WaterBodyType::Lake : WaterBodyType::Pond);
        salinity = 0.0f;
        turbidity = (wType == WaterBodyType::Marsh) ? 0.72f : 0.22f;
      }
    }
  }

  // 4) Global Ocean Free-Surface W = 0.0 m (always dominates below sea level & seamlessly absorbs estuaries)
  if (hCur < 0.0 || (det.isOcean && wSurface < 0.0))
  {
    if (0.0 >= wSurface)
    {
      wSurface = 0.0;
      const double depthBelowSea = std::max(0.0, -hCur);
      const float riverPlume = static_cast<float>(std::clamp(std::max(rawRiverMask, static_cast<double>(det.valleyMask) * 0.85), 0.0, 1.0));
      // Smooth estuarine salinity & turbidity transition as river mixes into open ocean!
      const float oceanSal = static_cast<float>(std::clamp(1.0 - riverPlume * std::exp(-depthBelowSea / 5.5) * 0.85, 0.12, 1.0));
      wType = (riverPlume > 0.35f && depthBelowSea < 4.5) ? WaterBodyType::River : WaterBodyType::Ocean;
      salinity = oceanSal;
      // Coral reefs & deep pelagic waters are crystal clear; estuary plumes & muddy shelves carry sediment
      const bool isCoral = (det.landformId == "coral_atoll_reef" || det.biomeId == "tropical_coral_shelf");
      const float baseOceanTurb = isCoral ? 0.06f : static_cast<float>(std::clamp(0.18 - depthBelowSea * 0.002, 0.07, 0.22));
      turbidity = std::clamp(baseOceanTurb + (1.0f - oceanSal) * 0.55f, 0.05f, 0.85f);
      if (riverPlume > 0.15f)
      {
        const float estSpd = static_cast<float>(0.45 * riverPlume * std::exp(-depthBelowSea / 6.0));
        flowVX = det.riverFlowX * estSpd;
        flowVZ = det.riverFlowZ * estSpd;
      }
    }
  }

  // Compute true 3D volumetric depth d(x,z) = max(0, W(x,z) - B(x,z))!
  double depthM = (wSurface > kNoWaterY + 1.0) ? std::max(0.0, wSurface - hCur) : 0.0;
  if (depthM <= 0.015)
  {
    depthM = 0.0;
    if (wType != WaterBodyType::Ocean && wType != WaterBodyType::River && wType != WaterBodyType::Lake)
      wSurface = kNoWaterY;
    if (depthM <= 0.0 && hCur > wSurface + 1.5)
      wType = WaterBodyType::None;
  }

  // 5) Physical Cryosphere Freezing Pass: sub-zero water bodies & polar sea freeze directly into walkable ice heightfield!
  double freeze01 = std::clamp((0.5 - localTempC) / 4.0, 0.0, 1.0);
  freeze01 = freeze01 * freeze01 * (3.0 - 2.0 * freeze01);
  if (det.iceThicknessM > 20.0f && localTempC < 0.0)
    freeze01 = std::max(freeze01, 0.88);

  float iceM = 0.0f;
  if (freeze01 > 0.18 && depthM > 0.01)
  {
    Math::FractalParameters iceFp{};
    iceFp.octaves = 2;
    iceFp.frequency = 1.0;
    const double hummock = 0.5 + 0.5 * Math::Fbm2D(wx * 0.014, wz * 0.014, regionSeed ^ 0x1CE5ULL, iceFp);
    if (wType == WaterBodyType::Ocean || wSurface <= 0.05)
    {
      const double seaIceT = std::clamp((freeze01 - 0.30) / 0.50, 0.0, 1.0);
      const double sIce = seaIceT * seaIceT * (3.0 - 2.0 * seaIceT);
      if (sIce > 0.01)
      {
        const double seaIceY = 0.25 + 0.65 * hummock;
        hCur = hCur * (1.0 - sIce) + seaIceY * sIce;
        iceM = std::max(iceM, static_cast<float>(sIce));
        depthM *= (1.0 - sIce);
        if (sIce > 0.55)
        {
          wSurface = kNoWaterY;
          depthM = 0.0;
          wType = WaterBodyType::None;
        }
      }
    }
    else
    {
      const double inlandIceT = std::clamp((freeze01 - 0.18) / 0.52, 0.0, 1.0);
      const double sInl = inlandIceT * inlandIceT * (3.0 - 2.0 * inlandIceT);
      const double frozenSurfY = std::max(hCur, wSurface + 0.14 + 0.22 * hummock);
      hCur = hCur * (1.0 - sInl) + frozenSurfY * sInl;
      iceM = std::max(iceM, static_cast<float>(std::clamp(sInl * 1.15, 0.0, 1.0)));
      depthM *= (1.0 - sInl);
      if (sInl > 0.55)
      {
        wSurface = kNoWaterY;
        depthM = 0.0;
        wType = WaterBodyType::None;
      }
    }
  }

  det.waterSurfaceY = wSurface;
  det.waterDepthM = static_cast<float>(depthM);
  det.waterSalinity01 = salinity;
  det.waterTurbidity01 = turbidity;
  det.waterFlowVelX = flowVX;
  det.waterFlowVelZ = flowVZ;
  det.waterType = static_cast<std::uint8_t>(wType);

  // Authoritative water mask strictly locked to TRUE volumetric depth (0.00% climbing on dry banks!)
  if (depthM > 0.02 && wType != WaterBodyType::Ocean)
    ioRiverMask = static_cast<float>(std::clamp(depthM / (0.75 * vNorm), 0.0, 1.0));
  else if (wType == WaterBodyType::Ocean && hCur < 0.0 && rawRiverMask > 0.15)
    ioRiverMask = static_cast<float>(std::clamp(rawRiverMask, 0.0, 1.0));
  else
    ioRiverMask = 0.0f;

  ioHeight = hCur;
  outIceMask = iceM;
}
} // namespace

std::array<float, 3> ComputeBiomeWaterTint(const std::string& biomeId, const std::string& landformId, double tempC, double precipM)
{
  auto toLower = [](std::string s)
  {
    for (char& ch : s)
      ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return s;
  };
  const std::string b = toLower(biomeId);
  const std::string l = toLower(landformId);
  auto has = [](const std::string& hay, const char* needle) { return hay.find(needle) != std::string::npos; };

  // Default temperate/coastal cerulean-teal harmonized with ocean shallow (0.10, 0.46, 0.68)
  float r = 0.11f;
  float g = 0.48f;
  float bl = 0.68f;

  if (has(b, "glaci") || has(b, "ice") || has(b, "polar") || has(b, "tundra") || has(b, "alpine") || has(l, "glaci") || has(l, "fjord") || has(l, "cirque"))
  {
    // Glacial rock-flour aquamarine-turquoise
    r = 0.18f;
    g = 0.61f;
    bl = 0.72f;
  }
  else if (has(b, "swamp") || has(b, "marsh") || has(b, "wetland") || has(b, "mangrove") || has(b, "bog") || has(b, "peat") || has(l, "delta") || has(l, "wetland"))
  {
    // Tannin-rich olive-teal wetland water
    r = 0.17f;
    g = 0.43f;
    bl = 0.38f;
  }
  else if (has(b, "rainforest") || has(b, "tropical") || has(b, "jungle") || has(b, "monsoon") || has(l, "karst"))
  {
    // Lush tropical emerald-jade river water
    r = 0.09f;
    g = 0.51f;
    bl = 0.49f;
  }
  else if (has(l, "volcan") || has(l, "caldera") || has(l, "geotherm"))
  {
    // Mineral-rich volcanic cyan-turquoise
    r = 0.14f;
    g = 0.57f;
    bl = 0.64f;
  }
  else if (has(b, "desert") || has(b, "arid") || has(b, "steppe") || has(b, "savanna") || has(l, "badland") || has(l, "canyon") || has(l, "braided") || has(l, "playa"))
  {
    // Mineral-silt jade-turquoise (glacial outwash / semi-arid sediment load)
    r = 0.19f;
    g = 0.51f;
    bl = 0.58f;
  }
  else if (has(b, "boreal") || has(b, "taiga"))
  {
    // Deep crisp boreal sapphire-teal
    r = 0.10f;
    g = 0.43f;
    bl = 0.64f;
  }
  else
  {
    // Smooth climate-driven fallback tinting when biome tags are generic
    if (tempC < 2.5)
    {
      const float t = static_cast<float>(std::clamp((2.5 - tempC) / 10.0, 0.0, 1.0));
      r = r * (1.0f - t) + 0.17f * t;
      g = g * (1.0f - t) + 0.59f * t;
      bl = bl * (1.0f - t) + 0.72f * t;
    }
    else if (precipM < 0.40)
    {
      const float t = static_cast<float>(std::clamp((0.40 - precipM) / 0.35, 0.0, 1.0));
      r = r * (1.0f - t) + 0.19f * t;
      g = g * (1.0f - t) + 0.50f * t;
      bl = bl * (1.0f - t) + 0.57f * t;
    }
    else if (tempC > 22.0 && precipM > 1.6)
    {
      const float t = static_cast<float>(std::clamp((tempC - 22.0) / 8.0, 0.0, 1.0));
      r = r * (1.0f - t) + 0.09f * t;
      g = g * (1.0f - t) + 0.51f * t;
      bl = bl * (1.0f - t) + 0.50f * t;
    }
  }
  return { r, g, bl };
}

SampleDetail SampleWorldSurface(const WorldTerrainContext& ctx, const TangentFrame& frame, double wx, double wz, double reliefScale, std::uint64_t regionSeed)
{
  const auto& grid = *ctx.grid;
  const auto& surface = *ctx.surface;
  const double radiusMeters = ctx.radiusMeters;
  const double vScale = std::max(1.0, ctx.verticalScale);
  const double vNorm = 5.0 / vScale;
  const auto* drv = ctx.derived;
  const WorldGenTuning& tuning = ctx.worldgen ? ctx.worldgen->tuning : DefaultTuning();
  const auto& geoT = tuning.geochemistry;
  const auto& hydroT = tuning.hydrology;
  const auto& tsT = tuning.terrainSynthesis;

  static const std::vector<TerrainRule> kEmptyRules;
  const auto& rules = ctx.rules ? *ctx.rules : kEmptyRules;

  SampleDetail out{};
  const Math::Vec dirUnit = LocalToSphereDir(frame, wx, wz);
  int rawCell = 0;
  const BlendedStrategy baseSt = EvaluateBlendedStrategy(grid, surface, ctx.bioCells, rules, dirUnit, &rawCell);
  const SmoothCellBlendSet cellBlend = ComputeSmoothCellWeights(grid, dirUnit, frame.playableRadiusM, regionSeed);
  const int cell = (cellBlend.count > 0) ? cellBlend.dominantCell : rawCell;
  out.cell = cell;
  out.strategy = baseSt;

  auto computeCellWeathering = [&](int cid, const Geo::CellSurface& cSurf) -> double
  {
    if (drv && cid >= 0 && cid < static_cast<int>(drv->cellWeathering.size()))
      return drv->cellWeathering[cid];
    return std::clamp(geoT.weatheringBase + std::clamp(cSurf.precipitationMetersYr / geoT.weatheringPrecipNormM, 0.0, 1.0) * geoT.weatheringPrecipWeight
                        + std::clamp((cSurf.temperatureC + geoT.weatheringTempOffsetC) / geoT.weatheringTempNormC, 0.0, 1.0) * geoT.weatheringTempWeight
                        + std::clamp(cSurf.crustalAgeMyr / geoT.weatheringAgeNormMyr, 0.0, 1.0) * geoT.weatheringAgeWeight,
                      0.0,
                      1.0);
  };

  double blendWeath = 0.0, blendFe = 0.0, blendCu = 0.0, blendS = 0.0, blendMn = 0.0, blendAu = 0.0;
  double blendCoastal = 0.0, blendAge = 0.0, blendWindX = 0.0, blendWindZ = 0.0, blendWindSpd = 0.0;
  double blendStrikeX = 0.0, blendStrikeZ = 0.0, blendTempC = 0.0, blendIceM = 0.0;
  const Math::Vec refStrike = (cell >= 0 && cell < static_cast<int>(surface.cells.size())) ? surface.cells[cell].tectonicStrikeDir : Math::Vec(0.0, 0.0, 0.0);
  for (int bi = 0; bi < cellBlend.count; ++bi)
  {
    const int cid = cellBlend.entries[bi].cell;
    const double wc = cellBlend.entries[bi].weight;
    const auto& cSurf = surface.cells[cid];
    blendWeath += wc * computeCellWeathering(cid, cSurf);
    if (drv && cid < static_cast<int>(drv->cellFePpm.size()))
    {
      blendFe += wc * std::clamp((drv->cellFePpm[cid] - geoT.feBasePpm) / geoT.feSpanPpm, 0.0, 1.0);
      blendCu += wc * std::clamp((drv->cellCuPpm[cid] - geoT.cuBasePpm) / geoT.cuSpanPpm, 0.0, 1.0);
      blendS += wc * std::clamp((drv->cellSPpm[cid] - geoT.sBasePpm) / geoT.sSpanPpm, 0.0, 1.0);
      blendMn += wc * std::clamp((drv->cellMnPpm[cid] - geoT.mnBasePpm) / geoT.mnSpanPpm, 0.0, 1.0);
      blendAu += wc * std::clamp(drv->cellAuPpm[cid] / geoT.auNormPpm, 0.0, 1.0);
    }
    const double cDist = (drv && cid < static_cast<int>(drv->topology.coastalDistNorm.size())) ? drv->topology.coastalDistNorm[cid] : 0.50;
    blendCoastal += wc * cDist;
    blendAge += wc * std::clamp(cSurf.crustalAgeMyr / geoT.weatheringAgeNormMyr, 0.0, 1.0);
    blendTempC += wc * cSurf.temperatureC;
    blendIceM += wc * std::max(0.0, cSurf.iceThicknessMeters);
    blendWindX += wc * cSurf.surfaceWindMS.dot(frame.eastAxis);
    blendWindZ += wc * (-cSurf.surfaceWindMS.dot(frame.northAxis));
    blendWindSpd += wc * cSurf.surfaceWindMS.norm();
    const double sSign = (refStrike.squaredNorm() > 1e-6 && cSurf.tectonicStrikeDir.dot(refStrike) < 0.0) ? -1.0 : 1.0;
    blendStrikeX += wc * sSign * cSurf.tectonicStrikeDir.dot(frame.eastAxis);
    blendStrikeZ += wc * sSign * (-cSurf.tectonicStrikeDir.dot(frame.northAxis));
  }
  out.weathering01 = static_cast<float>(blendWeath);
  out.feFactor = static_cast<float>(blendFe);
  out.cuFactor = static_cast<float>(blendCu);
  out.sFactor = static_cast<float>(blendS);
  out.mnFactor = static_cast<float>(blendMn);
  out.auFactor = static_cast<float>(blendAu);
  if (drv && cell < static_cast<int>(drv->cellAltId.size()))
  {
    out.altId = drv->cellAltId[cell];
    out.altStrength = drv->cellAltStrength[cell];
    out.veinId = drv->cellVeinId[cell];
    out.veinStrength = drv->cellVeinStrength[cell];
  }
  out.coastalDistNorm = static_cast<float>(blendCoastal);
  out.crustAgeNorm = static_cast<float>(blendAge);
  out.localTempC = static_cast<float>(blendTempC);
  out.iceThicknessM = static_cast<float>(blendIceM);
  out.windSpeedMS = static_cast<float>(std::max(1.2, blendWindSpd));
  {
    Math::FractalParameters swirlFp{};
    swirlFp.octaves = 2;
    swirlFp.frequency = 1.0;
    // Smooth synoptic curl in 3D sphere coordinates (~10-20 km scale) so aeolian/tectonic trends vary naturally across the globe
    const double windSwirlRad = Math::Fbm3D(dirUnit * 22.0 + Math::Vec(4.1, -9.3, 6.7), regionSeed ^ 0x51D1ULL, swirlFp) * 0.48;
    const double wLen = std::hypot(blendWindX, blendWindZ);
    double wxU = 0.88, wzU = 0.47;
    if (wLen > 1e-4)
    {
      wxU = blendWindX / wLen;
      wzU = blendWindZ / wLen;
    }
    else
    {
      const double latRad = std::asin(std::clamp(dirUnit.z(), -1.0, 1.0));
      const double tradeSign = (std::abs(latRad) < 0.52) ? -1.0 : 1.0; // Easterly trades vs mid-lat westerlies
      wxU = tradeSign * 0.90;
      wzU = (latRad >= 0.0 ? 0.42 : -0.42);
    }
    const double cw = std::cos(windSwirlRad);
    const double sw = std::sin(windSwirlRad);
    out.windX = static_cast<float>(wxU * cw - wzU * sw);
    out.windZ = static_cast<float>(wxU * sw + wzU * cw);

    // True planetary tectonic strike vector with smooth cratonic structural grain fallback
    const double sLen = std::hypot(blendStrikeX, blendStrikeZ);
    const double strikeSwirlRad = Math::Fbm3D(dirUnit * 16.0 + Math::Vec(-11.4, 5.2, 8.8), regionSeed ^ 0x57C3ULL, swirlFp) * 0.42;
    if (sLen > 0.08)
    {
      const double sxU = blendStrikeX / sLen;
      const double szU = blendStrikeZ / sLen;
      const double csR = std::cos(strikeSwirlRad * 0.55);
      const double snR = std::sin(strikeSwirlRad * 0.55);
      out.strikeX = static_cast<float>(sxU * csR - szU * snR);
      out.strikeZ = static_cast<float>(sxU * snR + szU * csR);
    }
    else
    {
      const double grainAng = Math::Fbm3D(dirUnit * 11.0 + Math::Vec(2.7, 13.1, -6.4), regionSeed ^ 0x57C9ULL, swirlFp) * std::numbers::pi;
      out.strikeX = static_cast<float>(std::cos(grainAng));
      out.strikeZ = static_cast<float>(std::sin(grainAng));
    }
  }

  double blendGrain = 0.50, blendFoldSusc = 0.45, blendFaultSusc = 0.55, blendDiffus = 0.45;

  // Layer 2/3 decoupled overrides smoothly interpolated across 2-ring Soft-Voronoi cells (zero cross-cell cliffs!).
  if (ctx.worldgen)
  {
    const auto& wg = *ctx.worldgen;
    const auto& lRules = wg.competition.rules;
    double sSurfR = 0.0, sSurfG = 0.0, sSurfB = 0.0;
    double sShoreR = 0.0, sShoreG = 0.0, sShoreB = 0.0;
    double sSnowR = 0.0, sSnowG = 0.0, sSnowB = 0.0;
    double sRockR = 0.0, sRockG = 0.0, sRockB = 0.0;
    double sCliffR = 0.0, sCliffG = 0.0, sCliffB = 0.0;
    double sWeath = 0.0;
    double sRidgeW = 0.0, sRidgeP = 0.0, sTerrS = 0.0, sTerrStep = 0.0, sMesaP = 0.0;
    double sCanyonD = 0.0, sKarstW = 0.0, sGlacC = 0.0, sFlat = 0.0, sReliefA = 0.0;
    double sGrain = 0.0, sFold = 0.0, sFault = 0.0, sDiff = 0.0;
    double sWaterR = 0.0, sWaterG = 0.0, sWaterB = 0.0;
    double sSoilDepth = 0.0;

    struct RawLfAcc
    {
      std::string id;
      double w = 0.0;
    };
    std::array<RawLfAcc, 16> lfAcc{};
    int nLfAcc = 0;
    std::array<RawLfAcc, 16> bioAcc{};
    int nBioAcc = 0;

    for (int bi = 0; bi < cellBlend.count; ++bi)
    {
      const int cid = cellBlend.entries[bi].cell;
      const double wc = cellBlend.entries[bi].weight;
      const auto& cSurf = surface.cells[cid];
      const std::string cSrcLith = (drv && cid < static_cast<int>(drv->cellSourceLith.size())) ? drv->cellSourceLith[cid] : CellLithologyGuess(cSurf, &geoT);
      const double cWeathRaw = computeCellWeathering(cid, cSurf);
      const double cCoast = (drv && cid < static_cast<int>(drv->topology.coastalDistNorm.size())) ? drv->topology.coastalDistNorm[cid] : 0.50;

      float rockR = baseSt.rockR, rockG = baseSt.rockG, rockB = baseSt.rockB;
      float cliffR = baseSt.cliffR, cliffG = baseSt.cliffG, cliffB = baseSt.cliffB;
      double locWeath = cWeathRaw;
      double gScale = 0.50, foldS = 0.45, faultS = 0.55, diffS = 0.45;
      if (const auto* ld = FindLithologyForCell(wg, cSrcLith, cid))
      {
        if (cid == cell)
        {
          out.lithologyId = ld->id;
          out.shaderPattern = ld->shaderPattern;
        }
        rockR = ld->baseR;
        rockG = ld->baseG;
        rockB = ld->baseB;
        cliffR = ld->cliffR;
        cliffG = ld->cliffG;
        cliffB = ld->cliffB;
        locWeath = std::clamp(cWeathRaw * (0.4 + 0.8 * ld->weatheringSens), 0.0, 1.0);
        gScale = ld->grainScale;
        foldS = ld->foldSusceptibility;
        faultS = ld->faultSusceptibility;
        diffS = ld->porosityDiffusivity;
      }

      float surfR = baseSt.surfaceR, surfG = baseSt.surfaceG, surfB = baseSt.surfaceB;
      float shoreR = baseSt.shoreR, shoreG = baseSt.shoreG, shoreB = baseSt.shoreB;
      float snowR = baseSt.snowR, snowG = baseSt.snowG, snowB = baseSt.snowB;
      const BiomeDef* cBm = ResolveCellPrimaryBiome(wg, drv, cSurf, cid);
      if (cBm)
      {
        if (cid == cell)
        {
          out.biomeId = cBm->id;
          out.groundFabricId = cBm->groundFabricId;
        }
        surfR = cBm->surfaceR;
        surfG = cBm->surfaceG;
        surfB = cBm->surfaceB;
        shoreR = cBm->shoreR;
        shoreG = cBm->shoreG;
        shoreB = cBm->shoreB;
        snowR = cBm->snowR;
        snowG = cBm->snowG;
        snowB = cBm->snowB;
        sSoilDepth += wc * cBm->soilDepthM;

        bool mergedBio = false;
        for (int m = 0; m < nBioAcc; ++m)
        {
          if (bioAcc[m].id == cBm->id)
          {
            bioAcc[m].w += wc;
            mergedBio = true;
            break;
          }
        }
        if (!mergedBio && nBioAcc < static_cast<int>(bioAcc.size()))
          bioAcc[nBioAcc++] = { cBm->id, wc };
      }
      else
      {
        sSoilDepth += wc * 0.8;
      }

      sSurfR += wc * surfR;
      sSurfG += wc * surfG;
      sSurfB += wc * surfB;
      sShoreR += wc * shoreR;
      sShoreG += wc * shoreG;
      sShoreB += wc * shoreB;
      sSnowR += wc * snowR;
      sSnowG += wc * snowG;
      sSnowB += wc * snowB;
      sRockR += wc * rockR;
      sRockG += wc * rockG;
      sRockB += wc * rockB;
      sCliffR += wc * cliffR;
      sCliffG += wc * cliffG;
      sCliffB += wc * cliffB;
      sWeath += wc * locWeath;
      sGrain += wc * gScale;
      sFold += wc * foldS;
      sFault += wc * faultS;
      sDiff += wc * diffS;

      const int pIdx = ResolveCellPrimaryLandformRule(grid, surface, wg, drv, cSurf, cSrcLith, locWeath, cCoast, cid, dirUnit, regionSeed);
      const LandformDef* lf = (pIdx >= 0 && pIdx < static_cast<int>(lRules.size())) ? FindLandformById(wg, lRules[pIdx].landformId) : nullptr;
      const std::string cBioId = cBm ? cBm->id : out.biomeId;
      const std::string cLfId = lf ? lf->id : out.landformId;
      const auto cWt = (cBm && cBm->hasWaterTint) ? std::array<float, 3>{ cBm->waterTintR, cBm->waterTintG, cBm->waterTintB }
                                                  : ComputeBiomeWaterTint(cBioId, cLfId, cSurf.temperatureC, cSurf.precipitationMetersYr);
      sWaterR += wc * cWt[0];
      sWaterG += wc * cWt[1];
      sWaterB += wc * cWt[2];
      if (lf)
      {
        sRidgeW += wc * lf->ridgeWeight;
        sRidgeP += wc * lf->ridgePower;
        sTerrS += wc * lf->terraceStrength;
        sTerrStep += wc * lf->terraceStepM;
        sMesaP += wc * lf->mesaPower;
        sCanyonD += wc * lf->canyonDepthM;
        sKarstW += wc * lf->karstWeight;
        sGlacC += wc * lf->glacierCarve;
        sFlat += wc * lf->flatness;
        sReliefA += wc * lf->reliefAmpM;

        bool merged = false;
        for (int m = 0; m < nLfAcc; ++m)
        {
          if (lfAcc[m].id == lf->id)
          {
            lfAcc[m].w += wc;
            merged = true;
            break;
          }
        }
        if (!merged && nLfAcc < static_cast<int>(lfAcc.size()))
          lfAcc[nLfAcc++] = { lf->id, wc };
      }
      else
      {
        sRidgeW += wc * baseSt.ridgeWeight;
        sRidgeP += wc * baseSt.ridgePower;
        sTerrS += wc * baseSt.terraceStrength;
        sTerrStep += wc * baseSt.terraceStepM;
        sMesaP += wc * baseSt.mesaPower;
        sCanyonD += wc * baseSt.canyonDepthM;
        sKarstW += wc * baseSt.karstWeight;
        sGlacC += wc * baseSt.glacierCarve;
        sFlat += wc * baseSt.valleyFlatness;
        sReliefA += wc * baseSt.reliefAmpM;
      }
    }

    out.strategy.surfaceR = static_cast<float>(sSurfR);
    out.strategy.surfaceG = static_cast<float>(sSurfG);
    out.strategy.surfaceB = static_cast<float>(sSurfB);
    out.strategy.shoreR = static_cast<float>(sShoreR);
    out.strategy.shoreG = static_cast<float>(sShoreG);
    out.strategy.shoreB = static_cast<float>(sShoreB);
    out.strategy.snowR = static_cast<float>(sSnowR);
    out.strategy.snowG = static_cast<float>(sSnowG);
    out.strategy.snowB = static_cast<float>(sSnowB);
    out.strategy.rockR = static_cast<float>(sRockR);
    out.strategy.rockG = static_cast<float>(sRockG);
    out.strategy.rockB = static_cast<float>(sRockB);
    out.strategy.cliffR = static_cast<float>(sCliffR);
    out.strategy.cliffG = static_cast<float>(sCliffG);
    out.strategy.cliffB = static_cast<float>(sCliffB);
    out.weathering01 = static_cast<float>(std::clamp(sWeath, 0.0, 1.0));
    out.strategy.ridgeWeight = sRidgeW;
    out.strategy.ridgePower = sRidgeP;
    out.strategy.terraceStrength = sTerrS;
    out.strategy.terraceStepM = sTerrStep;
    out.strategy.mesaPower = sMesaP;
    out.strategy.canyonDepthM = sCanyonD;
    out.strategy.karstWeight = sKarstW;
    out.strategy.glacierCarve = sGlacC;
    out.strategy.valleyFlatness = sFlat;
    out.strategy.reliefAmpM = sReliefA;
    blendGrain = sGrain;
    blendFoldSusc = sFold;
    blendFaultSusc = sFault;
    blendDiffus = sDiff;
    out.waterTintRgb = { static_cast<float>(std::clamp(sWaterR, 0.0, 1.0)), static_cast<float>(std::clamp(sWaterG, 0.0, 1.0)), static_cast<float>(std::clamp(sWaterB, 0.0, 1.0)) };
    out.soilDepthM = static_cast<float>(std::clamp(sSoilDepth, 0.02, 4.0));

    std::sort(lfAcc.begin(), lfAcc.begin() + nLfAcc, [](const RawLfAcc& a, const RawLfAcc& b) { return a.w > b.w; });
    out.landformBlendCount = std::min(nLfAcc, static_cast<int>(out.landformBlends.size()));
    double lfKeepSum = 0.0;
    for (int m = 0; m < out.landformBlendCount; ++m)
    {
      out.landformBlends[m] = { lfAcc[m].id, lfAcc[m].w };
      lfKeepSum += lfAcc[m].w;
    }
    if (lfKeepSum > 1.0e-9)
    {
      for (int m = 0; m < out.landformBlendCount; ++m)
        out.landformBlends[m].weight /= lfKeepSum;
      out.landformId = out.landformBlends[0].landformId;
      out.landformPrimaryWeight = out.landformBlends[0].weight;
    }

    std::sort(bioAcc.begin(), bioAcc.begin() + nBioAcc, [](const RawLfAcc& a, const RawLfAcc& b) { return a.w > b.w; });
    out.biomeBlendCount = std::min(nBioAcc, static_cast<int>(out.biomeBlends.size()));
    double bioKeepSum = 0.0;
    for (int m = 0; m < out.biomeBlendCount; ++m)
    {
      out.biomeBlends[m] = { bioAcc[m].id, bioAcc[m].w };
      bioKeepSum += bioAcc[m].w;
    }
    if (bioKeepSum > 1.0e-9)
    {
      for (int m = 0; m < out.biomeBlendCount; ++m)
        out.biomeBlends[m].weight /= bioKeepSum;
      out.biomeId = out.biomeBlends[0].biomeId;
      if (const auto* domBm = FindBiomeById(wg, out.biomeId))
        out.groundFabricId = domBm->groundFabricId;
    }
  }
  const BlendedStrategy& st = out.strategy;
  if (!ctx.worldgen)
  {
    const auto& cs0 = surface.cells[cell];
    out.waterTintRgb = ComputeBiomeWaterTint(out.biomeId, out.landformId, cs0.temperatureC, cs0.precipitationMetersYr);
  }

  const double snowlineSimM = ComputeBlendedSnowlineM(ctx, dirUnit, cell);
  out.snowlineSimM = snowlineSimM;
  out.snowlinePlayableY = snowlineSimM / vScale;

  Math::FractalParameters ridgeParams{};
  ridgeParams.octaves = 4;
  ridgeParams.lacunarity = 2.04;
  ridgeParams.gain = 0.5;
  Math::FractalParameters broadParams{};
  broadParams.octaves = 3;
  broadParams.lacunarity = 2.06;
  broadParams.gain = 0.5;
  Math::FractalParameters karstParams{};
  karstParams.octaves = 2;
  karstParams.lacunarity = 2.2;
  karstParams.gain = 0.48;

  const double ridge = Math::Ridged2D(wx * tsT.ridgeFreqPerM, wz * tsT.ridgeFreqPerM, regionSeed ^ kSaltRidge, ridgeParams);
  const double broad = Math::Fbm2D(wx * tsT.broadFreqPerM, wz * tsT.broadFreqPerM, regionSeed ^ kSaltBroad, broadParams);
  const double karst = std::pow(std::max(0.0, Math::Billow2D(wx * tsT.karstFreqPerM, wz * tsT.karstFreqPerM, regionSeed ^ kSaltKarst, karstParams)), 2.2);
  const double micro = Math::Fbm2D(wx * tsT.microFreqPerM, wz * tsT.microFreqPerM, regionSeed ^ kSaltMicro, karstParams);

  const double macroElevM = Geo::SampleSeamlessSurfaceElevation(grid, surface, dirUnit, radiusMeters, 18.0, regionSeed);
  out.macroElevM = macroElevM;
  const float tectonicStrain = static_cast<float>(std::clamp((macroElevM / 3200.0) * 0.55 + ridge * 0.45, 0.18, 1.0));
  out.tectonicStrain = tectonicStrain;
  out.grainScale = static_cast<float>(blendGrain);
  out.foldIntensity = std::clamp(static_cast<float>(blendFoldSusc) * (0.35f + 0.85f * tectonicStrain), 0.0f, 1.0f);
  out.faultIntensity = std::clamp(static_cast<float>(blendFaultSusc) * (0.30f + 0.90f * tectonicStrain), 0.0f, 1.0f);
  out.diffusivity = static_cast<float>(blendDiffus);
  const double rScale = std::clamp(reliefScale, 0.25, 3.0);

  // Blend ocean fraction smoothly across Soft-Voronoi cells so shallow continental shelves (oceanFrac -> 1) stay
  // submerged below -12 m without creating Voronoi seams or sinking small land islands.
  double oceanFrac = 0.0;
  for (int bi = 0; bi < cellBlend.count; ++bi)
  {
    const int cid = cellBlend.entries[bi].cell;
    if (cid >= 0 && cid < static_cast<int>(surface.cells.size()) && (surface.cells[cid].waterDepthMeters > 0.0 || surface.cells[cid].elevationMeters <= 0.0))
      oceanFrac += cellBlend.entries[bi].weight;
  }
  const double seaSpan = std::max(24.0, tsT.seaBlendHalfWidthM);
  const double negFloorM = 12.0 * oceanFrac + seaSpan * (1.0 - oceanFrac);
  const double seaBlend = std::clamp((macroElevM + negFloorM) / (seaSpan + negFloorM), 0.0, 1.0);
  const double landMask = seaBlend * seaBlend * (3.0 - 2.0 * seaBlend);
  out.isOcean = (macroElevM < -20.0);

  // Project 3-tier continental hydrology: C1 Catmull-Rom splines + endpoint-pinned organic meander + exact 8-segment
  // polyline closest-point distance (guarantees constant physical width around sharp bends and 0.000 m junction seams).
  // Extends to macroElevM > -75 m so rivers carve smoothly through beaches & feed offshore estuary plumes.
  double bestRiverMask = 0.0;
  double bestValleyMask = 0.0;
  double bestRiverQ = 0.0;
  double bestMonoRiverElevM = macroElevM;
  int bestRiverOrder = 1;
  double bestAbsAxisDist = 1.0e5;
  double bestSignedAxisDist = 1.0e5;
  double bestFlowX = 1.0;
  double bestFlowZ = 0.0;
  double bestAxisQ = 0.0;
  if (macroElevM > -110.0 && drv && !drv->hydro.cellRivers.empty())
  {
    std::array<int, 96> incBuf{};
    int nInc = 0;
    auto pushRiversFromCell = [&](int cid)
    {
      if (cid < 0 || cid >= static_cast<int>(drv->hydro.cellRivers.size()))
        return;
      for (int ri : drv->hydro.cellRivers[cid])
      {
        if (nInc >= static_cast<int>(incBuf.size()))
          break;
        bool seen = false;
        for (int k = 0; k < nInc; ++k)
          if (incBuf[k] == ri)
          {
            seen = true;
            break;
          }
        if (!seen)
          incBuf[nInc++] = ri;
      }
    };
    pushRiversFromCell(rawCell);
    for (int bi = 0; bi < cellBlend.count; ++bi)
      pushRiversFromCell(cellBlend.entries[bi].cell);

    if (nInc > 0)
    {
      // Accumulate all overlapping river segments for C-infinity smooth confluence elevation & flow blending
      // (eliminates hard winner-take-all vertical steps and separated water sheets where tributaries join!).
      struct ActiveRiverHit
      {
        double vMask = 0.0;
        double wMask = 0.0;
        double elevM = 0.0;
        double fx = 1.0;
        double fz = 0.0;
        double q = 0.0;
        int order = 1;
      };
      std::array<ActiveRiverHit, 16> riverHits{};
      int nRiverHits = 0;

      for (int ii = 0; ii < nInc; ++ii)
      {
        const int ri = incBuf[ii];
        if (ri < 0 || ri >= static_cast<int>(drv->hydro.terrainRivers.size()))
          continue;
        const auto& rv = drv->hydro.terrainRivers[ri];
        double ax = 0.0, az = 0.0, bx = 0.0, bz = 0.0;
        ProjectSphereToLocal(frame, grid.Center(rv.fromCell).normalized(), ax, az);
        ProjectSphereToLocal(frame, grid.Center(rv.toCell).normalized(), bx, bz);
        const double dx = bx - ax;
        const double dz = bz - az;
        const double len2 = dx * dx + dz * dz;
        if (len2 < 1.0)
          continue;
        const double len = std::sqrt(len2);

        // Dynamic slope-coupled meander & channel width: steep mountain gorges are narrow & straighter; flat lowlands are wide & sweeping
        const double segDropM = std::max(0.0, rv.elevFromM - rv.elevToM);
        const double segSlope = std::clamp(segDropM / std::max(400.0, len * ctx.horizontalScale), 0.0003, 0.08);
        const double lowlandT = std::clamp(1.0 - (segSlope - 0.0015) / 0.014, 0.0, 1.0);
        const double smoothLow = lowlandT * lowlandT * (3.0 - 2.0 * lowlandT);
        const double maxMeander = std::min(len * (0.09 + 0.14 * smoothLow), hydroT.domainWarpAmpM * (0.75 + 1.35 * smoothLow));

        const double logQ = std::clamp(std::log10(std::max(10.0, rv.discharge)), 1.5, 6.2);
        const double orderScale =
          hydroT.baseOrderWidthM + std::pow(static_cast<double>(std::clamp(rv.strahlerOrder, 1, hydroT.maxStrahlerOrder)), hydroT.orderWidthExponent) * hydroT.orderWidthScaleM;
        const double slopeWidthMul = 0.58 + 1.45 * smoothLow;
        const double maxEstuaryFlare = (rv.elevToM <= 1.0) ? 2.35 : 1.0;
        const double maxHalfW = std::clamp((orderScale + (logQ - 2.0) * hydroT.dischargeWidthScaleM + st.glacierCarve * 4.0) * slopeWidthMul * maxEstuaryFlare,
                                           hydroT.minRiverHalfWidthM * 0.70,
                                           hydroT.maxRiverHalfWidthM * 2.40);
        const double maxValleyHalfW = std::max(maxHalfW * (hydroT.valleyWidthMultiplier * (0.85 + 0.55 * smoothLow)), hydroT.minValleyHalfWidthM);

        // Fast chord-corridor rejection before evaluating the 8-segment curved polyline
        // For ocean-mouth links (elevToM <= 1 m), extend seaward by 0.65 * len so wide sandy beaches/spits never dam a river mouth
        const bool isOceanMouth = (rv.elevToM <= 1.0);
        const double maxU = isOceanMouth ? 1.65 : 1.0;
        const double tChord = std::clamp(((wx - ax) * dx + (wz - az) * dz) / len2, 0.0, maxU);
        const double dChord = std::hypot(wx - (ax + tChord * dx), wz - (az + tChord * dz));
        const double maxReach = maxMeander * 1.15 + maxValleyHalfW * 3.2 + (rv.isDeltaMouth ? maxHalfW * 4.2 : 0.0) + 120.0;
        if (dChord > maxReach && (dChord - maxMeander * 1.15) >= bestAbsAxisDist)
          continue;

        double p0x = ax - dx, p0z = az - dz;
        double p3x = bx + dx, p3z = bz + dz;
        if (rv.prevCell >= 0 && rv.prevCell < grid.Size())
          ProjectSphereToLocal(frame, grid.Center(rv.prevCell).normalized(), p0x, p0z);
        if (rv.nextCell >= 0 && rv.nextCell < grid.Size())
          ProjectSphereToLocal(frame, grid.Center(rv.nextCell).normalized(), p3x, p3z);

        // Endpoint-pinned multi-harmonic meander: strictly 0 at u=0 and u=1 so adjacent cell segments meet with 0.000 m discontinuity!
        const std::uint64_t segSeed = HashU64(regionSeed ^ kSaltRiverWarpX ^ (static_cast<std::uint64_t>(rv.fromCell) * Math::Spatial::kSpatialHashPrimeX)
                                              ^ (static_cast<std::uint64_t>(rv.toCell) * Math::Spatial::kSpatialHashPrimeY));
        const double phase1 = static_cast<double>(segSeed & 4095ULL) / 4096.0 * kTwoPi;
        const double phase2 = static_cast<double>((segSeed >> 12) & 4095ULL) / 4096.0 * kTwoPi;
        const double cycles = (1.5 + 1.5 * smoothLow);

        auto evalCurve = [&](double u, double& ox, double& oz)
        {
          const double u2 = u * u;
          const double u3 = u2 * u;
          const double crx = 0.5 * ((2.0 * ax) + (-p0x + bx) * u + (2.0 * p0x - 5.0 * ax + 4.0 * bx - p3x) * u2 + (-p0x + 3.0 * ax - 3.0 * bx + p3x) * u3);
          const double crz = 0.5 * ((2.0 * az) + (-p0z + bz) * u + (2.0 * p0z - 5.0 * az + 4.0 * bz - p3z) * u2 + (-p0z + 3.0 * az - 3.0 * bz + p3z) * u3);
          const double trx = 0.5 * ((-p0x + bx) + 2.0 * (2.0 * p0x - 5.0 * ax + 4.0 * bx - p3x) * u + 3.0 * (-p0x + 3.0 * ax - 3.0 * bx + p3x) * u2);
          const double trz = 0.5 * ((-p0z + bz) + 2.0 * (2.0 * p0z - 5.0 * az + 4.0 * bz - p3z) * u + 3.0 * (-p0z + 3.0 * az - 3.0 * bz + p3z) * u2);
          const double tL = std::hypot(trx, trz);
          const double fxR = (tL > 1e-4) ? (trx / tL) : (dx / len);
          const double fzR = (tL > 1e-4) ? (trz / tL) : (dz / len);
          const double sinEnv = std::sin(u * std::numbers::pi);
          const double mWave = 0.62 * std::sin(u * kTwoPi * cycles + phase1) + 0.38 * std::sin(u * kTwoPi * (cycles * 2.15) + phase2);
          const double off = sinEnv * maxMeander * mWave;
          ox = crx + (-fzR) * off;
          oz = crz + fxR * off;
        };

        constexpr int kPolySegs = 8;
        double prevX = ax, prevZ = az;
        double bestD2 = 1.0e18;
        double t = std::clamp(tChord, 0.0, 1.0);
        double uRaw = t;
        double cx = ax, cz = az;
        double fxSeg = dx / len, fzSeg = dz / len;
        double endFx = dx / len, endFz = dz / len;
        for (int s = 1; s <= kPolySegs; ++s)
        {
          const double u1 = static_cast<double>(s) / static_cast<double>(kPolySegs);
          double curX = 0.0, curZ = 0.0;
          evalCurve(u1, curX, curZ);
          const double ex = curX - prevX;
          const double ez = curZ - prevZ;
          const double eLen2 = ex * ex + ez * ez;
          const double eLen = std::sqrt(std::max(1e-8, eLen2));
          if (s == kPolySegs)
          {
            endFx = ex / eLen;
            endFz = ez / eLen;
          }
          const double f = (eLen2 > 1e-6) ? std::clamp(((wx - prevX) * ex + (wz - prevZ) * ez) / eLen2, 0.0, 1.0) : 0.0;
          const double qx = prevX + f * ex;
          const double qz = prevZ + f * ez;
          const double d2 = (wx - qx) * (wx - qx) + (wz - qz) * (wz - qz);
          if (d2 < bestD2)
          {
            bestD2 = d2;
            t = (static_cast<double>(s - 1) + f) / static_cast<double>(kPolySegs);
            uRaw = t;
            cx = qx;
            cz = qz;
            fxSeg = ex / eLen;
            fzSeg = ez / eLen;
          }
          prevX = curX;
          prevZ = curZ;
        }
        if (isOceanMouth)
        {
          // Smooth seaward extension past ocean cell center so shallow shelves/beaches/spits never dam a river mouth
          const double extLen = 0.65 * len;
          const double ex = endFx * extLen;
          const double ez = endFz * extLen;
          const double eLen2 = ex * ex + ez * ez;
          const double f = (eLen2 > 1e-6) ? std::clamp(((wx - bx) * ex + (wz - bz) * ez) / eLen2, 0.0, 1.0) : 0.0;
          const double qx = bx + f * ex;
          const double qz = bz + f * ez;
          const double d2 = (wx - qx) * (wx - qx) + (wz - qz) * (wz - qz);
          if (d2 < bestD2)
          {
            bestD2 = d2;
            t = 1.0;
            uRaw = 1.0 + 0.65 * f;
            cx = qx;
            cz = qz;
            fxSeg = endFx;
            fzSeg = endFz;
          }
        }

        const double nx = -fzSeg;
        const double nz = fxSeg;
        const double sAxis = (wx - cx) * nx + (wz - cz) * nz;
        const double absAxis = std::sqrt(bestD2);
        if (absAxis < bestAbsAxisDist)
        {
          bestAbsAxisDist = absAxis;
          bestSignedAxisDist = (sAxis >= 0.0) ? absAxis : -absAxis;
          bestFlowX = fxSeg;
          bestFlowZ = fzSeg;
          bestAxisQ = rv.discharge;
        }

        double headTaper = 1.0;
        if (rv.isHeadwater)
        {
          const double headT = std::clamp(t / hydroT.headwaterTaperFraction, 0.0, 1.0);
          headTaper = headT * headT * (3.0 - 2.0 * headT);
        }

        const double estuaryFlare = (rv.elevToM <= 1.0) ? (1.0 + 1.35 * t * t) : 1.0;
        const double baseHalfW = std::clamp((orderScale + (logQ - 2.0) * hydroT.dischargeWidthScaleM + st.glacierCarve * 4.0) * slopeWidthMul * estuaryFlare,
                                            hydroT.minRiverHalfWidthM * 0.70,
                                            hydroT.maxRiverHalfWidthM * 2.40);
        const double halfW = baseHalfW * (rv.isHeadwater ? (0.30 + 0.70 * headTaper) : 1.0);
        const double valleyHalfW = std::max(halfW * (hydroT.valleyWidthMultiplier * (0.85 + 0.55 * smoothLow)), hydroT.minValleyHalfWidthM);

        double d = absAxis;
        if (rv.isDeltaMouth && macroElevM < hydroT.deltaMaxElevM)
        {
          const double fanSpread = halfW * (0.70 + 3.2 * t);
          const double dLeft = std::hypot(wx - (cx + nx * fanSpread), wz - (cz + nz * fanSpread));
          const double dRight = std::hypot(wx - (cx - nx * fanSpread), wz - (cz - nz * fanSpread));
          d = std::min(d, std::min(dLeft * 1.15, dRight * 1.15));
        }

        if (d > valleyHalfW * 3.0)
          continue;
        // Fade offshore estuary plume smoothly as seabed deepens and along the seaward extension tail (never a sharp cutoff!)
        const double offshoreAtten = (macroElevM < -15.0) ? std::clamp(1.0 + (macroElevM + 15.0) / 90.0, 0.0, 1.0) : 1.0;
        double tailFade = 1.0;
        if (uRaw > 1.25)
        {
          const double tf = std::clamp((1.65 - uRaw) / 0.40, 0.0, 1.0);
          tailFade = tf * tf * (3.0 - 2.0 * tf);
        }
        const double vMask = std::exp(-(d * d) / (2.0 * valleyHalfW * valleyHalfW)) * headTaper * offshoreAtten * tailFade;
        const double wMask = std::exp(-(d * d) / (2.0 * halfW * halfW)) * headTaper * offshoreAtten * tailFade;
        const double segElevM = rv.elevFromM * (1.0 - t) + rv.elevToM * t;
        if (vMask > 1.0e-4 || wMask > 1.0e-4)
        {
          if (nRiverHits < static_cast<int>(riverHits.size()))
          {
            riverHits[nRiverHits++] = ActiveRiverHit{ vMask, wMask, segElevM, fxSeg, fzSeg, rv.discharge, rv.strahlerOrder };
          }
          else
          {
            // Replace weakest hit if buffer is full
            int minI = 0;
            for (int k = 1; k < nRiverHits; ++k)
              if (riverHits[k].wMask + 0.2 * riverHits[k].vMask < riverHits[minI].wMask + 0.2 * riverHits[minI].vMask)
                minI = k;
            if (wMask + 0.2 * vMask > riverHits[minI].wMask + 0.2 * riverHits[minI].vMask)
              riverHits[minI] = ActiveRiverHit{ vMask, wMask, segElevM, fxSeg, fzSeg, rv.discharge, rv.strahlerOrder };
          }
        }
      }

      if (nRiverHits > 0)
      {
        // C-infinity smooth probabilistic union of masks + Boltzmann lower-elevation-biased confluence elevation blend!
        double prodInvV = 1.0;
        double prodInvW = 1.0;
        double minElevM = 1.0e18;
        for (int k = 0; k < nRiverHits; ++k)
        {
          prodInvV *= (1.0 - std::clamp(riverHits[k].vMask, 0.0, 1.0));
          prodInvW *= (1.0 - std::clamp(riverHits[k].wMask, 0.0, 1.0));
          if (riverHits[k].vMask > 0.005 || riverHits[k].wMask > 0.005)
            minElevM = std::min(minElevM, riverHits[k].elevM);
        }
        bestValleyMask = std::clamp(1.0 - prodInvV, 0.0, 1.0);
        bestRiverMask = std::clamp(1.0 - prodInvW, 0.0, 1.0);

        double sumW = 0.0;
        double sumElev = 0.0;
        double sumFx = 0.0;
        double sumFz = 0.0;
        double maxQ = 0.0;
        int maxOrd = 1;
        for (int k = 0; k < nRiverHits; ++k)
        {
          const auto& h = riverHits[k];
          const double spatialW = h.wMask * h.wMask + 0.12 * h.vMask * h.vMask;
          if (spatialW <= 1.0e-8)
            continue;
          // At confluences, higher tributaries smoothly grade down into the lower trunk water surface (zero step!)
          const double softminBias = std::exp(-std::clamp((h.elevM - minElevM) / 22.0, 0.0, 10.0));
          const double w = spatialW * (0.18 + 0.82 * softminBias);
          sumW += w;
          sumElev += w * h.elevM;
          sumFx += w * h.fx;
          sumFz += w * h.fz;
          if (h.wMask > 0.05 || h.vMask > 0.15)
          {
            maxQ = std::max(maxQ, h.q);
            maxOrd = std::max(maxOrd, h.order);
          }
        }
        if (sumW > 1.0e-8)
        {
          bestMonoRiverElevM = sumElev / sumW;
          const double fLen = std::hypot(sumFx, sumFz);
          if (fLen > 1.0e-5)
          {
            bestFlowX = sumFx / fLen;
            bestFlowZ = sumFz / fLen;
          }
          bestRiverQ = maxQ;
          bestRiverOrder = maxOrd;
        }
      }
    }
  }

  double mountain = std::pow(std::clamp(ridge, 0.0, 1.0), st.ridgePower) * st.ridgeWeight;
  if (st.mesaPower < 0.999)
  {
    const double mesaBlend = std::clamp((1.0 - st.mesaPower) / 0.22, 0.0, 1.0);
    const double mesaBase = std::clamp(0.5 + broad * 0.72 + ridge * 0.35, 0.0, 1.0);
    const double mesaMtn = mountain * 0.45 + std::pow(std::min(mesaBase, 0.78) / 0.78, st.mesaPower) * 0.65;
    mountain = mountain * (1.0 - mesaBlend) + mesaMtn * mesaBlend;
  }
  mountain += karst * st.karstWeight * 0.65;
  double duneBlendW = 0.0;
  double calderaBlendW = 0.0;
  for (int m = 0; m < out.landformBlendCount; ++m)
  {
    const auto& lbe = out.landformBlends[m];
    if (lbe.landformId == "erg_dune_sea" || lbe.landformId == "barchan_dune_field")
      duneBlendW += lbe.weight;
    else if (lbe.landformId == "volcanic_caldera")
      calderaBlendW += lbe.weight;
  }
  if (duneBlendW > 1.0e-4)
  {
    const double dune = 0.5 + 0.5 * std::sin(wx * 0.032 + wz * 0.018 + broad * 2.8);
    const double duneMtn = mountain * 0.25 + dune * 0.42;
    mountain = mountain * (1.0 - duneBlendW) + duneMtn * duneBlendW;
  }
  if (calderaBlendW > 1.0e-4)
  {
    const double ring = std::abs(std::sin(broad * 3.14159));
    const double caldMtn = mountain * 0.55 + ring * 0.50;
    mountain = mountain * (1.0 - calderaBlendW) + caldMtn * calderaBlendW;
  }

  const double shaped = std::pow(std::max(0.0, mountain), 1.0 + st.valleyFlatness * 0.55);

  const double oceanBathymetry = std::max(-110.0, std::min(-2.5, macroElevM / (vScale * 6.0))) + broad * 3.0 + micro * 0.7;
  const double macroLandY = std::max(2.5, macroElevM / vScale);
  const double elevRough = std::clamp(0.30 + (std::max(0.0, macroElevM) / 2800.0) * 0.85, 0.30, 1.20);
  double landH =
    macroLandY + broad * tsT.broadAmpM * rScale * elevRough * vNorm + shaped * st.reliefAmpM * tsT.shapedReliefWeight * rScale * elevRough * vNorm + micro * tsT.microAmpM * vNorm;

  if (st.terraceStrength > 1.0e-4)
  {
    const double step = std::max(6.0, st.terraceStepM * vNorm);
    const double posH = std::max(0.0, landH);
    const double rem = std::fmod(posH, step) / step;
    const double stepped = std::floor(posH / step) * step + (rem < 0.42 ? rem * 0.22 : std::pow((rem - 0.42) / 0.58, 1.7) * 0.90 + 0.10) * step;
    landH = landH * (1.0 - st.terraceStrength) + stepped * st.terraceStrength;
  }

  const double dischBoost = std::clamp(std::log10(std::max(10.0, bestRiverQ)) / 4.5, 0.35, 1.25);
  const double channelDepth = (hydroT.channelBaseDepthM + hydroT.channelDischargeDepthM * dischBoost) * vNorm;
  const double monoPlayY = std::max(0.0, bestMonoRiverElevM / vScale);
  const double coastCapY = (macroElevM < 120.0) ? std::max(0.0, macroElevM / vScale) : monoPlayY;
  const double smoothWaterY = std::max(0.0, std::min(monoPlayY, coastCapY) - hydroT.waterSurfaceBelowLandM * vNorm);
  out.riverWaterY = smoothWaterY;
  out.valleyMask = static_cast<float>(bestValleyMask);
  out.riverOrder = bestRiverOrder;
  if (drv && !drv->hydro.cellLakeSurfaceM.empty())
  {
    // Smooth Soft-Voronoi lake weight prevents razor-straight Voronoi hex-border cuts on Great Lakes
    double lakeW = 0.0;
    double lakeElevSum = 0.0;
    for (int bi = 0; bi < cellBlend.count; ++bi)
    {
      const int cid = cellBlend.entries[bi].cell;
      if (cid >= 0 && cid < static_cast<int>(drv->hydro.cellLakeSurfaceM.size()) && drv->hydro.cellLakeSurfaceM[cid] > -1.0e5)
      {
        const double wc = cellBlend.entries[bi].weight;
        lakeW += wc;
        lakeElevSum += wc * drv->hydro.cellLakeSurfaceM[cid];
      }
    }
    if (lakeW > 0.05)
    {
      out.lakeMask = static_cast<float>(std::clamp(lakeW, 0.0, 1.0));
      out.lakeWaterY = std::max(0.5, (lakeElevSum / lakeW) / vScale);
    }
  }

  // NOTE: Continental trunk river carving is intentionally applied AFTER landform rule-graph synthesis
  // in BuildChunkData (post-terrain local valley optimization) so rule graphs cannot bury or disconnect rivers.
  // For standalone fallback terrain without rule graphs, apply gentle base corridor depression here only when
  // no landform rule graph owns this cell.
  const bool hasActiveLandformGraph = (ctx.worldgen && !out.landformId.empty() && FindLandformById(*ctx.worldgen, out.landformId) != nullptr
                                       && !FindLandformById(*ctx.worldgen, out.landformId)->terrainGraphJson.empty());
  if (!hasActiveLandformGraph && bestValleyMask > 0.05)
  {
    const double valleyT = std::clamp((bestValleyMask - 0.05) / 0.67, 0.0, 1.0);
    const double smoothValley = valleyT * valleyT * (3.0 - 2.0 * valleyT);
    const double orderDepthBoost = 0.72 + 0.16 * static_cast<double>(std::clamp(bestRiverOrder, 1, 6));
    const double channelFloor = std::max(0.15, smoothWaterY - channelDepth * orderDepthBoost);
    landH = landH * (1.0 - smoothValley) + channelFloor * smoothValley;

    if (bestRiverMask > 0.35)
    {
      const double bedT = std::clamp((bestRiverMask - 0.35) / 0.40, 0.0, 1.0);
      const double smoothBed = bedT * bedT * (3.0 - 2.0 * bedT);
      landH = landH * (1.0 - smoothBed) + channelFloor * smoothBed;
    }
  }

  double h = oceanBathymetry * (1.0 - landMask) + landH * landMask;

  // Layer 4: Scale-aware multi-zone wonder SDF and shader override stack (KD-tree accelerated).
  if (ctx.enableWonders && drv && !drv->placedWonders.empty())
  {
    auto applyWonder = [&](const PlacedWonder& pw)
    {
      double wpx = 0.0, wpz = 0.0;
      ProjectSphereToLocal(frame, pw.sphereDir, wpx, wpz);
      const double rx = wx - wpx;
      const double rz = wz - wpz;
      const double d = std::hypot(rx, rz);
      const double outerR = pw.radiusM * 1.35;
      if (d > outerR)
        return;
      const double rn = std::clamp(d / std::max(1.0, pw.radiusM), 0.0, 1.35);
      const double w = std::clamp(1.0 - (rn - 0.58) / 0.77, 0.0, 1.0);
      const double blend = w * w * (3.0 - 2.0 * w);
      const double relY = std::max(28.0, pw.reliefM / vScale * 2.15);
      double deltaY = 0.0;

      if (pw.sdfStamp == "columnar_basalt_canyon")
      {
        const double meander = std::sin(rz * 0.0042) * std::min(pw.radiusM * 0.24, 180.0);
        const double gx = std::abs(rx - meander);
        const double halfGorge = std::clamp(pw.radiusM * 0.16, 48.0, 140.0);
        const double canyonT = std::clamp((gx - halfGorge) / std::max(40.0, halfGorge * 1.1), 0.0, 1.0);
        const double stepH = std::floor(canyonT * 4.5) / 4.5 * relY * 0.85;
        deltaY = (stepH - (1.0 - canyonT) * relY * 0.45) * blend;
        out.shaderPattern = 1;
      }
      else if (pw.sdfStamp == "travertine_thermal_terraces")
      {
        const double warp = Math::Fbm2D(rx * 0.0065, rz * 0.0065, regionSeed ^ 401ULL, broadParams) * 0.14;
        const double rWarp = std::clamp(rn + warp, 0.0, 1.25);
        const double stepH = 3.2;
        const double slopeY = (1.0 - std::clamp(rWarp, 0.0, 1.0)) * relY * 0.90;
        const double stepIdx = std::floor(slopeY / stepH);
        const double frac = (slopeY / stepH) - stepIdx;
        const bool isRim = (frac < 0.28);
        const double poolStep = stepIdx * stepH + (isRim ? 1.15 : 0.0);
        deltaY = (poolStep - 6.0 * vNorm) * blend;
        out.shaderPattern = 4;
        if (blend > 0.30 && rWarp < 0.94)
        {
          out.hasWonderSurface = true;
          if (isRim)
          {
            out.wonderSurfR = 0.94f;
            out.wonderSurfG = 0.92f;
            out.wonderSurfB = 0.86f;
          }
          else
          {
            out.wonderSurfR = 0.14f;
            out.wonderSurfG = 0.72f;
            out.wonderSurfB = 0.78f;
          }
        }
      }
      else if (pw.sdfStamp == "giant_karst_sinkhole")
      {
        const double rim = relY * 0.14 * std::exp(-std::pow((rn - 0.78) * 5.0, 2.0));
        double pit = 0.0;
        if (rn < 0.68)
        {
          const double upper = -relY * 0.44 * std::clamp(1.0 - std::pow(rn / 0.68, 4.0), 0.0, 1.0);
          const double lower = rn < 0.38 ? -relY * 0.46 * std::clamp(1.0 - std::pow(rn / 0.38, 5.0), 0.0, 1.0) : 0.0;
          pit = upper + lower;
        }
        deltaY = (pit + rim) * blend;
        out.shaderPattern = 4;
        if (blend > 0.35 && rn < 0.34)
        {
          out.hasWonderSurface = true;
          out.wonderSurfR = 0.16f;
          out.wonderSurfG = 0.46f;
          out.wonderSurfB = 0.36f;
        }
      }
      else if (pw.sdfStamp == "rainbow_danxia_peaks")
      {
        const double warpX = rx + Math::Fbm2D(rx * 0.0008, rz * 0.0008, regionSeed ^ 733ULL, broadParams) * 320.0;
        const double fold = std::pow(std::max(0.0, Math::Ridged2D(warpX * 0.0022, rz * 0.0014, regionSeed ^ 771ULL, ridgeParams)), 1.15);
        const double cuestas = 0.5 + 0.5 * std::sin(warpX * 0.011 + broad * 1.4);
        const double strataElev = (fold * 0.72 + cuestas * 0.28) * relY * 1.05;
        deltaY = strataElev * blend;
        out.shaderPattern = 0;
      }
      else if (pw.sdfStamp == "impact_crater_lake")
      {
        const double rim = relY * 0.34 * std::exp(-std::pow((rn - 0.70) * 6.0, 2.0));
        const double bowl = rn < 0.68 ? -relY * 0.62 * (1.0 - std::pow(rn / 0.68, 2.4)) : 0.0;
        const double peak = rn < 0.14 ? relY * 0.28 * (1.0 - rn / 0.14) : 0.0;
        deltaY = (bowl + rim + peak) * blend;
        out.shaderPattern = 5;
        if (rn < 0.56 && rn > 0.13)
        {
          out.riverMask = std::max(out.riverMask, 0.90f);
          out.riverWaterY = std::max(0.0, macroLandY - relY * 0.26);
        }
      }
      else if (pw.sdfStamp == "glacial_ice_cathedral")
      {
        const double ang = std::atan2(rz, rx);
        const double arete = 0.55 + 0.45 * std::abs(std::cos(ang * 2.5 + broad * 0.9));
        const double fin = std::pow(std::max(0.0, Math::Ridged2D(rx * 0.0028, rz * 0.0028, regionSeed ^ 883ULL, ridgeParams)), 1.4);
        const double horn = std::exp(-rn * rn * 2.8) * relY * 1.25 * arete;
        deltaY = (horn + fin * relY * 0.35) * blend;
        out.shaderPattern = 2;
      }
      else if (pw.sdfStamp == "volcanic_caldera_spire")
      {
        const double cone = relY * 0.95 * std::exp(-std::pow((rn - 0.54) * 3.6, 2.0));
        const double floorDrop = rn < 0.46 ? -relY * 0.28 * (1.0 - std::pow(rn / 0.46, 2.0)) : 0.0;
        const double spire = rn < 0.16 ? relY * 0.72 * (1.0 - rn / 0.16) : 0.0;
        deltaY = (cone + floorDrop + spire) * blend;
        out.shaderPattern = 1;
      }
      else if (pw.sdfStamp == "monolith_arch_plateau")
      {
        const double talus = rn < 0.78 ? relY * 0.22 * std::clamp(1.0 - (rn - 0.52) / 0.28, 0.0, 1.0) : 0.0;
        const double wall = std::clamp(1.0 - std::pow(std::max(0.0, rn - 0.42) / 0.16, 4.0), 0.0, 1.0);
        const double summitGroove = (wall > 0.85) ? Math::Fbm2D(rx * 0.012, rz * 0.012, regionSeed ^ 947ULL, broadParams) * 5.0 : 0.0;
        deltaY = (talus + wall * relY * 0.92 + summitGroove) * blend;
        out.shaderPattern = 3;
      }

      h += deltaY;
      out.wonderId = pw.wonderId;
      out.wonderName = pw.name;
      out.wonderScaleTier = pw.scaleTier;
      out.wonderStrata = pw.strataSummary;
      out.wonderRadiusM = pw.radiusM;
      out.wonderBlend = static_cast<float>(blend);
      out.wonderShaderId = pw.wonderShaderId;
      out.wonderFxStrength = static_cast<float>(blend);
      out.microTempOffsetC = pw.microTempOffsetC * blend;
      out.microPrecipMult = 1.0 + (pw.microPrecipMult - 1.0) * blend;
      if (!out.hasWonderSurface && blend > 0.35 && pw.hasSurfaceRgb)
      {
        out.hasWonderSurface = true;
        out.wonderSurfR = pw.surfaceR;
        out.wonderSurfG = pw.surfaceG;
        out.wonderSurfB = pw.surfaceB;
      }
      if (blend > 0.35 && pw.hasCliffRgb)
      {
        out.hasWonderCliff = true;
        out.wonderCliffR = pw.cliffR;
        out.wonderCliffG = pw.cliffG;
        out.wonderCliffB = pw.cliffB;
      }
    };

    if (!drv->wonderIndex.Empty() && drv->wonderIndex.PointCount() == static_cast<int>(drv->placedWonders.size()))
    {
      const double searchChordR = (drv->maxWonderRadiusM * 1.35) / std::max(1.0, frame.playableRadiusM) + 1.0e-4;
      std::array<int, 16> stackHits{};
      int stackCount = 0;
      std::vector<int> overflowHits;
      drv->wonderIndex.RadiusSearch(dirUnit,
                                    searchChordR,
                                    [&](int idx, double)
                                    {
                                      if (stackCount < static_cast<int>(stackHits.size()))
                                        stackHits[stackCount++] = idx;
                                      else
                                        overflowHits.push_back(idx);
                                      return true;
                                    });
      if (overflowHits.empty())
      {
        if (stackCount > 1)
          std::sort(stackHits.begin(), stackHits.begin() + stackCount);
        for (int i = 0; i < stackCount; ++i)
          applyWonder(drv->placedWonders[stackHits[i]]);
      }
      else
      {
        overflowHits.insert(overflowHits.begin(), stackHits.begin(), stackHits.begin() + stackCount);
        std::sort(overflowHits.begin(), overflowHits.end());
        for (int idx : overflowHits)
          applyWonder(drv->placedWonders[idx]);
      }
    }
    else
    {
      for (const auto& pw : drv->placedWonders)
        applyWonder(pw);
    }
  }

  // Layer 5: C1 Hermite settlement plateau flattening (KD-tree accelerated).
  if (ctx.enableSettlements && drv && !drv->placedSettlements.empty())
  {
    auto applySettlement = [&](const PlacedSettlementPad& ps)
    {
      double spx = 0.0, spz = 0.0;
      ProjectSphereToLocal(frame, ps.sphereDir, spx, spz);
      const double rx = wx - spx;
      const double rz = wz - spz;
      const double d = std::hypot(rx, rz);
      const double outerR = ps.padRadiusM + ps.blendSkirtM;
      if (d >= outerR)
        return;
      double padBlend = 1.0;
      if (d > ps.padRadiusM)
      {
        const double t = std::clamp(1.0 - (d - ps.padRadiusM) / std::max(1.0, ps.blendSkirtM), 0.0, 1.0);
        padBlend = t * t * (3.0 - 2.0 * t);
      }
      h = h * (1.0 - padBlend) + ps.targetPlayY * padBlend;
      if (padBlend > out.settlementPadBlend)
      {
        out.settlementPadBlend = static_cast<float>(padBlend);
        out.settlementId = ps.settlementId;
      }
      if (d <= ps.padRadiusM * 0.96)
      {
        const float gradeMix = static_cast<float>(std::clamp((ps.padRadiusM * 0.96 - d) / std::max(8.0, ps.padRadiusM * 0.14), 0.0, 1.0));
        out.strategy.surfaceR = out.strategy.surfaceR * (1.0f - 0.58f * gradeMix) + 0.62f * 0.58f * gradeMix;
        out.strategy.surfaceG = out.strategy.surfaceG * (1.0f - 0.58f * gradeMix) + 0.58f * 0.58f * gradeMix;
        out.strategy.surfaceB = out.strategy.surfaceB * (1.0f - 0.58f * gradeMix) + 0.50f * 0.58f * gradeMix;
      }
    };

    if (!drv->settlementIndex.Empty() && drv->settlementIndex.PointCount() == static_cast<int>(drv->placedSettlements.size()))
    {
      const double searchChordR = drv->maxSettlementOuterRadiusM / std::max(1.0, frame.playableRadiusM) + 1.0e-4;
      std::array<int, 16> stackHits{};
      int stackCount = 0;
      std::vector<int> overflowHits;
      drv->settlementIndex.RadiusSearch(dirUnit,
                                        searchChordR,
                                        [&](int idx, double)
                                        {
                                          if (stackCount < static_cast<int>(stackHits.size()))
                                            stackHits[stackCount++] = idx;
                                          else
                                            overflowHits.push_back(idx);
                                          return true;
                                        });
      if (overflowHits.empty())
      {
        if (stackCount > 1)
          std::sort(stackHits.begin(), stackHits.begin() + stackCount);
        for (int i = 0; i < stackCount; ++i)
          applySettlement(drv->placedSettlements[stackHits[i]]);
      }
      else
      {
        overflowHits.insert(overflowHits.begin(), stackHits.begin(), stackHits.begin() + stackCount);
        std::sort(overflowHits.begin(), overflowHits.end());
        for (int idx : overflowHits)
          applySettlement(drv->placedSettlements[idx]);
      }
    }
    else
    {
      for (const auto& ps : drv->placedSettlements)
        applySettlement(ps);
    }
  }

  if (bestAbsAxisDist < 1.0e4)
  {
    out.riverSignedDistM = static_cast<float>(bestSignedAxisDist);
    out.riverFlowX = static_cast<float>(bestFlowX);
    out.riverFlowZ = static_cast<float>(bestFlowZ);
    out.riverDischargeM3S = static_cast<float>(std::max(bestRiverQ, bestAxisQ));
  }
  else if (cell >= 0 && cell < static_cast<int>(surface.cells.size()))
  {
    out.riverDischargeM3S = static_cast<float>(surface.cells[cell].dischargeM3S);
  }
  if (out.wonderBlend < 0.25f && macroElevM > -105.0 && bestRiverMask > 0.20)
    out.riverMask = static_cast<float>(std::clamp((bestRiverMask - 0.18) / 0.52, 0.0, 1.0));

  // Project simulated non-maritime civilization roads.
  if (ctx.enableRoads && ctx.roads && drv && cell >= 0 && cell < static_cast<int>(drv->cellRoads.size()) && landMask > 0.55 && h > 1.8 && out.riverMask < 0.25f)
  {
    const auto& incR = drv->cellRoads[cell];
    for (int rdi : incR)
    {
      if (rdi < 0 || rdi >= static_cast<int>(ctx.roads->size()))
        continue;
      const auto& rd = (*ctx.roads)[rdi];
      if (rd.maritime)
        continue;
      double ax = 0.0, az = 0.0, bx = 0.0, bz = 0.0;
      ProjectSphereToLocal(frame, grid.Center(rd.fromCell).normalized(), ax, az);
      ProjectSphereToLocal(frame, grid.Center(rd.toCell).normalized(), bx, bz);
      const double dx = bx - ax;
      const double dz = bz - az;
      const double len2 = dx * dx + dz * dz;
      if (len2 < 1.0)
        continue;
      const double len = std::sqrt(len2);
      const double t = std::clamp(((wx - ax) * dx + (wz - az) * dz) / len2, 0.0, 1.0);
      const std::uint64_t segSeed = HashU64(regionSeed ^ kSaltRoadSegment ^ (static_cast<std::uint64_t>(rd.fromCell) * Math::Spatial::kSpatialHashPrimeX)
                                            ^ (static_cast<std::uint64_t>(rd.toCell) * Math::Spatial::kSpatialHashPrimeY));
      const double env = std::sin(t * std::numbers::pi);
      const double meanderAmp = std::min(len * tsT.roadMeanderFrac, tsT.roadMaxMeanderM);
      const double offset = env * meanderAmp * Math::Fbm2D(t * 4.5, static_cast<double>(segSeed & 1023ULL) * 0.23, segSeed, broadParams);
      const double nx = -dz / len;
      const double nz = dx / len;
      const double cx = ax + dx * t + nx * offset;
      const double cz = az + dz * t + nz * offset;
      const double d = std::hypot(wx - cx, wz - cz);
      const double roadHalfW = tsT.roadBaseHalfWidthM + std::clamp(rd.traffic * 0.6, 0.0, tsT.roadTrafficHalfWidthBonusM);
      if (d < roadHalfW)
      {
        const float rm = static_cast<float>(std::clamp(1.0 - d / roadHalfW, 0.0, 1.0));
        if (rm > out.roadMask)
          out.roadMask = rm;
      }
    }
  }

  out.height = h;
  return out;
}

double SampleWorldHeight(const WorldTerrainContext& ctx,
                         const TangentFrame& frame,
                         double wx,
                         double wz,
                         double reliefScale,
                         std::uint64_t regionSeed,
                         int* outCell,
                         BlendedStrategy* outStrategy)
{
  const SampleDetail d = SampleWorldSurface(ctx, frame, wx, wz, reliefScale, regionSeed);
  if (outCell)
    *outCell = d.cell;
  if (outStrategy)
    *outStrategy = d.strategy;
  return d.height;
}

MacroSampleFn MakeRuleGraphMacroSampler(const WorldTerrainContext& ctx, const TangentFrame& frame, std::uint64_t regionSeed)
{
  const double vScale = std::max(1.0, ctx.verticalScale);
  return [ctx, frame, regionSeed, vScale](double wx, double wz) -> MacroCellSample
  {
    const SampleDetail det = SampleWorldSurface(ctx, frame, wx, wz, 1.0, regionSeed);
    MacroCellSample ms{};
    ms.macroElevM = det.macroElevM;
    ms.signedPlayableY = det.macroElevM / vScale;
    ms.playableY = std::max(2.5, ms.signedPlayableY);
    ms.riverMask = det.riverMask;
    ms.valleyMask = det.valleyMask;
    ms.riverWaterY = det.riverWaterY;
    ms.snowlineM = det.snowlinePlayableY * vScale;
    ms.weathering01 = det.weathering01;
    ms.tectonicStrain = det.tectonicStrain;
    ms.crustAgeNorm = det.crustAgeNorm;
    ms.coastalDistNorm = det.coastalDistNorm;
    ms.riverFlowX = det.riverFlowX;
    ms.riverFlowZ = det.riverFlowZ;
    ms.riverSignedDistM = det.riverSignedDistM;
    ms.riverDischargeM3S = det.riverDischargeM3S;
    ms.windX = det.windX;
    ms.windZ = det.windZ;
    ms.windSpeedMS = det.windSpeedMS;
    ms.strikeX = det.strikeX;
    ms.strikeZ = det.strikeZ;
    if (ctx.grid && ctx.surface)
    {
      constexpr double kMacroGradStepM = 400.0;
      const double ePx = Geo::SampleSeamlessSurfaceElevation(*ctx.grid, *ctx.surface, LocalToSphereDir(frame, wx + kMacroGradStepM, wz), ctx.radiusMeters, 0.0, regionSeed);
      const double eMx = Geo::SampleSeamlessSurfaceElevation(*ctx.grid, *ctx.surface, LocalToSphereDir(frame, wx - kMacroGradStepM, wz), ctx.radiusMeters, 0.0, regionSeed);
      const double ePz = Geo::SampleSeamlessSurfaceElevation(*ctx.grid, *ctx.surface, LocalToSphereDir(frame, wx, wz + kMacroGradStepM), ctx.radiusMeters, 0.0, regionSeed);
      const double eMz = Geo::SampleSeamlessSurfaceElevation(*ctx.grid, *ctx.surface, LocalToSphereDir(frame, wx, wz - kMacroGradStepM), ctx.radiusMeters, 0.0, regionSeed);
      const double downX = eMx - ePx;
      const double downZ = eMz - ePz;
      const double dLen = std::hypot(downX, downZ);
      if (dLen > 1e-4)
      {
        ms.slopeDirX = downX / dLen;
        ms.slopeDirZ = downZ / dLen;
        // Topographic wind deflection: steep slopes deflect prevailing wind tangentially along contours
        const double gradRatio = std::clamp(dLen / (2.0 * kMacroGradStepM * 0.25), 0.0, 0.48);
        const double wDotN = ms.windX * ms.slopeDirX + ms.windZ * ms.slopeDirZ;
        const double dwx = ms.windX - gradRatio * wDotN * ms.slopeDirX;
        const double dwz = ms.windZ - gradRatio * wDotN * ms.slopeDirZ;
        const double dwL = std::hypot(dwx, dwz);
        if (dwL > 1e-4)
        {
          ms.windX = dwx / dwL;
          ms.windZ = dwz / dwL;
        }
      }
    }
    if (ctx.surface && det.cell >= 0 && det.cell < static_cast<int>(ctx.surface->cells.size()))
    {
      const auto& cs = ctx.surface->cells[det.cell];
      ms.tempC = cs.temperatureC;
      ms.precipM = cs.precipitationMetersYr;
      const double drainSupply = std::clamp(std::log10(1.0 + std::max(0.0, cs.drainageAreaM2) / 1.0e8) / 4.0, 0.0, 1.0);
      ms.sedimentIndex = std::clamp(0.55 * drainSupply + 0.45 * det.weathering01, 0.0, 1.0);
    }
    ms.surfR = det.strategy.surfaceR;
    ms.surfG = det.strategy.surfaceG;
    ms.surfB = det.strategy.surfaceB;
    ms.rockR = det.strategy.rockR;
    ms.rockG = det.strategy.rockG;
    ms.rockB = det.strategy.rockB;
    ms.cliffR = det.strategy.cliffR;
    ms.cliffG = det.strategy.cliffG;
    ms.cliffB = det.strategy.cliffB;
    ms.snowR = det.strategy.snowR;
    ms.snowG = det.strategy.snowG;
    ms.snowB = det.strategy.snowB;
    ms.shoreR = det.strategy.shoreR;
    ms.shoreG = det.strategy.shoreG;
    ms.shoreB = det.strategy.shoreB;
    ms.biomeId = det.biomeId;
    ms.lithology = det.lithologyId;
    ms.shaderPattern = det.shaderPattern;
    return ms;
  };
}

namespace
{
void ApplySingleGeoEdifice(const PlacedGeoEdifice& ed,
                           const TangentFrame& frame,
                           double wx,
                           double wz,
                           double macroElevM,
                           double& ioHeight,
                           float& ioRiverMask,
                           float& ioLakeMask,
                           double& ioLakeWaterY,
                           float settlementPadBlend,
                           float wonderBlend)
{
  (void)ioRiverMask;
  const double keep = (1.0 - std::clamp(static_cast<double>(settlementPadBlend), 0.0, 1.0)) * (1.0 - std::clamp(static_cast<double>(wonderBlend), 0.0, 1.0));
  if (keep <= 1.0e-4)
    return;

  auto smoothstep01 = [](double e0, double e1, double x) -> double
  {
    if (e0 < e1)
    {
      const double t = std::clamp((x - e0) / std::max(1.0e-9, e1 - e0), 0.0, 1.0);
      return t * t * (3.0 - 2.0 * t);
    }
    const double t = std::clamp((e0 - x) / std::max(1.0e-9, e0 - e1), 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
  };

  double ex = 0.0, ez = 0.0;
  ProjectSphereToLocal(frame, ed.sphereDir, ex, ez);
  const double dx = wx - ex;
  const double dz = wz - ez;

  const double stepAxis = 1.0e-3;
  double ax1 = 0.0, az1 = 0.0;
  ProjectSphereToLocal(frame, (ed.sphereDir + ed.axisDir * stepAxis).normalized(), ax1, az1);
  double ax = ax1 - ex;
  double az = az1 - ez;
  const double aLen = std::hypot(ax, az);
  if (aLen > 1.0e-6)
  {
    ax /= aLen;
    az /= aLen;
  }
  else
  {
    ax = 1.0;
    az = 0.0;
  }
  const double px = -az;
  const double pz = ax;

  const double u = dx * ax + dz * az;
  const double v = dx * px + dz * pz;
  const double elong = std::clamp(ed.elongation, 1.0, 2.8);
  const double R = std::max(250.0, ed.radiusM);

  // Submarine 1D connecting arc / hotspot ridge (for IslandArcVolcano and SeamountGuyot chains)
  if (ed.hasLinkNext && (ed.kind == GeoEdificeKind::IslandArcVolcano || ed.kind == GeoEdificeKind::SeamountGuyot))
  {
    const double oceanGate = smoothstep01(15.0, -45.0, macroElevM);
    if (oceanGate > 1.0e-4)
    {
      double nx = 0.0, nz = 0.0;
      ProjectSphereToLocal(frame, ed.linkNextDir, nx, nz);
      const double sx = nx - ex;
      const double sz = nz - ez;
      const double sLen2 = sx * sx + sz * sz;
      if (sLen2 > 100.0)
      {
        const double tSeg = std::clamp((dx * sx + dz * sz) / sLen2, 0.0, 1.0);
        const double qx = ex + tSeg * sx;
        const double qz = ez + tSeg * sz;
        const double rw = std::max(450.0, ed.ridgeLinkWidthM);
        const double dSeg = std::hypot(wx - qx, wz - qz);
        if (dSeg < rw * 2.2)
        {
          Math::FractalParameters wp{};
          wp.octaves = 3;
          wp.lacunarity = 2.0;
          wp.gain = 0.48;
          const double nWarp = Math::Fbm2D(wx * 0.0009, wz * 0.0009, ed.seed ^ 0x71D6EULL, wp) * rw * 0.28;
          const double dW = std::max(0.0, dSeg + nWarp);
          const double ridgeProf = smoothstep01(rw * 1.9, 0.0, dW);
          const double ridgePeakY = (ed.kind == GeoEdificeKind::IslandArcVolcano) ? -32.0 : -58.0;
          const double wR = ridgeProf * 0.72 * oceanGate * keep;
          const double targetY = ioHeight * (1.0 - wR) + std::max(ioHeight, ridgePeakY) * wR;
          ioHeight = std::max(ioHeight, targetY);
        }
      }
    }
  }

  const double maxReach = R * elong * 1.48;
  if (dx * dx + dz * dz > maxReach * maxReach)
    return;

  const double ph1 = static_cast<double>(ed.seed & 4095ULL) / 4096.0 * kTwoPi;
  const double ph2 = static_cast<double>((ed.seed >> 12) & 4095ULL) / 4096.0 * kTwoPi;
  const double ph3 = static_cast<double>((ed.seed >> 24) & 4095ULL) / 4096.0 * kTwoPi;

  const double us = u / elong;
  double vs = v;
  if (ed.kind == GeoEdificeKind::CoralAtoll)
    vs -= 0.18 * (us * us) / R * ((ed.seed & 1ULL) ? 1.0 : -1.0);

  const double warpAmp = (ed.kind == GeoEdificeKind::CoralAtoll || ed.kind == GeoEdificeKind::IslandArcVolcano) ? 0.27 : ((ed.kind == GeoEdificeKind::Caldera) ? 0.23 : 0.18);
  const double wFreq = 1.55 / R;
  Math::FractalParameters warpP{};
  warpP.octaves = 3;
  warpP.lacunarity = 2.05;
  warpP.gain = 0.50;
  Math::FractalParameters detailP{};
  detailP.octaves = 4;
  detailP.lacunarity = 2.10;
  detailP.gain = 0.48;
  const double wu = Math::Fbm2D(us * wFreq, vs * wFreq, ed.seed ^ 0x1111ULL, warpP) * R * warpAmp;
  const double wv = Math::Fbm2D(us * wFreq + 13.7, vs * wFreq - 8.3, ed.seed ^ 0x2222ULL, warpP) * R * warpAmp;
  const double uw = us + wu;
  const double vw = vs + wv;
  const double r = std::hypot(uw, vw);
  const double rn = r / R;
  const double theta = std::atan2(vw, uw);

  if (ed.kind == GeoEdificeKind::Stratovolcano)
  {
    const double landGate = smoothstep01(-20.0, 45.0, macroElevM) * keep;
    if (landGate <= 1.0e-4)
      return;
    const double lobe = 1.0 + 0.19 * std::cos(2.0 * theta) + 0.13 * std::cos(3.0 * theta + ph1) + 0.07 * std::sin(5.0 * theta + ph2);
    const double re = rn / std::max(0.55, lobe);
    if (re >= 1.05)
      return;

    const double skirt = smoothstep01(1.05, 0.72, re);
    const double concave = std::pow(std::clamp(1.0 - re, 0.0, 1.0), 2.20);
    double delta = concave * (ed.heightM * 1.22);

    const double gullyEnv = smoothstep01(0.06, 0.24, re) * smoothstep01(0.96, 0.40, re);
    const double rayAng = std::sin(theta * 11.0 + ph1) * 0.55 + std::sin(theta * 19.0 + ph2) * 0.30 + Math::Fbm2D(uw * 3.8 / R, vw * 3.8 / R, ed.seed ^ 0x3333ULL, detailP) * 0.65;
    const double ravine = std::pow(std::clamp(0.5 - 0.5 * rayAng, 0.0, 1.0), 1.65);
    delta -= ravine * gullyEnv * ed.heightM * 0.19;

    const double ridgeTex = Math::Ridged2D(uw * 3.0 / R, vw * 3.0 / R, ed.seed ^ 0x4444ULL, detailP);
    delta += (ridgeTex - 0.32) * gullyEnv * ed.heightM * 0.14;

    const double cr = std::clamp(ed.craterRatio, 0.04, 0.18);
    if (re < cr * 1.15)
    {
      const double cT = smoothstep01(cr * 1.15, 0.0, re);
      delta -= cT * cT * ed.craterDepthM;
    }

    if (ed.breachStrength > 0.05)
    {
      const double dAng = std::atan2(std::sin(theta - ed.breachAngleRad), std::cos(theta - ed.breachAngleRad));
      const double wedge = std::exp(-(dAng * dAng) / (2.0 * 0.34 * 0.34)) * smoothstep01(0.85, 0.20, re) * smoothstep01(0.02, 0.14, re);
      delta -= wedge * ed.breachStrength * ed.heightM * 0.42;
    }

    ioHeight += delta * skirt * landGate;
  }
  else if (ed.kind == GeoEdificeKind::Caldera)
  {
    const double landGate = smoothstep01(-15.0, 40.0, macroElevM) * keep;
    if (landGate <= 1.0e-4)
      return;
    const double lobe = 1.0 + 0.17 * std::cos(2.0 * theta + ph1) + 0.12 * std::sin(3.0 * theta + ph2) + 0.06 * std::cos(5.0 * theta + ph3);
    const double re = rn / std::max(0.58, lobe);
    if (re >= 1.12)
      return;

    const double cr = std::clamp(ed.craterRatio, 0.36, 0.62);
    const double rimUndul = 0.78 + 0.32 * Math::Fbm2D(uw * 3.2 / R, vw * 3.2 / R, ed.seed ^ 0x5555ULL, detailP);
    const double outerApron = smoothstep01(1.10, cr, re) * std::pow(std::clamp(1.0 - std::max(0.0, re - cr) / std::max(0.25, 1.10 - cr), 0.0, 1.0), 1.45) * ed.heightM * rimUndul;

    const double innerFloorT = smoothstep01(cr * 1.02, cr * 0.76, re);
    const double rimCrest = std::exp(-std::pow((re - cr) / 0.11, 2.0)) * ed.heightM * 0.24 * rimUndul;
    double delta = outerApron * (1.0 - innerFloorT) + rimCrest - innerFloorT * ed.craterDepthM;

    if (ed.breachStrength > 0.10)
    {
      const double dAng = std::atan2(std::sin(theta - ed.breachAngleRad), std::cos(theta - ed.breachAngleRad));
      const double bW = std::exp(-(dAng * dAng) / (2.0 * 0.24 * 0.24)) * smoothstep01(cr + 0.32, cr * 0.75, re) * smoothstep01(cr * 0.45, cr * 0.88, re);
      delta -= bW * ed.breachStrength * (ed.heightM * 0.75 + ed.craterDepthM * 0.45);
    }

    double domeMask = 0.0;
    if (ed.hasCentralIsland)
    {
      const double domOffU = std::cos(ph2) * cr * 0.28 * R;
      const double domOffV = std::sin(ph2) * cr * 0.28 * R;
      const double dDom = std::hypot(uw - domOffU, vw - domOffV) / (cr * 0.34 * R);
      if (dDom < 1.0)
      {
        domeMask = std::pow(1.0 - dDom, 1.65);
        delta += domeMask * (ed.craterDepthM * 0.82 + ed.heightM * 0.25);
      }
    }

    const double baseBefore = ioHeight;
    const double blend = smoothstep01(1.12, 0.92, re) * landGate;
    ioHeight = baseBefore + delta * blend;

    if (ed.hasCalderaLake && ed.breachStrength < 0.35 && innerFloorT > 0.72 && domeMask < 0.28)
    {
      const double lakeElev = baseBefore - ed.craterDepthM * 0.48;
      if (ioHeight < lakeElev + 1.5)
      {
        const float lMask = static_cast<float>(smoothstep01(0.72, 0.94, innerFloorT) * smoothstep01(0.28, 0.05, domeMask) * landGate);
        ioLakeMask = std::max(ioLakeMask, lMask);
        ioLakeWaterY = std::max(2.0, lakeElev);
      }
    }
  }
  else if (ed.kind == GeoEdificeKind::ShieldVolcano)
  {
    const double landGate = smoothstep01(-20.0, 40.0, macroElevM) * keep;
    if (landGate <= 1.0e-4)
      return;
    const double re = rn;
    if (re >= 1.10)
      return;
    const double dome = std::pow(std::clamp(1.0 - std::pow(re / 1.10, 1.85), 0.0, 1.0), 1.30) * ed.heightM;
    const double riftSpine = std::exp(-std::pow(vw / (R * 0.26), 2.0)) * smoothstep01(1.05, 0.12, std::abs(uw) / R) * ed.heightM * 0.22;
    const double flows = (Math::Fbm2D(uw * 3.5 / R, vw * 3.5 / R, ed.seed ^ 0x6666ULL, detailP) - 0.1) * ed.heightM * 0.08 * smoothstep01(1.05, 0.20, re);
    double delta = dome + riftSpine + flows;
    const double cr = std::clamp(ed.craterRatio, 0.06, 0.16);
    if (re < cr)
      delta -= smoothstep01(cr, 0.0, re) * ed.craterDepthM;
    ioHeight += delta * landGate;
  }
  else if (ed.kind == GeoEdificeKind::IslandArcVolcano)
  {
    const double oceanGate = smoothstep01(15.0, -45.0, macroElevM) * keep;
    if (oceanGate <= 1.0e-4)
      return;
    const double lobe = 1.0 + 0.24 * std::cos(2.0 * theta + ph1) + 0.17 * std::sin(3.0 * theta + ph2) + 0.09 * std::cos(5.0 * theta + ph3);
    const double re = rn / std::max(0.52, lobe);
    if (re >= 1.25)
      return;

    const double baseSeafloor = std::min(ioHeight, -28.0);
    const double coneProf = std::pow(std::clamp(1.0 - re / 1.18, 0.0, 1.0), 1.85);
    const double flankTex = (Math::Ridged2D(uw * 4.2 / R, vw * 4.2 / R, ed.seed ^ 0x7777ULL, detailP) - 0.35) * 9.0 * smoothstep01(1.10, 0.18, re);
    double islandY = baseSeafloor + coneProf * (ed.heightM - baseSeafloor) + flankTex;

    const double cr = std::clamp(ed.craterRatio, 0.07, 0.18);
    if (re < cr * 1.2)
      islandY -= smoothstep01(cr * 1.2, 0.0, re) * ed.craterDepthM;
    if (ed.breachStrength > 0.15)
    {
      const double dAng = std::atan2(std::sin(theta - ed.breachAngleRad), std::cos(theta - ed.breachAngleRad));
      const double cove = std::exp(-(dAng * dAng) / (2.0 * 0.42 * 0.42)) * smoothstep01(0.92, 0.18, re);
      islandY -= cove * ed.breachStrength * (ed.heightM * 0.55 + 14.0);
    }

    const double blend = smoothstep01(1.25, 0.78, re) * oceanGate;
    ioHeight = std::max(ioHeight, ioHeight * (1.0 - blend) + islandY * blend);
  }
  else if (ed.kind == GeoEdificeKind::SeamountGuyot)
  {
    const double oceanGate = smoothstep01(15.0, -55.0, macroElevM) * keep;
    if (oceanGate <= 1.0e-4)
      return;
    const double lobe = 1.0 + 0.18 * std::cos(3.0 * theta + ph1) + 0.10 * std::sin(2.0 * theta + ph2);
    const double re = rn / std::max(0.58, lobe);
    if (re >= 1.18)
      return;

    const double baseFloor = ioHeight;
    const double rawCone = std::pow(std::clamp(1.0 - re / 1.15, 0.0, 1.0), 1.65) * ed.heightM;
    const double capFrac = 0.88 - 0.36 * std::clamp(ed.ageProgress01, 0.0, 1.0);
    const double capH = ed.heightM * capFrac;
    const double guyotH = (rawCone > capH) ? (capH + (rawCone - capH) * (1.0 - 0.88 * ed.ageProgress01)) : rawCone;
    const double targetY = std::min(-10.0, baseFloor + guyotH);
    const double blend = smoothstep01(1.18, 0.82, re) * oceanGate;
    ioHeight = std::max(ioHeight, baseFloor * (1.0 - blend) + targetY * blend);
  }
  else if (ed.kind == GeoEdificeKind::CoralAtoll)
  {
    const double oceanGate = smoothstep01(12.0, -35.0, macroElevM) * keep;
    if (oceanGate <= 1.0e-4)
      return;
    const double lobe = 1.0 + 0.22 * std::cos(2.0 * theta + ph1) + 0.15 * std::sin(3.0 * theta + ph2) + 0.08 * std::cos(5.0 * theta + ph3);
    const double re = rn / std::max(0.54, lobe);
    if (re >= 1.24)
      return;

    const double cr = std::clamp(ed.craterRatio, 0.54, 0.78);
    const double ringDist = std::abs(re - cr);
    const double ringProfile = std::exp(-std::pow(ringDist / 0.105, 2.0));

    // Break the coral ring with 3..5 deep tidal passes (Hoa channels) + windward/leeward asymmetry
    const int nPasses = 3 + static_cast<int>((ed.seed >> 4) % 3ULL);
    double passCut = 0.0;
    for (int p = 0; p < nPasses; ++p)
    {
      const double pAng = ed.breachAngleRad + (static_cast<double>(p) + 0.28 * std::sin(ph2 + p * 2.1)) * (kTwoPi / static_cast<double>(nPasses));
      const double dA = std::atan2(std::sin(theta - pAng), std::cos(theta - pAng));
      const double pw = 0.16 + 0.07 * std::abs(std::cos(ph1 + p * 1.7));
      passCut = std::max(passCut, std::exp(-(dA * dA) / (2.0 * pw * pw)));
    }
    const double windward = 0.55 + 0.45 * std::cos(theta - ph1);
    const double motuTex = Math::Fbm2D(uw * 6.5 / R, vw * 6.5 / R, ed.seed ^ 0x8888ULL, detailP);
    const double rimTopY = -1.2 + (ed.heightM + 1.4) * (0.42 + 0.58 * windward) + motuTex * 1.1;
    const double passFloorY = -7.5 - 3.5 * ed.breachStrength;
    const double brokenRimY = rimTopY * (1.0 - passCut * 0.92) + passFloorY * (passCut * 0.92);

    const double lagoonMask = smoothstep01(cr + 0.06, cr - 0.14, re);
    const double patchNoise = Math::Fbm2D(uw * 5.2 / R, vw * 5.2 / R, ed.seed ^ 0x9999ULL, detailP);
    const double patchReef = smoothstep01(0.46, 0.78, patchNoise) * 4.2;
    double lagoonY = -ed.craterDepthM + patchReef;

    if (ed.hasCentralIsland && re < cr * 0.58)
    {
      const double islR = re / (cr * 0.56);
      const double islLobe = 1.0 + 0.26 * std::cos(3.0 * theta + ph2) + 0.14 * std::sin(2.0 * theta + ph3);
      const double iRe = islR / std::max(0.55, islLobe);
      if (iRe < 1.0)
      {
        const double peak = std::pow(1.0 - iRe, 1.75) * (26.0 + 18.0 * windward);
        const double crags = Math::Ridged2D(uw * 7.0 / R, vw * 7.0 / R, ed.seed ^ 0xAAAAULL, detailP) * 6.5 * (1.0 - iRe);
        lagoonY = std::max(lagoonY, -4.5 + peak + crags);
      }
    }

    const double platformMask = smoothstep01(cr + 0.28, cr - 0.02, re);
    const double atollY = lagoonY * lagoonMask + brokenRimY * (1.0 - lagoonMask);
    const double combinedAtollY = std::max(atollY, brokenRimY * ringProfile + (-16.0) * (1.0 - ringProfile));
    const double finalBlend = std::max(platformMask, ringProfile) * smoothstep01(1.24, 0.96, re) * oceanGate;
    ioHeight = ioHeight * (1.0 - finalBlend) + combinedAtollY * finalBlend;
  }
}
} // namespace

void ApplyGeoEdificesToPoint(const WorldTerrainContext& ctx,
                             const TangentFrame& frame,
                             double wx,
                             double wz,
                             double macroElevM,
                             double& ioHeight,
                             float& ioRiverMask,
                             float& ioLakeMask,
                             double& ioLakeWaterY,
                             float settlementPadBlend,
                             float wonderBlend)
{
  const PlanetDerivedData* drv = ctx.derived;
  if (!drv || drv->placedEdifices.empty())
    return;
  const Math::Vec dirUnit = LocalToSphereDir(frame, wx, wz);
  if (!drv->edificeIndex.Empty() && drv->edificeIndex.PointCount() == static_cast<int>(drv->placedEdifices.size()))
  {
    const double searchChordR = (drv->maxEdificeRadiusM * 1.10) / std::max(1.0, frame.playableRadiusM) + 2.0e-4;
    std::array<int, 24> stackHits{};
    int stackCount = 0;
    std::vector<int> overflowHits;
    drv->edificeIndex.RadiusSearch(dirUnit,
                                   searchChordR,
                                   [&](int idx, double)
                                   {
                                     if (stackCount < static_cast<int>(stackHits.size()))
                                       stackHits[stackCount++] = idx;
                                     else
                                       overflowHits.push_back(idx);
                                     return true;
                                   });
    if (overflowHits.empty())
    {
      if (stackCount > 1)
        std::sort(stackHits.begin(), stackHits.begin() + stackCount);
      for (int i = 0; i < stackCount; ++i)
        ApplySingleGeoEdifice(drv->placedEdifices[stackHits[i]], frame, wx, wz, macroElevM, ioHeight, ioRiverMask, ioLakeMask, ioLakeWaterY, settlementPadBlend, wonderBlend);
    }
    else
    {
      overflowHits.insert(overflowHits.begin(), stackHits.begin(), stackHits.begin() + stackCount);
      std::sort(overflowHits.begin(), overflowHits.end());
      for (int idx : overflowHits)
        ApplySingleGeoEdifice(drv->placedEdifices[idx], frame, wx, wz, macroElevM, ioHeight, ioRiverMask, ioLakeMask, ioLakeWaterY, settlementPadBlend, wonderBlend);
    }
  }
  else
  {
    for (const auto& ed : drv->placedEdifices)
      ApplySingleGeoEdifice(ed, frame, wx, wz, macroElevM, ioHeight, ioRiverMask, ioLakeMask, ioLakeWaterY, settlementPadBlend, wonderBlend);
  }
}

SampleDetail SampleAuthoritativeSurface(const WorldTerrainContext& ctx, const TangentFrame& frame, double wx, double wz, double reliefScale, std::uint64_t regionSeed)
{
  SampleDetail det = SampleWorldSurface(ctx, frame, wx, wz, reliefScale, regionSeed);
  const double vScale = std::max(1.0, ctx.verticalScale);

  if (ctx.worldgen && det.landformBlendCount > 0)
  {
    const bool inRiverCorridor =
      (!det.isOcean && det.macroElevM > -110.0 && (det.valleyMask > 0.03f || det.riverMask > 0.02f) && det.wonderBlend <= 0.35f && det.settlementPadBlend <= 0.65f);
    const int evalRes = inRiverCorridor ? 12 : 4;
    const double evalStep = inRiverCorridor ? 10.0 : 5.0;
    const double evalSpan = evalStep * static_cast<double>(evalRes);
    const double evalHalf = evalSpan * 0.5;
    const int evalStride = evalRes + 1;
    const int evalVerts = evalStride * evalStride;
    const int midCell = evalRes / 2;
    const int midIdx = midCell * evalStride + midCell;

    MacroSampleFn macroFn;
    bool hasMacroFn = false;
    std::vector<SampleDetail> patchDets;
    std::vector<double> patchHeights;
    if (inRiverCorridor)
    {
      patchDets.resize(static_cast<size_t>(evalVerts));
      patchHeights.assign(static_cast<size_t>(evalVerts), 0.0);
      for (int iz = 0; iz <= evalRes; ++iz)
      {
        const double pz = wz - evalHalf + iz * evalStep;
        for (int ix = 0; ix <= evalRes; ++ix)
        {
          const double px = wx - evalHalf + ix * evalStep;
          const int pIdx = iz * evalStride + ix;
          patchDets[static_cast<size_t>(pIdx)] = (ix == midCell && iz == midCell) ? det : SampleWorldSurface(ctx, frame, px, pz, reliefScale, regionSeed);
          patchHeights[static_cast<size_t>(pIdx)] = patchDets[static_cast<size_t>(pIdx)].height;
        }
      }
    }

    double sumGraphW = 0.0;
    double sumGraphH = 0.0;
    double sumSlopeDeg = 0.0;
    double sumWaterW = 0.0;
    double sumGraphWater = 0.0;
    std::vector<double> patchSumW(inRiverCorridor ? static_cast<size_t>(evalVerts) : 0, 0.0);
    std::vector<double> patchSumH(inRiverCorridor ? static_cast<size_t>(evalVerts) : 0, 0.0);

    for (int m = 0; m < det.landformBlendCount; ++m)
    {
      const double alpha = det.landformBlends[m].weight;
      if (alpha <= 1.0e-4)
        continue;
      const LandformDef* boundLf = FindLandformById(*ctx.worldgen, det.landformBlends[m].landformId);
      if (!boundLf || boundLf->terrainGraphJson.empty())
        continue;
      if (!hasMacroFn)
      {
        macroFn = MakeRuleGraphMacroSampler(ctx, frame, regionSeed);
        hasMacroFn = true;
      }
      std::vector<double> gh;
      std::vector<double> gw;
      if (RuleGraphEngine::EvaluateHeightGrid(boundLf->terrainGraphJson, wx - evalHalf, wz - evalHalf, evalSpan, evalRes, regionSeed, macroFn, vScale, gh, 2, &gw)
          && static_cast<int>(gh.size()) == evalVerts)
      {
        const bool isMarineGraph = (boundLf->domain == "ocean" || HasTag(boundLf->tags, "marine"));
        const bool isCoastalGraph = !isMarineGraph
                                    && (boundLf->terrainGraphJson.find("CoastalProfile2D") != std::string::npos || HasTag(boundLf->tags, "coastal")
                                        || HasTag(boundLf->tags, "fjord") || HasTag(boundLf->tags, "delta"));
        const double seaBlend = isMarineGraph ? std::clamp((-det.macroElevM + 10.0) / 70.0, 0.0, 1.0)
                                              : (isCoastalGraph ? std::clamp((det.macroElevM + 260.0) / 220.0, 0.0, 1.0) : std::clamp((det.macroElevM + 12.0) / 90.0, 0.0, 1.0));
        const double landMask = seaBlend * seaBlend * (3.0 - 2.0 * seaBlend);
        const double wonderKeep = 1.0 - std::clamp(static_cast<double>(det.wonderBlend), 0.0, 1.0);
        const double wg = alpha * landMask * (1.0 - static_cast<double>(det.settlementPadBlend)) * wonderKeep;
        sumGraphW += wg;
        sumGraphH += wg * gh[static_cast<size_t>(midIdx)];
        const double gDx = (gh[static_cast<size_t>(midIdx + 1)] - gh[static_cast<size_t>(midIdx - 1)]) / (2.0 * evalStep);
        const double gDz = (gh[static_cast<size_t>(midIdx + evalStride)] - gh[static_cast<size_t>(midIdx - evalStride)]) / (2.0 * evalStep);
        sumSlopeDeg += wg * std::atan(std::hypot(gDx, gDz)) * kRadToDeg;
        if (static_cast<int>(gw.size()) == evalVerts && det.wonderBlend < 0.65f)
        {
          sumWaterW += wg;
          sumGraphWater += wg * std::clamp(gw[static_cast<size_t>(midIdx)], 0.0, 1.0);
        }
        if (inRiverCorridor)
        {
          for (int pIdx = 0; pIdx < evalVerts; ++pIdx)
          {
            const SampleDetail& pd = patchDets[static_cast<size_t>(pIdx)];
            double pAlpha = 0.0;
            for (int pm = 0; pm < pd.landformBlendCount; ++pm)
            {
              if (pd.landformBlends[pm].landformId == det.landformBlends[m].landformId)
              {
                pAlpha = pd.landformBlends[pm].weight;
                break;
              }
            }
            if (pAlpha <= 1.0e-5)
              continue;
            const double pSea = isMarineGraph ? std::clamp((-pd.macroElevM + 10.0) / 70.0, 0.0, 1.0)
                                              : (isCoastalGraph ? std::clamp((pd.macroElevM + 260.0) / 220.0, 0.0, 1.0) : std::clamp((pd.macroElevM + 12.0) / 90.0, 0.0, 1.0));
            const double pLm = pSea * pSea * (3.0 - 2.0 * pSea);
            const double pWg = pAlpha * pLm * (1.0 - static_cast<double>(pd.settlementPadBlend)) * (1.0 - std::clamp(static_cast<double>(pd.wonderBlend), 0.0, 1.0));
            patchSumW[static_cast<size_t>(pIdx)] += pWg;
            patchSumH[static_cast<size_t>(pIdx)] += pWg * gh[static_cast<size_t>(pIdx)];
          }
        }
      }
    }

    if (sumGraphW > 1.0e-6)
    {
      const double wClamped = std::clamp(sumGraphW, 0.0, 1.0);
      const double scale = (sumGraphW > 1.0) ? (1.0 / sumGraphW) : 1.0;
      det.height = det.height * (1.0 - wClamped) + sumGraphH * scale;
    }
    double localBankFloorY = 1.0e9;
    if (inRiverCorridor)
    {
      for (int pIdx = 0; pIdx < evalVerts; ++pIdx)
      {
        const double sw = patchSumW[static_cast<size_t>(pIdx)];
        if (sw > 1.0e-6)
        {
          const double wC = std::clamp(sw, 0.0, 1.0);
          const double sc = (sw > 1.0) ? (1.0 / sw) : 1.0;
          patchHeights[static_cast<size_t>(pIdx)] = patchHeights[static_cast<size_t>(pIdx)] * (1.0 - wC) + patchSumH[static_cast<size_t>(pIdx)] * sc;
        }
        const int ix = pIdx % evalStride;
        const int iz = pIdx / evalStride;
        const double px = wx - evalHalf + ix * evalStep;
        const double pz = wz - evalHalf + iz * evalStep;
        SampleDetail& pd = patchDets[static_cast<size_t>(pIdx)];
        ApplyGeoEdificesToPoint(
          ctx, frame, px, pz, pd.macroElevM, patchHeights[static_cast<size_t>(pIdx)], pd.riverMask, pd.lakeMask, pd.lakeWaterY, pd.settlementPadBlend, pd.wonderBlend);
      }
      const double hydCap = std::max(0.0, std::min(det.riverWaterY, std::max(0.0, det.macroElevM / vScale)));
      localBankFloorY = ComputeLocalBankFloorY(patchHeights, patchDets, evalStride, evalRes, midCell, midCell, evalStep, vScale, 6, hydCap);
    }
    float microPond = 0.0f;
    if (sumWaterW > 1.0e-6)
    {
      const double wClamped = std::clamp(sumWaterW, 0.0, 1.0);
      const double scale = (sumWaterW > 1.0) ? (1.0 / sumWaterW) : 1.0;
      microPond = static_cast<float>(std::clamp(sumGraphWater * scale * wClamped, 0.0, 1.0));
    }
    // Planetary tectonic GeoEdifice layer (sparse stratovolcanoes, calderas, 1D island arcs, hotspot guyots, Darwinian coral atolls).
    ApplyGeoEdificesToPoint(ctx, frame, wx, wz, det.macroElevM, det.height, det.riverMask, det.lakeMask, det.lakeWaterY, det.settlementPadBlend, det.wonderBlend);

    const auto& hydroT = (ctx.worldgen ? ctx.worldgen->tuning : DefaultTuning()).hydrology;
    float outIce = 0.0f;
    float outLocalTemp = det.localTempC;
    const double localSlopeDeg = (sumGraphW > 1.0e-6) ? (sumSlopeDeg / sumGraphW) : 0.0;
    ApplyPostTerrainHydrologyAndCryosphere(det, hydroT, vScale, wx, wz, regionSeed, microPond, localSlopeDeg, det.height, det.riverMask, outIce, outLocalTemp, localBankFloorY);
    det.iceMask = outIce;
    det.localTempC = outLocalTemp;
  }
  else
  {
    ApplyGeoEdificesToPoint(ctx, frame, wx, wz, det.macroElevM, det.height, det.riverMask, det.lakeMask, det.lakeWaterY, det.settlementPadBlend, det.wonderBlend);
    const auto& hydroT = (ctx.worldgen ? ctx.worldgen->tuning : DefaultTuning()).hydrology;
    float outIce = 0.0f;
    float outLocalTemp = det.localTempC;
    ApplyPostTerrainHydrologyAndCryosphere(det, hydroT, vScale, wx, wz, regionSeed, 0.0f, 0.0, det.height, det.riverMask, outIce, outLocalTemp);
    det.iceMask = outIce;
    det.localTempC = outLocalTemp;
  }

  // Post-terrain local surface cover rule-graph blend for SampleAuthoritativeSurface (matches BuildChunkData).
  if (ctx.worldgen && det.biomeBlendCount > 0)
  {
    SurfaceContextSample sc{};
    sc.wx = wx;
    sc.wz = wz;
    sc.localElevM = det.height * vScale;
    sc.localTempC = static_cast<double>(det.localTempC);
    sc.precipM = (ctx.surface && det.cell >= 0 && det.cell < static_cast<int>(ctx.surface->cells.size())) ? ctx.surface->cells[det.cell].precipitationMetersYr : 1.0;
    sc.slopeDeg = 6.0;
    sc.aspectSun = 0.5;
    sc.tpiLocalM = 0.0;
    sc.riverMask = static_cast<double>(det.riverMask);
    sc.valleyMask = static_cast<double>(det.valleyMask);
    sc.iceMask = static_cast<double>(det.iceMask);
    sc.snowlineM = det.snowlineSimM;
    sc.weathering01 = static_cast<double>(det.weathering01);
    sc.coastalDistNorm = static_cast<double>(det.coastalDistNorm);
    const std::vector<SurfaceContextSample> oneSample{ sc };

    double sumSw = 0.0;
    double sr = 0.0, sg = 0.0, sb = 0.0;
    double shr = 0.0, shg = 0.0, shb = 0.0;
    double wr = 0.0, wgC = 0.0, wb = 0.0;
    double soilSum = 0.0, rockSum = 0.0, wetSum = 0.0, snowSum = 0.0;
    int bestFab = det.groundFabricId;
    double bestFabW = -1.0;

    for (int m = 0; m < det.biomeBlendCount; ++m)
    {
      const double alpha = det.biomeBlends[m].weight;
      if (alpha <= 1.0e-4)
        continue;
      const BiomeDef* bm = FindBiomeById(*ctx.worldgen, det.biomeBlends[m].biomeId);
      if (!bm || bm->surfaceGraphJson.empty())
        continue;
      const auto sgRes = RuleGraphEngine::EvaluateSurfaceGrid(bm->surfaceGraphJson, 1, oneSample, regionSeed, false);
      if (!sgRes.ok || sgRes.surfR.empty())
        continue;
      sumSw += alpha;
      sr += alpha * sgRes.surfR[0];
      sg += alpha * sgRes.surfG[0];
      sb += alpha * sgRes.surfB[0];
      shr += alpha * sgRes.shoreR[0];
      shg += alpha * sgRes.shoreG[0];
      shb += alpha * sgRes.shoreB[0];
      wr += alpha * sgRes.waterR[0];
      wgC += alpha * sgRes.waterG[0];
      wb += alpha * sgRes.waterB[0];
      soilSum += alpha * sgRes.soilDepthM[0];
      rockSum += alpha * sgRes.rockExposure[0];
      wetSum += alpha * sgRes.wetness[0];
      snowSum += alpha * sgRes.snowBias[0];
      if (alpha > bestFabW)
      {
        bestFabW = alpha;
        bestFab = sgRes.groundFabricId[0];
      }
    }
    if (sumSw > 1.0e-5)
    {
      const float t = static_cast<float>(std::clamp(sumSw, 0.0, 1.0));
      const double inv = 1.0 / sumSw;
      det.strategy.surfaceR = det.strategy.surfaceR * (1.0f - t) + static_cast<float>(sr * inv) * t;
      det.strategy.surfaceG = det.strategy.surfaceG * (1.0f - t) + static_cast<float>(sg * inv) * t;
      det.strategy.surfaceB = det.strategy.surfaceB * (1.0f - t) + static_cast<float>(sb * inv) * t;
      det.strategy.shoreR = det.strategy.shoreR * (1.0f - t) + static_cast<float>(shr * inv) * t;
      det.strategy.shoreG = det.strategy.shoreG * (1.0f - t) + static_cast<float>(shg * inv) * t;
      det.strategy.shoreB = det.strategy.shoreB * (1.0f - t) + static_cast<float>(shb * inv) * t;
      det.waterTintRgb[0] = det.waterTintRgb[0] * (1.0f - t) + static_cast<float>(wr * inv) * t;
      det.waterTintRgb[1] = det.waterTintRgb[1] * (1.0f - t) + static_cast<float>(wgC * inv) * t;
      det.waterTintRgb[2] = det.waterTintRgb[2] * (1.0f - t) + static_cast<float>(wb * inv) * t;
      det.soilDepthM = det.soilDepthM * (1.0f - t) + static_cast<float>(soilSum * inv) * t;
      det.rockExposureBias = static_cast<float>(rockSum * inv) * t;
      det.groundWetness = static_cast<float>(wetSum * inv) * t;
      det.snowBias = static_cast<float>(snowSum * inv) * t;
      if (t >= 0.45f)
        det.groundFabricId = bestFab;
    }
  }
  return det;
}

WaterSample SampleWaterAt(const WorldTerrainContext& ctx, const TangentFrame& frame, double wx, double wz, double reliefScale, std::uint64_t regionSeed)
{
  const SampleDetail det = SampleAuthoritativeSurface(ctx, frame, wx, wz, reliefScale, regionSeed);
  WaterSample ws{};
  ws.bedY = det.height;
  ws.tempC = det.localTempC;
  ws.tintRgb = det.waterTintRgb;
  ws.isFrozen = (det.iceMask >= 0.50f);
  ws.hasWater = (!ws.isFrozen && det.waterDepthM > 0.015f && det.waterSurfaceY > -1.0e8);
  if (ws.hasWater)
  {
    ws.waterSurfaceY = det.waterSurfaceY;
    ws.depthM = static_cast<double>(det.waterDepthM);
    ws.type = static_cast<WaterBodyType>(det.waterType);
    ws.flowVelX = det.waterFlowVelX;
    ws.flowVelZ = det.waterFlowVelZ;
    ws.salinity01 = det.waterSalinity01;
    ws.turbidity01 = det.waterTurbidity01;
  }
  else
  {
    ws.waterSurfaceY = det.height;
    ws.depthM = 0.0;
    ws.type = WaterBodyType::None;
  }
  return ws;
}

ChunkData BuildChunkData(const WorldTerrainContext& ctx,
                         const TangentFrame& frame,
                         int cx,
                         int cz,
                         double chunkSizeM,
                         int resolution,
                         double reliefScale,
                         std::uint64_t regionSeed,
                         bool includeSpawns,
                         bool includeImpostors)
{
  const auto& grid = *ctx.grid;
  const auto& surface = *ctx.surface;
  const auto* drv = ctx.derived;
  const double vScale = std::max(1.0, ctx.verticalScale);

  ChunkData cd{};
  cd.cx = cx;
  cd.cz = cz;
  cd.chunkSizeM = std::max(32.0, chunkSizeM);
  cd.resolution = std::clamp(resolution, 8, 48);
  cd.stride = cd.resolution + 1;
  cd.stepM = cd.chunkSizeM / cd.resolution;
  cd.x0 = cx * cd.chunkSizeM;
  cd.z0 = cz * cd.chunkSizeM;

  const int res = cd.resolution;
  const int stride = cd.stride;
  const int nVerts = stride * stride;
  const double step = cd.stepM;
  const double chunkSize = cd.chunkSizeM;
  const double x0 = cd.x0;
  const double z0 = cd.z0;

  cd.heights.assign(nVerts, 0.0);
  cd.smoothNormals.assign(nVerts, Eigen::Vector3f(0.0f, 1.0f, 0.0f));
  cd.cellIds.assign(nVerts, 0);
  cd.riverMasks.assign(nVerts, 0.0f);
  cd.valleyMasks.assign(nVerts, 0.0f);
  cd.roadMasks.assign(nVerts, 0.0f);
  cd.settlePadBlends.assign(nVerts, 0.0f);
  cd.riverWaterYs.assign(nVerts, 0.0);
  cd.snowlineYs.assign(nVerts, 640.0);
  cd.shaderPats.assign(nVerts, 3);
  cd.weatherVals.assign(nVerts, 0.45f);
  cd.wonderSurfFlags.assign(nVerts, 0);
  cd.wonderSurfRgb.assign(nVerts, { 0.5f, 0.5f, 0.5f });
  cd.wonderCliffFlags.assign(nVerts, 0);
  cd.wonderCliffRgb.assign(nVerts, { 0.4f, 0.4f, 0.4f });
  cd.wonderShaderIds.assign(nVerts, 0);
  cd.wonderFxStrengths.assign(nVerts, 0.0f);
  cd.feVals.assign(nVerts, 0.0f);
  cd.cuVals.assign(nVerts, 0.0f);
  cd.sVals.assign(nVerts, 0.0f);
  cd.mnVals.assign(nVerts, 0.0f);
  cd.auVals.assign(nVerts, 0.0f);
  cd.altIds.assign(nVerts, 0);
  cd.altStrs.assign(nVerts, 0.0f);
  cd.veinIds.assign(nVerts, 0);
  cd.veinStrs.assign(nVerts, 0.0f);
  cd.grainScales.assign(nVerts, 0.50f);
  cd.foldVals.assign(nVerts, 0.35f);
  cd.faultVals.assign(nVerts, 0.35f);
  cd.diffVals.assign(nVerts, 0.45f);
  cd.strats.resize(nVerts);
  cd.lfIds.resize(nVerts);
  cd.lfPrimaryWeights.assign(nVerts, 1.0);
  cd.macroElevs.assign(nVerts, 0.0);
  cd.riverFlowXs.assign(nVerts, 1.0f);
  cd.riverFlowZs.assign(nVerts, 0.0f);
  cd.riverSignedDists.assign(nVerts, 1.0e5f);
  cd.riverDischarges.assign(nVerts, 0.0f);
  cd.wonderBlends.assign(nVerts, 0.0f);
  cd.windXs.assign(nVerts, 0.88f);
  cd.windZs.assign(nVerts, 0.47f);
  cd.windSpeeds.assign(nVerts, 6.5f);
  cd.iceMasks.assign(nVerts, 0.0f);
  cd.localTempsC.assign(nVerts, 14.0f);
  cd.waterTints.assign(nVerts, { 0.11f, 0.48f, 0.68f });
  cd.groundFabricIds.assign(nVerts, 0);
  cd.groundWetnesses.assign(nVerts, 0.0f);
  cd.soilDepthsM.assign(nVerts, 0.8f);
  cd.rockExposureBiases.assign(nVerts, 0.0f);
  cd.snowBiases.assign(nVerts, 0.0f);
  cd.waterSurfaceYs.assign(nVerts, -1.0e9);
  cd.waterDepthsM.assign(nVerts, 0.0f);
  cd.waterSalinities.assign(nVerts, 0.0f);
  cd.waterTurbidities.assign(nVerts, 0.22f);
  cd.waterFlowVelXs.assign(nVerts, 0.0f);
  cd.waterFlowVelZs.assign(nVerts, 0.0f);
  cd.waterTypes.assign(nVerts, 0);

  // Sample a 1-cell-padded core grid first; if this chunk intersects any river corridor,
  // expand padding to (bankRadCells + 1) so the 60 m cross-channel bank-floor soft-min AND
  // central-difference border normals are 100% chunk-independent and bit-exact across chunk seams!
  const int baseRes = res + 2;
  const int baseStride = baseRes + 1;
  const int baseVerts = baseStride * baseStride;
  std::vector<SampleDetail> baseDets(static_cast<size_t>(baseVerts));
  bool chunkHasRiver = false;
  for (int izB = 0; izB <= baseRes; ++izB)
  {
    const double wz = (z0 - step) + izB * step;
    for (int ixB = 0; ixB <= baseRes; ++ixB)
    {
      const double wx = (x0 - step) + ixB * step;
      SampleDetail& det = baseDets[static_cast<size_t>(izB * baseStride + ixB)];
      det = SampleWorldSurface(ctx, frame, wx, wz, reliefScale, regionSeed);
      if (!det.isOcean && det.macroElevM > -110.0 && (det.valleyMask > 0.03f || det.riverMask > 0.02f))
        chunkHasRiver = true;
    }
  }

  const int bankRadCells = std::clamp(static_cast<int>(std::ceil(60.0 / std::max(1.0, step))), 1, 6);
  const int pad = chunkHasRiver ? (bankRadCells + 1) : 1;
  const int pRes = res + 2 * pad;
  const int pStride = pRes + 1;
  const int pVerts = pStride * pStride;
  const double pX0 = x0 - pad * step;
  const double pZ0 = z0 - pad * step;
  const double pSpan = chunkSize + 2.0 * pad * step;

  std::vector<SampleDetail> pDets(static_cast<size_t>(pVerts));
  std::vector<double> pHeights(static_cast<size_t>(pVerts), 0.0);
  std::vector<float> pRiverMasks(static_cast<size_t>(pVerts), 0.0f);
  std::vector<float> pMicroPonds(static_cast<size_t>(pVerts), 0.0f);
  std::vector<float> pIceMasks(static_cast<size_t>(pVerts), 0.0f);
  std::vector<float> pLocalTemps(static_cast<size_t>(pVerts), 14.0f);
  std::vector<std::string> activeGraphIds;
  activeGraphIds.reserve(4);

  const int padOff = pad - 1;
  for (int izP = 0; izP <= pRes; ++izP)
  {
    const double wz = pZ0 + izP * step;
    const int izB = izP - padOff;
    for (int ixP = 0; ixP <= pRes; ++ixP)
    {
      const double wx = pX0 + ixP * step;
      const int ixB = ixP - padOff;
      const int pIdx = izP * pStride + ixP;
      SampleDetail& det = pDets[static_cast<size_t>(pIdx)];
      if (ixB >= 0 && ixB <= baseRes && izB >= 0 && izB <= baseRes)
        det = std::move(baseDets[static_cast<size_t>(izB * baseStride + ixB)]);
      else
        det = SampleWorldSurface(ctx, frame, wx, wz, reliefScale, regionSeed);
      pHeights[static_cast<size_t>(pIdx)] = det.height;
      pRiverMasks[static_cast<size_t>(pIdx)] = det.riverMask;
      if (ctx.worldgen)
      {
        for (int m = 0; m < det.landformBlendCount; ++m)
        {
          if (det.landformBlends[m].weight <= 1.0e-4)
            continue;
          const std::string& lfId = det.landformBlends[m].landformId;
          if (std::find(activeGraphIds.begin(), activeGraphIds.end(), lfId) == activeGraphIds.end())
          {
            const LandformDef* lfDef = FindLandformById(*ctx.worldgen, lfId);
            if (lfDef && !lfDef->terrainGraphJson.empty())
              activeGraphIds.push_back(lfId);
          }
        }
      }
    }
  }

  if (ctx.worldgen && !activeGraphIds.empty())
  {
    std::sort(activeGraphIds.begin(), activeGraphIds.end());
    auto macroFn = [&](double wx, double wz) -> MacroCellSample
    {
      MacroCellSample ms{};
      const double pSpanLocal = static_cast<double>(pRes) * step;
      const bool inBounds = (wx >= pX0 - 1e-3 && wx <= pX0 + pSpanLocal + 1e-3 && wz >= pZ0 - 1e-3 && wz <= pZ0 + pSpanLocal + 1e-3);
      const int ixP = std::clamp(static_cast<int>(std::round((wx - pX0) / step)), 0, pRes);
      const int izP = std::clamp(static_cast<int>(std::round((wz - pZ0) / step)), 0, pRes);
      SampleDetail oobStorage{};
      const SampleDetail& kd = inBounds ? pDets[static_cast<size_t>(izP * pStride + ixP)] : (oobStorage = SampleWorldSurface(ctx, frame, wx, wz, 1.0, regionSeed));
      const Math::Vec dirU = LocalToSphereDir(frame, wx, wz);
      const double mElev = Geo::SampleSeamlessSurfaceElevation(grid, surface, dirU, ctx.radiusMeters, 18.0, regionSeed);
      ms.macroElevM = mElev;
      ms.signedPlayableY = mElev / vScale;
      ms.playableY = std::max(2.5, ms.signedPlayableY);
      ms.riverMask = kd.riverMask;
      ms.valleyMask = kd.valleyMask;
      ms.riverWaterY = kd.riverWaterY;
      ms.snowlineM = kd.snowlinePlayableY * vScale;
      ms.weathering01 = kd.weathering01;
      ms.coastalDistNorm = (drv && kd.cell >= 0 && kd.cell < static_cast<int>(drv->topology.coastalDistNorm.size())) ? drv->topology.coastalDistNorm[kd.cell] : 0.50;
      ms.tectonicStrain = std::clamp((mElev / 3200.0) * 0.55 + 0.30, 0.15, 1.0);
      ms.riverFlowX = kd.riverFlowX;
      ms.riverFlowZ = kd.riverFlowZ;
      ms.riverDischargeM3S = kd.riverDischargeM3S;
      ms.windX = kd.windX;
      ms.windZ = kd.windZ;
      ms.windSpeedMS = kd.windSpeedMS;
      ms.strikeX = kd.strikeX;
      ms.strikeZ = kd.strikeZ;
      constexpr double kMacroGradStepM = 400.0;
      const double ePx = Geo::SampleSeamlessSurfaceElevation(grid, surface, LocalToSphereDir(frame, wx + kMacroGradStepM, wz), ctx.radiusMeters, 0.0, regionSeed);
      const double eMx = Geo::SampleSeamlessSurfaceElevation(grid, surface, LocalToSphereDir(frame, wx - kMacroGradStepM, wz), ctx.radiusMeters, 0.0, regionSeed);
      const double ePz = Geo::SampleSeamlessSurfaceElevation(grid, surface, LocalToSphereDir(frame, wx, wz + kMacroGradStepM), ctx.radiusMeters, 0.0, regionSeed);
      const double eMz = Geo::SampleSeamlessSurfaceElevation(grid, surface, LocalToSphereDir(frame, wx, wz - kMacroGradStepM), ctx.radiusMeters, 0.0, regionSeed);
      const double downX = eMx - ePx;
      const double downZ = eMz - ePz;
      const double dLen = std::hypot(downX, downZ);
      if (dLen > 1e-4)
      {
        ms.slopeDirX = downX / dLen;
        ms.slopeDirZ = downZ / dLen;
        const double gradRatio = std::clamp(dLen / (2.0 * kMacroGradStepM * 0.25), 0.0, 0.48);
        const double wDotN = ms.windX * ms.slopeDirX + ms.windZ * ms.slopeDirZ;
        const double dwx = ms.windX - gradRatio * wDotN * ms.slopeDirX;
        const double dwz = ms.windZ - gradRatio * wDotN * ms.slopeDirZ;
        const double dwL = std::hypot(dwx, dwz);
        if (dwL > 1e-4)
        {
          ms.windX = dwx / dwL;
          ms.windZ = dwz / dwL;
        }
      }
      if (std::abs(kd.riverSignedDistM) < 5.0e4f)
      {
        if (inBounds)
        {
          const double clampedWx = pX0 + ixP * step;
          const double clampedWz = pZ0 + izP * step;
          ms.riverSignedDistM = static_cast<double>(kd.riverSignedDistM) + (wx - clampedWx) * (-ms.riverFlowZ) + (wz - clampedWz) * ms.riverFlowX;
        }
        else
        {
          ms.riverSignedDistM = static_cast<double>(kd.riverSignedDistM);
        }
      }
      if (kd.cell >= 0 && kd.cell < static_cast<int>(surface.cells.size()))
      {
        const auto& cCell = surface.cells[kd.cell];
        ms.crustAgeNorm = std::clamp(cCell.crustalAgeMyr / 1200.0, 0.0, 1.0);
        ms.tempC = cCell.temperatureC;
        ms.precipM = cCell.precipitationMetersYr;
        const double drainSupply = std::clamp(std::log10(1.0 + std::max(0.0, cCell.drainageAreaM2) / 1.0e8) / 4.0, 0.0, 1.0);
        ms.sedimentIndex = std::clamp(0.55 * drainSupply + 0.45 * ms.weathering01, 0.0, 1.0);
      }
      return ms;
    };

    struct EvalGraphLayer
    {
      std::string lfId;
      bool isMarine = false;
      bool isCoastal = false;
      bool hasWater = false;
      std::vector<double> heights;
      std::vector<double> water;
    };
    std::vector<EvalGraphLayer> layers;
    layers.reserve(activeGraphIds.size());

    for (const auto& lfId : activeGraphIds)
    {
      const LandformDef* boundLf = FindLandformById(*ctx.worldgen, lfId);
      if (!boundLf || boundLf->terrainGraphJson.empty())
        continue;
      EvalGraphLayer lay;
      lay.lfId = lfId;
      lay.isMarine = (boundLf->domain == "ocean" || HasTag(boundLf->tags, "marine"));
      lay.isCoastal = !lay.isMarine
                      && (boundLf->terrainGraphJson.find("CoastalProfile2D") != std::string::npos || HasTag(boundLf->tags, "coastal") || HasTag(boundLf->tags, "fjord")
                          || HasTag(boundLf->tags, "delta"));
      if (RuleGraphEngine::EvaluateHeightGrid(boundLf->terrainGraphJson, pX0, pZ0, pSpan, pRes, regionSeed, macroFn, vScale, lay.heights, 3, &lay.water, nullptr)
          && static_cast<int>(lay.heights.size()) == pVerts)
      {
        lay.hasWater = (static_cast<int>(lay.water.size()) == pVerts);
        layers.push_back(std::move(lay));
      }
    }

    if (!layers.empty())
    {
      for (int pIdx = 0; pIdx < pVerts; ++pIdx)
      {
        const SampleDetail& det = pDets[static_cast<size_t>(pIdx)];
        double sumGraphW = 0.0;
        double sumGraphH = 0.0;
        double sumWaterW = 0.0;
        double sumGraphWater = 0.0;
        for (const auto& lay : layers)
        {
          double alpha = 0.0;
          for (int m = 0; m < det.landformBlendCount; ++m)
          {
            if (det.landformBlends[m].landformId == lay.lfId)
            {
              alpha = det.landformBlends[m].weight;
              break;
            }
          }
          if (alpha <= 1.0e-5)
            continue;
          const double seaBlend = lay.isMarine ? std::clamp((-det.macroElevM + 10.0) / 70.0, 0.0, 1.0)
                                               : (lay.isCoastal ? std::clamp((det.macroElevM + 260.0) / 220.0, 0.0, 1.0) : std::clamp((det.macroElevM + 12.0) / 90.0, 0.0, 1.0));
          const double landMask = seaBlend * seaBlend * (3.0 - 2.0 * seaBlend);
          const double wonderKeep = 1.0 - std::clamp(static_cast<double>(det.wonderBlend), 0.0, 1.0);
          const double wg = alpha * landMask * (1.0 - static_cast<double>(det.settlementPadBlend)) * wonderKeep;
          sumGraphW += wg;
          sumGraphH += wg * lay.heights[static_cast<size_t>(pIdx)];
          if (lay.hasWater && det.wonderBlend < 0.65f)
          {
            sumWaterW += wg;
            sumGraphWater += wg * std::clamp(lay.water[static_cast<size_t>(pIdx)], 0.0, 1.0);
          }
        }
        if (sumGraphW > 1.0e-6)
        {
          const double wClamped = std::clamp(sumGraphW, 0.0, 1.0);
          const double scale = (sumGraphW > 1.0) ? (1.0 / sumGraphW) : 1.0;
          pHeights[static_cast<size_t>(pIdx)] = pHeights[static_cast<size_t>(pIdx)] * (1.0 - wClamped) + sumGraphH * scale;
        }
        if (sumWaterW > 1.0e-6)
        {
          // Rule-graph micro-water is kept separate from global trunk rivers so DSVH gates it strictly to flat pond basins.
          const double wClamped = std::clamp(sumWaterW, 0.0, 1.0);
          const double scale = (sumWaterW > 1.0) ? (1.0 / sumWaterW) : 1.0;
          const float microWater = static_cast<float>(std::clamp(sumGraphWater * scale * wClamped, 0.0, 1.0));
          pMicroPonds[static_cast<size_t>(pIdx)] = std::max(pMicroPonds[static_cast<size_t>(pIdx)], microWater);
        }
      }
    }
  }

  // Planetary tectonic GeoEdifice layer: single chunk-level KD-tree pre-filter -> zero overhead on non-volcanic/non-reef chunks!
  if (drv && !drv->placedEdifices.empty())
  {
    std::vector<int> chunkEdifices;
    const Math::Vec chunkCenterDir = LocalToSphereDir(frame, x0 + 0.5 * chunkSizeM, z0 + 0.5 * chunkSizeM);
    const double chunkHalfDiagM = std::hypot(0.5 * pSpan, 0.5 * pSpan);
    if (!drv->edificeIndex.Empty() && drv->edificeIndex.PointCount() == static_cast<int>(drv->placedEdifices.size()))
    {
      const double searchChordR = (chunkHalfDiagM + drv->maxEdificeRadiusM * 1.10) / std::max(1.0, frame.playableRadiusM) + 2.0e-4;
      drv->edificeIndex.RadiusSearch(chunkCenterDir,
                                     searchChordR,
                                     [&](int idx, double)
                                     {
                                       chunkEdifices.push_back(idx);
                                       return true;
                                     });
      std::sort(chunkEdifices.begin(), chunkEdifices.end());
    }
    else
    {
      chunkEdifices.resize(drv->placedEdifices.size());
      for (size_t i = 0; i < drv->placedEdifices.size(); ++i)
        chunkEdifices[i] = static_cast<int>(i);
    }

    if (!chunkEdifices.empty())
    {
      for (int izP = 0; izP <= pRes; ++izP)
      {
        const double wzP = pZ0 + izP * step;
        for (int ixP = 0; ixP <= pRes; ++ixP)
        {
          const double wxP = pX0 + ixP * step;
          const int pIdx = izP * pStride + ixP;
          SampleDetail& det = pDets[static_cast<size_t>(pIdx)];
          for (int edIdx : chunkEdifices)
          {
            ApplySingleGeoEdifice(drv->placedEdifices[edIdx],
                                  frame,
                                  wxP,
                                  wzP,
                                  det.macroElevM,
                                  pHeights[static_cast<size_t>(pIdx)],
                                  pRiverMasks[static_cast<size_t>(pIdx)],
                                  det.lakeMask,
                                  det.lakeWaterY,
                                  det.settlementPadBlend,
                                  det.wonderBlend);
          }
        }
      }
    }
  }

  // Post-terrain local hydrological optimization, forced monotonic carving to sea,
  // and physical cryosphere freezing (shared bit-for-bit with SampleAuthoritativeSurface).
  {
    const auto& hydroT = (ctx.worldgen ? ctx.worldgen->tuning : DefaultTuning()).hydrology;
    const std::vector<double> preHydroHeights = pHeights;
    const int izMin = std::max(0, pad - 1);
    const int izMax = std::min(pRes, pad + res + 1);
    const int ixMin = std::max(0, pad - 1);
    const int ixMax = std::min(pRes, pad + res + 1);
    for (int izP = izMin; izP <= izMax; ++izP)
    {
      const double wzP = pZ0 + izP * step;
      const int izM = std::max(0, izP - 1);
      const int izN = std::min(pRes, izP + 1);
      const double zDenom = std::max(0.5, static_cast<double>(izN - izM) * step);
      for (int ixP = ixMin; ixP <= ixMax; ++ixP)
      {
        const double wxP = pX0 + ixP * step;
        const int pIdx = izP * pStride + ixP;
        const int ixM = std::max(0, ixP - 1);
        const int ixN = std::min(pRes, ixP + 1);
        const double xDenom = std::max(0.5, static_cast<double>(ixN - ixM) * step);
        const double hDx = (preHydroHeights[static_cast<size_t>(izP * pStride + ixN)] - preHydroHeights[static_cast<size_t>(izP * pStride + ixM)]) / xDenom;
        const double hDz = (preHydroHeights[static_cast<size_t>(izN * pStride + ixP)] - preHydroHeights[static_cast<size_t>(izM * pStride + ixP)]) / zDenom;
        const double localSlopeDeg = std::atan(std::hypot(hDx, hDz)) * kRadToDeg;
        const double localMinNbH = std::min(std::min(preHydroHeights[static_cast<size_t>(izP * pStride + ixM)], preHydroHeights[static_cast<size_t>(izP * pStride + ixN)]),
                                            std::min(preHydroHeights[static_cast<size_t>(izM * pStride + ixP)], preHydroHeights[static_cast<size_t>(izN * pStride + ixP)]));
        const SampleDetail& detRef = pDets[static_cast<size_t>(pIdx)];
        double localBankFloorY = 1.0e9;
        if (chunkHasRiver && !detRef.isOcean && detRef.macroElevM > -110.0 && (detRef.valleyMask > 0.03f || detRef.riverMask > 0.02f))
        {
          const double hydCap = std::max(0.0, std::min(detRef.riverWaterY, std::max(0.0, detRef.macroElevM / vScale)));
          localBankFloorY = ComputeLocalBankFloorY(preHydroHeights, pDets, pStride, pRes, ixP, izP, step, vScale, bankRadCells, hydCap);
        }
        ApplyPostTerrainHydrologyAndCryosphere(pDets[static_cast<size_t>(pIdx)],
                                               hydroT,
                                               vScale,
                                               wxP,
                                               wzP,
                                               regionSeed,
                                               pMicroPonds[static_cast<size_t>(pIdx)],
                                               localSlopeDeg,
                                               pHeights[static_cast<size_t>(pIdx)],
                                               pRiverMasks[static_cast<size_t>(pIdx)],
                                               pIceMasks[static_cast<size_t>(pIdx)],
                                               pLocalTemps[static_cast<size_t>(pIdx)],
                                               localBankFloorY,
                                               localMinNbH);
      }
    }
  }

  for (int iz = 0; iz <= res; ++iz)
  {
    for (int ix = 0; ix <= res; ++ix)
    {
      const int idx = iz * stride + ix;
      const int pIdx = (iz + pad) * pStride + (ix + pad);
      const SampleDetail& det = pDets[static_cast<size_t>(pIdx)];
      cd.heights[idx] = pHeights[static_cast<size_t>(pIdx)];
      cd.riverMasks[idx] = pRiverMasks[static_cast<size_t>(pIdx)];
      cd.valleyMasks[idx] = det.valleyMask;
      cd.waterTints[idx] = det.waterTintRgb;
      cd.cellIds[idx] = det.cell;
      cd.lfIds[idx] = det.landformId;
      cd.lfPrimaryWeights[idx] = det.landformPrimaryWeight;
      cd.macroElevs[idx] = det.macroElevM;
      cd.riverFlowXs[idx] = det.riverFlowX;
      cd.riverFlowZs[idx] = det.riverFlowZ;
      cd.riverSignedDists[idx] = det.riverSignedDistM;
      cd.riverDischarges[idx] = det.riverDischargeM3S;
      cd.wonderBlends[idx] = det.wonderBlend;
      cd.windXs[idx] = det.windX;
      cd.windZs[idx] = det.windZ;
      cd.windSpeeds[idx] = det.windSpeedMS;
      cd.iceMasks[idx] = pIceMasks[static_cast<size_t>(pIdx)];
      cd.localTempsC[idx] = pLocalTemps[static_cast<size_t>(pIdx)];
      cd.roadMasks[idx] = det.roadMask;
      cd.settlePadBlends[idx] = det.settlementPadBlend;
      cd.riverWaterYs[idx] = det.riverWaterY;
      cd.snowlineYs[idx] = det.snowlinePlayableY;
      cd.shaderPats[idx] = det.shaderPattern;
      cd.weatherVals[idx] = det.weathering01;
      cd.wonderSurfFlags[idx] = det.hasWonderSurface ? 1 : 0;
      cd.wonderSurfRgb[idx] = { det.wonderSurfR, det.wonderSurfG, det.wonderSurfB };
      cd.wonderCliffFlags[idx] = det.hasWonderCliff ? 1 : 0;
      cd.wonderCliffRgb[idx] = { det.wonderCliffR, det.wonderCliffG, det.wonderCliffB };
      cd.wonderShaderIds[idx] = det.wonderShaderId;
      cd.wonderFxStrengths[idx] = det.wonderFxStrength;
      cd.feVals[idx] = det.feFactor;
      cd.cuVals[idx] = det.cuFactor;
      cd.sVals[idx] = det.sFactor;
      cd.mnVals[idx] = det.mnFactor;
      cd.auVals[idx] = det.auFactor;
      cd.altIds[idx] = det.altId;
      cd.altStrs[idx] = det.altStrength;
      cd.veinIds[idx] = det.veinId;
      cd.veinStrs[idx] = det.veinStrength;
      cd.grainScales[idx] = det.grainScale;
      cd.foldVals[idx] = det.foldIntensity;
      cd.faultVals[idx] = det.faultIntensity;
      cd.diffVals[idx] = det.diffusivity;
      cd.strats[idx] = det.strategy;
      cd.groundFabricIds[idx] = det.groundFabricId;
      cd.groundWetnesses[idx] = det.groundWetness;
      cd.soilDepthsM[idx] = det.soilDepthM;
      cd.rockExposureBiases[idx] = det.rockExposureBias;
      cd.snowBiases[idx] = det.snowBias;
      cd.waterSurfaceYs[idx] = det.waterSurfaceY;
      cd.waterDepthsM[idx] = det.waterDepthM;
      cd.waterSalinities[idx] = det.waterSalinity01;
      cd.waterTurbidities[idx] = det.waterTurbidity01;
      cd.waterFlowVelXs[idx] = det.waterFlowVelX;
      cd.waterFlowVelZs[idx] = det.waterFlowVelZ;
      cd.waterTypes[idx] = det.waterType;

      const double dhX = pHeights[static_cast<size_t>(pIdx - 1)] - pHeights[static_cast<size_t>(pIdx + 1)];
      const double dhZ = pHeights[static_cast<size_t>(pIdx - pStride)] - pHeights[static_cast<size_t>(pIdx + pStride)];
      Eigen::Vector3f n(static_cast<float>(dhX), static_cast<float>(2.0 * step), static_cast<float>(dhZ));
      const float len = n.norm();
      cd.smoothNormals[idx] = (len > 1e-6f) ? (n / len) : Eigen::Vector3f(0.0f, 1.0f, 0.0f);
    }
  }

  // Post-terrain local biome surface cover rule graphs (.surface.json):
  // Runs directly over the finalized (stride x stride) vertex grid with zero halo (fast for all LOD0-4 chunks).
  if (ctx.worldgen)
  {
    std::vector<std::string> activeSurfaceBiomes;
    activeSurfaceBiomes.reserve(4);
    for (int iz = 0; iz <= res; ++iz)
    {
      for (int ix = 0; ix <= res; ++ix)
      {
        const SampleDetail& det = pDets[static_cast<size_t>((iz + pad) * pStride + (ix + pad))];
        for (int m = 0; m < det.biomeBlendCount; ++m)
        {
          if (det.biomeBlends[m].weight <= 1.0e-4)
            continue;
          const std::string& bId = det.biomeBlends[m].biomeId;
          if (std::find(activeSurfaceBiomes.begin(), activeSurfaceBiomes.end(), bId) == activeSurfaceBiomes.end())
          {
            const BiomeDef* bm = FindBiomeById(*ctx.worldgen, bId);
            if (bm && !bm->surfaceGraphJson.empty())
              activeSurfaceBiomes.push_back(bId);
          }
        }
      }
    }

    if (!activeSurfaceBiomes.empty())
    {
      std::vector<SurfaceContextSample> surfSamples(static_cast<size_t>(nVerts));
      const double hemiSign = (frame.originDir.z() >= 0.0) ? 1.0 : -1.0;
      for (int iz = 0; iz <= res; ++iz)
      {
        const double wz = z0 + iz * step;
        for (int ix = 0; ix <= res; ++ix)
        {
          const double wx = x0 + ix * step;
          const int idx = iz * stride + ix;
          const int pIdx = (iz + pad) * pStride + (ix + pad);
          const SampleDetail& det = pDets[static_cast<size_t>(pIdx)];
          const Eigen::Vector3f& sn = cd.smoothNormals[idx];
          const double slopeDeg = std::acos(std::clamp(static_cast<double>(sn.y()), 0.0, 1.0)) * kRadToDeg;
          const double aspectSun = std::clamp(0.5 + 0.5 * static_cast<double>(sn.z()) * hemiSign, 0.0, 1.0);
          const double nbAvgH = 0.25
                                * (pHeights[static_cast<size_t>(pIdx - 1)] + pHeights[static_cast<size_t>(pIdx + 1)] + pHeights[static_cast<size_t>(pIdx - pStride)]
                                   + pHeights[static_cast<size_t>(pIdx + pStride)]);
          SurfaceContextSample& sc = surfSamples[static_cast<size_t>(idx)];
          sc.wx = wx;
          sc.wz = wz;
          sc.localElevM = cd.heights[idx] * vScale;
          sc.localTempC = static_cast<double>(cd.localTempsC[idx]);
          sc.precipM = (det.cell >= 0 && det.cell < static_cast<int>(surface.cells.size())) ? surface.cells[det.cell].precipitationMetersYr : 1.0;
          sc.slopeDeg = slopeDeg;
          sc.aspectSun = aspectSun;
          sc.tpiLocalM = cd.heights[idx] - nbAvgH;
          sc.riverMask = static_cast<double>(cd.riverMasks[idx]);
          sc.valleyMask = static_cast<double>(cd.valleyMasks[idx]);
          sc.iceMask = static_cast<double>(cd.iceMasks[idx]);
          sc.snowlineM = cd.snowlineYs[idx] * vScale;
          sc.talusMask = std::clamp((slopeDeg - 26.0) / 22.0, 0.0, 1.0);
          sc.flowMask = std::clamp(sc.riverMask + sc.valleyMask * 0.5, 0.0, 1.0);
          sc.weathering01 = static_cast<double>(cd.weatherVals[idx]);
          sc.coastalDistNorm = static_cast<double>(det.coastalDistNorm);
        }
      }

      std::vector<SurfaceGridResult> evaluatedSurfaces;
      evaluatedSurfaces.reserve(activeSurfaceBiomes.size());
      std::vector<std::string> evaluatedIds;
      evaluatedIds.reserve(activeSurfaceBiomes.size());
      for (const auto& bId : activeSurfaceBiomes)
      {
        const BiomeDef* bm = FindBiomeById(*ctx.worldgen, bId);
        if (!bm || bm->surfaceGraphJson.empty())
          continue;
        auto sgRes = RuleGraphEngine::EvaluateSurfaceGrid(bm->surfaceGraphJson, stride, surfSamples, regionSeed, false);
        if (sgRes.ok && static_cast<int>(sgRes.surfR.size()) == nVerts)
        {
          evaluatedSurfaces.push_back(std::move(sgRes));
          evaluatedIds.push_back(bId);
        }
      }

      if (!evaluatedSurfaces.empty())
      {
        for (int iz = 0; iz <= res; ++iz)
        {
          for (int ix = 0; ix <= res; ++ix)
          {
            const int idx = iz * stride + ix;
            const SampleDetail& det = pDets[static_cast<size_t>((iz + pad) * pStride + (ix + pad))];
            double sumW = 0.0;
            double sr = 0.0, sg = 0.0, sb = 0.0;
            double shr = 0.0, shg = 0.0, shb = 0.0;
            double wr = 0.0, wgC = 0.0, wb = 0.0;
            double soilS = 0.0, rockS = 0.0, wetS = 0.0, snowS = 0.0;
            int bestFab = cd.groundFabricIds[idx];
            double bestFabW = -1.0;

            for (size_t gi = 0; gi < evaluatedSurfaces.size(); ++gi)
            {
              double alpha = 0.0;
              for (int m = 0; m < det.biomeBlendCount; ++m)
              {
                if (det.biomeBlends[m].biomeId == evaluatedIds[gi])
                {
                  alpha = det.biomeBlends[m].weight;
                  break;
                }
              }
              if (alpha <= 1.0e-5)
                continue;
              const auto& sgRes = evaluatedSurfaces[gi];
              sumW += alpha;
              sr += alpha * sgRes.surfR[idx];
              sg += alpha * sgRes.surfG[idx];
              sb += alpha * sgRes.surfB[idx];
              shr += alpha * sgRes.shoreR[idx];
              shg += alpha * sgRes.shoreG[idx];
              shb += alpha * sgRes.shoreB[idx];
              wr += alpha * sgRes.waterR[idx];
              wgC += alpha * sgRes.waterG[idx];
              wb += alpha * sgRes.waterB[idx];
              soilS += alpha * sgRes.soilDepthM[idx];
              rockS += alpha * sgRes.rockExposure[idx];
              wetS += alpha * sgRes.wetness[idx];
              snowS += alpha * sgRes.snowBias[idx];
              if (alpha > bestFabW)
              {
                bestFabW = alpha;
                bestFab = sgRes.groundFabricId[idx];
              }
            }
            if (sumW > 1.0e-5)
            {
              const float t = static_cast<float>(std::clamp(sumW, 0.0, 1.0));
              const double inv = 1.0 / sumW;
              cd.strats[idx].surfaceR = cd.strats[idx].surfaceR * (1.0f - t) + static_cast<float>(sr * inv) * t;
              cd.strats[idx].surfaceG = cd.strats[idx].surfaceG * (1.0f - t) + static_cast<float>(sg * inv) * t;
              cd.strats[idx].surfaceB = cd.strats[idx].surfaceB * (1.0f - t) + static_cast<float>(sb * inv) * t;
              cd.strats[idx].shoreR = cd.strats[idx].shoreR * (1.0f - t) + static_cast<float>(shr * inv) * t;
              cd.strats[idx].shoreG = cd.strats[idx].shoreG * (1.0f - t) + static_cast<float>(shg * inv) * t;
              cd.strats[idx].shoreB = cd.strats[idx].shoreB * (1.0f - t) + static_cast<float>(shb * inv) * t;
              cd.waterTints[idx][0] = cd.waterTints[idx][0] * (1.0f - t) + static_cast<float>(wr * inv) * t;
              cd.waterTints[idx][1] = cd.waterTints[idx][1] * (1.0f - t) + static_cast<float>(wgC * inv) * t;
              cd.waterTints[idx][2] = cd.waterTints[idx][2] * (1.0f - t) + static_cast<float>(wb * inv) * t;
              cd.soilDepthsM[idx] = cd.soilDepthsM[idx] * (1.0f - t) + static_cast<float>(soilS * inv) * t;
              cd.rockExposureBiases[idx] = static_cast<float>(rockS * inv) * t;
              cd.groundWetnesses[idx] = static_cast<float>(wetS * inv) * t;
              cd.snowBiases[idx] = static_cast<float>(snowS * inv) * t;
              if (t >= 0.45f)
                cd.groundFabricIds[idx] = bestFab;
            }
          }
        }
      }
    }
  }

  const int centerIdx = (res / 2) * stride + (res / 2);
  cd.midCell = cd.cellIds[centerIdx];
  if (includeSpawns && ctx.enableFloraProps)
    PopulateChunkSpawns(ctx, frame, cd, reliefScale, regionSeed);

  cd.midDetail = pDets[static_cast<size_t>((res / 2 + pad) * pStride + (res / 2 + pad))];
  cd.midDetail.height = cd.heights[centerIdx];
  cd.midDetail.riverMask = cd.riverMasks[centerIdx];

  if (includeImpostors && ctx.enableFloraProps && ctx.worldgen)
  {
    const auto& wg = *ctx.worldgen;
    const auto& midCsI = surface.cells[cd.midCell];
    auto isWoodyCanopy = [](const FloraDef& fl) -> bool
    {
      if (fl.heightM < 2.8)
        return false;
      static constexpr const char* kRejectTags[] = { "deadwood", "grass", "herb", "moss", "mushroom", "aquatic", "kelp", "coral", "marine" };
      for (const char* rt : kRejectTags)
        if (HasTag(fl.tags, rt))
          return false;
      return true;
    };

    if (includeSpawns && !cd.spawns.empty())
    {
      // When LOD0 3D spawns were already generated, derive impostors 1:1 from the exact woody flora spawns
      // so LOD0 impostor -> 3D handoff has zero species, height, or position mismatch.
      std::unordered_map<std::string, const FloraDef*> floraById;
      floraById.reserve(wg.flora.size());
      for (const auto& fl : wg.flora)
        floraById.emplace(fl.id, &fl);
      cd.impostors.reserve(std::min<size_t>(360, cd.spawns.size()));
      for (const auto& sp : cd.spawns)
      {
        if (cd.impostors.size() >= 360)
          break;
        if (sp.category != "flora")
          continue;
        auto it = floraById.find(sp.kind);
        if (it == floraById.end() || !isWoodyCanopy(*it->second))
          continue;
        const FloraDef& fl = *it->second;
        const float hM = static_cast<float>(std::clamp(fl.heightM * sp.scaleY, 2.6, 36.0));
        const bool isConifer = HasTag(fl.tags, "conifer") || HasTag(fl.tags, "pine") || HasTag(fl.tags, "spruce") || HasTag(fl.tags, "fir") || HasTag(fl.tags, "redwood");
        const float rM = hM * (isConifer ? 0.34f : 0.44f);
        ChunkImpostorInstance inst{};
        inst.speciesId = fl.id;
        inst.lx = static_cast<float>(sp.lx);
        inst.y = static_cast<float>(sp.y);
        inst.lz = static_cast<float>(sp.lz);
        inst.heightM = hM;
        inst.radiusM = rM;
        inst.yaw = static_cast<float>(sp.yaw);
        inst.tint = static_cast<float>(Hash01(HashString64(fl.id) ^ regionSeed, static_cast<int>(std::floor(sp.lx)), static_cast<int>(std::floor(sp.lz))));
        cd.impostors.push_back(std::move(inst));
      }
    }
    else if (midCsI.precipitationMetersYr > 0.14 && midCsI.temperatureC > -10.0 && midCsI.elevationMeters > -50.0)
    {
      const auto* midBiome = ResolveCellPrimaryBiome(wg, drv, midCsI, cd.midCell);
      const std::string midBiomeId = midBiome ? midBiome->id : "";
      std::vector<std::string> suppressed;
      for (const auto& ov : wg.biomeFloraOverrides)
      {
        if (ov.biomeId == midBiomeId)
        {
          suppressed = ov.suppressTags;
          break;
        }
      }

      struct ImpostorRulePool
      {
        const FloraBindingRule* rule = nullptr;
        double macroSuit = 1.0;
        double weight = 0.0;
        double maxSlopeDeg = 35.0;
        double minSoilM = 0.0;
        bool riparianOnly = false;
        std::vector<const FloraDef*> species;
      };

      auto floraBiomeAffinity = [](const FloraBindingRule& r, const std::string& bid) -> double
      {
        if (r.preferredBiomes.empty())
          return 1.0;
        for (const auto& pb : r.preferredBiomes)
          if (pb == bid)
            return 2.25;
        return 0.62;
      };

      auto evalStandScore = [&](const FloraBindingRule& r, double mSuit, const std::string& bid, double wx, double wz) -> double
      {
        Math::FractalParameters sfp{};
        sfp.octaves = 2;
        sfp.lacunarity = 2.0;
        sfp.gain = 0.5;
        const double sc = std::max(180.0, r.standScaleM);
        const double fq = 1.0 / sc;
        const std::uint64_t rh = HashString64(r.id);
        const double ox = static_cast<double>(rh & 4095ULL) * 0.37;
        const double oz = static_cast<double>((rh >> 12) & 4095ULL) * 0.37;
        const double n = std::clamp(0.5 + 0.5 * Math::Fbm2D(wx * fq + ox, wz * fq - oz, regionSeed ^ 0x57A1D0E1ULL, sfp), 0.0, 1.0);
        const double densF = std::clamp(0.65 + 0.35 * std::sqrt(std::max(1.0, r.densityPerChunk) / 48.0), 0.55, 1.35);
        return mSuit * floraBiomeAffinity(r, bid) * densF * (0.42 + 1.15 * n);
      };

      std::vector<ImpostorRulePool> pools;
      double totalWeight = 0.0;
      double totalDryWeight = 0.0;
      for (size_t ri = 0; ri < wg.floraRules.size(); ++ri)
      {
        const auto& rule = wg.floraRules[ri];
        if (rule.domain == "ocean" || rule.domain == "freshwater")
          continue;
        double macroSuit = 1.0;
        const bool hasDistGraph = !rule.distGraphJson.empty();
        if (hasDistGraph && ctx.derived && ri < ctx.derived->cellFloraRuleSuitability.size() && cd.midCell >= 0
            && cd.midCell < static_cast<int>(ctx.derived->cellFloraRuleSuitability[ri].size()))
        {
          macroSuit = static_cast<double>(ctx.derived->cellFloraRuleSuitability[ri][static_cast<size_t>(cd.midCell)]);
          if (macroSuit < rule.microSite.macroThreshold)
            continue;
        }
        else
        {
          if (rule.pred.hasMinPrecip && midCsI.precipitationMetersYr < rule.pred.minPrecipM)
            continue;
          if (rule.pred.hasMaxPrecip && midCsI.precipitationMetersYr > rule.pred.maxPrecipM)
            continue;
          if (rule.pred.hasMinTemp && midCsI.temperatureC + 14.0 < rule.pred.minTempC)
            continue;
          if (rule.pred.hasMaxTemp && midCsI.temperatureC - 18.0 > rule.pred.maxTempC)
            continue;
        }

        ImpostorRulePool pool{};
        pool.rule = &rule;
        pool.macroSuit = macroSuit;
        pool.maxSlopeDeg = rule.hasMicroSite ? rule.microSite.maxSlopeDeg : rule.pred.maxSlopeDeg;
        pool.minSoilM = rule.hasMicroSite ? rule.microSite.minSoilDepthM : rule.pred.minSoilM;
        pool.riparianOnly = (rule.distributionMode == "riparian_ribbon") || (rule.domain == "shoreline") || (rule.hasMicroSite && rule.microSite.riverAffinity > 0.45);
        for (const auto& fl : wg.flora)
        {
          if (!fl.wildSpawnEnabled || HasTag(fl.tags, "cultivated_only") || !isWoodyCanopy(fl))
            continue;
          if (!FloraClimateCompatible(fl, midCsI.temperatureC, midCsI.precipitationMetersYr))
            continue;
          bool ok = true;
          for (const auto& t : rule.targetTagsAll)
            if (!HasTag(fl.tags, t))
            {
              ok = false;
              break;
            }
          if (!ok)
            continue;
          if (!rule.targetTagsAny.empty())
          {
            bool anyOk = false;
            for (const auto& t : rule.targetTagsAny)
              if (HasTag(fl.tags, t))
              {
                anyOk = true;
                break;
              }
            if (!anyOk)
              continue;
          }
          for (const auto& t : rule.excludeTags)
            if (HasTag(fl.tags, t))
            {
              ok = false;
              break;
            }
          for (const auto& t : suppressed)
            if (HasTag(fl.tags, t))
            {
              ok = false;
              break;
            }
          if (ok)
            pool.species.push_back(&fl);
        }
        if (pool.species.empty())
          continue;
        const double macroScale = hasDistGraph ? std::clamp(0.32 + 0.92 * macroSuit, 0.15, 1.35) : 1.0;
        pool.weight = std::max(0.5, rule.densityPerChunk * macroScale);
        totalWeight = std::max(totalWeight, pool.weight);
        if (!pool.riparianOnly)
          totalDryWeight = std::max(totalDryWeight, pool.weight);
        pools.push_back(std::move(pool));
      }

      if (wg.floraRules.empty() && pools.empty() && midCsI.precipitationMetersYr > 0.35 && midCsI.temperatureC > -4.0 && midCsI.elevationMeters > 2.0)
      {
        ImpostorRulePool fallbackPool{};
        fallbackPool.weight = 48.0;
        for (const auto& fl : wg.flora)
        {
          if (!fl.wildSpawnEnabled || HasTag(fl.tags, "cultivated_only") || !isWoodyCanopy(fl) || fl.heightM < 3.0)
            continue;
          if (!FloraClimateCompatible(fl, midCsI.temperatureC, midCsI.precipitationMetersYr))
            continue;
          bool sup = false;
          for (const auto& t : suppressed)
            if (HasTag(fl.tags, t))
            {
              sup = true;
              break;
            }
          if (!sup)
            fallbackPool.species.push_back(&fl);
        }
        if (!fallbackPool.species.empty())
        {
          totalWeight = fallbackPool.weight;
          totalDryWeight = fallbackPool.weight;
          pools.push_back(std::move(fallbackPool));
        }
      }

      if (!pools.empty() && totalWeight > 0.0)
      {
        const int gridN = (chunkSize <= 140.0) ? 13 : ((chunkSize <= 280.0) ? 19 : 22);
        const double cellSz = chunkSize / static_cast<double>(gridN);
        // Derive canopy cover directly from the summed active woody rule densities instead of a climate-blind constant,
        // so dense forests and monoculture bamboo seas stay lush while savannas/steppes/deserts match LOD0 density cleanly.
        const double dryCover = std::clamp(totalDryWeight / 72.0, 0.0, 0.98);
        const double wetCover = std::clamp(totalWeight / 72.0, 0.0, 0.98);
        const bool isMacroLod = (chunkSize > 140.0);
        const float sizeBoost = isMacroLod ? 1.12f : 1.0f;
        const std::uint64_t impSeed = HashU64(regionSeed ^ 0x494D504F53544F52ULL ^ (static_cast<std::uint64_t>(cx) * 73856093ULL) ^ (static_cast<std::uint64_t>(cz) * 19349663ULL)
                                              ^ static_cast<std::uint64_t>(gridN * 83492791ULL));

        Math::FractalParameters standFbm{};
        standFbm.octaves = 2;
        standFbm.lacunarity = 2.0;
        standFbm.gain = 0.5;

        cd.impostors.reserve(std::min<size_t>(480, static_cast<size_t>(gridN * gridN)));
        for (int gz = 0; gz < gridN && cd.impostors.size() < 480; ++gz)
        {
          for (int gx = 0; gx < gridN && cd.impostors.size() < 480; ++gx)
          {
            const std::uint64_t cellSeed = HashU64(impSeed ^ static_cast<std::uint64_t>(gz * 131 + gx * 977));
            const double jx = 0.12 + 0.76 * Hash01(cellSeed, gx, gz + 11);
            const double jz = 0.12 + 0.76 * Hash01(cellSeed, gx + 17, gz);
            const double lx = (gx + jx) * cellSz;
            const double lz = (gz + jz) * cellSz;
            if (lx < 2.0 || lz < 2.0 || lx > chunkSize - 2.0 || lz > chunkSize - 2.0)
              continue;

            const double fx = std::clamp(lx / chunkSize, 0.0, 0.99999) * res;
            const double fz = std::clamp(lz / chunkSize, 0.0, 0.99999) * res;
            const int ix = static_cast<int>(fx);
            const int iz = static_cast<int>(fz);
            const double tx = fx - ix;
            const double tz = fz - iz;
            const int i00 = iz * stride + ix;
            const int i10 = i00 + 1;
            const int i01 = i00 + stride;
            const int i11 = i01 + 1;

            const double py = (cd.heights[i00] * (1.0 - tx) + cd.heights[i10] * tx) * (1.0 - tz) + (cd.heights[i01] * (1.0 - tx) + cd.heights[i11] * tx) * tz;
            const float rivM =
              static_cast<float>((cd.riverMasks[i00] * (1.0 - tx) + cd.riverMasks[i10] * tx) * (1.0 - tz) + (cd.riverMasks[i01] * (1.0 - tx) + cd.riverMasks[i11] * tx) * tz);
            const float roadM =
              static_cast<float>((cd.roadMasks[i00] * (1.0 - tx) + cd.roadMasks[i10] * tx) * (1.0 - tz) + (cd.roadMasks[i01] * (1.0 - tx) + cd.roadMasks[i11] * tx) * tz);
            const float padM = cd.settlePadBlends[i00];
            const float iceM =
              (!cd.iceMasks.empty())
                ? static_cast<float>((cd.iceMasks[i00] * (1.0 - tx) + cd.iceMasks[i10] * tx) * (1.0 - tz) + (cd.iceMasks[i01] * (1.0 - tx) + cd.iceMasks[i11] * tx) * tz)
                : 0.0f;
            const double snowY = (cd.snowlineYs[i00] * (1.0 - tx) + cd.snowlineYs[i10] * tx) * (1.0 - tz) + (cd.snowlineYs[i01] * (1.0 - tx) + cd.snowlineYs[i11] * tx) * tz;
            const float maxCornerWaterD =
              (!cd.waterDepthsM.empty()) ? std::max(std::max(cd.waterDepthsM[i00], cd.waterDepthsM[i10]), std::max(cd.waterDepthsM[i01], cd.waterDepthsM[i11])) : 0.0f;
            const float maxCornerRiv = std::max(std::max(cd.riverMasks[i00], cd.riverMasks[i10]), std::max(cd.riverMasks[i01], cd.riverMasks[i11]));
            const double localWet = (!cd.groundWetnesses.empty()) ? static_cast<double>(cd.groundWetnesses[i00]) : 0.25;
            const double localSoil = (!cd.soilDepthsM.empty()) ? static_cast<double>(cd.soilDepthsM[i00]) : 0.6;
            const bool isNearWater = (localWet > 0.48) || (py < kGlobalWaterY + 10.0 && midCsI.elevationMeters < 25.0);

            if (py <= kGlobalWaterY + 1.2 || maxCornerWaterD > 0.01f || maxCornerRiv > 0.02f || rivM > 0.02f || iceM > 0.28f || roadM > 0.25f || padM > 0.15f || py > snowY - 3.0)
              continue;

            const double dhdx = (cd.heights[i10] - cd.heights[i00]) / std::max(0.5, step);
            const double dhdz = (cd.heights[i01] - cd.heights[i00]) / std::max(0.5, step);
            const double tanSlope = std::hypot(dhdx, dhdz);
            const double slopeDeg = std::atan(tanSlope) * kRadToDeg;
            if (slopeDeg > 37.0)
              continue;

            const double wx = x0 + lx;
            const double wz = z0 + lz;
            const double effCover = isNearWater ? wetCover : dryCover;
            if (effCover <= 0.01)
              continue;
            const double standN = 0.5 + 0.5 * Math::Fbm2D(wx * 0.007, wz * 0.007, regionSeed ^ 0x51A9DULL, standFbm);
            const double prob = std::clamp(effCover * (0.32 + 1.05 * standN), 0.0, 0.94);
            if (Hash01(cellSeed, gx + 31, gz + 7) > prob)
              continue;

            // Competitive stand winner matching LOD0 canopy_dominant stands 1:1 (one dominant guild + primary species per stand)
            const ImpostorRulePool* chosenPool = nullptr;
            double bestScore = -1.0;
            for (const auto& p : pools)
            {
              if (p.riparianOnly && !isNearWater)
                continue;
              if (slopeDeg > p.maxSlopeDeg || localSoil < p.minSoilM)
                continue;
              const double sc = p.rule ? evalStandScore(*p.rule, p.macroSuit, midBiomeId, wx, wz) : p.weight;
              if (sc > bestScore)
              {
                bestScore = sc;
                chosenPool = &p;
              }
            }
            if (!chosenPool || chosenPool->species.empty())
              continue;

            const double standSc = chosenPool->rule ? std::max(220.0, chosenPool->rule->standScaleM * 0.85) : 340.0;
            const double warpX = wx + Math::Fbm2D(wx / standSc * 0.7, wz / standSc * 0.7, regionSeed ^ 0xA1B2C3ULL, standFbm) * standSc * 0.25;
            const double warpZ = wz + Math::Fbm2D(wx / standSc * 0.7 + 7.3, wz / standSc * 0.7 - 4.1, regionSeed ^ 0xD4E5F6ULL, standFbm) * standSc * 0.25;
            const int stx = static_cast<int>(std::floor(warpX / standSc));
            const int stz = static_cast<int>(std::floor(warpZ / standSc));
            const std::uint64_t rHashI = chosenPool->rule ? HashString64(chosenPool->rule->id) : 0ULL;
            const std::uint64_t domHash = HashU64(regionSeed ^ (static_cast<std::uint64_t>(stx) * Math::Spatial::kSpatialHashPrimeX)
                                                  ^ (static_cast<std::uint64_t>(stz) * Math::Spatial::kSpatialHashPrimeY) ^ rHashI);
            const size_t primaryIdx = static_cast<size_t>(domHash % chosenPool->species.size());
            size_t spIdx = primaryIdx;
            const double domShare = chosenPool->rule ? chosenPool->rule->dominantShare : 0.85;
            const int maxSp = chosenPool->rule ? chosenPool->rule->maxSpeciesPerChunk : 2;
            if (chosenPool->species.size() > 1 && maxSp >= 2 && Hash01(cellSeed, gx + 19, gz + 37) > domShare)
            {
              const size_t compOff = 1 + static_cast<size_t>(HashU64(domHash ^ 0x9E3779B9ULL) % (chosenPool->species.size() - 1));
              spIdx = (primaryIdx + compOff) % chosenPool->species.size();
            }
            const FloraDef& fl = *chosenPool->species[spIdx];

            const double matSpan = std::max(0.05, fl.maxMaturity - fl.minMaturity);
            const double maturity = fl.minMaturity + Hash01(cellSeed, gx + 5, gz + 23) * matSpan;
            const float hM = static_cast<float>(std::clamp(fl.heightM * maturity * sizeBoost, 2.6, 36.0));
            const bool isConifer = HasTag(fl.tags, "conifer") || HasTag(fl.tags, "pine") || HasTag(fl.tags, "spruce") || HasTag(fl.tags, "fir") || HasTag(fl.tags, "redwood");
            const bool isBamboo = HasTag(fl.tags, "bamboo");
            const float rM = hM * (isBamboo ? 0.56f : (isConifer ? 0.34f : 0.44f));
            const float sink = rM * static_cast<float>(std::clamp(tanSlope * 0.48, 0.08, 0.55));

            ChunkImpostorInstance inst{};
            inst.speciesId = fl.id;
            inst.lx = static_cast<float>(lx);
            inst.y = static_cast<float>(py) - sink;
            inst.lz = static_cast<float>(lz);
            inst.heightM = hM;
            inst.radiusM = rM;
            inst.yaw = static_cast<float>(Hash01(cellSeed, gx + 43, gz + 19) * kTwoPi);
            inst.tint = static_cast<float>(Hash01(cellSeed, gx + 61, gz + 29));
            cd.impostors.push_back(std::move(inst));
          }
        }
      }
    }
  }

  return cd;
}

void PopulateChunkSpawns(const WorldTerrainContext& ctx, const TangentFrame& frame, ChunkData& cd, double reliefScale, std::uint64_t regionSeed)
{
  if (!ctx.grid || !ctx.surface || cd.heights.empty())
    return;
  if (!ctx.enableFloraProps)
  {
    cd.spawns.clear();
    return;
  }
  const auto& grid = *ctx.grid;
  const auto& surface = *ctx.surface;
  const auto* drv = ctx.derived;
  const double vScale = std::max(1.0, ctx.verticalScale);
  const int cx = cd.cx;
  const int cz = cd.cz;
  const int res = cd.resolution;
  const int stride = cd.stride;
  const double step = cd.stepM;
  const double chunkSize = cd.chunkSizeM;
  const double x0 = cd.x0;
  const double z0 = cd.z0;
  const int centerIdx = (res / 2) * stride + (res / 2);
  const BlendedStrategy fallbackSt{};
  const BlendedStrategy& midSt = (!cd.strats.empty() && centerIdx < static_cast<int>(cd.strats.size())) ? cd.strats[centerIdx] : fallbackSt;
  cd.spawns.clear();
  const std::uint64_t cSeed = HashU64(regionSeed ^ (static_cast<std::uint64_t>(cx) * 73856093ULL) ^ (static_cast<std::uint64_t>(cz) * 19349663ULL));
  auto pushLocalProp = [&](const std::string& kind, double lx, double lz, double scale, double yaw, double sink)
  {
    const double h = SampleWorldHeight(ctx, frame, x0 + lx, z0 + lz, reliefScale, regionSeed);
    ChunkSpawnInstance sp{};
    sp.kind = kind;
    sp.lx = lx;
    sp.y = h - sink;
    sp.lz = lz;
    sp.scale = scale;
    sp.yaw = yaw;
    cd.spawns.push_back(std::move(sp));
  };

  if (cx == 0 && cz == 0)
  {
    const double bx = chunkSize * 0.48;
    const double bz = chunkSize * 0.42;
    const int bix = std::clamp(static_cast<int>(bx / std::max(0.5, step)), 0, res - 1);
    const int biz = std::clamp(static_cast<int>(bz / std::max(0.5, step)), 0, res - 1);
    const int bi00 = biz * stride + bix;
    const float bMaxW = (!cd.waterDepthsM.empty())
                          ? std::max(std::max(cd.waterDepthsM[bi00], cd.waterDepthsM[bi00 + 1]), std::max(cd.waterDepthsM[bi00 + stride], cd.waterDepthsM[bi00 + stride + 1]))
                          : 0.0f;
    if (cd.heights[bi00] > kGlobalWaterY + 1.2 && bMaxW <= 0.01f && cd.riverMasks[bi00] <= 0.02f)
      pushLocalProp("expedition_beacon", bx, bz, 1.35, 0.35, 0.55);
  }

  if (ctx.worldgen)
  {
    const auto& wg = *ctx.worldgen;
    const auto& spT = wg.tuning.chunkSpawns;
    const auto& tsT = wg.tuning.terrainSynthesis;
    const auto& midCsW = surface.cells[cd.midCell];
    const std::string midSrcLith =
      (drv && cd.midCell < static_cast<int>(drv->cellSourceLith.size())) ? drv->cellSourceLith[cd.midCell] : CellLithologyGuess(midCsW, &wg.tuning.geochemistry);
    const auto* midBiome = ResolveCellPrimaryBiome(wg, drv, midCsW, cd.midCell);
    const std::string midBiomeId = midBiome ? midBiome->id : "";

    auto sampleIceMask = [&](double lx, double lz) -> float
    {
      if (cd.iceMasks.empty())
        return 0.0f;
      const double fx = std::clamp(lx / chunkSize, 0.0, 0.99999) * res;
      const double fz = std::clamp(lz / chunkSize, 0.0, 0.99999) * res;
      const int ix = static_cast<int>(fx);
      const int iz = static_cast<int>(fz);
      const double tx = fx - ix;
      const double tz = fz - iz;
      const int i00 = iz * stride + ix;
      const int i10 = i00 + 1;
      const int i01 = i00 + stride;
      const int i11 = i01 + 1;
      return static_cast<float>((cd.iceMasks[i00] * (1.0 - tx) + cd.iceMasks[i10] * tx) * (1.0 - tz) + (cd.iceMasks[i01] * (1.0 - tx) + cd.iceMasks[i11] * tx) * tz);
    };
    auto sampleSettlePad = [&](double lx, double lz) -> float
    {
      const double fx = std::clamp(lx / chunkSize, 0.0, 0.99999) * res;
      const double fz = std::clamp(lz / chunkSize, 0.0, 0.99999) * res;
      const int ix = static_cast<int>(fx);
      const int iz = static_cast<int>(fz);
      return cd.settlePadBlends[iz * stride + ix];
    };
    auto sampleGrid = [&](double lx, double lz, double& outY, double& outSlopeDeg, float& outRiv, float& outRoad, double& outSnowY)
    {
      const double fx = std::clamp(lx / chunkSize, 0.0, 0.99999) * res;
      const double fz = std::clamp(lz / chunkSize, 0.0, 0.99999) * res;
      const int ix = static_cast<int>(fx);
      const int iz = static_cast<int>(fz);
      const double tx = fx - ix;
      const double tz = fz - iz;
      const int i00 = iz * stride + ix;
      const int i10 = i00 + 1;
      const int i01 = i00 + stride;
      const int i11 = i01 + 1;
      outY = (cd.heights[i00] * (1.0 - tx) + cd.heights[i10] * tx) * (1.0 - tz) + (cd.heights[i01] * (1.0 - tx) + cd.heights[i11] * tx) * tz;
      outRiv = static_cast<float>((cd.riverMasks[i00] * (1.0 - tx) + cd.riverMasks[i10] * tx) * (1.0 - tz) + (cd.riverMasks[i01] * (1.0 - tx) + cd.riverMasks[i11] * tx) * tz);
      outRoad = static_cast<float>((cd.roadMasks[i00] * (1.0 - tx) + cd.roadMasks[i10] * tx) * (1.0 - tz) + (cd.roadMasks[i01] * (1.0 - tx) + cd.roadMasks[i11] * tx) * tz);
      outSnowY = (cd.snowlineYs[i00] * (1.0 - tx) + cd.snowlineYs[i10] * tx) * (1.0 - tz) + (cd.snowlineYs[i01] * (1.0 - tx) + cd.snowlineYs[i11] * tx) * tz;
      const double dx = (cd.heights[i10] - cd.heights[i00]) / std::max(0.5, step);
      const double dz = (cd.heights[i01] - cd.heights[i00]) / std::max(0.5, step);
      outSlopeDeg = std::atan(std::hypot(dx, dz)) * kRadToDeg;
    };
    auto sampleWaterDepthAtPt = [&](double lx, double lz) -> float
    {
      const double fx = std::clamp(lx / chunkSize, 0.0, 0.99999) * res;
      const double fz = std::clamp(lz / chunkSize, 0.0, 0.99999) * res;
      const int ix = static_cast<int>(fx);
      const int iz = static_cast<int>(fz);
      const int i00 = iz * stride + ix;
      const int i10 = i00 + 1;
      const int i01 = i00 + stride;
      const int i11 = i01 + 1;
      float md = 0.0f;
      if (!cd.waterDepthsM.empty())
        md = std::max(std::max(cd.waterDepthsM[i00], cd.waterDepthsM[i10]), std::max(cd.waterDepthsM[i01], cd.waterDepthsM[i11]));
      const float mr = std::max(std::max(cd.riverMasks[i00], cd.riverMasks[i10]), std::max(cd.riverMasks[i01], cd.riverMasks[i11]));
      return std::max(md, mr > 0.02f ? mr * 0.75f : 0.0f);
    };
    // Strict dry-bank clearance check: guarantees zero trees, outcrops, or props stand submerged in water!
    auto sampleMaxWaterNear = [&](double lx, double lz, double radiusM) -> float
    {
      float m = sampleWaterDepthAtPt(lx, lz);
      if (radiusM > 0.5)
      {
        static constexpr double kOff[8][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 }, { 0.707, 0.707 }, { -0.707, 0.707 }, { 0.707, -0.707 }, { -0.707, -0.707 } };
        for (int k = 0; k < 8; ++k)
          m = std::max(m, sampleWaterDepthAtPt(lx + kOff[k][0] * radiusM, lz + kOff[k][1] * radiusM));
      }
      return m;
    };

    const PlacedWonder* activeWonder = nullptr;
    double wonderCenterDist = 1e9;
    double activeWonderWx = 0.0, activeWonderWz = 0.0;
    if (ctx.enableWonders && drv && !drv->placedWonders.empty())
    {
      const double chunkCenterWx = x0 + chunkSize * 0.5;
      const double chunkCenterWz = z0 + chunkSize * 0.5;
      auto checkWonder = [&](const PlacedWonder& pw)
      {
        double wpx = 0.0, wpz = 0.0;
        ProjectSphereToLocal(frame, pw.sphereDir, wpx, wpz);
        const double d = std::hypot(chunkCenterWx - wpx, chunkCenterWz - wpz);
        if (d < pw.radiusM * spT.wonderSearchRadiusMult && d < wonderCenterDist)
        {
          wonderCenterDist = d;
          activeWonder = &pw;
          activeWonderWx = wpx;
          activeWonderWz = wpz;
        }
      };
      if (!drv->wonderIndex.Empty() && drv->wonderIndex.PointCount() == static_cast<int>(drv->placedWonders.size()))
      {
        const Math::Vec chunkCenterDir = LocalToSphereDir(frame, chunkCenterWx, chunkCenterWz);
        const double searchChordR = (drv->maxWonderRadiusM * spT.wonderSearchRadiusMult + chunkSize * 0.75) / std::max(1.0, frame.playableRadiusM) + 1.0e-4;
        drv->wonderIndex.RadiusSearch(chunkCenterDir,
                                      searchChordR,
                                      [&](int idx, double)
                                      {
                                        checkWonder(drv->placedWonders[idx]);
                                        return true;
                                      });
      }
      else
      {
        for (const auto& pw : drv->placedWonders)
          checkWonder(pw);
      }
    }
    const double wMicroTemp = activeWonder ? activeWonder->microTempOffsetC : 0.0;
    const double wMicroPrecip = activeWonder ? activeWonder->microPrecipMult : 1.0;
    const double wFloraMult = activeWonder ? activeWonder->floraDensityMult : 1.0;

    // SOTA flat 2D spatial hash grid for O(1) variable-radius self-thinning queries.
    Math::Spatial::DynamicHashGrid2 selfThinGrid;
    const double binSz = chunkSize / static_cast<double>(std::max(4, spT.selfThinningGridRes));
    selfThinGrid.Reset(0.0, 0.0, chunkSize, binSz);
    auto canPlace = [&](double lx, double lz, double minR) -> bool { return !selfThinGrid.HasConflict(lx, lz, minR, 0.5); };
    auto recordPlace = [&](double lx, double lz, double minR) { selfThinGrid.Insert(lx, lz, minR); };

    Math::FractalParameters standParams{};
    standParams.octaves = 2;
    standParams.lacunarity = 2.0;
    standParams.gain = 0.5;

    // 1. Ecological 6-mode flora scattering engine (coupled to post-terrain surface cover: soil depth, wetness & rock exposure).
    const double soilBase = midBiome ? midBiome->soilDepthM : 0.8;
    const auto sampleLocalField = [&](const std::vector<float>& gridVals, double lx, double lz, double fallback) -> double
    {
      if (static_cast<int>(gridVals.size()) != stride * stride)
        return fallback;
      const double fx = std::clamp(lx / step, 0.0, static_cast<double>(res));
      const double fz = std::clamp(lz / step, 0.0, static_cast<double>(res));
      const int gx = std::min(res - 1, static_cast<int>(std::floor(fx)));
      const int gz = std::min(res - 1, static_cast<int>(std::floor(fz)));
      const double tx = fx - gx;
      const double tz = fz - gz;
      const int i00 = gz * stride + gx;
      const double v0 = gridVals[i00] * (1.0 - tx) + gridVals[i00 + 1] * tx;
      const double v1 = gridVals[i00 + stride] * (1.0 - tx) + gridVals[i00 + stride + 1] * tx;
      return v0 * (1.0 - tz) + v1 * tz;
    };
    int totalFloraInChunk = 0;
    const int maxFloraPerChunk = spT.maxFloraPerChunk;
    const auto sampleWaterType = [&](double lx, double lz) -> std::uint8_t
    {
      if (static_cast<int>(cd.waterTypes.size()) != stride * stride)
        return 0;
      const int gx = std::clamp(static_cast<int>(std::llround(lx / step)), 0, res);
      const int gz = std::clamp(static_cast<int>(std::llround(lz / step)), 0, res);
      return cd.waterTypes[static_cast<size_t>(gz * stride + gx)];
    };

    // Pre-scan chunk water profile so coastal ocean shelves & inland lakes/rivers can spawn specialized aquatic/marine flora
    bool chunkHasOceanWater = false;
    bool chunkHasFreshWater = false;
    if (!cd.waterTypes.empty() && !cd.waterDepthsM.empty())
    {
      const size_t nGrid = std::min(cd.waterTypes.size(), cd.waterDepthsM.size());
      for (size_t gi = 0; gi < nGrid; ++gi)
      {
        const auto wt = cd.waterTypes[gi];
        const float wd = cd.waterDepthsM[gi];
        if (wt == static_cast<std::uint8_t>(WaterBodyType::Ocean) && wd > 0.25f)
          chunkHasOceanWater = true;
        else if (wt != static_cast<std::uint8_t>(WaterBodyType::None) && wt != static_cast<std::uint8_t>(WaterBodyType::Ocean) && wd > 0.04f)
          chunkHasFreshWater = true;
      }
    }
    if (!chunkHasFreshWater)
    {
      for (float rm : cd.riverMasks)
      {
        if (rm > 0.05f)
        {
          chunkHasFreshWater = true;
          break;
        }
      }
    }

    const double coarseT = midCsW.temperatureC + wMicroTemp;
    const double coarseP = midCsW.precipitationMetersYr * wMicroPrecip;
    std::vector<std::string> suppressed;
    std::map<std::string, double> mults;
    for (const auto& ov : wg.biomeFloraOverrides)
    {
      if (ov.biomeId == midBiomeId)
      {
        suppressed = ov.suppressTags;
        for (const auto& [k, v] : ov.speciesMultipliers)
          mults[k] = v;
        break;
      }
    }

    auto floraBiomeAffinity = [](const FloraBindingRule& r, const std::string& bid) -> double
    {
      if (r.preferredBiomes.empty())
        return 1.0;
      for (const auto& pb : r.preferredBiomes)
        if (pb == bid)
          return 2.25;
      return 0.62;
    };

    auto evalStandCompScore = [&](const FloraBindingRule& r, double mSuit, double wx, double wz) -> double
    {
      const double sc = std::max(180.0, r.standScaleM);
      const double fq = 1.0 / sc;
      const std::uint64_t rh = HashString64(r.id);
      const double ox = static_cast<double>(rh & 4095ULL) * 0.37;
      const double oz = static_cast<double>((rh >> 12) & 4095ULL) * 0.37;
      const double n = std::clamp(0.5 + 0.5 * Math::Fbm2D(wx * fq + ox, wz * fq - oz, regionSeed ^ 0x57A1D0E1ULL, standParams), 0.0, 1.0);
      const double densF = std::clamp(0.65 + 0.35 * std::sqrt(std::max(1.0, r.densityPerChunk) / 48.0), 0.55, 1.35);
      return mSuit * floraBiomeAffinity(r, midBiomeId) * densF * (0.42 + 1.15 * n);
    };

    auto smoothRange = [](double lo, double hi, double margin, double x) -> double
    {
      const auto ss = [](double a, double b, double v) -> double
      {
        const double t = std::clamp((v - a) / std::max(1.0e-6, b - a), 0.0, 1.0);
        return t * t * (3.0 - 2.0 * t);
      };
      return ss(lo - margin, lo + margin, x) * (1.0 - ss(hi - margin, hi + margin, x));
    };

    struct ActiveFloraRule
    {
      size_t ruleIdx = 0;
      const FloraBindingRule* rule = nullptr;
      double macroSuit = 1.0;
      std::string effectiveExclusiveGroup;
      std::vector<const FloraDef*> candidates;
    };

    std::vector<ActiveFloraRule> activeRules;
    activeRules.reserve(wg.floraRules.size());

    for (size_t ri = 0; ri < wg.floraRules.size(); ++ri)
    {
      const auto& rule = wg.floraRules[ri];
      const bool isOceanRule = (rule.domain == "ocean");
      const bool isFreshRule = (rule.domain == "freshwater");
      const bool isShoreRule = (rule.domain == "shoreline");
      const bool hasDistGraph = !rule.distGraphJson.empty();
      double macroSuit = 1.0;

      if (hasDistGraph && drv && ri < drv->cellFloraRuleSuitability.size() && cd.midCell >= 0 && cd.midCell < static_cast<int>(drv->cellFloraRuleSuitability[ri].size()))
      {
        macroSuit = static_cast<double>(drv->cellFloraRuleSuitability[ri][static_cast<size_t>(cd.midCell)]);
      }
      else
      {
        if (isOceanRule && !chunkHasOceanWater && midCsW.waterDepthMeters <= 0.0)
          continue;
        if (!isOceanRule && !isShoreRule && midCsW.waterDepthMeters > 0.0 && midCsW.elevationMeters <= 0.0)
          continue;
        if (rule.pred.hasMinPrecip && coarseP < rule.pred.minPrecipM)
          continue;
        if (rule.pred.hasMaxPrecip && coarseP > rule.pred.maxPrecipM)
          continue;
        if (rule.pred.hasMinTemp && coarseT + 14.0 < rule.pred.minTempC)
          continue;
        if (rule.pred.hasMaxTemp && coarseT - 18.0 > rule.pred.maxTempC)
          continue;
      }

      // Coastal shelf & inland pond/lake fallback: when the chunk actually contains matching water bodies even though
      // cd.midCell is on the land side of a coastline or lacks planetary river_order, evaluate climate-based floor suitability.
      if (isOceanRule && chunkHasOceanWater && macroSuit < rule.microSite.macroThreshold)
      {
        const double tLo = rule.pred.hasMinTemp ? rule.pred.minTempC : -2.0;
        const double tHi = rule.pred.hasMaxTemp ? rule.pred.maxTempC : 40.0;
        const double coastSuit = smoothRange(tLo, tHi, 3.0, coarseT);
        macroSuit = std::max(macroSuit, coastSuit * 0.78);
      }
      else if (isFreshRule && chunkHasFreshWater && macroSuit < rule.microSite.macroThreshold)
      {
        const double tLo = rule.pred.hasMinTemp ? rule.pred.minTempC : 4.0;
        const double tHi = rule.pred.hasMaxTemp ? rule.pred.maxTempC : 42.0;
        const double eHi = rule.pred.hasMaxElev ? rule.pred.maxElevM : 1800.0;
        const double freshSuit = smoothRange(tLo, tHi, 3.5, coarseT) * (midCsW.elevationMeters < eHi ? 1.0 : 0.0);
        macroSuit = std::max(macroSuit, freshSuit * 0.72);
      }
      else if (isShoreRule && (chunkHasFreshWater || (chunkHasOceanWater && HasTag(rule.targetTagsAll, "mangrove"))) && macroSuit < rule.microSite.macroThreshold)
      {
        const double tLo = rule.pred.hasMinTemp ? rule.pred.minTempC : -2.0;
        const double tHi = rule.pred.hasMaxTemp ? rule.pred.maxTempC : 42.0;
        const double eHi = rule.pred.hasMaxElev ? rule.pred.maxElevM : 1400.0;
        const double shoreSuit = smoothRange(tLo, tHi, 3.5, coarseT) * (midCsW.elevationMeters < eHi ? 1.0 : 0.0);
        macroSuit = std::max(macroSuit, shoreSuit * 0.72);
      }

      if (hasDistGraph && macroSuit < rule.microSite.macroThreshold)
        continue;
      if (isOceanRule && !chunkHasOceanWater)
        continue;
      if (isFreshRule && !chunkHasFreshWater)
        continue;

      std::vector<const FloraDef*> candidates;
      for (const auto& fl : wg.flora)
      {
        if (!fl.wildSpawnEnabled || HasTag(fl.tags, "cultivated_only") || HasTag(fl.tags, "deadwood"))
          continue;
        if (!isOceanRule && !FloraClimateCompatible(fl, coarseT, coarseP))
          continue;
        bool ok = true;
        for (const auto& t : rule.targetTagsAll)
          if (!HasTag(fl.tags, t))
          {
            ok = false;
            break;
          }
        if (!ok)
          continue;
        if (!rule.targetTagsAny.empty())
        {
          bool anyOk = false;
          for (const auto& t : rule.targetTagsAny)
            if (HasTag(fl.tags, t))
            {
              anyOk = true;
              break;
            }
          if (!anyOk)
            continue;
        }
        for (const auto& t : rule.excludeTags)
          if (HasTag(fl.tags, t))
          {
            ok = false;
            break;
          }
        for (const auto& t : suppressed)
          if (HasTag(fl.tags, t))
          {
            ok = false;
            break;
          }
        if (ok)
          candidates.push_back(&fl);
      }
      if (candidates.empty())
        continue;

      ActiveFloraRule ar{};
      ar.ruleIdx = ri;
      ar.rule = &rule;
      ar.macroSuit = macroSuit;
      ar.effectiveExclusiveGroup = !rule.exclusiveGroup.empty() ? rule.exclusiveGroup : (rule.stratum == "specialty" ? std::string("specialty_pocket") : std::string{});
      ar.candidates = std::move(candidates);
      activeRules.push_back(std::move(ar));
    }

    // Helper: check whether activeRules[ai] wins its competitive exclusion group at world position (wx, wz).
    auto winsExclusiveGroupAt = [&](size_t ai, double wx, double wz) -> bool
    {
      const auto& grp = activeRules[ai].effectiveExclusiveGroup;
      if (grp.empty())
        return true;
      const double myScore = evalStandCompScore(*activeRules[ai].rule, activeRules[ai].macroSuit, wx, wz);
      for (size_t oj = 0; oj < activeRules.size(); ++oj)
      {
        if (oj == ai || activeRules[oj].effectiveExclusiveGroup != grp)
          continue;
        const double otherScore = evalStandCompScore(*activeRules[oj].rule, activeRules[oj].macroSuit, wx, wz);
        if (otherScore > myScore)
          return false;
      }
      return true;
    };

    // Per-chunk ecological stratum unique-species budgets (keeps every region visually coherent & uncluttered!)
    std::map<std::string, std::vector<std::string>> stratumSpeciesUsed;
    std::vector<std::string> terrestrialSpeciesUsed;
    constexpr int kMaxTerrestrialSpeciesPerChunk = 6;
    auto stratumSpeciesCap = [](const std::string& st, int ruleCap) -> int
    {
      if (st == "canopy")
        return std::clamp(ruleCap, 1, 2);
      if (st == "understory")
        return 2;
      if (st == "groundcover")
        return 2;
      if (st == "specialty")
        return 1;
      if (st == "aquatic" || st == "marine")
        return 3;
      return std::clamp(ruleCap, 1, 2);
    };
    auto containsStr = [](const std::vector<std::string>& vec, const std::string& v) -> bool { return std::find(vec.begin(), vec.end(), v) != vec.end(); };

    for (size_t ai = 0; ai < activeRules.size(); ++ai)
    {
      const auto& ar = activeRules[ai];
      const auto& rule = *ar.rule;
      const double macroSuit = ar.macroSuit;
      const auto& candidates = ar.candidates;
      const bool hasDistGraph = !rule.distGraphJson.empty();
      if (totalFloraInChunk >= maxFloraPerChunk)
        break;

      // Fast chunk-level competitive exclusion check across 5 probe points (center + 4 quadrants)
      if (!ar.effectiveExclusiveGroup.empty())
      {
        const double probes[5][2] = {
          { x0 + chunkSize * 0.50, z0 + chunkSize * 0.50 }, { x0 + chunkSize * 0.20, z0 + chunkSize * 0.20 }, { x0 + chunkSize * 0.80, z0 + chunkSize * 0.20 },
          { x0 + chunkSize * 0.20, z0 + chunkSize * 0.80 }, { x0 + chunkSize * 0.80, z0 + chunkSize * 0.80 },
        };
        bool wonAny = false;
        for (int p = 0; p < 5; ++p)
        {
          if (winsExclusiveGroupAt(ai, probes[p][0], probes[p][1]))
          {
            wonAny = true;
            break;
          }
        }
        if (!wonAny)
          continue;
      }

      const bool isOceanRule = (rule.domain == "ocean");
      const bool isFreshRule = (rule.domain == "freshwater");
      const bool isShoreRule = (rule.domain == "shoreline");
      const bool isAquaticLike = isOceanRule || isFreshRule || isShoreRule;
      const bool isMono = (rule.distributionMode == "monoculture_grove");
      const bool isUnder = (rule.distributionMode == "canopy_understory");
      const bool isRiparian = (rule.distributionMode == "riparian_ribbon") || isShoreRule;
      const bool isSparse = (rule.distributionMode == "sparse_pioneer");
      const bool allowOceanShore = isShoreRule && HasTag(rule.targetTagsAll, "mangrove");
      const double patchFreq = 1.0 / std::max(24.0, rule.patchScaleM);
      const std::uint64_t ruleHash = HashString64(rule.id);
      const double ruleHashOff = static_cast<double>(HashU64(ruleHash) & 4095ULL) * 0.13;
      const double macroDensityScale = hasDistGraph ? std::clamp(0.32 + 0.92 * macroSuit, 0.18, 1.35) : 1.0;
      const double attemptMult = isAquaticLike ? 3.5 : (isMono ? 2.4 : (isUnder ? 1.25 : 1.35));
      const int maxRuleCap = isMono ? 260 : 120;
      const int maxRuleAttempts = isMono ? 560 : 240;
      const int attempts = std::clamp(static_cast<int>(std::round(rule.densityPerChunk * wFloraMult * macroDensityScale * attemptMult)), 8, maxRuleAttempts);
      const int capForRule = std::clamp(static_cast<int>(std::round(rule.densityPerChunk * wFloraMult * macroDensityScale)), 2, maxRuleCap);
      int placedForRule = 0;

      // Build biome-weighted candidate table so biome-native species (e.g. moso_bamboo in bamboo_highland) lead stands
      std::vector<const FloraDef*> weightedCands;
      weightedCands.reserve(candidates.size() * 2);
      for (const auto* cf : candidates)
      {
        weightedCands.push_back(cf);
        const auto mit = mults.find(cf->id);
        if (mit != mults.end() && mit->second > 1.15)
        {
          weightedCands.push_back(cf);
          if (mit->second > 1.45)
            weightedCands.push_back(cf);
        }
      }

      for (int i = 0; i < attempts && placedForRule < capForRule && totalFloraInChunk < maxFloraPerChunk; ++i)
      {
        const std::uint64_t rSeed = HashU64(cSeed ^ ruleHash ^ static_cast<std::uint64_t>(i * 97 + 13));
        const double lx = 3.0 + Hash01(rSeed, i, 11) * (chunkSize - 6.0);
        const double lz = 3.0 + Hash01(rSeed, i, 12) * (chunkSize - 6.0);
        const double wx = x0 + lx;
        const double wz = z0 + lz;

        if (!ar.effectiveExclusiveGroup.empty() && !winsExclusiveGroupAt(ai, wx, wz))
          continue;

        double py = 0.0, slopeDeg = 0.0, snowY = 640.0;
        float rivM = 0.0f, roadM = 0.0f;
        sampleGrid(lx, lz, py, slopeDeg, rivM, roadM, snowY);

        if (roadM > 0.14f || sampleSettlePad(lx, lz) > 0.15f)
          continue;

        const double localSoilM = sampleLocalField(cd.soilDepthsM, lx, lz, soilBase);
        const double localWet = sampleLocalField(cd.groundWetnesses, lx, lz, 0.25);
        const double localRockExp = sampleLocalField(cd.rockExposureBiases, lx, lz, 0.0);
        const double localIce = static_cast<double>(sampleIceMask(lx, lz));
        const double localWaterDepth = sampleLocalField(cd.waterDepthsM, lx, lz, 0.0);
        const std::uint8_t localWt = sampleWaterType(lx, lz);
        const double pointElevM = py * vScale;
        const double pointTempC = coarseT - (pointElevM - midCsW.elevationMeters) * tsT.troposphericLapseRateCPerM;

        if (activeWonder)
        {
          const double wrn = std::hypot(wx - activeWonderWx, wz - activeWonderWz) / std::max(1.0, activeWonder->radiusM);
          if (wrn < activeWonder->innerClearRadiusNorm)
            continue;
        }

        double effWaterDepth = localWaterDepth;
        if (rule.hasMicroSite)
        {
          if (slopeDeg > rule.microSite.maxSlopeDeg)
            continue;
          double maxWaterNear4 = 0.0;
          if (isOceanRule)
          {
            if (localWt != static_cast<std::uint8_t>(WaterBodyType::Ocean))
              continue;
            effWaterDepth = std::max(localWaterDepth, std::max(0.0, kGlobalWaterY - py));
          }
          else if (isFreshRule)
          {
            if (localWt == static_cast<std::uint8_t>(WaterBodyType::Ocean))
              continue;
            effWaterDepth = std::max(localWaterDepth, rivM > 0.04f ? static_cast<double>(rivM) * 0.75 : 0.0);
            if (effWaterDepth < std::max(0.05, rule.microSite.minWaterDepthM) || localIce > 0.25)
              continue;
          }
          else if (isShoreRule)
          {
            if (localWt == static_cast<std::uint8_t>(WaterBodyType::Ocean) && !allowOceanShore)
              continue;
            effWaterDepth = (localWt == static_cast<std::uint8_t>(WaterBodyType::Ocean)) ? std::max(localWaterDepth, std::max(0.0, kGlobalWaterY - py)) : localWaterDepth;
            if (localIce > 0.25)
              continue;
          }
          else
          {
            if (py < kGlobalWaterY + rule.microSite.minHeightAboveWaterM || py > snowY - rule.microSite.minSnowlineMarginM || localIce > 0.28 || localWaterDepth > 0.015
                || rivM > 0.02f)
              continue;
            maxWaterNear4 = static_cast<double>(sampleMaxWaterNear(lx, lz, 4.0));
            if (maxWaterNear4 > 0.01)
              continue;
            effWaterDepth = std::max(localWaterDepth, maxWaterNear4);
          }
          const bool needsWaterProx = isShoreRule || (std::abs(rule.microSite.riverAffinity) > 0.05);
          const double maxWaterNear16 = needsWaterProx ? static_cast<double>(sampleMaxWaterNear(lx, lz, 16.0)) : 0.0;
          const double localValley = needsWaterProx ? sampleLocalField(cd.valleyMasks, lx, lz, 0.0) : 0.0;
          FloraMicroSiteInput mIn{};
          mIn.wx = wx;
          mIn.wz = wz;
          mIn.heightM = py;
          mIn.waterSurfaceM = isFreshRule ? (py + effWaterDepth) : kGlobalWaterY;
          mIn.waterDepthM = effWaterDepth;
          mIn.slopeDeg = slopeDeg;
          mIn.localElevM = pointElevM;
          mIn.localTempC = pointTempC;
          mIn.snowlineY = snowY;
          mIn.riverMask = static_cast<double>(rivM);
          mIn.nearWaterMask = std::clamp(maxWaterNear16 * 1.5, 0.0, 1.0);
          mIn.valleyMask = localValley;
          mIn.iceMask = localIce;
          mIn.groundWetness = localWet;
          mIn.soilDepthM = localSoilM;
          mIn.rockExposure = std::clamp(localRockExp, 0.0, 1.0);
          mIn.vegCover = std::clamp(0.45 + localSoilM * 0.35 - std::max(0.0, localRockExp), 0.0, 1.0);
          mIn.macroSuitability = macroSuit;
          mIn.seed = regionSeed;
          const auto mEval = EvaluateMicroFloraSite(rule, mIn);
          if (!mEval.pass)
            continue;
        }
        else
        {
          if (isOceanRule)
          {
            if (localWt != static_cast<std::uint8_t>(WaterBodyType::Ocean))
              continue;
            effWaterDepth = std::max(localWaterDepth, std::max(0.0, kGlobalWaterY - py));
            if (effWaterDepth < 0.6 || effWaterDepth > 95.0 || localIce > 0.45)
              continue;
          }
          else if (isFreshRule)
          {
            if (localWt == static_cast<std::uint8_t>(WaterBodyType::Ocean) || localWaterDepth < 0.06 || localWaterDepth > 3.5 || localIce > 0.25)
              continue;
          }
          else if (isShoreRule)
          {
            if (localWt == static_cast<std::uint8_t>(WaterBodyType::Ocean) && !allowOceanShore)
              continue;
            if (localWaterDepth > 1.6 || localIce > 0.25)
              continue;
          }
          else
          {
            if (py < kGlobalWaterY + spT.floraMinAboveWaterM || py > snowY - spT.floraSnowlineBufferM || rivM > 0.02f || localIce > 0.28 || localWaterDepth > 0.015
                || sampleMaxWaterNear(lx, lz, 4.0) > 0.01f)
              continue;
            if (!isUnder && !isSparse && !isRiparian && (localSoilM < 0.14 || localRockExp > 0.42))
              continue;
          }
          if (slopeDeg > rule.pred.maxSlopeDeg)
            continue;
          if (!isAquaticLike && rule.pred.minSoilM > 0.01 && localSoilM < rule.pred.minSoilM)
            continue;
          if (rule.pred.hasMinTemp && pointTempC < rule.pred.minTempC)
            continue;
          if (rule.pred.hasMaxTemp && pointTempC > rule.pred.maxTempC)
            continue;
          if (rule.pred.hasMinElev && pointElevM < rule.pred.minElevM)
            continue;
          if (rule.pred.hasMaxElev && pointElevM > rule.pred.maxElevM)
            continue;

          const double standN = 0.5 + 0.5 * Math::Fbm2D(wx * patchFreq + ruleHashOff, wz * patchFreq - ruleHashOff, regionSeed ^ kSaltStandNoise, standParams);
          if (isRiparian)
          {
            const bool nearWater = (localWaterDepth > 0.01 || sampleMaxWaterNear(lx, lz, 16.0) > 0.05f || localWet > 0.48 || py < kGlobalWaterY + 16.0);
            if (!nearWater && standN < spT.floraStandNoiseRiparian)
              continue;
          }
          else if (isMono)
          {
            if (standN < spT.floraStandNoiseMonoculture)
              continue;
          }
          else if (isUnder)
          {
            if (standN < spT.floraStandNoiseUnderstory)
              continue;
          }
          else if (isSparse)
          {
            if (standN < spT.floraStandNoiseSparse)
              continue;
          }
          else if (!isOceanRule && !isFreshRule)
          {
            if (standN < spT.floraStandNoiseDefault)
              continue;
          }
        }

        // Coherent macro-stand dominant species selection (domain-warped territory prevents chaotic mixing & chunk seams)
        const double tileScale = std::max(180.0, rule.standScaleM * 0.85);
        const double warpX = wx + Math::Fbm2D(wx / tileScale * 0.7, wz / tileScale * 0.7, regionSeed ^ 0xA1B2C3ULL, standParams) * tileScale * 0.25;
        const double warpZ = wz + Math::Fbm2D(wx / tileScale * 0.7 + 7.3, wz / tileScale * 0.7 - 4.1, regionSeed ^ 0xD4E5F6ULL, standParams) * tileScale * 0.25;
        const int stx = static_cast<int>(std::floor(warpX / tileScale));
        const int stz = static_cast<int>(std::floor(warpZ / tileScale));
        const std::uint64_t standHash = HashU64(regionSeed ^ (static_cast<std::uint64_t>(stx) * Math::Spatial::kSpatialHashPrimeX)
                                                ^ (static_cast<std::uint64_t>(stz) * Math::Spatial::kSpatialHashPrimeY) ^ ruleHash);
        const FloraDef* primaryPick = weightedCands[standHash % weightedCands.size()];
        const FloraDef* pick = primaryPick;

        const double domShare = isMono ? std::max(0.95, rule.dominantShare) : rule.dominantShare;
        if (candidates.size() > 1 && rule.maxSpeciesPerChunk >= 2 && Hash01(rSeed, i, 19) > domShare)
        {
          // Pick deterministic stand companion species (at most 1 companion per stand!)
          const size_t compIdx = static_cast<size_t>(HashU64(standHash ^ 0x9E3779B9ULL) % candidates.size());
          const FloraDef* comp = candidates[compIdx];
          if (comp == primaryPick && candidates.size() > 1)
            comp = candidates[(compIdx + 1) % candidates.size()];
          pick = comp;
        }

        // Enforce freshwater depth check for rooted emergent vs floating aquatic species
        const bool isFloating = isFreshRule && IsFloatingAquaticSpecies(*pick);
        if (isFreshRule && !isFloating && effWaterDepth > 1.35)
        {
          // Prefer a floating aquatic species in deeper water if available in candidates
          const FloraDef* floatCand = nullptr;
          for (const auto* cf : candidates)
            if (IsFloatingAquaticSpecies(*cf))
            {
              floatCand = cf;
              break;
            }
          if (!floatCand)
            continue;
          pick = floatCand;
        }

        // Enforce per-stratum and total-terrestrial unique species budget per chunk
        const std::string& stKey = rule.stratum;
        const bool isTerrestrialStratum = (stKey != "aquatic" && stKey != "marine");
        auto& stUsed = stratumSpeciesUsed[stKey];
        const int stCap = stratumSpeciesCap(stKey, rule.maxSpeciesPerChunk);
        if (!containsStr(stUsed, pick->id))
        {
          const bool stratumFull = static_cast<int>(stUsed.size()) >= stCap;
          const bool terrFull =
            isTerrestrialStratum && !containsStr(terrestrialSpeciesUsed, pick->id) && static_cast<int>(terrestrialSpeciesUsed.size()) >= kMaxTerrestrialSpeciesPerChunk;
          if (stratumFull || terrFull)
          {
            // Remap to an already-established species in this rule/stratum if available, else skip
            const FloraDef* existing = nullptr;
            for (const auto* cf : candidates)
              if (containsStr(stUsed, cf->id))
              {
                existing = cf;
                break;
              }
            if (!existing)
              continue;
            pick = existing;
          }
        }

        const double uMat = Hash01(rSeed, i, 13);
        const double skewedMat = std::pow(uMat, 1.35);
        double maturity = pick->minMaturity + skewedMat * (pick->maxMaturity - pick->minMaturity);
        const double treelinePenalty = isOceanRule ? 1.0 : std::clamp((snowY - py) / 48.0, 0.55, 1.0);
        const double soilVigor = isAquaticLike ? 1.0 : std::clamp(0.72 + localSoilM * 0.26 + localWet * 0.08, 0.68, 1.20);
        maturity = std::clamp(maturity * treelinePenalty * soilVigor, 0.35, 1.68);
        if (mults.count(pick->id))
          maturity *= std::clamp(0.85 + mults[pick->id] * 0.12, 0.80, 1.30);
        if (isOceanRule && pick->id == "giant_marine_kelp" && effWaterDepth > 1.5)
          maturity = std::clamp((effWaterDepth * 0.85) / std::max(1.0, pick->heightM), 0.35, 1.85);

        const double spacing = std::max(1.2, rule.minSpacingM * (0.65 + 0.45 * maturity));
        if (!isUnder && !canPlace(lx, lz, spacing))
          continue;
        if (!isUnder)
          recordPlace(lx, lz, spacing);

        const double widthAspect = 0.82 + Hash01(rSeed, i, 16) * 0.36;
        const double hScale = maturity;
        const double wScale = maturity * widthAspect;
        const bool floatNow = isFreshRule && IsFloatingAquaticSpecies(*pick);
        const double tiltAmp = floatNow ? 0.0 : ((slopeDeg > 18.0 ? 0.08 : 0.035) * (1.0 - 0.35 * std::min(1.0, maturity)));
        const double tiltX = (Hash01(rSeed, i, 17) - 0.5) * 2.0 * tiltAmp;
        const double tiltZ = (Hash01(rSeed, i, 18) - 0.5) * 2.0 * tiltAmp;

        double spawnY = py - 0.18;
        std::string spawnCategory = "flora";
        if (isOceanRule)
        {
          spawnY = py - 0.14;
          spawnCategory = "marine_flora";
        }
        else if (isFreshRule)
        {
          // Anchor freshwater aquatics against the authoritative DSVH free-surface W(x,z) for 0.000 m surface alignment.
          const auto wsExact = SampleWaterAt(ctx, frame, wx, wz, reliefScale, regionSeed);
          if (!wsExact.hasWater || wsExact.isFrozen || wsExact.type == WaterBodyType::Ocean || wsExact.depthM < 0.05)
            continue;
          if (!floatNow && wsExact.depthM > 1.35)
            continue;
          spawnY = floatNow ? (wsExact.waterSurfaceY - 0.03) : (wsExact.bedY - 0.08);
          spawnCategory = "aquatic_flora";
        }
        else if (isShoreRule)
        {
          spawnY = py - 0.14;
          const bool inOrRightAtWater = (localWaterDepth > 0.015 || rivM > 0.02f || sampleMaxWaterNear(lx, lz, 3.0) > 0.01f);
          spawnCategory = inOrRightAtWater ? "aquatic_flora" : "flora";
        }

        if (!containsStr(stUsed, pick->id))
          stUsed.push_back(pick->id);
        if (isTerrestrialStratum && !containsStr(terrestrialSpeciesUsed, pick->id))
          terrestrialSpeciesUsed.push_back(pick->id);

        ChunkSpawnInstance sp{};
        sp.kind = pick->id;
        sp.lx = lx;
        sp.y = spawnY;
        sp.lz = lz;
        sp.scale = hScale;
        sp.hasScaleVec = true;
        sp.scaleX = wScale;
        sp.scaleY = hScale;
        sp.scaleZ = wScale;
        sp.yaw = Hash01(rSeed, i, 14) * kTwoPi;
        sp.hasTilt = true;
        sp.tiltX = tiltX;
        sp.tiltZ = tiltZ;
        sp.hasInteractable = true;
        sp.category = spawnCategory;
        sp.interactId = pick->id;
        sp.tool = pick->tool;
        sp.roles = pick->roles;
        sp.maturity = maturity;
        sp.yieldMult = std::clamp(maturity, 0.5, 2.0);
        cd.spawns.push_back(std::move(sp));
        ++placedForRule;
        ++totalFloraInChunk;
      }
    }

    auto inWonderInnerCore = [&](double lx, double lz) -> bool
    {
      if (!activeWonder || activeWonder->innerClearRadiusNorm <= 0.01)
        return false;
      const double wrn = std::hypot((x0 + lx) - activeWonderWx, (z0 + lz) - activeWonderWz) / std::max(1.0, activeWonder->radiusM);
      return wrn < activeWonder->innerClearRadiusNorm;
    };

    // 2. Decoupled interactable lithology outcrops.
    const double midW = (drv && cd.midCell < static_cast<int>(drv->cellWeathering.size())) ? drv->cellWeathering[cd.midCell] : 0.45;
    const auto* cellLith = FindLithologyForCell(wg, midSrcLith, cd.midCell);
    if (!cellLith)
      cellLith = FindLithologyForSource(wg, midSrcLith);

    std::vector<const OutcropRule*> matchingOutcrops;
    for (const auto& orule : wg.outcropRules)
    {
      if (!MatchesEnv(orule.pred, midCsW.temperatureC, midCsW.precipitationMetersYr, midCsW.elevationMeters, 0.0, 0.0, midSrcLith))
        continue;
      if (midW < orule.minWeathering || midW > orule.maxWeathering)
        continue;
      matchingOutcrops.push_back(&orule);
    }

    std::string primaryRockId = cellLith ? cellLith->id : "";
    std::string secondaryRockId;
    if (!matchingOutcrops.empty())
    {
      bool matchedCellPrimary = false;
      if (!primaryRockId.empty())
      {
        for (const auto* r : matchingOutcrops)
          if (r->lithologyId == primaryRockId)
          {
            matchedCellPrimary = true;
            break;
          }
      }
      if (!matchedCellPrimary)
      {
        const auto* pick = matchingOutcrops[HashU64(cSeed ^ kSaltOutcropPick) % matchingOutcrops.size()];
        if (!pick->lithologyId.empty())
          primaryRockId = pick->lithologyId;
      }
      if (matchingOutcrops.size() > 1 && (Hash01(cSeed, 41, 7) < 0.35 || cd.feVals[centerIdx] > 0.45f || cd.cuVals[centerIdx] > 0.45f))
      {
        const std::size_t startIdx = static_cast<std::size_t>(HashU64(cSeed ^ kSaltOutcropAlt) % matchingOutcrops.size());
        for (std::size_t k = 0; k < matchingOutcrops.size(); ++k)
        {
          const auto* cand = matchingOutcrops[(startIdx + k) % matchingOutcrops.size()];
          const std::string cid = cand->lithologyId.empty() ? (cellLith ? cellLith->id : "") : cand->lithologyId;
          if (!cid.empty() && cid != primaryRockId)
          {
            secondaryRockId = cid;
            break;
          }
        }
      }
    }

    if (!primaryRockId.empty())
    {
      double maxSlope = 0.0;
      for (int sz = 0; sz < 5; ++sz)
        for (int sx = 0; sx < 5; ++sx)
        {
          const double gx = 12.0 + (chunkSize - 24.0) * (sx / 4.0);
          const double gz = 12.0 + (chunkSize - 24.0) * (sz / 4.0);
          double gy = 0.0, gSlope = 0.0, gSnow = 640.0;
          float gRiv = 0.0f, gRoad = 0.0f;
          sampleGrid(gx, gz, gy, gSlope, gRiv, gRoad, gSnow);
          if (gy > kGlobalWaterY + 1.0 && gSlope > maxSlope)
            maxSlope = gSlope;
        }

      const int maxOutcropsPerChunk = spT.maxOutcropsPerChunk;
      int targetClusters = 1;
      if (maxSlope >= spT.outcropClusterSlopeMidDeg || midCsW.elevationMeters > spT.outcropClusterElevMidM)
        targetClusters = 2;
      if (maxSlope >= spT.outcropClusterSlopeHighDeg || midCsW.elevationMeters > spT.outcropClusterElevHighM)
        targetClusters = 3;
      int totalOutcropsInChunk = 0;

      auto emitOutcrop = [&](const std::string& rockId, double lx, double lz, double py, double scale, double yaw)
      {
        int outPat = cd.shaderPats[centerIdx];
        float outFold = cd.foldVals[centerIdx];
        float outFault = cd.faultVals[centerIdx];
        float outDiff = cd.diffVals[centerIdx];
        for (const auto& ld : wg.lithologies)
        {
          if (ld.id == rockId)
          {
            outPat = ld.shaderPattern;
            outFold = std::clamp(ld.foldSusceptibility * (0.45f + 0.55f * cd.foldVals[centerIdx]), 0.0f, 1.0f);
            outFault = std::clamp(ld.faultSusceptibility * (0.45f + 0.55f * cd.faultVals[centerIdx]), 0.0f, 1.0f);
            outDiff = ld.porosityDiffusivity;
            break;
          }
        }
        const float packedPatW = static_cast<float>((std::clamp(outPat, 0, 5) + 0.05 + std::clamp(static_cast<float>(midW), 0.0f, 1.0f) * 0.88) / 6.0);

        ChunkSpawnInstance sp{};
        sp.kind = rockId;
        sp.lx = lx;
        sp.y = py - 0.38 * std::min(scale, 1.5);
        sp.lz = lz;
        sp.scale = scale;
        sp.yaw = yaw;
        sp.hasRockMeta = true;
        sp.rockMeta = { packedPatW, outFold, outFault, outDiff };
        sp.elemMeta = { cd.feVals[centerIdx], cd.cuVals[centerIdx], cd.sVals[centerIdx], cd.mnVals[centerIdx] };
        sp.hasInteractable = true;
        sp.category = "rock_outcrop";
        sp.interactId = rockId;
        sp.lithology = midSrcLith;
        sp.weathering = midW;
        sp.tool = "rock_hammer";
        cd.spawns.push_back(std::move(sp));
        recordPlace(lx, lz, 2.8 * scale);
        ++totalOutcropsInChunk;
      };

      for (int c = 0; c < targetClusters && totalOutcropsInChunk < maxOutcropsPerChunk; ++c)
      {
        const std::uint64_t rSeed = HashU64(cSeed ^ kSaltOutcropCluster ^ static_cast<std::uint64_t>(c * 131 + 17));
        double heroX = 0.0, heroZ = 0.0, heroY = 0.0;
        bool foundHero = false;
        for (int attempt = 0; attempt < 14; ++attempt)
        {
          const double lx = 10.0 + Hash01(rSeed, attempt, 21) * (chunkSize - 20.0);
          const double lz = 10.0 + Hash01(rSeed, attempt, 22) * (chunkSize - 20.0);
          double py = 0.0, slopeDeg = 0.0, snowY = 640.0;
          float rivM = 0.0f, roadM = 0.0f;
          sampleGrid(lx, lz, py, slopeDeg, rivM, roadM, snowY);
          if (py < kGlobalWaterY + 1.0 || py > snowY - 4.0 || rivM > 0.02f || sampleMaxWaterNear(lx, lz, 3.5) > 0.01f || sampleIceMask(lx, lz) > 0.28f || roadM > 0.14f
              || sampleSettlePad(lx, lz) > 0.15f || inWonderInnerCore(lx, lz))
            continue;
          if (slopeDeg < 8.0 && rivM < 0.06f && Hash01(rSeed, attempt, 25) < 0.75)
            continue;
          if (!canPlace(lx, lz, 5.0))
            continue;
          heroX = lx;
          heroZ = lz;
          heroY = py;
          foundHero = true;
          break;
        }
        if (!foundHero)
          continue;

        const std::string& rockId = (c == 0 || secondaryRockId.empty()) ? primaryRockId : secondaryRockId;
        const double heroScale = 1.25 + Hash01(rSeed, c, 23) * 0.70;
        emitOutcrop(rockId, heroX, heroZ, heroY, heroScale, Hash01(rSeed, c, 24) * kTwoPi);

        const int talusCount = static_cast<int>(HashU64(rSeed ^ static_cast<std::uint64_t>(c * 59 + 3)) % 3);
        for (int t = 0; t < talusCount && totalOutcropsInChunk < maxOutcropsPerChunk; ++t)
        {
          const double ang = Hash01(rSeed, c * 7 + t, 26) * kTwoPi;
          const double dist = 3.2 + Hash01(rSeed, c * 7 + t, 27) * 3.0;
          const double cxp = heroX + std::cos(ang) * dist;
          const double czp = heroZ + std::sin(ang) * dist;
          if (cxp < 8.0 || cxp > chunkSize - 8.0 || czp < 8.0 || czp > chunkSize - 8.0)
            continue;
          double cy = 0.0, cSlope = 0.0, cSnow = 640.0;
          float cRiv = 0.0f, cRoad = 0.0f;
          sampleGrid(cxp, czp, cy, cSlope, cRiv, cRoad, cSnow);
          if (cy < kGlobalWaterY + 1.0 || cy > cSnow - 4.0 || cRiv > 0.02f || sampleMaxWaterNear(cxp, czp, 3.0) > 0.01f || sampleIceMask(cxp, czp) > 0.28f || cRoad > 0.14f
              || sampleSettlePad(cxp, czp) > 0.15f || inWonderInnerCore(cxp, czp))
            continue;
          if (!canPlace(cxp, czp, 2.2))
            continue;
          const double tScale = 0.55 + Hash01(rSeed, c * 7 + t, 28) * 0.38;
          emitOutcrop(rockId, cxp, czp, cy, tScale, Hash01(rSeed, c * 7 + t, 29) * kTwoPi);
        }
      }
    }

    // 3. Decoupled restrained ambient vibe props.
    int totalVibePropsInChunk = 0;
    const int maxVibePropsPerChunk = spT.maxVibePropsPerChunk;
    for (const auto& prule : wg.propRules)
    {
      if (totalVibePropsInChunk >= maxVibePropsPerChunk)
        break;
      if (!MatchesEnv(prule.pred, midCsW.temperatureC, midCsW.precipitationMetersYr, midCsW.elevationMeters, 0.0, 0.0, midSrcLith))
        continue;
      std::vector<const PropDef*> candidates;
      for (const auto& pr : wg.props)
      {
        if (IsClutteredRandomProp(pr.id, spT))
          continue;
        bool ok = true;
        for (const auto& t : prule.targetTagsAll)
          if (!HasTag(pr.tags, t))
          {
            ok = false;
            break;
          }
        if (!ok)
          continue;
        if (!prule.targetTagsAny.empty())
        {
          bool anyOk = false;
          for (const auto& t : prule.targetTagsAny)
            if (HasTag(pr.tags, t))
            {
              anyOk = true;
              break;
            }
          if (!anyOk)
            continue;
        }
        candidates.push_back(&pr);
      }
      if (candidates.empty())
        continue;
      const int count = std::clamp(static_cast<int>(std::round(prule.densityPerChunk)), 0, 1);
      const std::uint64_t pruleHash = HashString64(prule.id);
      for (int i = 0; i < count && totalVibePropsInChunk < maxVibePropsPerChunk; ++i)
      {
        const std::uint64_t rSeed = HashU64(cSeed ^ pruleHash ^ static_cast<std::uint64_t>(i * 193));
        const double lx = 10.0 + Hash01(rSeed, i, 31) * (chunkSize - 20.0);
        const double lz = 10.0 + Hash01(rSeed, i, 32) * (chunkSize - 20.0);
        double py = 0.0, slopeDeg = 0.0, snowY = 640.0;
        float rivM = 0.0f, roadM = 0.0f;
        sampleGrid(lx, lz, py, slopeDeg, rivM, roadM, snowY);
        if (py < kGlobalWaterY + 1.5 || slopeDeg >= spT.vibeMaxSlopeDeg || rivM > 0.02f || sampleMaxWaterNear(lx, lz, 4.0) > 0.01f || sampleIceMask(lx, lz) > 0.28f || roadM > 0.14f
            || sampleSettlePad(lx, lz) > 0.15f || inWonderInnerCore(lx, lz))
          continue;
        if (!canPlace(lx, lz, 4.5))
          continue;
        const auto* pick = candidates[HashU64(rSeed) % candidates.size()];
        ChunkSpawnInstance sp{};
        sp.kind = pick->id;
        sp.lx = lx;
        sp.y = py - 0.18;
        sp.lz = lz;
        sp.scale = pick->minScale + Hash01(rSeed, i, 33) * (pick->maxScale - pick->minScale);
        sp.yaw = Hash01(rSeed, i, 34) * kTwoPi;
        sp.hasInteractable = true;
        sp.category = "vibe_prop";
        sp.interactId = pick->id;
        sp.tool = pick->tool;
        cd.spawns.push_back(std::move(sp));
        recordPlace(lx, lz, 3.6);
        ++totalVibePropsInChunk;
      }
    }

    // 4. Holistic 7-pillar wonder structures, ore vein clusters, and ambient accents.
    if (activeWonder)
    {
      if (!activeWonder->structureKinds.empty() && Hash01(cSeed, 91, 17) < spT.wonderStructureChance)
      {
        const std::uint64_t sSeed = HashU64(cSeed ^ kSaltWonderStruct);
        const double lx = 26.0 + Hash01(sSeed, 1, 1) * (chunkSize - 52.0);
        const double lz = 26.0 + Hash01(sSeed, 1, 2) * (chunkSize - 52.0);
        double py = 0.0, slopeDeg = 0.0, snowY = 640.0;
        float rivM = 0.0f, roadM = 0.0f;
        sampleGrid(lx, lz, py, slopeDeg, rivM, roadM, snowY);
        if (py > kGlobalWaterY + 2.0 && slopeDeg < 26.0 && rivM < 0.02f && sampleMaxWaterNear(lx, lz, 5.0) <= 0.01f && sampleIceMask(lx, lz) < 0.25f)
        {
          const auto& sk = activeWonder->structureKinds[HashU64(sSeed) % activeWonder->structureKinds.size()];
          ChunkSpawnInstance sp{};
          sp.kind = sk;
          sp.lx = lx;
          sp.y = py - 0.25;
          sp.lz = lz;
          sp.scale = 1.05 + Hash01(sSeed, 2, 3) * 0.28;
          sp.yaw = Hash01(sSeed, 3, 4) * kTwoPi;
          sp.hasInteractable = true;
          sp.category = "wonder_structure";
          sp.interactId = sk;
          sp.wonderId = activeWonder->wonderId;
          sp.tool = "inspect";
          cd.spawns.push_back(std::move(sp));
        }
      }
      if (!activeWonder->orePropKinds.empty())
      {
        const int nOre = std::clamp(static_cast<int>(std::round(activeWonder->oreDensity * 8.0)), 1, 6);
        for (int i = 0; i < nOre; ++i)
        {
          const std::uint64_t oSeed = HashU64(cSeed ^ kSaltWonderOre ^ static_cast<std::uint64_t>(i * 73));
          const double lx = 10.0 + Hash01(oSeed, i, 1) * (chunkSize - 20.0);
          const double lz = 10.0 + Hash01(oSeed, i, 2) * (chunkSize - 20.0);
          double py = 0.0, slopeDeg = 0.0, snowY = 640.0;
          float rivM = 0.0f, roadM = 0.0f;
          sampleGrid(lx, lz, py, slopeDeg, rivM, roadM, snowY);
          if (py < kGlobalWaterY + 1.0 || rivM > 0.02f || sampleMaxWaterNear(lx, lz, 3.0) > 0.01f || sampleIceMask(lx, lz) > 0.25f)
            continue;
          const auto& ok = activeWonder->orePropKinds[HashU64(oSeed) % activeWonder->orePropKinds.size()];
          ChunkSpawnInstance sp{};
          sp.kind = ok;
          sp.lx = lx;
          sp.y = py - 0.30;
          sp.lz = lz;
          sp.scale = 1.05 + Hash01(oSeed, i, 3) * 0.95;
          sp.yaw = Hash01(oSeed, i, 4) * kTwoPi;
          sp.hasInteractable = true;
          sp.category = "wonder_ore";
          sp.interactId = ok;
          sp.wonderId = activeWonder->wonderId;
          sp.tool = "rock_hammer";
          cd.spawns.push_back(std::move(sp));
        }
      }
      if (!activeWonder->propKinds.empty())
      {
        const std::uint64_t pSeed = HashU64(cSeed ^ kSaltWonderProp);
        const double lx = 12.0 + Hash01(pSeed, 0, 1) * (chunkSize - 24.0);
        const double lz = 12.0 + Hash01(pSeed, 0, 2) * (chunkSize - 24.0);
        double py = 0.0, slopeDeg = 0.0, snowY = 640.0;
        float rivM = 0.0f, roadM = 0.0f;
        sampleGrid(lx, lz, py, slopeDeg, rivM, roadM, snowY);
        if (py >= kGlobalWaterY + 1.2 && slopeDeg < 16.0 && rivM <= 0.02f && sampleMaxWaterNear(lx, lz, 3.5) <= 0.01f && sampleIceMask(lx, lz) <= 0.25f)
        {
          const auto& pk = activeWonder->propKinds[HashU64(pSeed) % activeWonder->propKinds.size()];
          if (!IsClutteredRandomProp(pk, spT))
          {
            ChunkSpawnInstance sp{};
            sp.kind = pk;
            sp.lx = lx;
            sp.y = py - 0.14;
            sp.lz = lz;
            sp.scale = 0.95 + Hash01(pSeed, 0, 3) * 0.55;
            sp.yaw = Hash01(pSeed, 0, 4) * kTwoPi;
            sp.hasInteractable = true;
            sp.category = "vibe_prop";
            sp.interactId = pk;
            sp.wonderId = activeWonder->wonderId;
            sp.tool = "inspect";
            cd.spawns.push_back(std::move(sp));
          }
        }
      }
    }
  }
  else
  {
    auto isDryFallback = [&](double lx, double lz) -> bool
    {
      if (cd.waterDepthsM.size() != static_cast<size_t>(stride * stride))
        return true;
      const double fx = std::clamp(lx / chunkSize, 0.0, 0.99999) * res;
      const double fz = std::clamp(lz / chunkSize, 0.0, 0.99999) * res;
      const int ix = static_cast<int>(fx);
      const int iz = static_cast<int>(fz);
      const int i00 = iz * stride + ix;
      return cd.waterDepthsM[i00] <= 0.01f && cd.waterDepthsM[i00 + 1] <= 0.01f && cd.waterDepthsM[i00 + stride] <= 0.01f && cd.waterDepthsM[i00 + stride + 1] <= 0.01f;
    };
    const int nCrys = static_cast<int>(std::round(midSt.crystalDensity * 7.0));
    for (int i = 0; i < nCrys; ++i)
    {
      const double lx = 8.0 + Hash01(cSeed, i, 101) * (chunkSize - 16.0);
      const double lz = 8.0 + Hash01(cSeed, i, 102) * (chunkSize - 16.0);
      if (!isDryFallback(lx, lz))
        continue;
      const SampleDetail sd = SampleWorldSurface(ctx, frame, x0 + lx, z0 + lz, reliefScale, regionSeed);
      if (sd.height < kGlobalWaterY + 2.0 || sd.riverMask > 0.02f || sd.height > sd.snowlinePlayableY + 45.0)
        continue;
      pushLocalProp(midSt.crystalKind, lx, lz, 1.15 + Hash01(cSeed, i, 103) * 1.45, Hash01(cSeed, i, 104) * 6.28, 0.90);
    }
    const int nBld = static_cast<int>(std::round(midSt.boulderDensity * 8.0));
    for (int i = 0; i < nBld; ++i)
    {
      const double lx = 8.0 + Hash01(cSeed, i, 201) * (chunkSize - 16.0);
      const double lz = 8.0 + Hash01(cSeed, i, 202) * (chunkSize - 16.0);
      if (!isDryFallback(lx, lz))
        continue;
      const SampleDetail sd = SampleWorldSurface(ctx, frame, x0 + lx, z0 + lz, reliefScale, regionSeed);
      if (sd.height < kGlobalWaterY + 0.5 || sd.riverMask > 0.02f || sd.height > sd.snowlinePlayableY + 60.0)
        continue;
      pushLocalProp((i % 2 == 0) ? "stylized_boulder_01" : "stylized_boulder_02", lx, lz, 1.3 + Hash01(cSeed, i, 203) * 2.2, Hash01(cSeed, i, 204) * 6.28, 1.05);
    }
    const int nPine = static_cast<int>(std::round(midSt.pineDensity * 14.0));
    for (int i = 0; i < nPine; ++i)
    {
      const double lx = 6.0 + Hash01(cSeed, i, 301) * (chunkSize - 12.0);
      const double lz = 6.0 + Hash01(cSeed, i, 302) * (chunkSize - 12.0);
      if (!isDryFallback(lx, lz))
        continue;
      const SampleDetail sd = SampleWorldSurface(ctx, frame, x0 + lx, z0 + lz, reliefScale, regionSeed);
      if (sd.height < kGlobalWaterY + 2.2 || sd.height > sd.snowlinePlayableY - 12.0 || sd.roadMask > 0.15f || sd.riverMask > 0.02f)
        continue;
      pushLocalProp("stylized_pine_01", lx, lz, 1.1 + Hash01(cSeed, i, 303) * 1.15, Hash01(cSeed, i, 304) * 6.28, 1.10);
    }
    const int nBroad = static_cast<int>(std::round(midSt.broadleafDensity * 18.0));
    for (int i = 0; i < nBroad; ++i)
    {
      const double lx = 6.0 + Hash01(cSeed, i, 401) * (chunkSize - 12.0);
      const double lz = 6.0 + Hash01(cSeed, i, 402) * (chunkSize - 12.0);
      if (!isDryFallback(lx, lz))
        continue;
      const SampleDetail sd = SampleWorldSurface(ctx, frame, x0 + lx, z0 + lz, reliefScale, regionSeed);
      if (sd.height < kGlobalWaterY + 2.0 || sd.height > sd.snowlinePlayableY - 22.0 || sd.roadMask > 0.15f || sd.riverMask > 0.02f)
        continue;
      pushLocalProp("stylized_broadleaf_01", lx, lz, 1.05 + Hash01(cSeed, i, 403) * 1.1, Hash01(cSeed, i, 404) * 6.28, 0.95);
    }
  }
}
} // namespace Derivia::WorldGen
