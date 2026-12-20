#include "DeriviaCore/WorldGen/ChunkSampler.hpp"
#include "DeriviaCore/Geoscience/Terrain.hpp"
#include "DeriviaCore/Math/Noise.hpp"
#include "DeriviaCore/Math/Spatial/SpatialHashGrid.hpp"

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
  int cell = 0;
  const BlendedStrategy baseSt = EvaluateBlendedStrategy(grid, surface, ctx.bioCells, rules, dirUnit, &cell);
  out.cell = cell;
  out.strategy = baseSt;

  const auto& cs = surface.cells[cell];
  std::string srcLith = (drv && cell < static_cast<int>(drv->cellSourceLith.size())) ? drv->cellSourceLith[cell] : CellLithologyGuess(cs, &geoT);
  double cellW = (drv && cell < static_cast<int>(drv->cellWeathering.size()))
                   ? drv->cellWeathering[cell]
                   : std::clamp(geoT.weatheringBase + std::clamp(cs.precipitationMetersYr / geoT.weatheringPrecipNormM, 0.0, 1.0) * geoT.weatheringPrecipWeight
                                  + std::clamp((cs.temperatureC + geoT.weatheringTempOffsetC) / geoT.weatheringTempNormC, 0.0, 1.0) * geoT.weatheringTempWeight
                                  + std::clamp(cs.crustalAgeMyr / geoT.weatheringAgeNormMyr, 0.0, 1.0) * geoT.weatheringAgeWeight,
                                0.0,
                                1.0);
  out.weathering01 = static_cast<float>(cellW);

  if (drv && cell < static_cast<int>(drv->cellFePpm.size()))
  {
    out.feFactor = static_cast<float>(std::clamp((drv->cellFePpm[cell] - geoT.feBasePpm) / geoT.feSpanPpm, 0.0, 1.0));
    out.cuFactor = static_cast<float>(std::clamp((drv->cellCuPpm[cell] - geoT.cuBasePpm) / geoT.cuSpanPpm, 0.0, 1.0));
    out.sFactor = static_cast<float>(std::clamp((drv->cellSPpm[cell] - geoT.sBasePpm) / geoT.sSpanPpm, 0.0, 1.0));
    out.mnFactor = static_cast<float>(std::clamp((drv->cellMnPpm[cell] - geoT.mnBasePpm) / geoT.mnSpanPpm, 0.0, 1.0));
    out.auFactor = static_cast<float>(std::clamp(drv->cellAuPpm[cell] / geoT.auNormPpm, 0.0, 1.0));
  }
  if (drv && cell < static_cast<int>(drv->cellAltId.size()))
  {
    out.altId = drv->cellAltId[cell];
    out.altStrength = drv->cellAltStrength[cell];
    out.veinId = drv->cellVeinId[cell];
    out.veinStrength = drv->cellVeinStrength[cell];
  }

  const double coastalDist01 = (drv && cell < static_cast<int>(drv->topology.coastalDistNorm.size())) ? drv->topology.coastalDistNorm[cell] : 0.50;
  out.coastalDistNorm = static_cast<float>(coastalDist01);
  out.crustAgeNorm = static_cast<float>(std::clamp(cs.crustalAgeMyr / geoT.weatheringAgeNormMyr, 0.0, 1.0));
  {
    const double wxProj = cs.surfaceWindMS.dot(frame.eastAxis);
    const double wzProj = -cs.surfaceWindMS.dot(frame.northAxis);
    const double wLen = std::hypot(wxProj, wzProj);
    out.windSpeedMS = static_cast<float>(cs.surfaceWindMS.norm());
    if (wLen > 1e-4)
    {
      out.windX = static_cast<float>(wxProj / wLen);
      out.windZ = static_cast<float>(wzProj / wLen);
    }
  }

  // Layer 2/3 decoupled overrides when 4-layer worldgen catalogs are loaded.
  if (ctx.worldgen)
  {
    if (const auto* ld = FindLithologyForCell(*ctx.worldgen, srcLith, cell))
    {
      out.lithologyId = ld->id;
      out.shaderPattern = ld->shaderPattern;
      out.strategy.rockR = ld->baseR;
      out.strategy.rockG = ld->baseG;
      out.strategy.rockB = ld->baseB;
      out.strategy.cliffR = ld->cliffR;
      out.strategy.cliffG = ld->cliffG;
      out.strategy.cliffB = ld->cliffB;
      out.weathering01 = static_cast<float>(std::clamp(cellW * (0.4 + 0.8 * ld->weatheringSens), 0.0, 1.0));
    }
    if (const auto* bm = MatchWorldgenBiome(*ctx.worldgen, cs))
    {
      out.biomeId = bm->id;
      out.strategy.surfaceR = bm->surfaceR;
      out.strategy.surfaceG = bm->surfaceG;
      out.strategy.surfaceB = bm->surfaceB;
      out.strategy.shoreR = bm->shoreR;
      out.strategy.shoreG = bm->shoreG;
      out.strategy.shoreB = bm->shoreB;
      out.strategy.snowR = bm->snowR;
      out.strategy.snowG = bm->snowG;
      out.strategy.snowB = bm->snowB;
    }
    int pIdx1 = -1;
    int pIdx2 = -1;
    double pBlendW = 1.0;
    if (drv && cell >= 0 && cell < static_cast<int>(drv->cellLandformPrimary.size()))
    {
      pIdx1 = drv->cellLandformPrimary[cell];
      pIdx2 = (cell < static_cast<int>(drv->cellLandformSecondary.size())) ? drv->cellLandformSecondary[cell] : pIdx1;
      pBlendW = (cell < static_cast<int>(drv->cellLandformPrimaryWeight.size())) ? drv->cellLandformPrimaryWeight[cell] : 1.0;
      if (pIdx1 < 0)
      {
        // Nearshore ocean cell: inherit closest 1-ring coastal land neighbor's landform so shoreline/stacks are continuous across Voronoi edges.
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
        {
          pIdx1 = drv->cellLandformPrimary[bestLandNb];
          pIdx2 = (bestLandNb < static_cast<int>(drv->cellLandformSecondary.size())) ? drv->cellLandformSecondary[bestLandNb] : pIdx1;
          pBlendW = (bestLandNb < static_cast<int>(drv->cellLandformPrimaryWeight.size())) ? drv->cellLandformPrimaryWeight[bestLandNb] : 1.0;
        }
      }
    }
    const auto& lRules = ctx.worldgen->competition.rules;
    if (pIdx1 < 0 || pIdx1 >= static_cast<int>(lRules.size()))
    {
      const auto comp = ComputeSingleCellCompetition(
        ctx.worldgen->competition, cs.temperatureC, cs.precipitationMetersYr, cs.elevationMeters, srcLith, out.weathering01, coastalDist01, dirUnit, regionSeed, false);
      pIdx1 = comp.primaryRuleIdx;
      pIdx2 = comp.secondaryRuleIdx;
      pBlendW = comp.primaryBlendWeight;
    }
    const auto* lf1 = (pIdx1 >= 0 && pIdx1 < static_cast<int>(lRules.size())) ? FindLandformById(*ctx.worldgen, lRules[pIdx1].landformId) : nullptr;
    const auto* lf2 = (pIdx2 >= 0 && pIdx2 < static_cast<int>(lRules.size())) ? FindLandformById(*ctx.worldgen, lRules[pIdx2].landformId) : lf1;
    if (lf1)
    {
      const double w1 = lf2 ? pBlendW : 1.0;
      const double w2 = 1.0 - w1;
      const auto& b = lf2 ? *lf2 : *lf1;
      out.landformId = lf1->id;
      out.landformPrimaryWeight = w1;
      out.strategy.ridgeWeight = lf1->ridgeWeight * w1 + b.ridgeWeight * w2;
      out.strategy.ridgePower = lf1->ridgePower * w1 + b.ridgePower * w2;
      out.strategy.terraceStrength = lf1->terraceStrength * w1 + b.terraceStrength * w2;
      out.strategy.terraceStepM = lf1->terraceStepM * w1 + b.terraceStepM * w2;
      out.strategy.mesaPower = lf1->mesaPower * w1 + b.mesaPower * w2;
      out.strategy.canyonDepthM = lf1->canyonDepthM * w1 + b.canyonDepthM * w2;
      out.strategy.karstWeight = lf1->karstWeight * w1 + b.karstWeight * w2;
      out.strategy.glacierCarve = lf1->glacierCarve * w1 + b.glacierCarve * w2;
      out.strategy.valleyFlatness = lf1->flatness * w1 + b.flatness * w2;
      out.strategy.reliefAmpM = lf1->reliefAmpM * w1 + b.reliefAmpM * w2;
    }
  }
  const BlendedStrategy& st = out.strategy;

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
  if (ctx.worldgen)
  {
    if (const auto* ld = FindLithologyForCell(*ctx.worldgen, srcLith, cell))
    {
      out.grainScale = ld->grainScale;
      out.foldIntensity = std::clamp(ld->foldSusceptibility * (0.35f + 0.85f * tectonicStrain), 0.0f, 1.0f);
      out.faultIntensity = std::clamp(ld->faultSusceptibility * (0.30f + 0.90f * tectonicStrain), 0.0f, 1.0f);
      out.diffusivity = ld->porosityDiffusivity;
    }
  }
  else
  {
    out.foldIntensity = std::clamp(0.45f * (0.35f + 0.85f * tectonicStrain), 0.0f, 1.0f);
    out.faultIntensity = std::clamp(0.55f * (0.30f + 0.90f * tectonicStrain), 0.0f, 1.0f);
  }
  const double rScale = std::clamp(reliefScale, 0.25, 3.0);

  const double seaBlend = std::clamp((macroElevM + tsT.seaBlendHalfWidthM) / (2.0 * tsT.seaBlendHalfWidthM), 0.0, 1.0);
  const double landMask = seaBlend * seaBlend * (3.0 - 2.0 * seaBlend);
  out.isOcean = (macroElevM < -20.0);

  // Project 3-tier continental hydrology (C1 Catmull-Rom splines + continuous world-space domain warp).
  double bestRiverMask = 0.0;
  double bestValleyMask = 0.0;
  double bestRiverQ = 0.0;
  int bestRiverOrder = 1;
  double bestAbsAxisDist = 1.0e5;
  double bestSignedAxisDist = 1.0e5;
  double bestFlowX = 1.0;
  double bestFlowZ = 0.0;
  double bestAxisQ = 0.0;
  if (macroElevM > 5.0 && landMask > 0.35 && drv && cell >= 0 && cell < static_cast<int>(drv->hydro.cellRivers.size()))
  {
    const auto& inc = drv->hydro.cellRivers[cell];
    if (!inc.empty())
    {
      const double warpScale = hydroT.domainWarpFreqPerM;
      const double warpAmp = hydroT.domainWarpAmpM;
      const double qx = wx + Math::Fbm2D(wx * warpScale + 13.7, wz * warpScale - 9.1, regionSeed ^ kSaltRiverWarpX, broadParams) * warpAmp;
      const double qz = wz + Math::Fbm2D(wx * warpScale - 27.3, wz * warpScale + 19.4, regionSeed ^ kSaltRiverWarpZ, broadParams) * warpAmp;

      for (int ri : inc)
      {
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
        const double t = std::clamp(((qx - ax) * dx + (qz - az) * dz) / len2, 0.0, 1.0);

        double p0x = ax - dx, p0z = az - dz;
        double p3x = bx + dx, p3z = bz + dz;
        if (rv.prevCell >= 0 && rv.prevCell < grid.Size())
          ProjectSphereToLocal(frame, grid.Center(rv.prevCell).normalized(), p0x, p0z);
        if (rv.nextCell >= 0 && rv.nextCell < grid.Size())
          ProjectSphereToLocal(frame, grid.Center(rv.nextCell).normalized(), p3x, p3z);
        const double t2 = t * t;
        const double t3 = t2 * t;
        const double cx = 0.5 * ((2.0 * ax) + (-p0x + bx) * t + (2.0 * p0x - 5.0 * ax + 4.0 * bx - p3x) * t2 + (-p0x + 3.0 * ax - 3.0 * bx + p3x) * t3);
        const double cz = 0.5 * ((2.0 * az) + (-p0z + bz) * t + (2.0 * p0z - 5.0 * az + 4.0 * bz - p3z) * t2 + (-p0z + 3.0 * az - 3.0 * bz + p3z) * t3);

        const double nx = -dz / len;
        const double nz = dx / len;

        // Smooth unwarped Catmull-Rom axis signed cross-track distance & tangent flow vector for rule graphs.
        const double tRaw = std::clamp(((wx - ax) * dx + (wz - az) * dz) / len2, 0.0, 1.0);
        const double tRaw2 = tRaw * tRaw;
        const double tRaw3 = tRaw2 * tRaw;
        const double cxRaw = 0.5 * ((2.0 * ax) + (-p0x + bx) * tRaw + (2.0 * p0x - 5.0 * ax + 4.0 * bx - p3x) * tRaw2 + (-p0x + 3.0 * ax - 3.0 * bx + p3x) * tRaw3);
        const double czRaw = 0.5 * ((2.0 * az) + (-p0z + bz) * tRaw + (2.0 * p0z - 5.0 * az + 4.0 * bz - p3z) * tRaw2 + (-p0z + 3.0 * az - 3.0 * bz + p3z) * tRaw3);
        double txRaw = 0.5 * ((-p0x + bx) + 2.0 * (2.0 * p0x - 5.0 * ax + 4.0 * bx - p3x) * tRaw + 3.0 * (-p0x + 3.0 * ax - 3.0 * bx + p3x) * tRaw2);
        double tzRaw = 0.5 * ((-p0z + bz) + 2.0 * (2.0 * p0z - 5.0 * az + 4.0 * bz - p3z) * tRaw + 3.0 * (-p0z + 3.0 * az - 3.0 * bz + p3z) * tRaw2);
        const double tLen = std::hypot(txRaw, tzRaw);
        const double fxRaw = (tLen > 1e-4) ? (txRaw / tLen) : (dx / len);
        const double fzRaw = (tLen > 1e-4) ? (tzRaw / tLen) : (dz / len);
        const double sAxis = (wx - cxRaw) * (-fzRaw) + (wz - czRaw) * fxRaw;
        const double absAxis = std::hypot(wx - cxRaw, wz - czRaw);
        if (absAxis < bestAbsAxisDist)
        {
          bestAbsAxisDist = absAxis;
          bestSignedAxisDist = (sAxis >= 0.0) ? absAxis : -absAxis;
          bestFlowX = fxRaw;
          bestFlowZ = fzRaw;
          bestAxisQ = rv.discharge;
        }

        double headTaper = 1.0;
        if (rv.isHeadwater)
        {
          const double headT = std::clamp(t / hydroT.headwaterTaperFraction, 0.0, 1.0);
          headTaper = headT * headT * (3.0 - 2.0 * headT);
        }

        const double logQ = std::clamp(std::log10(std::max(10.0, rv.discharge)), 1.5, 6.2);
        const double orderScale =
          hydroT.baseOrderWidthM + std::pow(static_cast<double>(std::clamp(rv.strahlerOrder, 1, hydroT.maxStrahlerOrder)), hydroT.orderWidthExponent) * hydroT.orderWidthScaleM;
        const double baseHalfW = std::clamp(orderScale + (logQ - 2.0) * hydroT.dischargeWidthScaleM + st.glacierCarve * 4.0, hydroT.minRiverHalfWidthM, hydroT.maxRiverHalfWidthM);
        const double halfW = baseHalfW * (rv.isHeadwater ? (0.25 + 0.75 * headTaper) : 1.0);
        const double valleyHalfW = std::max(halfW * hydroT.valleyWidthMultiplier, hydroT.minValleyHalfWidthM);

        double d = std::hypot(qx - cx, qz - cz);
        if (rv.isDeltaMouth && macroElevM < hydroT.deltaMaxElevM)
        {
          const double fanSpread = halfW * (0.65 + 2.8 * t);
          const double dLeft = std::hypot(qx - (cx + nx * fanSpread), qz - (cz + nz * fanSpread));
          const double dRight = std::hypot(qx - (cx - nx * fanSpread), qz - (cz - nz * fanSpread));
          d = std::min(d, std::min(dLeft * 1.18, dRight * 1.18));
        }

        if (d > valleyHalfW * 2.8)
          continue;
        const double vMask = std::exp(-(d * d) / (2.0 * valleyHalfW * valleyHalfW)) * headTaper;
        const double wMask = std::exp(-(d * d) / (2.0 * halfW * halfW)) * headTaper;
        if (vMask > bestValleyMask)
          bestValleyMask = vMask;
        if (wMask > bestRiverMask)
        {
          bestRiverMask = wMask;
          bestRiverQ = rv.discharge;
          bestRiverOrder = rv.strahlerOrder;
        }
      }
    }
  }

  double mountain = std::pow(std::clamp(ridge, 0.0, 1.0), st.ridgePower) * st.ridgeWeight;
  if (st.mesaPower < 0.99)
  {
    const double mesaBase = std::clamp(0.5 + broad * 0.72 + ridge * 0.35, 0.0, 1.0);
    mountain = mountain * 0.45 + std::pow(std::min(mesaBase, 0.78) / 0.78, st.mesaPower) * 0.65;
  }
  mountain += karst * st.karstWeight * 0.65;
  if (out.landformId == "erg_dune_sea" || out.landformId == "barchan_dune_field")
  {
    const double dune = 0.5 + 0.5 * std::sin(wx * 0.032 + wz * 0.018 + broad * 2.8);
    mountain = mountain * 0.25 + dune * 0.42;
  }
  else if (out.landformId == "volcanic_caldera")
  {
    const double ring = std::abs(std::sin(broad * 3.14159));
    mountain = mountain * 0.55 + ring * 0.50;
  }

  const double shaped = std::pow(std::max(0.0, mountain), 1.0 + st.valleyFlatness * 0.55);

  const double oceanBathymetry = std::max(-110.0, std::min(-2.5, macroElevM / (vScale * 6.0))) + broad * 3.0 + micro * 0.7;
  const double macroLandY = std::max(2.5, macroElevM / vScale);
  const double elevRough = std::clamp(0.30 + (std::max(0.0, macroElevM) / 2800.0) * 0.85, 0.30, 1.20);
  double landH =
    macroLandY + broad * tsT.broadAmpM * rScale * elevRough * vNorm + shaped * st.reliefAmpM * tsT.shapedReliefWeight * rScale * elevRough * vNorm + micro * tsT.microAmpM * vNorm;

  if (st.terraceStrength > 0.01)
  {
    const double step = std::max(6.0, st.terraceStepM * vNorm);
    const double posH = std::max(0.0, landH);
    const double rem = std::fmod(posH, step) / step;
    const double stepped = std::floor(posH / step) * step + (rem < 0.42 ? rem * 0.22 : std::pow((rem - 0.42) / 0.58, 1.7) * 0.90 + 0.10) * step;
    landH = landH * (1.0 - st.terraceStrength) + stepped * st.terraceStrength;
  }

  const double dischBoost = std::clamp(std::log10(std::max(10.0, bestRiverQ)) / 4.5, 0.35, 1.25);
  const double channelDepth = (hydroT.channelBaseDepthM + hydroT.channelDischargeDepthM * dischBoost) * vNorm;
  const double smoothWaterY = std::max(0.0, macroLandY - hydroT.waterSurfaceBelowLandM * vNorm);
  out.riverWaterY = smoothWaterY;

  if (bestValleyMask > 0.05)
  {
    const double valleyT = std::clamp((bestValleyMask - 0.05) / 0.67, 0.0, 1.0);
    const double smoothValley = valleyT * valleyT * (3.0 - 2.0 * valleyT);
    const double orderDepthBoost = 0.72 + 0.16 * static_cast<double>(std::clamp(bestRiverOrder, 1, 6));
    const double channelFloor = (macroElevM < 180.0) ? std::max(0.2, smoothWaterY - channelDepth * orderDepthBoost) : std::max(0.8, smoothWaterY - channelDepth * orderDepthBoost);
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
  if (out.wonderBlend < 0.25f && landMask > 0.30 && bestRiverMask > 0.25)
    out.riverMask = static_cast<float>(std::clamp((bestRiverMask - 0.22) / 0.50, 0.0, 1.0));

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
    if (ctx.grid && ctx.surface)
    {
      constexpr double kMacroGradStepM = 96.0;
      const double ePx = Geo::SampleSeamlessSurfaceElevation(*ctx.grid, *ctx.surface, LocalToSphereDir(frame, wx + kMacroGradStepM, wz), ctx.radiusMeters, 18.0, regionSeed);
      const double eMx = Geo::SampleSeamlessSurfaceElevation(*ctx.grid, *ctx.surface, LocalToSphereDir(frame, wx - kMacroGradStepM, wz), ctx.radiusMeters, 18.0, regionSeed);
      const double ePz = Geo::SampleSeamlessSurfaceElevation(*ctx.grid, *ctx.surface, LocalToSphereDir(frame, wx, wz + kMacroGradStepM), ctx.radiusMeters, 18.0, regionSeed);
      const double eMz = Geo::SampleSeamlessSurfaceElevation(*ctx.grid, *ctx.surface, LocalToSphereDir(frame, wx, wz - kMacroGradStepM), ctx.radiusMeters, 18.0, regionSeed);
      const double downX = eMx - ePx;
      const double downZ = eMz - ePz;
      const double dLen = std::hypot(downX, downZ);
      if (dLen > 1e-4)
      {
        ms.slopeDirX = downX / dLen;
        ms.slopeDirZ = downZ / dLen;
        ms.strikeX = -ms.slopeDirZ;
        ms.strikeZ = ms.slopeDirX;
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

  for (int iz = 0; iz <= res; ++iz)
  {
    const double wz = z0 + iz * step;
    for (int ix = 0; ix <= res; ++ix)
    {
      const double wx = x0 + ix * step;
      const SampleDetail det = SampleWorldSurface(ctx, frame, wx, wz, reliefScale, regionSeed);
      const int idx = iz * stride + ix;
      cd.heights[idx] = det.height;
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
      cd.riverMasks[idx] = det.riverMask;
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
    }
  }

  // Optional landform-bound pure terrain DAG override (cached, 3-cell halo for seamless borders & normals).
  const int centerIdx = (res / 2) * stride + (res / 2);
  const std::string& centerLfId = cd.lfIds[centerIdx];
  const LandformDef* boundLf = (ctx.worldgen && !centerLfId.empty()) ? FindLandformById(*ctx.worldgen, centerLfId) : nullptr;
  std::vector<double> graphGradXZ;
  std::vector<double> graphBlendW(nVerts, 0.0);
  bool hasGraphGrad = false;
  if (boundLf && !boundLf->terrainGraphJson.empty())
  {
    const bool isCoastalGraph = (boundLf->terrainGraphJson.find("signed_elev") != std::string::npos || boundLf->terrainGraphJson.find("CoastalProfile2D") != std::string::npos
                                 || HasTag(boundLf->tags, "coastal") || HasTag(boundLf->tags, "fjord"));
    auto macroFn = [&](double wx, double wz) -> MacroCellSample
    {
      MacroCellSample ms{};
      const int ix = std::clamp(static_cast<int>(std::round((wx - x0) / step)), 0, res);
      const int iz = std::clamp(static_cast<int>(std::round((wz - z0) / step)), 0, res);
      const int k = iz * stride + ix;
      const Math::Vec dirU = LocalToSphereDir(frame, wx, wz);
      const double mElev = Geo::SampleSeamlessSurfaceElevation(grid, surface, dirU, ctx.radiusMeters, 18.0, regionSeed);
      ms.macroElevM = mElev;
      ms.signedPlayableY = mElev / vScale;
      ms.playableY = std::max(2.5, ms.signedPlayableY);
      ms.riverMask = cd.riverMasks[k];
      ms.riverWaterY = cd.riverWaterYs[k];
      ms.snowlineM = cd.snowlineYs[k] * vScale;
      ms.weathering01 = cd.weatherVals[k];
      ms.coastalDistNorm =
        (drv && cd.cellIds[k] >= 0 && cd.cellIds[k] < static_cast<int>(drv->topology.coastalDistNorm.size())) ? drv->topology.coastalDistNorm[cd.cellIds[k]] : 0.50;
      ms.tectonicStrain = std::clamp((mElev / 3200.0) * 0.55 + 0.30, 0.15, 1.0);
      ms.riverFlowX = cd.riverFlowXs[k];
      ms.riverFlowZ = cd.riverFlowZs[k];
      ms.riverDischargeM3S = cd.riverDischarges[k];
      ms.windX = cd.windXs[k];
      ms.windZ = cd.windZs[k];
      ms.windSpeedMS = cd.windSpeeds[k];
      constexpr double kMacroGradStepM = 96.0;
      const double ePx = Geo::SampleSeamlessSurfaceElevation(grid, surface, LocalToSphereDir(frame, wx + kMacroGradStepM, wz), ctx.radiusMeters, 18.0, regionSeed);
      const double eMx = Geo::SampleSeamlessSurfaceElevation(grid, surface, LocalToSphereDir(frame, wx - kMacroGradStepM, wz), ctx.radiusMeters, 18.0, regionSeed);
      const double ePz = Geo::SampleSeamlessSurfaceElevation(grid, surface, LocalToSphereDir(frame, wx, wz + kMacroGradStepM), ctx.radiusMeters, 18.0, regionSeed);
      const double eMz = Geo::SampleSeamlessSurfaceElevation(grid, surface, LocalToSphereDir(frame, wx, wz - kMacroGradStepM), ctx.radiusMeters, 18.0, regionSeed);
      const double downX = eMx - ePx;
      const double downZ = eMz - ePz;
      const double dLen = std::hypot(downX, downZ);
      if (dLen > 1e-4)
      {
        ms.slopeDirX = downX / dLen;
        ms.slopeDirZ = downZ / dLen;
        ms.strikeX = -ms.slopeDirZ;
        ms.strikeZ = ms.slopeDirX;
      }
      if (std::abs(cd.riverSignedDists[k]) < 5.0e4f)
      {
        const double clampedWx = x0 + ix * step;
        const double clampedWz = z0 + iz * step;
        ms.riverSignedDistM = static_cast<double>(cd.riverSignedDists[k]) + (wx - clampedWx) * (-ms.riverFlowZ) + (wz - clampedWz) * ms.riverFlowX;
      }
      if (cd.cellIds[k] >= 0 && cd.cellIds[k] < static_cast<int>(surface.cells.size()))
      {
        const auto& cCell = surface.cells[cd.cellIds[k]];
        ms.crustAgeNorm = std::clamp(cCell.crustalAgeMyr / 1200.0, 0.0, 1.0);
        ms.tempC = cCell.temperatureC;
        ms.precipM = cCell.precipitationMetersYr;
        const double drainSupply = std::clamp(std::log10(1.0 + std::max(0.0, cCell.drainageAreaM2) / 1.0e8) / 4.0, 0.0, 1.0);
        ms.sedimentIndex = std::clamp(0.55 * drainSupply + 0.45 * ms.weathering01, 0.0, 1.0);
      }
      return ms;
    };
    std::vector<double> graphHeights;
    std::vector<double> graphWater;
    if (RuleGraphEngine::EvaluateHeightGrid(boundLf->terrainGraphJson, x0, z0, chunkSize, res, regionSeed, macroFn, vScale, graphHeights, 3, &graphWater, &graphGradXZ))
    {
      const bool hasGraphWater = (static_cast<int>(graphWater.size()) == nVerts);
      hasGraphGrad = (static_cast<int>(graphGradXZ.size()) == nVerts * 2);
      for (int i = 0; i < nVerts; ++i)
      {
        if (cd.lfIds[i] != centerLfId)
          continue;
        const double seaBlend = isCoastalGraph ? std::clamp((cd.macroElevs[i] + 540.0) / 320.0, 0.0, 1.0) : std::clamp((cd.macroElevs[i] + 160.0) / 320.0, 0.0, 1.0);
        const double landMask = seaBlend * seaBlend * (3.0 - 2.0 * seaBlend);
        const double wonderKeep = 1.0 - std::clamp(static_cast<double>(cd.wonderBlends[i]), 0.0, 1.0);
        const double w = landMask * (1.0 - static_cast<double>(cd.settlePadBlends[i])) * wonderKeep * cd.lfPrimaryWeights[i];
        graphBlendW[i] = w;
        cd.heights[i] = cd.heights[i] * (1.0 - w) + graphHeights[i] * w;
        if (hasGraphWater && cd.wonderBlends[i] < 0.65f)
        {
          const float wf = static_cast<float>(std::clamp(w, 0.0, 1.0));
          cd.riverMasks[i] = cd.riverMasks[i] * (1.0f - wf) + static_cast<float>(std::clamp(graphWater[i], 0.0, 1.0)) * wf;
        }
      }
    }
  }

  // Seamless vertex normals: reuse interior heights, use halo graph gradients (when active) or neighbor heights at chunk borders.
  for (int iz = 0; iz <= res; ++iz)
  {
    const double wz = z0 + iz * step;
    for (int ix = 0; ix <= res; ++ix)
    {
      const double wx = x0 + ix * step;
      const int idx = iz * stride + ix;
      double dhX = 0.0;
      double dhZ = 0.0;
      if (ix > 0 && ix < res && iz > 0 && iz < res)
      {
        dhX = cd.heights[idx - 1] - cd.heights[idx + 1];
        dhZ = cd.heights[idx - stride] - cd.heights[idx + stride];
      }
      else if (hasGraphGrad && graphBlendW[idx] > 1e-4)
      {
        const double gw = std::clamp(graphBlendW[idx], 0.0, 1.0);
        if (gw > 0.999)
        {
          dhX = graphGradXZ[static_cast<size_t>(idx * 2)];
          dhZ = graphGradXZ[static_cast<size_t>(idx * 2 + 1)];
        }
        else
        {
          const double baseDhX = SampleWorldHeight(ctx, frame, wx - step, wz, reliefScale, regionSeed) - SampleWorldHeight(ctx, frame, wx + step, wz, reliefScale, regionSeed);
          const double baseDhZ = SampleWorldHeight(ctx, frame, wx, wz - step, reliefScale, regionSeed) - SampleWorldHeight(ctx, frame, wx, wz + step, reliefScale, regionSeed);
          dhX = baseDhX * (1.0 - gw) + graphGradXZ[static_cast<size_t>(idx * 2)] * gw;
          dhZ = baseDhZ * (1.0 - gw) + graphGradXZ[static_cast<size_t>(idx * 2 + 1)] * gw;
        }
      }
      else
      {
        const double hxL = (ix > 0) ? cd.heights[idx - 1] : SampleWorldHeight(ctx, frame, wx - step, wz, reliefScale, regionSeed);
        const double hxR = (ix < res) ? cd.heights[idx + 1] : SampleWorldHeight(ctx, frame, wx + step, wz, reliefScale, regionSeed);
        const double hzU = (iz > 0) ? cd.heights[idx - stride] : SampleWorldHeight(ctx, frame, wx, wz - step, reliefScale, regionSeed);
        const double hzD = (iz < res) ? cd.heights[idx + stride] : SampleWorldHeight(ctx, frame, wx, wz + step, reliefScale, regionSeed);
        dhX = hxL - hxR;
        dhZ = hzU - hzD;
      }
      Eigen::Vector3f n(static_cast<float>(dhX), static_cast<float>(2.0 * step), static_cast<float>(dhZ));
      const float len = n.norm();
      cd.smoothNormals[idx] = (len > 1e-6f) ? (n / len) : Eigen::Vector3f(0.0f, 1.0f, 0.0f);
    }
  }

  cd.midCell = cd.cellIds[centerIdx];
  if (includeSpawns && ctx.enableFloraProps)
    PopulateChunkSpawns(ctx, frame, cd, reliefScale, regionSeed);

  cd.midDetail = SampleWorldSurface(ctx, frame, x0 + chunkSize * 0.5, z0 + chunkSize * 0.5, reliefScale, regionSeed);

  if (includeImpostors && ctx.enableFloraProps && ctx.worldgen)
  {
    const auto& wg = *ctx.worldgen;
    const auto& midCsI = surface.cells[cd.midCell];
    const bool viableClimate = (midCsI.precipitationMetersYr > 0.25 && midCsI.temperatureC > -8.0 && midCsI.elevationMeters > -50.0);
    if (viableClimate)
    {
      auto isWoodyCanopy = [](const FloraDef& fl) -> bool
      {
        if (fl.heightM < 2.8)
          return false;
        static constexpr const char* kRejectTags[] = { "deadwood", "grass", "herb", "moss", "mushroom", "aquatic", "kelp", "coral" };
        for (const char* rt : kRejectTags)
          if (HasTag(fl.tags, rt))
            return false;
        return true;
      };

      const auto* midBiome = MatchWorldgenBiome(wg, midCsI);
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

      std::vector<const FloraDef*> candidates;
      for (const auto& rule : wg.floraRules)
      {
        if (rule.pred.hasMinPrecip && midCsI.precipitationMetersYr < rule.pred.minPrecipM)
          continue;
        if (rule.pred.hasMaxPrecip && midCsI.precipitationMetersYr > rule.pred.maxPrecipM)
          continue;
        if (rule.pred.hasMinTemp && midCsI.temperatureC + 14.0 < rule.pred.minTempC)
          continue;
        if (rule.pred.hasMaxTemp && midCsI.temperatureC - 18.0 > rule.pred.maxTempC)
          continue;
        for (const auto& fl : wg.flora)
        {
          if (!isWoodyCanopy(fl))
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
          if (ok && std::find(candidates.begin(), candidates.end(), &fl) == candidates.end())
            candidates.push_back(&fl);
        }
      }

      if (candidates.empty() && midCsI.precipitationMetersYr > 0.35 && midCsI.temperatureC > -4.0 && midCsI.elevationMeters > 2.0)
      {
        for (const auto& fl : wg.flora)
        {
          if (!isWoodyCanopy(fl) || fl.heightM < 3.0)
            continue;
          bool sup = false;
          for (const auto& t : suppressed)
            if (HasTag(fl.tags, t))
            {
              sup = true;
              break;
            }
          if (!sup)
            candidates.push_back(&fl);
        }
      }

      if (!candidates.empty())
      {
        const int gridN = (chunkSize <= 140.0) ? 11 : ((chunkSize <= 280.0) ? 17 : 21);
        const double cellSz = chunkSize / static_cast<double>(gridN);
        const double precipCover = std::clamp((midCsI.precipitationMetersYr - 0.18) / 1.15, 0.18, 0.96);
        const double tempCover = std::clamp((midCsI.temperatureC + 8.0) / 18.0, 0.25, 1.0);
        const double biomeCover = precipCover * tempCover;
        const bool isMacroLod = (chunkSize > 140.0);
        const float sizeBoost = isMacroLod ? 1.12f : 1.0f;
        const std::uint64_t impSeed = HashU64(regionSeed ^ 0x494D504F53544F52ULL ^ (static_cast<std::uint64_t>(cx) * 73856093ULL) ^ (static_cast<std::uint64_t>(cz) * 19349663ULL)
                                              ^ static_cast<std::uint64_t>(gridN * 83492791ULL));

        Math::FractalParameters standFbm{};
        standFbm.octaves = 2;
        standFbm.lacunarity = 2.0;
        standFbm.gain = 0.5;

        cd.impostors.reserve(std::min<size_t>(360, static_cast<size_t>(gridN * gridN)));
        for (int gz = 0; gz < gridN && cd.impostors.size() < 360; ++gz)
        {
          for (int gx = 0; gx < gridN && cd.impostors.size() < 360; ++gx)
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
            const double snowY = (cd.snowlineYs[i00] * (1.0 - tx) + cd.snowlineYs[i10] * tx) * (1.0 - tz) + (cd.snowlineYs[i01] * (1.0 - tx) + cd.snowlineYs[i11] * tx) * tz;

            if (py <= kGlobalWaterY + 1.2 || rivM > 0.22f || roadM > 0.25f || padM > 0.15f || py > snowY + 2.5)
              continue;

            const double dhdx = (cd.heights[i10] - cd.heights[i00]) / std::max(0.5, step);
            const double dhdz = (cd.heights[i01] - cd.heights[i00]) / std::max(0.5, step);
            const double tanSlope = std::hypot(dhdx, dhdz);
            const double slopeDeg = std::atan(tanSlope) * kRadToDeg;
            if (slopeDeg > 37.0)
              continue;

            const double wx = x0 + lx;
            const double wz = z0 + lz;
            const double standN = 0.5 + 0.5 * Math::Fbm2D(wx * 0.007, wz * 0.007, regionSeed ^ 0x51A9DULL, standFbm);
            const double prob = std::clamp(biomeCover * (0.35 + 1.05 * standN), 0.0, 0.96);
            if (Hash01(cellSeed, gx + 31, gz + 7) > prob)
              continue;

            // Use a coarse stand noise to pick coherent groves of the same species across ridges.
            const double spNoise = std::clamp(0.5 + 0.5 * Math::Fbm2D(wx * 0.0045 + 19.3, wz * 0.0045 - 7.1, regionSeed ^ 0x77EEULL, standFbm), 0.0, 0.9999);
            const size_t spIdx = std::min(candidates.size() - 1, static_cast<size_t>(spNoise * candidates.size()));
            const FloraDef& fl = *candidates[spIdx];

            const double matSpan = std::max(0.05, fl.maxMaturity - fl.minMaturity);
            const double maturity = fl.minMaturity + Hash01(cellSeed, gx + 5, gz + 23) * matSpan;
            const float hM = static_cast<float>(std::clamp(fl.heightM * maturity * sizeBoost, 2.6, 36.0));
            const bool isConifer = HasTag(fl.tags, "conifer") || HasTag(fl.tags, "pine") || HasTag(fl.tags, "spruce") || HasTag(fl.tags, "fir");
            const float rM = hM * (isConifer ? 0.34f : 0.44f);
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
    pushLocalProp("expedition_beacon", chunkSize * 0.48, chunkSize * 0.42, 1.35, 0.35, 0.55);

  if (ctx.worldgen)
  {
    const auto& wg = *ctx.worldgen;
    const auto& spT = wg.tuning.chunkSpawns;
    const auto& tsT = wg.tuning.terrainSynthesis;
    const auto& midCsW = surface.cells[cd.midCell];
    const std::string midSrcLith =
      (drv && cd.midCell < static_cast<int>(drv->cellSourceLith.size())) ? drv->cellSourceLith[cd.midCell] : CellLithologyGuess(midCsW, &wg.tuning.geochemistry);
    const auto* midBiome = MatchWorldgenBiome(wg, midCsW);
    const std::string midBiomeId = midBiome ? midBiome->id : "";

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

    // 1. Ecological 6-mode flora scattering engine.
    const double soilBase = midBiome ? midBiome->soilDepthM : 0.8;
    int totalFloraInChunk = 0;
    const int maxFloraPerChunk = spT.maxFloraPerChunk;

    for (const auto& rule : wg.floraRules)
    {
      if (totalFloraInChunk >= maxFloraPerChunk)
        break;
      const double coarseT = midCsW.temperatureC + wMicroTemp;
      const double coarseP = midCsW.precipitationMetersYr * wMicroPrecip;
      if (rule.pred.hasMinPrecip && coarseP < rule.pred.minPrecipM)
        continue;
      if (rule.pred.hasMaxPrecip && coarseP > rule.pred.maxPrecipM)
        continue;
      if (rule.pred.hasMinTemp && coarseT + 14.0 < rule.pred.minTempC)
        continue;
      if (rule.pred.hasMaxTemp && coarseT - 18.0 > rule.pred.maxTempC)
        continue;

      std::vector<const FloraDef*> candidates;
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
      for (const auto& fl : wg.flora)
      {
        if (HasTag(fl.tags, "deadwood"))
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

      const bool isMono = (rule.distributionMode == "monoculture_grove");
      const bool isUnder = (rule.distributionMode == "canopy_understory");
      const bool isRiparian = (rule.distributionMode == "riparian_ribbon");
      const bool isSparse = (rule.distributionMode == "sparse_pioneer");
      const double patchFreq = 1.0 / std::max(24.0, rule.patchScaleM);
      const std::uint64_t ruleHash = HashString64(rule.id);
      const double ruleHashOff = static_cast<double>(HashU64(ruleHash) & 4095ULL) * 0.13;
      const int attempts = std::clamp(static_cast<int>(std::round(rule.densityPerChunk * wFloraMult * (isUnder ? 1.25 : 1.35))), 4, 160);
      const int capForRule = std::clamp(static_cast<int>(std::round(rule.densityPerChunk * wFloraMult)), 2, 95);
      int placedForRule = 0;

      for (int i = 0; i < attempts && placedForRule < capForRule && totalFloraInChunk < maxFloraPerChunk; ++i)
      {
        const std::uint64_t rSeed = HashU64(cSeed ^ ruleHash ^ static_cast<std::uint64_t>(i * 97 + 13));
        const double lx = 3.0 + Hash01(rSeed, i, 11) * (chunkSize - 6.0);
        const double lz = 3.0 + Hash01(rSeed, i, 12) * (chunkSize - 6.0);
        const double wx = x0 + lx;
        const double wz = z0 + lz;

        double py = 0.0, slopeDeg = 0.0, snowY = 640.0;
        float rivM = 0.0f, roadM = 0.0f;
        sampleGrid(lx, lz, py, slopeDeg, rivM, roadM, snowY);

        if (py < kGlobalWaterY + spT.floraMinAboveWaterM || py > snowY - spT.floraSnowlineBufferM || roadM > 0.14f || rivM > 0.32f || sampleSettlePad(lx, lz) > 0.15f)
          continue;
        if (slopeDeg > rule.pred.maxSlopeDeg)
          continue;

        if (activeWonder)
        {
          const double wrn = std::hypot(wx - activeWonderWx, wz - activeWonderWz) / std::max(1.0, activeWonder->radiusM);
          if (wrn < activeWonder->innerClearRadiusNorm)
            continue;
        }

        const double pointElevM = py * vScale;
        const double pointTempC = coarseT - (pointElevM - midCsW.elevationMeters) * tsT.troposphericLapseRateCPerM;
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
          const bool nearWater = (rivM > 0.04f || py < kGlobalWaterY + 16.0);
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
        else
        {
          if (standN < spT.floraStandNoiseDefault)
            continue;
        }

        const FloraDef* pick = nullptr;
        if (isMono)
        {
          const int gx = static_cast<int>(std::floor(wx / std::max(32.0, rule.patchScaleM)));
          const int gz = static_cast<int>(std::floor(wz / std::max(32.0, rule.patchScaleM)));
          const std::uint64_t patchHash = HashU64(regionSeed ^ static_cast<std::uint64_t>(gx * Math::Spatial::kSpatialHashPrimeX)
                                                  ^ static_cast<std::uint64_t>(gz * Math::Spatial::kSpatialHashPrimeY) ^ ruleHash);
          pick = candidates[patchHash % candidates.size()];
        }
        else
        {
          const int sx = static_cast<int>(std::floor(wx / std::max(24.0, rule.patchScaleM * 0.55)));
          const int sz = static_cast<int>(std::floor(wz / std::max(24.0, rule.patchScaleM * 0.55)));
          const std::uint64_t clusterHash =
            HashU64(regionSeed ^ (static_cast<std::uint64_t>(sx) * kSaltClusterHashX) ^ (static_cast<std::uint64_t>(sz) * kSaltClusterHashZ) ^ ruleHash);
          pick = (Hash01(rSeed, i, 19) < 0.75) ? candidates[clusterHash % candidates.size()] : candidates[HashU64(rSeed) % candidates.size()];
        }

        const double uMat = Hash01(rSeed, i, 13);
        const double skewedMat = std::pow(uMat, 1.35);
        double maturity = pick->minMaturity + skewedMat * (pick->maxMaturity - pick->minMaturity);
        const double treelinePenalty = std::clamp((snowY - py) / 48.0, 0.55, 1.0);
        const double soilVigor = std::clamp(0.75 + soilBase * 0.25, 0.70, 1.18);
        maturity = std::clamp(maturity * treelinePenalty * soilVigor, 0.35, 1.68);
        if (mults.count(pick->id))
          maturity *= std::clamp(0.85 + mults[pick->id] * 0.12, 0.80, 1.30);

        const double spacing = std::max(1.4, rule.minSpacingM * (0.65 + 0.45 * maturity));
        if (!isUnder && !canPlace(lx, lz, spacing))
          continue;
        if (!isUnder)
          recordPlace(lx, lz, spacing);

        const double widthAspect = 0.82 + Hash01(rSeed, i, 16) * 0.36;
        const double hScale = maturity;
        const double wScale = maturity * widthAspect;
        const double tiltAmp = (slopeDeg > 18.0 ? 0.08 : 0.035) * (1.0 - 0.35 * std::min(1.0, maturity));
        const double tiltX = (Hash01(rSeed, i, 17) - 0.5) * 2.0 * tiltAmp;
        const double tiltZ = (Hash01(rSeed, i, 18) - 0.5) * 2.0 * tiltAmp;

        ChunkSpawnInstance sp{};
        sp.kind = pick->id;
        sp.lx = lx;
        sp.y = py - 0.18;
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
        sp.category = "flora";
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
          if (py < kGlobalWaterY + 1.0 || py > snowY - 4.0 || rivM > 0.22f || roadM > 0.14f || sampleSettlePad(lx, lz) > 0.15f || inWonderInnerCore(lx, lz))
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
          if (cy < kGlobalWaterY + 1.0 || cy > cSnow - 4.0 || cRiv > 0.22f || cRoad > 0.14f || sampleSettlePad(cxp, czp) > 0.15f || inWonderInnerCore(cxp, czp))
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
        if (py < kGlobalWaterY + 1.5 || slopeDeg >= spT.vibeMaxSlopeDeg || rivM > 0.28f || roadM > 0.14f || sampleSettlePad(lx, lz) > 0.15f || inWonderInnerCore(lx, lz))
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
        if (py > kGlobalWaterY + 2.0 && slopeDeg < 26.0 && rivM < 0.15f)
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
          if (py < kGlobalWaterY + 1.0 || rivM > 0.20f)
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
        if (py >= kGlobalWaterY + 1.2 && slopeDeg < 16.0 && rivM <= 0.20f)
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
    const int nCrys = static_cast<int>(std::round(midSt.crystalDensity * 7.0));
    for (int i = 0; i < nCrys; ++i)
    {
      const double lx = 8.0 + Hash01(cSeed, i, 101) * (chunkSize - 16.0);
      const double lz = 8.0 + Hash01(cSeed, i, 102) * (chunkSize - 16.0);
      const SampleDetail sd = SampleWorldSurface(ctx, frame, x0 + lx, z0 + lz, reliefScale, regionSeed);
      if (sd.height < kGlobalWaterY + 2.0 || sd.riverMask > 0.25f || sd.height > sd.snowlinePlayableY + 45.0)
        continue;
      pushLocalProp(midSt.crystalKind, lx, lz, 1.15 + Hash01(cSeed, i, 103) * 1.45, Hash01(cSeed, i, 104) * 6.28, 0.90);
    }
    const int nBld = static_cast<int>(std::round(midSt.boulderDensity * 8.0));
    for (int i = 0; i < nBld; ++i)
    {
      const double lx = 8.0 + Hash01(cSeed, i, 201) * (chunkSize - 16.0);
      const double lz = 8.0 + Hash01(cSeed, i, 202) * (chunkSize - 16.0);
      const SampleDetail sd = SampleWorldSurface(ctx, frame, x0 + lx, z0 + lz, reliefScale, regionSeed);
      if (sd.height < kGlobalWaterY - 0.5 || sd.height > sd.snowlinePlayableY + 60.0)
        continue;
      pushLocalProp((i % 2 == 0) ? "stylized_boulder_01" : "stylized_boulder_02", lx, lz, 1.3 + Hash01(cSeed, i, 203) * 2.2, Hash01(cSeed, i, 204) * 6.28, 1.05);
    }
    const int nPine = static_cast<int>(std::round(midSt.pineDensity * 14.0));
    for (int i = 0; i < nPine; ++i)
    {
      const double lx = 6.0 + Hash01(cSeed, i, 301) * (chunkSize - 12.0);
      const double lz = 6.0 + Hash01(cSeed, i, 302) * (chunkSize - 12.0);
      const SampleDetail sd = SampleWorldSurface(ctx, frame, x0 + lx, z0 + lz, reliefScale, regionSeed);
      if (sd.height < kGlobalWaterY + 2.2 || sd.height > sd.snowlinePlayableY - 12.0 || sd.roadMask > 0.15f || sd.riverMask > 0.25f)
        continue;
      pushLocalProp("stylized_pine_01", lx, lz, 1.1 + Hash01(cSeed, i, 303) * 1.15, Hash01(cSeed, i, 304) * 6.28, 1.10);
    }
    const int nBroad = static_cast<int>(std::round(midSt.broadleafDensity * 18.0));
    for (int i = 0; i < nBroad; ++i)
    {
      const double lx = 6.0 + Hash01(cSeed, i, 401) * (chunkSize - 12.0);
      const double lz = 6.0 + Hash01(cSeed, i, 402) * (chunkSize - 12.0);
      const SampleDetail sd = SampleWorldSurface(ctx, frame, x0 + lx, z0 + lz, reliefScale, regionSeed);
      if (sd.height < kGlobalWaterY + 2.0 || sd.height > sd.snowlinePlayableY - 22.0 || sd.roadMask > 0.15f || sd.riverMask > 0.25f)
        continue;
      pushLocalProp("stylized_broadleaf_01", lx, lz, 1.05 + Hash01(cSeed, i, 403) * 1.1, Hash01(cSeed, i, 404) * 6.28, 0.95);
    }
  }
}
} // namespace Derivia::WorldGen
