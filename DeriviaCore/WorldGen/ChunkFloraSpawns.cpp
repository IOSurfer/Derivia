#include "DeriviaCore/WorldGen/ChunkSampler.hpp"
#include "DeriviaCore/Math/Noise.hpp"
#include "DeriviaCore/Math/Spatial/SpatialHashGrid.hpp"
#include "DeriviaCore/WorldGen/FloraDistribution.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numbers>
#include <unordered_map>
#include <utility>

namespace Derivia::WorldGen
{
namespace
{
constexpr double kGlobalWaterY = 0.0;
constexpr double kTwoPi = 2.0 * std::numbers::pi;
constexpr double kRadToDeg = 180.0 / std::numbers::pi;
constexpr std::uint64_t kSaltStandNoise = 503ULL;
constexpr std::uint64_t kSaltOutcropPick = 0x51A7ULL;
constexpr std::uint64_t kSaltOutcropAlt = 0x9E37ULL;
constexpr std::uint64_t kSaltOutcropCluster = 0xB7E15162ULL;
constexpr std::uint64_t kSaltWonderStruct = 0xA5A51234ULL;
constexpr std::uint64_t kSaltWonderOre = 0xB7B75678ULL;
constexpr std::uint64_t kSaltWonderProp = 0xC9C99012ULL;
constexpr std::uint64_t kSaltClusterHashX = 83492791ULL;
constexpr std::uint64_t kSaltClusterHashZ = 2971215073ULL;

bool IsClutteredRandomProp(const std::string& pid, const ChunkSpawnTuning& cs)
{
  for (const auto& sub : cs.clutteredPropSubstrings)
  {
    if (pid.find(sub) != std::string::npos)
      return true;
  }
  return false;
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
} // namespace

void PopulateChunkImpostors(const WorldTerrainContext& ctx, const TangentFrame& /*frame*/, ChunkData& cd, std::uint64_t regionSeed, bool includeSpawns)
{
  cd.impostors.clear();
  if (!ctx.surface || !ctx.worldgen || !ctx.enableFloraProps || cd.heights.empty())
    return;
  const auto& surface = *ctx.surface;
  const auto* drv = ctx.derived;
  const int cx = cd.cx;
  const int cz = cd.cz;
  const int res = cd.resolution;
  const int stride = cd.stride;
  const double step = cd.stepM;
  const double chunkSize = cd.chunkSizeM;
  const double x0 = cd.x0;
  const double z0 = cd.z0;
  const bool includeImpostors = true;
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
}

void PopulateChunkGroundcover(const WorldTerrainContext& ctx, ChunkData& cd, std::uint64_t regionSeed)
{
  cd.groundcover.clear();
  if (!ctx.surface || !ctx.enableFloraProps || cd.heights.empty() || cd.chunkSizeM > 140.0)
    return;
  const int res = cd.resolution;
  const int stride = cd.stride;
  const double chunkSize = cd.chunkSizeM;
  const double step = cd.stepM;
  const auto& surface = *ctx.surface;
  const auto& midCs = surface.cells[std::clamp(cd.midCell, 0, static_cast<int>(surface.cells.size()) - 1)];
  if (midCs.elevationMeters < -20.0 || midCs.temperatureC < -8.0 || midCs.precipitationMetersYr < 0.14)
    return;

  // Determine biome groundcover richness & style from groundFabricId + precipitation
  const int centerIdx = (res / 2) * stride + (res / 2);
  const int midFab = (!cd.groundFabricIds.empty() && centerIdx < static_cast<int>(cd.groundFabricIds.size())) ? cd.groundFabricIds[centerIdx] : 0;
  // Skip bare desert sand (4), salt crust (5), and polar scree (7) except along damp oases
  const double baseDensity = (midFab == 4 || midFab == 5) ? 0.12 : ((midFab == 7) ? 0.25 : std::clamp(0.45 + midCs.precipitationMetersYr * 0.42, 0.30, 1.0));
  const int gridN = 22; // Up to 484 candidates, capped at 420 crisp GPU groundcover tufts per LOD0 chunk
  const double cellSz = chunkSize / static_cast<double>(gridN);
  const std::uint64_t gcSeed = HashU64(regionSeed ^ 0x67726F756E646376ULL ^ (static_cast<std::uint64_t>(cd.cx) * 73856093ULL) ^ (static_cast<std::uint64_t>(cd.cz) * 19349663ULL));

  cd.groundcover.reserve(380);
  for (int gz = 0; gz < gridN && cd.groundcover.size() < 420; ++gz)
  {
    for (int gx = 0; gx < gridN && cd.groundcover.size() < 420; ++gx)
    {
      const std::uint64_t s = HashU64(gcSeed ^ static_cast<std::uint64_t>(gz * 211 + gx * 997));
      const double lx = (gx + 0.12 + 0.76 * Hash01(s, gx, gz + 3)) * cellSz;
      const double lz = (gz + 0.12 + 0.76 * Hash01(s, gx + 7, gz)) * cellSz;
      if (lx < 1.5 || lz < 1.5 || lx > chunkSize - 1.5 || lz > chunkSize - 1.5)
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

      const float maxW = (!cd.waterDepthsM.empty()) ? std::max(std::max(cd.waterDepthsM[i00], cd.waterDepthsM[i10]), std::max(cd.waterDepthsM[i01], cd.waterDepthsM[i11])) : 0.0f;
      const float maxR = std::max(std::max(cd.riverMasks[i00], cd.riverMasks[i10]), std::max(cd.riverMasks[i01], cd.riverMasks[i11]));
      if (maxW > 0.01f || maxR > 0.02f)
        continue;
      if (cd.roadMasks[i00] > 0.10f || cd.settlePadBlends[i00] > 0.12f)
        continue;
      if (!cd.iceMasks.empty() && cd.iceMasks[i00] > 0.22f)
        continue;

      const double py = (cd.heights[i00] * (1.0 - tx) + cd.heights[i10] * tx) * (1.0 - tz) + (cd.heights[i01] * (1.0 - tx) + cd.heights[i11] * tx) * tz;
      const double snowY = cd.snowlineYs[i00];
      if (py < kGlobalWaterY + 0.65 || py > snowY - 3.5)
        continue;

      const double dx = (cd.heights[i10] - cd.heights[i00]) / std::max(0.5, step);
      const double dz = (cd.heights[i01] - cd.heights[i00]) / std::max(0.5, step);
      const double slopeDeg = std::atan(std::hypot(dx, dz)) * kRadToDeg;
      if (slopeDeg > 34.0)
        continue;

      const float soil = (!cd.soilDepthsM.empty()) ? cd.soilDepthsM[i00] : 0.6f;
      const float rock = (!cd.rockExposureBiases.empty()) ? cd.rockExposureBiases[i00] : 0.0f;
      const float wet = (!cd.groundWetnesses.empty()) ? cd.groundWetnesses[i00] : 0.25f;
      if (soil < 0.08f || rock > 0.52f)
        continue;

      const int fab = (!cd.groundFabricIds.empty()) ? cd.groundFabricIds[i00] : midFab;
      double localProb = baseDensity * std::clamp(0.60 + static_cast<double>(soil) * 0.40 - static_cast<double>(rock) * 0.85, 0.0, 1.0);
      if ((fab == 4 || fab == 5) && wet < 0.35f)
        localProb *= 0.08;
      if (Hash01(s, gx + 19, gz + 29) > localProb)
        continue;

      std::uint8_t style = 0; // meadow grass
      if (fab == 1 || fab == 4)
        style = 1; // steppe / dry bunchgrass
      else if (fab == 2)
        style = 2; // forest floor fern / bamboo groundcover
      else if (fab == 3 || fab == 6)
        style = 3; // moss / wetland sedge

      const auto& st = cd.strats[i00];
      const float vShift = static_cast<float>((Hash01(s, gx + 41, gz + 13) - 0.5) * 0.14);
      ChunkGroundcoverInstance gc{};
      gc.lx = static_cast<float>(lx);
      gc.y = static_cast<float>(py - 0.04);
      gc.lz = static_cast<float>(lz);
      gc.scale = static_cast<float>(0.68 + Hash01(s, gx + 53, gz + 17) * 0.85) * (style == 2 ? 1.25f : 1.0f);
      gc.yaw = static_cast<float>(Hash01(s, gx + 67, gz + 23) * kTwoPi);
      gc.r = std::clamp(st.surfaceR * (0.92f + vShift), 0.05f, 0.95f);
      gc.g = std::clamp(st.surfaceG * (1.06f + vShift), 0.08f, 0.96f);
      gc.b = std::clamp(st.surfaceB * (0.88f + vShift * 0.5f), 0.04f, 0.92f);
      gc.style = style;
      cd.groundcover.push_back(gc);
    }
  }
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

    // Precompute a 9x9 exclusive-group winner table across the chunk (81 probes instead of 5,600+ Fbm2D calls!).
    constexpr int kExclGridN = 9;
    std::unordered_map<std::string, std::array<int, kExclGridN * kExclGridN>> exclWinnerGrid;
    for (size_t ai = 0; ai < activeRules.size(); ++ai)
    {
      const auto& grp = activeRules[ai].effectiveExclusiveGroup;
      if (grp.empty() || exclWinnerGrid.count(grp))
        continue;
      auto& tbl = exclWinnerGrid[grp];
      for (int gz = 0; gz < kExclGridN; ++gz)
      {
        const double wzG = z0 + (static_cast<double>(gz) / static_cast<double>(kExclGridN - 1)) * chunkSize;
        for (int gx = 0; gx < kExclGridN; ++gx)
        {
          const double wxG = x0 + (static_cast<double>(gx) / static_cast<double>(kExclGridN - 1)) * chunkSize;
          int bestIdx = -1;
          double bestSc = -1.0;
          for (size_t oj = 0; oj < activeRules.size(); ++oj)
          {
            if (activeRules[oj].effectiveExclusiveGroup != grp)
              continue;
            const double sc = evalStandCompScore(*activeRules[oj].rule, activeRules[oj].macroSuit, wxG, wzG);
            if (sc > bestSc)
            {
              bestSc = sc;
              bestIdx = static_cast<int>(oj);
            }
          }
          tbl[static_cast<size_t>(gz * kExclGridN + gx)] = bestIdx;
        }
      }
    }
    auto winsExclusiveGroupAt = [&](size_t ai, double wx, double wz) -> bool
    {
      const auto& grp = activeRules[ai].effectiveExclusiveGroup;
      if (grp.empty())
        return true;
      const auto it = exclWinnerGrid.find(grp);
      if (it == exclWinnerGrid.end())
        return true;
      const int gx = std::clamp(static_cast<int>(std::llround(((wx - x0) / std::max(1.0, chunkSize)) * (kExclGridN - 1))), 0, kExclGridN - 1);
      const int gz = std::clamp(static_cast<int>(std::llround(((wz - z0) / std::max(1.0, chunkSize)) * (kExclGridN - 1))), 0, kExclGridN - 1);
      return it->second[static_cast<size_t>(gz * kExclGridN + gx)] == static_cast<int>(ai);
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
      const bool isDenseCanopy = (rule.densityPerChunk >= 95.0);
      const double attemptMult = isAquaticLike ? 3.5 : (isMono ? 2.4 : (isDenseCanopy ? 2.1 : (isUnder ? 1.25 : 1.35)));
      const int maxRuleCap = isMono ? 260 : (isDenseCanopy ? 180 : 120);
      const int maxRuleAttempts = isMono ? 560 : (isDenseCanopy ? 380 : 240);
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
