#include "DeriviaCore/WorldGen/FloraDistribution.hpp"

#include "DeriviaCore/Math/Noise.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace Derivia::WorldGen
{
namespace
{
using Json = nlohmann::json;

std::uint64_t HashStr64(const std::string& s)
{
  std::uint64_t h = 0xcbf29ce484222325ULL;
  for (unsigned char c : s)
  {
    h ^= static_cast<std::uint64_t>(c);
    h *= 0x100000001b3ULL;
  }
  return h;
}

double SmoothStep(double e0, double e1, double x)
{
  if (std::abs(e1 - e0) < 1.0e-9)
    return (x >= e1) ? 1.0 : 0.0;
  const double t = std::clamp((x - e0) / (e1 - e0), 0.0, 1.0);
  return t * t * (3.0 - 2.0 * t);
}

/// Fallback soft environmental suitability in [0, 1] when a flora binding rule has no .flora.dist.json graph.
double EvaluateLegacyRuleCellSuitability(const FloraBindingRule& rule, const PlanetCellInputs& pi, int i)
{
  const bool isLand = (i < static_cast<int>(pi.isLand.size()) && pi.isLand[i] != 0);
  if (rule.domain == "ocean")
  {
    if (isLand)
      return 0.0;
  }
  else if (rule.domain == "land" || rule.domain == "freshwater" || rule.domain == "shoreline")
  {
    if (!isLand)
      return 0.0;
  }

  double s = 1.0;
  const double t = pi.tempC[i];
  const double p = pi.precipM[i];
  const double e = pi.elevM[i];

  if (rule.pred.hasMinTemp)
    s *= SmoothStep(rule.pred.minTempC - 4.0, rule.pred.minTempC + 2.0, t);
  if (rule.pred.hasMaxTemp)
    s *= 1.0 - SmoothStep(rule.pred.maxTempC - 2.0, rule.pred.maxTempC + 4.0, t);
  if (rule.pred.hasMinPrecip)
    s *= SmoothStep(rule.pred.minPrecipM - 0.18, rule.pred.minPrecipM + 0.12, p);
  if (rule.pred.hasMaxPrecip)
    s *= 1.0 - SmoothStep(rule.pred.maxPrecipM - 0.12, rule.pred.maxPrecipM + 0.18, p);
  if (rule.pred.hasMinElev)
    s *= SmoothStep(rule.pred.minElevM - 150.0, rule.pred.minElevM + 120.0, e);
  if (rule.pred.hasMaxElev)
    s *= 1.0 - SmoothStep(rule.pred.maxElevM - 120.0, rule.pred.maxElevM + 150.0, e);

  if (rule.distributionMode == "riparian_ribbon")
  {
    const double rivBoost = std::clamp(pi.riverOrder[i] / 2.0, 0.0, 1.0);
    s *= (0.35 + 0.65 * std::max(rivBoost, SmoothStep(0.65, 1.4, p)));
  }
  return std::clamp(s, 0.0, 1.0);
}

std::vector<double> EvaluateSingleRulePlanetVector(const FloraBindingRule& rule,
                                                   const PlanetCellInputs& pi,
                                                   std::uint64_t seed,
                                                   const std::string* graphOverride,
                                                   PlanetGraphEvalResult* outEval = nullptr)
{
  const int n = pi.nCells;
  std::vector<double> suit(static_cast<size_t>(std::max(0, n)), 0.0);
  if (n <= 0)
    return suit;

  const std::string& gJson = (graphOverride && !graphOverride->empty()) ? *graphOverride : rule.distGraphJson;
  if (!gJson.empty())
  {
    auto res = RuleGraphEngine::EvaluatePlanetGraph(gJson, pi, seed ^ HashStr64(rule.id));
    if (res.ok && static_cast<int>(res.suitability.size()) == n)
      suit = res.suitability;
    if (outEval)
      *outEval = std::move(res);
    return suit;
  }

  for (int i = 0; i < n; ++i)
    suit[static_cast<size_t>(i)] = EvaluateLegacyRuleCellSuitability(rule, pi, i);
  if (outEval)
  {
    outEval->ok = true;
    outEval->outputDomain = rule.domain;
    outEval->suitability = suit;
  }
  return suit;
}
} // namespace

FloraMicroSiteConfig ParseFloraMicroSiteConfig(const std::string& distGraphJson, const FloraBindingRule* fallbackRule)
{
  FloraMicroSiteConfig cfg{};
  if (fallbackRule)
  {
    cfg.domain = fallbackRule->domain.empty() ? "land" : fallbackRule->domain;
    cfg.maxSlopeDeg = fallbackRule->pred.maxSlopeDeg;
    cfg.minSoilDepthM = fallbackRule->pred.minSoilM;
    cfg.patchScaleM = fallbackRule->patchScaleM;
    cfg.minSpacingM = fallbackRule->minSpacingM;
    if (fallbackRule->distributionMode == "riparian_ribbon")
    {
      cfg.riverAffinity = 0.85;
      cfg.patchThreshold = 0.56;
    }
    else if (fallbackRule->distributionMode == "monoculture_grove")
    {
      cfg.patchThreshold = 0.52;
    }
    else if (fallbackRule->distributionMode == "canopy_understory")
    {
      cfg.canopyShadeAffinity = 0.65;
      cfg.patchThreshold = 0.34;
    }
    else if (fallbackRule->distributionMode == "sparse_pioneer")
    {
      cfg.canopyShadeAffinity = -0.35;
      cfg.patchThreshold = 0.56;
    }
    else if (cfg.domain == "freshwater")
    {
      cfg.minWaterDepthM = 0.08;
      cfg.maxWaterDepthM = 3.5;
      cfg.minHeightAboveWaterM = -50.0;
      cfg.maxHeightAboveWaterM = 5000.0;
      cfg.maxSlopeDeg = std::min(cfg.maxSlopeDeg, 24.0);
      cfg.patchThreshold = 0.28;
      cfg.allowFloating = true;
    }
    else if (cfg.domain == "shoreline")
    {
      cfg.minWaterDepthM = 0.0;
      cfg.maxWaterDepthM = 1.6;
      cfg.minHeightAboveWaterM = -2.2;
      cfg.maxHeightAboveWaterM = 12.0;
      cfg.riverAffinity = 0.85;
      cfg.patchThreshold = 0.34;
    }
    else if (fallbackRule->distributionMode == "marine_reef" || cfg.domain == "ocean")
    {
      cfg.domain = "ocean";
      cfg.minWaterDepthM = 0.6;
      cfg.maxWaterDepthM = 95.0;
      cfg.minHeightAboveWaterM = -1000.0;
      cfg.patchThreshold = 0.36;
    }
    else
    {
      cfg.patchThreshold = 0.46;
    }
  }

  if (distGraphJson.empty())
    return cfg;

  try
  {
    const auto doc = Json::parse(distGraphJson);
    if (!doc.is_object())
      return cfg;
    if (doc.contains("domain") && doc["domain"].is_string())
      cfg.domain = doc["domain"].get<std::string>();
    if (doc.contains("micro_site") && doc["micro_site"].is_object())
    {
      const auto& ms = doc["micro_site"];
      cfg.domain = ms.value("domain", cfg.domain);
      cfg.maxSlopeDeg = std::clamp(ms.value("max_slope_deg", cfg.maxSlopeDeg), 2.0, 80.0);
      cfg.optSlopeDeg = std::clamp(ms.value("opt_slope_deg", cfg.optSlopeDeg), 0.0, cfg.maxSlopeDeg);
      cfg.minHeightAboveWaterM = ms.value("min_height_above_water_m", cfg.minHeightAboveWaterM);
      cfg.maxHeightAboveWaterM = ms.value("max_height_above_water_m", cfg.maxHeightAboveWaterM);
      cfg.minWaterDepthM = std::max(0.0, ms.value("min_water_depth_m", cfg.minWaterDepthM));
      cfg.maxWaterDepthM = std::max(cfg.minWaterDepthM, ms.value("max_water_depth_m", cfg.maxWaterDepthM));
      cfg.minWetness = std::clamp(ms.value("min_wetness", cfg.minWetness), 0.0, 1.0);
      cfg.maxWetness = std::clamp(ms.value("max_wetness", cfg.maxWetness), cfg.minWetness, 1.0);
      cfg.minSoilDepthM = std::max(0.0, ms.value("min_soil_depth_m", cfg.minSoilDepthM));
      cfg.maxRockExposure = std::clamp(ms.value("max_rock_exposure", cfg.maxRockExposure), 0.0, 1.0);
      cfg.minSnowlineMarginM = ms.value("min_snowline_margin_m", cfg.minSnowlineMarginM);
      cfg.riverAffinity = std::clamp(ms.value("river_affinity", cfg.riverAffinity), -1.0, 1.0);
      cfg.canopyShadeAffinity = std::clamp(ms.value("canopy_shade_affinity", cfg.canopyShadeAffinity), -1.0, 1.0);
      cfg.patchScaleM = std::max(12.0, ms.value("patch_scale_m", cfg.patchScaleM));
      cfg.patchThreshold = std::clamp(ms.value("patch_threshold", cfg.patchThreshold), 0.0, 0.92);
      cfg.minSpacingM = std::max(0.8, ms.value("min_spacing_m", cfg.minSpacingM));
      cfg.macroThreshold = std::clamp(ms.value("macro_threshold", cfg.macroThreshold), 0.0, 0.95);
      cfg.allowFloating = ms.value("allow_floating", cfg.allowFloating || cfg.domain == "freshwater");
    }
  }
  catch (...)
  {
    // Preserve fallback config on malformed JSON; graph validator reports parse error separately.
  }
  return cfg;
}

void RecomputePlanetFloraSuitability(const Math::SurfaceGrid& grid,
                                     const Geo::PlanetarySurface& surface,
                                     std::uint64_t seed,
                                     const WorldGenCatalogs& wg,
                                     PlanetDerivedData& derived)
{
  derived.cellFloraRuleSuitability.clear();
  const int nCells = grid.Size();
  if (nCells <= 0 || wg.floraRules.empty())
    return;

  const auto pi = BuildPlanetCellInputs(grid, surface, derived, &wg);
  if (pi.nCells != nCells)
    return;

  derived.cellFloraRuleSuitability.resize(wg.floraRules.size());
  for (size_t ri = 0; ri < wg.floraRules.size(); ++ri)
  {
    const auto suitD = EvaluateSingleRulePlanetVector(wg.floraRules[ri], pi, seed ^ 0x464C4F52ULL, nullptr);
    auto& dst = derived.cellFloraRuleSuitability[ri];
    dst.resize(static_cast<size_t>(nCells), 0.0f);
    for (int i = 0; i < nCells; ++i)
      dst[static_cast<size_t>(i)] = static_cast<float>(std::clamp(suitD[static_cast<size_t>(i)], 0.0, 1.0));
  }
}

FloraPlanetEvalResult EvaluatePlanetFloraDistGraph(const WorldGenCatalogs& wg,
                                                   const PlanetCellInputs& pi,
                                                   std::uint64_t seed,
                                                   const std::string& targetRuleId,
                                                   const std::string& graphJsonOverride,
                                                   const std::string& inspectNodeId)
{
  const auto t0 = std::chrono::steady_clock::now();
  FloraPlanetEvalResult out{};
  out.ruleId = targetRuleId;

  const int n = pi.nCells;
  if (n <= 0)
  {
    out.ok = false;
    out.errors.push_back("PlanetCellInputs has 0 cells.");
    return out;
  }

  int targetIdx = -1;
  for (size_t i = 0; i < wg.floraRules.size(); ++i)
  {
    if (wg.floraRules[i].id == targetRuleId)
    {
      targetIdx = static_cast<int>(i);
      break;
    }
  }

  // Evaluate target graph (either an existing catalog guild or a brand-new standalone draft graph)
  PlanetGraphEvalResult targetEval{};
  std::vector<double> targetSuit(static_cast<size_t>(n), 0.0);
  if (targetIdx >= 0)
  {
    targetSuit = EvaluateSingleRulePlanetVector(
      wg.floraRules[static_cast<size_t>(targetIdx)], pi, seed ^ 0x464C4F52ULL, graphJsonOverride.empty() ? nullptr : &graphJsonOverride, &targetEval);
    out.domain = !targetEval.outputDomain.empty() ? targetEval.outputDomain : wg.floraRules[static_cast<size_t>(targetIdx)].domain;
  }
  else if (!graphJsonOverride.empty())
  {
    targetEval = RuleGraphEngine::EvaluatePlanetGraph(graphJsonOverride, pi, seed ^ HashStr64(targetRuleId));
    if (targetEval.ok && static_cast<int>(targetEval.suitability.size()) == n)
      targetSuit = targetEval.suitability;
    out.domain = targetEval.outputDomain.empty() ? "land" : targetEval.outputDomain;
  }
  else
  {
    out.ok = false;
    out.errors.push_back("Flora distribution rule '" + targetRuleId + "' not found and no graph JSON override provided.");
    return out;
  }

  out.errors = targetEval.errors;
  out.warnings = targetEval.warnings;
  if (!targetEval.ok)
  {
    out.ok = false;
    return out;
  }

  if (!inspectNodeId.empty())
  {
    for (const auto& kv : targetEval.nodeOutputs)
    {
      if (kv.first.rfind(inspectNodeId + ":", 0) == 0)
      {
        out.inspectedNodeValues = kv.second;
        out.matchedNodeKey = kv.first;
        break;
      }
    }
  }

  // Evaluate peer flora guilds to compute relative ecological guild share & co-occurrence
  const size_t nRules = wg.floraRules.size();
  std::vector<std::vector<double>> peerSuits(nRules);
  for (size_t ri = 0; ri < nRules; ++ri)
  {
    if (static_cast<int>(ri) == targetIdx)
      peerSuits[ri] = targetSuit;
    else
      peerSuits[ri] = EvaluateSingleRulePlanetVector(wg.floraRules[ri], pi, seed ^ 0x464C4F52ULL, nullptr);
  }

  out.suitability = targetSuit;
  out.guildShare.assign(static_cast<size_t>(n), 0.0);

  const bool isOceanDomain = (out.domain == "ocean");
  const bool isAnyDomain = (out.domain == "any");
  double suitSum = 0.0;
  double bestSuit = -1.0;
  std::vector<double> cooccurSum(nRules, 0.0);

  for (int i = 0; i < n; ++i)
  {
    const bool cellLand = (pi.isLand[static_cast<size_t>(i)] != 0);
    if (!isAnyDomain && (isOceanDomain ? cellLand : !cellLand))
      continue;
    ++out.domainCells;

    const double sT = targetSuit[static_cast<size_t>(i)];
    suitSum += sT;
    if (sT > bestSuit)
    {
      bestSuit = sT;
      out.bestSampleCell = i;
    }

    double sumAll = (targetIdx < 0) ? sT : 0.0;
    double maxPeer = 0.0;
    for (size_t ri = 0; ri < nRules; ++ri)
    {
      const double sv = peerSuits[ri][static_cast<size_t>(i)];
      sumAll += sv;
      if (static_cast<int>(ri) != targetIdx)
      {
        maxPeer = std::max(maxPeer, sv);
        if (sT >= 0.25 && sv >= 0.25)
          cooccurSum[ri] += std::min(sT, sv);
      }
    }
    out.guildShare[static_cast<size_t>(i)] = (sumAll > 1.0e-5) ? (sT / sumAll) : 0.0;
    if (sT >= 0.25)
      ++out.suitableCells;
    if (sT >= 0.20 && sT >= maxPeer)
      ++out.dominantCells;
  }

  if (out.domainCells > 0)
  {
    out.meanSuitability = suitSum / static_cast<double>(out.domainCells);
    out.coveragePct = 100.0 * static_cast<double>(out.suitableCells) / static_cast<double>(out.domainCells);
    out.dominantPct = 100.0 * static_cast<double>(out.dominantCells) / static_cast<double>(out.domainCells);
  }

  std::vector<std::pair<std::string, double>> cooc;
  for (size_t ri = 0; ri < nRules; ++ri)
  {
    if (static_cast<int>(ri) == targetIdx || cooccurSum[ri] <= 0.0 || out.suitableCells <= 0)
      continue;
    cooc.push_back({ wg.floraRules[ri].id, 100.0 * cooccurSum[ri] / static_cast<double>(out.suitableCells) });
  }
  std::sort(cooc.begin(), cooc.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
  if (cooc.size() > 4)
    cooc.resize(4);
  out.topCooccurringGuilds = std::move(cooc);

  out.evalMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  out.ok = true;
  return out;
}

FloraCellExplainResult ExplainPlanetFloraCell(const WorldGenCatalogs& wg,
                                              const PlanetCellInputs& pi,
                                              std::uint64_t seed,
                                              const std::string& targetRuleId,
                                              const std::string& graphJsonOverride,
                                              int cellId)
{
  FloraCellExplainResult rep{};
  if (pi.nCells <= 0)
  {
    rep.ok = false;
    rep.summary = "No planet cells available.";
    return rep;
  }
  const int cid = std::clamp(cellId, 0, pi.nCells - 1);
  rep.cellId = cid;

  int targetIdx = -1;
  for (size_t i = 0; i < wg.floraRules.size(); ++i)
    if (wg.floraRules[i].id == targetRuleId)
      targetIdx = static_cast<int>(i);

  PlanetGraphEvalResult targetEval{};
  if (targetIdx >= 0)
    EvaluateSingleRulePlanetVector(wg.floraRules[static_cast<size_t>(targetIdx)], pi, seed ^ 0x464C4F52ULL, graphJsonOverride.empty() ? nullptr : &graphJsonOverride, &targetEval);
  else if (!graphJsonOverride.empty())
    targetEval = RuleGraphEngine::EvaluatePlanetGraph(graphJsonOverride, pi, seed ^ HashStr64(targetRuleId));

  for (const auto& kv : targetEval.nodeOutputs)
  {
    if (cid < static_cast<int>(kv.second.size()))
      rep.nodeValues[kv.first] = kv.second[static_cast<size_t>(cid)];
  }

  double sumSuit = 0.0;
  for (size_t ri = 0; ri < wg.floraRules.size(); ++ri)
  {
    const bool isTarget = (static_cast<int>(ri) == targetIdx);
    const auto sv = EvaluateSingleRulePlanetVector(wg.floraRules[ri], pi, seed ^ 0x464C4F52ULL, (isTarget && !graphJsonOverride.empty()) ? &graphJsonOverride : nullptr);
    const double s = (cid < static_cast<int>(sv.size())) ? sv[static_cast<size_t>(cid)] : 0.0;
    sumSuit += s;
    rep.rankings.push_back({ wg.floraRules[ri].id, s, 0.0, s * wg.floraRules[ri].densityPerChunk });
  }
  for (auto& r : rep.rankings)
    r.guildShare = (sumSuit > 1.0e-5) ? (r.suitability / sumSuit) : 0.0;
  std::sort(rep.rankings.begin(), rep.rankings.end(), [](const auto& a, const auto& b) { return a.suitability > b.suitability; });

  std::ostringstream oss;
  oss << std::fixed << std::setprecision(2);
  oss << "Cell #" << cid << " | T=" << pi.tempC[cid] << " C | P=" << pi.precipM[cid] << " m/yr | Elev=" << pi.elevM[cid] << " m";
  if (cid < static_cast<int>(pi.biomeId.size()) && !pi.biomeId[cid].empty())
    oss << " | Biome=" << pi.biomeId[cid];
  if (cid < static_cast<int>(pi.landformId.size()) && !pi.landformId[cid].empty())
    oss << " | Landform=" << pi.landformId[cid];
  if (!rep.rankings.empty())
    oss << " | Top Guild=" << rep.rankings.front().ruleId << " (suit=" << rep.rankings.front().suitability << ")";
  rep.summary = oss.str();
  rep.ok = true;
  return rep;
}

FloraMicroSiteEval EvaluateMicroFloraSite(const FloraBindingRule& rule, const FloraMicroSiteInput& in)
{
  FloraMicroSiteEval out{};
  const FloraMicroSiteConfig cfg = rule.hasMicroSite ? rule.microSite : ParseFloraMicroSiteConfig(rule.distGraphJson, &rule);

  if (in.macroSuitability < cfg.macroThreshold)
  {
    out.rejectReason = "macro_unsuitable";
    return out;
  }

  // Domain & water depth gate
  const bool isOcean = (cfg.domain == "ocean");
  const bool isFreshwater = (cfg.domain == "freshwater");
  const bool isShoreline = (cfg.domain == "shoreline");
  if (isOcean)
  {
    if (in.waterDepthM < cfg.minWaterDepthM || (cfg.maxWaterDepthM > 0.0 && in.waterDepthM > cfg.maxWaterDepthM))
    {
      out.rejectReason = "water_depth";
      return out;
    }
    if (in.iceMask > 0.45)
    {
      out.rejectReason = "sea_ice";
      return out;
    }
  }
  else if (isFreshwater)
  {
    const double minD = std::max(0.04, cfg.minWaterDepthM);
    const double maxD = (cfg.maxWaterDepthM > 0.0) ? cfg.maxWaterDepthM : 4.0;
    if (in.waterDepthM < minD || in.waterDepthM > maxD)
    {
      out.rejectReason = "freshwater_depth";
      return out;
    }
    if (in.iceMask > 0.25)
    {
      out.rejectReason = "frozen_ice";
      return out;
    }
    if (in.heightM > in.snowlineY - cfg.minSnowlineMarginM)
    {
      out.rejectReason = "above_snowline";
      return out;
    }
  }
  else if (isShoreline)
  {
    const double maxD = (cfg.maxWaterDepthM > 0.0) ? cfg.maxWaterDepthM : 1.6;
    const double heightAboveWater = in.heightM - in.waterSurfaceM;
    if (in.waterDepthM > maxD)
    {
      out.rejectReason = "shoreline_too_deep";
      return out;
    }
    const bool inShallowWater = (in.waterDepthM > 0.015 || in.riverMask > 0.02);
    if (!inShallowWater)
    {
      if (heightAboveWater < cfg.minHeightAboveWaterM || heightAboveWater > cfg.maxHeightAboveWaterM)
      {
        out.rejectReason = "shoreline_elevation";
        return out;
      }
      if (in.nearWaterMask < 0.05 && in.groundWetness < std::max(0.32, cfg.minWetness))
      {
        out.rejectReason = "not_shoreline";
        return out;
      }
    }
    if (in.iceMask > 0.25)
    {
      out.rejectReason = "frozen_ice";
      return out;
    }
    if (in.heightM > in.snowlineY - cfg.minSnowlineMarginM)
    {
      out.rejectReason = "above_snowline";
      return out;
    }
  }
  else
  {
    const double heightAboveWater = in.heightM - in.waterSurfaceM;
    if (in.waterDepthM > 0.02 || heightAboveWater < cfg.minHeightAboveWaterM || heightAboveWater > cfg.maxHeightAboveWaterM)
    {
      out.rejectReason = "submerged_or_water_margin";
      return out;
    }
    if (in.riverMask > 0.02)
    {
      out.rejectReason = "in_river_channel";
      return out;
    }
    if (in.iceMask > 0.28)
    {
      out.rejectReason = "frozen_ice";
      return out;
    }
    if (in.heightM > in.snowlineY - cfg.minSnowlineMarginM)
    {
      out.rejectReason = "above_snowline";
      return out;
    }
  }

  // Slope, soil depth, wetness, and bedrock exposure gates
  if (in.slopeDeg > cfg.maxSlopeDeg)
  {
    out.rejectReason = "too_steep";
    return out;
  }
  if (!isFreshwater && !isOcean && in.soilDepthM < cfg.minSoilDepthM)
  {
    out.rejectReason = "shallow_soil";
    return out;
  }
  if (!isFreshwater && !isOcean && in.rockExposure > cfg.maxRockExposure)
  {
    out.rejectReason = "bare_rock";
    return out;
  }
  if (!isFreshwater && !isOcean && !isShoreline && (in.groundWetness < cfg.minWetness || in.groundWetness > cfg.maxWetness))
  {
    out.rejectReason = "wetness_out_of_range";
    return out;
  }

  // Altitude-lapsed temperature & real elevation bounds
  if (rule.pred.hasMinTemp && in.localTempC < rule.pred.minTempC)
  {
    out.rejectReason = "too_cold";
    return out;
  }
  if (rule.pred.hasMaxTemp && in.localTempC > rule.pred.maxTempC)
  {
    out.rejectReason = "too_hot";
    return out;
  }
  if (rule.pred.hasMinElev && in.localElevM < rule.pred.minElevM)
  {
    out.rejectReason = "elev_too_low";
    return out;
  }
  if (rule.pred.hasMaxElev && in.localElevM > rule.pred.maxElevM)
  {
    out.rejectReason = "elev_too_high";
    return out;
  }

  // Coherent multi-octave stand/cluster FBM noise
  Math::FractalParameters fp{};
  fp.octaves = 2;
  fp.lacunarity = 2.0;
  fp.gain = 0.5;
  const double patchFreq = 1.0 / std::max(12.0, cfg.patchScaleM);
  const std::uint64_t rHash = HashStr64(rule.id);
  const double off = static_cast<double>(rHash & 4095ULL) * 0.13;
  const double standN = std::clamp(0.5 + 0.5 * Math::Fbm2D(in.wx * patchFreq + off, in.wz * patchFreq - off, in.seed ^ 0x57A9DULL, fp), 0.0, 1.0);
  out.standNoise = standN;

  // Riparian & canopy shade modulation
  double effThreshold = cfg.patchThreshold;
  double affinityScore = 1.0;
  if (cfg.riverAffinity > 0.05 && !isFreshwater && !isOcean)
  {
    const double waterProx = std::max({ in.nearWaterMask, in.valleyMask * 0.85, SmoothStep(0.45, 0.85, in.groundWetness), in.waterDepthM > 0.01 ? 1.0 : 0.0 });
    if (waterProx < 0.12 && standN < std::max(effThreshold, 0.72))
    {
      out.rejectReason = "not_riparian";
      return out;
    }
    effThreshold *= (1.0 - 0.55 * cfg.riverAffinity * waterProx);
    affinityScore *= (0.45 + 0.55 * waterProx);
  }
  else if (cfg.riverAffinity < -0.05)
  {
    const double floodPenalty = std::max(in.nearWaterMask, in.valleyMask * 0.65);
    affinityScore *= std::clamp(1.0 + cfg.riverAffinity * floodPenalty, 0.15, 1.0);
  }

  if (cfg.canopyShadeAffinity > 0.05)
  {
    const double shadeFactor = SmoothStep(0.18, 0.72, in.vegCover);
    effThreshold *= (1.0 - 0.25 * cfg.canopyShadeAffinity * shadeFactor);
    affinityScore *= (0.40 + 0.60 * shadeFactor);
  }
  else if (cfg.canopyShadeAffinity < -0.05)
  {
    const double openFactor = 1.0 - SmoothStep(0.30, 0.85, in.vegCover);
    affinityScore *= (0.50 + 0.50 * openFactor);
  }

  if (standN < effThreshold)
  {
    out.rejectReason = "outside_stand_patch";
    return out;
  }

  const double slopeScore = 1.0 - 0.55 * SmoothStep(cfg.optSlopeDeg, cfg.maxSlopeDeg, in.slopeDeg);
  out.score = std::clamp(in.macroSuitability * slopeScore * affinityScore * (0.65 + 0.35 * standN), 0.0, 1.0);
  out.pass = (out.score > 0.04);
  if (!out.pass)
    out.rejectReason = "low_combined_score";
  return out;
}
} // namespace Derivia::WorldGen
