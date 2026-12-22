#include "DeriviaCore/WorldGen/LandformCompetition.hpp"

#include "DeriviaCore/Math/Noise.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <iomanip>
#include <numbers>
#include <queue>
#include <sstream>
#include <unordered_map>

namespace Derivia::WorldGen
{
namespace
{
constexpr double kMinSoftMargin = 1.0e-4;
constexpr double kDefaultCoastalDist = 0.50;
constexpr double kCoastalNormMaxHops = 6.0;     ///< BFS hop count mapping to normalized coastal distance 1.0.
constexpr double kBasinHigherThresholdM = 15.0; ///< Elevation margin above center cell counted as enclosing (m).
constexpr double kRainShadowBarrierM = 1400.0;  ///< Upwind barrier height saturating rain-shadow index (m).
constexpr double kTradeWindLatDeg = 30.0;       ///< Latitude separating trade winds and westerlies (deg).
constexpr double kDegPerRad = 180.0 / std::numbers::pi;
constexpr double kWeatheringSoftMargin = 0.16;
constexpr double kCoastalSoftMargin = 0.14;

double SoftRangeSuitability(double value, bool hasMin, double minV, bool hasMax, double maxV, double margin)
{
  const double m = std::max(kMinSoftMargin, margin);
  double s = 1.0;
  if (hasMin && value < minV)
  {
    const double t = std::clamp(1.0 - (minV - value) / m, 0.0, 1.0);
    s *= t * t * (3.0 - 2.0 * t);
  }
  if (hasMax && value > maxV)
  {
    const double t = std::clamp(1.0 - (value - maxV) / m, 0.0, 1.0);
    s *= t * t * (3.0 - 2.0 * t);
  }
  return s;
}
} // namespace

PlanetTopologyFields ComputePlanetTopology(const Math::SurfaceGrid& grid, const Geo::PlanetarySurface& surface, const std::vector<RiverCellLink>& rivers)
{
  PlanetTopologyFields out;
  const int nCells = grid.Size();
  out.coastalDistNorm.assign(nCells, kDefaultCoastalDist);
  out.tpi1Ring.assign(nCells, 0.0);
  out.tpi3Ring.assign(nCells, 0.0);
  out.relief1Ring.assign(nCells, 0.0);
  out.basinEnclosure.assign(nCells, 0.0);
  out.riverOrder.assign(nCells, 0.0);
  out.riverDischarge.assign(nCells, 0.0);
  out.latitudeAbs.assign(nCells, 0.0);
  out.rainShadow.assign(nCells, 0.0);

  if (nCells <= 0 || static_cast<int>(surface.cells.size()) < nCells)
    return out;

  // Multi-source BFS from ocean cells for normalized coastal distance.
  {
    std::vector<int> distHops(nCells, -1);
    std::queue<int> bfs;
    for (int i = 0; i < nCells; ++i)
    {
      if (surface.cells[i].elevationMeters <= 0.0 || surface.cells[i].waterDepthMeters > 0.0)
      {
        distHops[i] = 0;
        bfs.push(i);
      }
    }
    while (!bfs.empty())
    {
      const int u = bfs.front();
      bfs.pop();
      for (int nb : grid.Neighbors(u))
      {
        if (nb >= 0 && nb < nCells && distHops[nb] < 0)
        {
          distHops[nb] = distHops[u] + 1;
          bfs.push(nb);
        }
      }
    }
    for (int i = 0; i < nCells; ++i)
      out.coastalDistNorm[i] = distHops[i] < 0 ? 1.0 : std::clamp(static_cast<double>(distHops[i]) / kCoastalNormMaxHops, 0.0, 1.0);
  }

  for (const auto& rv : rivers)
  {
    if (rv.fromCell >= 0 && rv.fromCell < nCells)
    {
      out.riverOrder[rv.fromCell] = std::max(out.riverOrder[rv.fromCell], static_cast<double>(rv.strahlerOrder));
      out.riverDischarge[rv.fromCell] = std::max(out.riverDischarge[rv.fromCell], rv.discharge);
    }
    if (rv.toCell >= 0 && rv.toCell < nCells)
    {
      out.riverOrder[rv.toCell] = std::max(out.riverOrder[rv.toCell], static_cast<double>(rv.strahlerOrder));
      out.riverDischarge[rv.toCell] = std::max(out.riverDischarge[rv.toCell], rv.discharge);
    }
  }

  std::vector<int> seen(nCells, -1);
  std::vector<int> frontier;
  std::vector<int> nextFrontier;
  frontier.reserve(64);
  nextFrontier.reserve(64);

  for (int i = 0; i < nCells; ++i)
  {
    const double ec = surface.cells[i].elevationMeters;
    const Math::Vec d = grid.Center(i).normalized();
    const double latDeg = std::asin(std::clamp(d.z(), -1.0, 1.0)) * kDegPerRad;
    out.latitudeAbs[i] = std::abs(latDeg);

    double sum1 = 0.0, mn1 = ec, mx1 = ec;
    int cnt1 = 0, higher1 = 0;
    for (int nb : grid.Neighbors(i))
    {
      if (nb < 0 || nb >= nCells)
        continue;
      const double en = surface.cells[nb].elevationMeters;
      sum1 += en;
      mn1 = std::min(mn1, en);
      mx1 = std::max(mx1, en);
      if (en > ec + kBasinHigherThresholdM)
        ++higher1;
      ++cnt1;
    }
    if (cnt1 > 0)
    {
      out.tpi1Ring[i] = ec - (sum1 / static_cast<double>(cnt1));
      out.relief1Ring[i] = std::max(0.0, mx1 - mn1);
      out.basinEnclosure[i] = static_cast<double>(higher1) / static_cast<double>(cnt1);
    }

    frontier.clear();
    seen[i] = i;
    frontier.push_back(i);
    double sum3 = 0.0;
    int cnt3 = 0;
    for (int hop = 0; hop < 3; ++hop)
    {
      nextFrontier.clear();
      for (int u : frontier)
      {
        for (int nb : grid.Neighbors(u))
        {
          if (nb < 0 || nb >= nCells || seen[nb] == i)
            continue;
          seen[nb] = i;
          nextFrontier.push_back(nb);
          sum3 += surface.cells[nb].elevationMeters;
          ++cnt3;
        }
      }
      frontier.swap(nextFrontier);
      if (frontier.empty())
        break;
    }
    if (cnt3 > 0)
      out.tpi3Ring[i] = ec - (sum3 / static_cast<double>(cnt3));

    // Prevailing wind rain shadow index (trades < 30 deg, westerlies >= 30 deg).
    const double windSign = (std::abs(latDeg) < kTradeWindLatDeg) ? 1.0 : -1.0;
    const Math::Vec east(-d.y(), d.x(), 0.0);
    const double eastLen = east.norm();
    if (eastLen > kMinSoftMargin)
    {
      const Math::Vec upwind = east * (windSign / eastLen);
      double maxUpElev = ec;
      for (int nb : grid.Neighbors(i))
      {
        if (nb < 0 || nb >= nCells)
          continue;
        const Math::Vec dn = grid.Center(nb).normalized() - d;
        if (dn.dot(upwind) > 0.0)
          maxUpElev = std::max(maxUpElev, surface.cells[nb].elevationMeters);
      }
      out.rainShadow[i] = std::clamp((maxUpElev - ec) / kRainShadowBarrierM, 0.0, 1.0);
    }
  }
  return out;
}

double
ComputeLandformRuleSuitability(const LandformRuleSpec& r, double tempC, double precipM, double elevM, const std::string& lithology, double weathering01, double coastalDistNorm)
{
  double s = 1.0;
  s *= SoftRangeSuitability(tempC, r.pred.hasMinTemp, r.pred.minTempC, r.pred.hasMaxTemp, r.pred.maxTempC, r.tempMarginC);
  s *= SoftRangeSuitability(precipM, r.pred.hasMinPrecip, r.pred.minPrecipM, r.pred.hasMaxPrecip, r.pred.maxPrecipM, r.precipMarginM);
  s *= SoftRangeSuitability(elevM, r.pred.hasMinElev, r.pred.minElevM, r.pred.hasMaxElev, r.pred.maxElevM, r.elevMarginM);
  if (r.hasMinWeathering || r.hasMaxWeathering)
    s *= SoftRangeSuitability(weathering01, r.hasMinWeathering, r.minWeathering, r.hasMaxWeathering, r.maxWeathering, kWeatheringSoftMargin);
  if (r.hasMaxCoastal)
    s *= SoftRangeSuitability(coastalDistNorm, false, 0.0, true, r.maxCoastal, kCoastalSoftMargin);
  if (!r.pred.lithologies.empty())
  {
    bool hit = false;
    for (const auto& l : r.pred.lithologies)
      if (l == lithology)
      {
        hit = true;
        break;
      }
    if (!hit)
      s *= std::clamp(r.lithologyFloor, 0.0, 1.0);
  }
  return std::clamp(s, 0.0, 1.0);
}

SingleCellCompetition ComputeSingleCellCompetition(const LandformCompetitionConfig& config,
                                                   double tempC,
                                                   double precipM,
                                                   double elevM,
                                                   const std::string& lithology,
                                                   double weathering01,
                                                   double coastalDistNorm,
                                                   const Eigen::Vector3d& dirUnit,
                                                   std::uint64_t seed,
                                                   bool computeVectors,
                                                   int overrideRuleIdx,
                                                   const LandformRuleSpec* overrideRule,
                                                   double overrideTemp)
{
  SingleCellCompetition res{};
  const size_t nRules = config.rules.size();
  if (nRules == 0)
    return res;

  const double tau = std::clamp(overrideTemp > 0.01 ? overrideTemp : config.competitionTemp, 0.08, 1.5);
  const double invTau = 1.0 / tau;
  const double freq = std::clamp(config.coherenceFreq, 0.5, 10.0);

  double rawSum = 0.0;
  std::vector<double> rawPow(nRules, 0.0);
  if (computeVectors)
  {
    res.suits.assign(nRules, 0.0);
    res.probs.assign(nRules, 0.0);
    res.coherentScores.assign(nRules, 0.0);
  }

  double bestM = -1.0, secondM = -1.0;
  int bestIdx = -1, secondIdx = -1;
  const Eigen::Vector3d p3 = dirUnit * freq;

  for (size_t i = 0; i < nRules; ++i)
  {
    const auto& r = (static_cast<int>(i) == overrideRuleIdx && overrideRule != nullptr) ? *overrideRule : config.rules[i];
    const double s = ComputeLandformRuleSuitability(r, tempC, precipM, elevM, lithology, weathering01, coastalDistNorm);
    const double ws = std::max(0.0, s * std::max(0.0, r.weight));
    const double pw = ws > 1e-6 ? std::pow(ws, invTau) : 0.0;
    rawPow[i] = pw;
    rawSum += pw;
    if (computeVectors)
      res.suits[i] = s;
  }

  const double invSum = rawSum > 1e-12 ? (1.0 / rawSum) : 0.0;
  for (size_t i = 0; i < nRules; ++i)
  {
    const double prob = rawSum > 1e-12 ? (rawPow[i] * invSum) : (i == nRules - 1 ? 1.0 : 0.0);
    const double n01 =
      0.5 + 0.5 * Math::Simplex3D(p3 + Eigen::Vector3d(static_cast<double>(i) * 7.13, static_cast<double>(i) * 3.91, -static_cast<double>(i) * 5.27), seed ^ 0x4C4652ULL);
    const double coh = prob * (0.68 + 0.64 * n01);
    if (computeVectors)
    {
      res.probs[i] = prob;
      res.coherentScores[i] = coh;
    }
    if (coh > bestM)
    {
      secondM = bestM;
      secondIdx = bestIdx;
      bestM = coh;
      bestIdx = static_cast<int>(i);
    }
    else if (coh > secondM)
    {
      secondM = coh;
      secondIdx = static_cast<int>(i);
    }
  }
  res.primaryRuleIdx = bestIdx;
  res.secondaryRuleIdx = secondIdx;
  res.primaryBlendWeight = (bestM > 1e-9 && secondM > 0.0) ? std::clamp(bestM / (bestM + secondM), 0.5, 1.0) : 1.0;
  return res;
}

PlanetLandformField ComputePlanetLandformField(const LandformCompetitionConfig& config,
                                               const PlanetCellInputs& planet,
                                               std::uint64_t seed,
                                               int overrideRuleIdx,
                                               const LandformRuleSpec* overrideRule,
                                               const std::string* overrideGraphJson,
                                               double overrideTemp,
                                               int overrideMrfIters)
{
  const auto t0 = std::chrono::steady_clock::now();
  PlanetLandformField out;
  const int nRules = static_cast<int>(config.rules.size());
  const int nCells = planet.nCells;
  if (nCells <= 0 || nRules == 0)
    return out;

  out.nCells = nCells;
  out.nRules = nRules;
  out.suits.assign(static_cast<size_t>(nRules) * nCells, 0.0);
  out.probs.assign(static_cast<size_t>(nRules) * nCells, 0.0);
  out.pass0Probs.assign(static_cast<size_t>(nRules) * nCells, 0.0);
  out.primaryRule.assign(nCells, -1);
  out.secondaryRule.assign(nCells, -1);
  out.primaryBlendWeight.assign(nCells, 1.0);
  out.weights.assign(nRules, 1.0);

  std::vector<double> cohMult(nRules, 1.0);
  std::vector<uint8_t> ruleAllowLand(nRules, 1);
  std::vector<uint8_t> ruleAllowOcean(nRules, 0);
  bool hasAnyOceanRule = false;
  std::unordered_map<std::string, int> ruleByLfId;
  for (int k = 0; k < nRules; ++k)
    ruleByLfId[config.rules[k].landformId] = k;

  // Stage A: evaluate suitability s_k(i) in [0, 1] for all rules (supports land, ocean, and any domains).
  for (int k = 0; k < nRules; ++k)
  {
    const auto& r = (k == overrideRuleIdx && overrideRule != nullptr) ? *overrideRule : config.rules[k];
    out.weights[k] = std::max(0.0, r.weight);
    cohMult[k] = std::clamp(r.coherenceMult, 0.0, 3.0);
    std::string effDomain = r.domain.empty() ? std::string("land") : r.domain;

    const std::string* gJsonPtr = nullptr;
    if (k == overrideRuleIdx && overrideGraphJson != nullptr)
      gJsonPtr = overrideGraphJson;
    else if (!r.distGraphJson.empty())
      gJsonPtr = &r.distGraphJson;

    bool usedGraph = false;
    if (gJsonPtr && !gJsonPtr->empty())
    {
      const auto gr = RuleGraphEngine::EvaluatePlanetGraph(*gJsonPtr, planet, seed ^ (static_cast<std::uint64_t>(k) * 0x9E3779B9ULL));
      if (k == overrideRuleIdx)
        out.targetGraphEval = gr;
      if (gr.ok && static_cast<int>(gr.suitability.size()) == nCells)
      {
        usedGraph = true;
        if (!gr.outputDomain.empty())
          effDomain = gr.outputDomain;
        if (gr.hasWeightOverride && !(k == overrideRuleIdx && overrideRule != nullptr))
          out.weights[k] = std::max(0.0, gr.outputWeight);
        if (gr.hasCoherenceOverride)
          cohMult[k] = std::clamp(gr.outputCoherence, 0.0, 3.0);
        const bool aLand = (effDomain != "ocean");
        const bool aOcean = (effDomain == "ocean" || effDomain == "any");
        ruleAllowLand[k] = aLand ? 1 : 0;
        ruleAllowOcean[k] = aOcean ? 1 : 0;
        if (aOcean)
          hasAnyOceanRule = true;
        for (int i = 0; i < nCells; ++i)
        {
          const bool okD = planet.isLand[i] ? aLand : aOcean;
          out.suits[static_cast<size_t>(k) * nCells + i] = okD ? std::clamp(gr.suitability[i], 0.0, 1.0) : 0.0;
        }
      }
    }
    if (!usedGraph)
    {
      const bool aLand = (effDomain != "ocean");
      const bool aOcean = (effDomain == "ocean" || effDomain == "any");
      ruleAllowLand[k] = aLand ? 1 : 0;
      ruleAllowOcean[k] = aOcean ? 1 : 0;
      if (aOcean)
        hasAnyOceanRule = true;
      for (int i = 0; i < nCells; ++i)
      {
        const bool okD = planet.isLand[i] ? aLand : aOcean;
        if (!okD)
          continue;
        out.suits[static_cast<size_t>(k) * nCells + i] =
          ComputeLandformRuleSuitability(r, planet.tempC[i], planet.precipM[i], planet.elevM[i], planet.lithology[i], planet.weathering01[i], planet.coastalDistNorm[i]);
      }
    }
  }

  int fallbackLandRule = -1;
  int fallbackOceanRule = -1;
  for (int k = nRules - 1; k >= 0; --k)
  {
    if (fallbackLandRule < 0 && ruleAllowLand[k])
      fallbackLandRule = k;
    if (fallbackOceanRule < 0 && ruleAllowOcean[k])
      fallbackOceanRule = k;
  }

  // Stage B: Pass 0 initial Softmax with mild 3D spherical coherence tie-breaker.
  const double tau = std::clamp(overrideTemp > 0.01 ? overrideTemp : config.competitionTemp, 0.08, 1.5);
  const double freq = std::clamp(config.coherenceFreq, 0.5, 10.0);
  const int mrfIters = std::clamp(overrideMrfIters >= 0 ? overrideMrfIters : config.mrfIterations, 0, 5);
  const double mrfCoh = std::clamp(config.mrfCoherence, 0.0, 5.0);
  const double mrfAdj = std::clamp(config.mrfAdjacencyStrength, 0.0, 4.0);

  std::vector<double> curP(static_cast<size_t>(nRules) * nCells, 0.0);
  std::vector<double> nxtP(static_cast<size_t>(nRules) * nCells, 0.0);
  std::vector<double> logits(nRules, -1e9);

  for (int i = 0; i < nCells; ++i)
  {
    const bool isL = (planet.isLand[i] != 0);
    if (!isL && !hasAnyOceanRule)
      continue;
    const Eigen::Vector3d p3(planet.dirX[i] * freq, planet.dirY[i] * freq, planet.dirZ[i] * freq);
    double maxZ = -1e9;
    bool anyFeas = false;
    for (int k = 0; k < nRules; ++k)
    {
      if (isL ? !ruleAllowLand[k] : !ruleAllowOcean[k])
      {
        logits[k] = -1e9;
        continue;
      }
      const double ws = out.suits[static_cast<size_t>(k) * nCells + i] * out.weights[k];
      if (ws <= 1e-6)
      {
        logits[k] = -1e9;
        continue;
      }
      anyFeas = true;
      const double n01 = 0.5 + 0.5 * Math::Simplex3D(p3 + Eigen::Vector3d(k * 7.13, k * 3.91, -k * 5.27), seed ^ 0x4C4652ULL);
      const double z = std::log(std::max(1e-4, ws)) / tau + (n01 - 0.5) * 0.25;
      logits[k] = z;
      if (z > maxZ)
        maxZ = z;
    }
    if (!anyFeas)
    {
      const int fb = isL ? fallbackLandRule : fallbackOceanRule;
      if (fb >= 0)
        curP[static_cast<size_t>(fb) * nCells + i] = 1.0;
      continue;
    }
    double sumE = 0.0;
    for (int k = 0; k < nRules; ++k)
    {
      if (logits[k] < -1e8)
        continue;
      const double e = std::exp(std::clamp(logits[k] - maxZ, -40.0, 0.0));
      curP[static_cast<size_t>(k) * nCells + i] = e;
      sumE += e;
    }
    const double invS = sumE > 1e-12 ? (1.0 / sumE) : 0.0;
    for (int k = 0; k < nRules; ++k)
      curP[static_cast<size_t>(k) * nCells + i] *= invS;
  }
  out.pass0Probs = curP;

  struct AdjEdge
  {
    int neighborRule;
    double bonus;
  };
  std::vector<std::vector<AdjEdge>> adjList(nRules);
  for (const auto& a : config.adjacencies)
  {
    auto itF = ruleByLfId.find(a.fromId);
    auto itT = ruleByLfId.find(a.toId);
    if (itF != ruleByLfId.end() && itT != ruleByLfId.end())
      adjList[itF->second].push_back({ itT->second, a.bonus });
  }

  // Stage C: Mean-Field Potts / cross-rule adjacency relaxation (within same land/ocean domain).
  std::vector<double> nbMean(nRules, 0.0);
  for (int it = 0; it < mrfIters; ++it)
  {
    std::fill(nxtP.begin(), nxtP.end(), 0.0);
    for (int i = 0; i < nCells; ++i)
    {
      const bool isL = (planet.isLand[i] != 0);
      if (!isL && !hasAnyOceanRule)
        continue;
      std::fill(nbMean.begin(), nbMean.end(), 0.0);
      int sameNb = 0;
      for (int nb : planet.neighbors[i])
      {
        if (nb < 0 || nb >= nCells || ((planet.isLand[nb] != 0) != isL))
          continue;
        ++sameNb;
        for (int k = 0; k < nRules; ++k)
          nbMean[k] += curP[static_cast<size_t>(k) * nCells + nb];
      }
      if (sameNb > 0)
      {
        const double invNb = 1.0 / static_cast<double>(sameNb);
        for (int k = 0; k < nRules; ++k)
          nbMean[k] *= invNb;
      }

      double maxZ = -1e9;
      bool anyFeas = false;
      for (int k = 0; k < nRules; ++k)
      {
        if (isL ? !ruleAllowLand[k] : !ruleAllowOcean[k])
        {
          logits[k] = -1e9;
          continue;
        }
        const double ws = out.suits[static_cast<size_t>(k) * nCells + i] * out.weights[k];
        if (ws <= 1e-6)
        {
          logits[k] = -1e9;
          continue;
        }
        anyFeas = true;
        double adjTerm = 0.0;
        for (const auto& ae : adjList[k])
          adjTerm += ae.bonus * nbMean[ae.neighborRule];
        const double z = std::log(std::max(1e-4, ws)) / tau + mrfCoh * cohMult[k] * nbMean[k] + mrfAdj * adjTerm;
        logits[k] = z;
        if (z > maxZ)
          maxZ = z;
      }
      if (!anyFeas)
      {
        const int fb = isL ? fallbackLandRule : fallbackOceanRule;
        if (fb >= 0)
          nxtP[static_cast<size_t>(fb) * nCells + i] = 1.0;
        continue;
      }
      double sumE = 0.0;
      for (int k = 0; k < nRules; ++k)
      {
        if (logits[k] < -1e8)
          continue;
        const double e = std::exp(std::clamp(logits[k] - maxZ, -40.0, 0.0));
        nxtP[static_cast<size_t>(k) * nCells + i] = e;
        sumE += e;
      }
      const double invS = sumE > 1e-12 ? (1.0 / sumE) : 0.0;
      for (int k = 0; k < nRules; ++k)
        nxtP[static_cast<size_t>(k) * nCells + i] *= invS;
    }
    curP.swap(nxtP);
  }
  out.probs = std::move(curP);

  for (int i = 0; i < nCells; ++i)
  {
    const bool isL = (planet.isLand[i] != 0);
    if (!isL && !hasAnyOceanRule)
      continue;
    double b1 = -1.0, b2 = -1.0;
    int i1 = -1, i2 = -1;
    for (int k = 0; k < nRules; ++k)
    {
      if (isL ? !ruleAllowLand[k] : !ruleAllowOcean[k])
        continue;
      const double p = out.probs[static_cast<size_t>(k) * nCells + i];
      if (p > b1)
      {
        b2 = b1;
        i2 = i1;
        b1 = p;
        i1 = k;
      }
      else if (p > b2)
      {
        b2 = p;
        i2 = k;
      }
    }
    out.primaryRule[i] = i1;
    out.secondaryRule[i] = i2;
    out.primaryBlendWeight[i] = (b1 > 1e-9 && b2 > 0.0) ? std::clamp(b1 / (b1 + b2), 0.5, 1.0) : 1.0;
  }

  const auto t1 = std::chrono::steady_clock::now();
  out.evalMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
  return out;
}

CellCompetitionReport ExplainPlanetCell(const LandformCompetitionConfig& config, const PlanetLandformField& field, const PlanetCellInputs& planet, int cellId)
{
  CellCompetitionReport rep;
  const int nCells = planet.nCells;
  if (nCells <= 0 || field.nRules <= 0)
    return rep;
  const int cid = std::clamp(cellId, 0, nCells - 1);
  rep.ok = true;
  rep.cellId = cid;
  rep.isLand = cid < static_cast<int>(planet.isLand.size()) && planet.isLand[cid] != 0;
  rep.elevM = planet.elevM[cid];
  rep.tempC = planet.tempC[cid];
  rep.precipM = planet.precipM[cid];
  rep.tpi1 = cid < static_cast<int>(planet.tpi1Ring.size()) ? planet.tpi1Ring[cid] : 0.0;
  rep.relief1 = cid < static_cast<int>(planet.relief1Ring.size()) ? planet.relief1Ring[cid] : 0.0;
  rep.basin = cid < static_cast<int>(planet.basinEnclosure.size()) ? planet.basinEnclosure[cid] : 0.0;
  rep.rainShadow = cid < static_cast<int>(planet.rainShadow.size()) ? planet.rainShadow[cid] : 0.0;
  rep.riverOrder = cid < static_cast<int>(planet.riverOrder.size()) ? planet.riverOrder[cid] : 0.0;
  rep.aridity = cid < static_cast<int>(planet.aridityIndex.size()) ? planet.aridityIndex[cid] : 1.0;
  rep.oceanDepthM = cid < static_cast<int>(planet.oceanDepthM.size()) ? planet.oceanDepthM[cid] : 0.0;

  std::ostringstream oss;
  oss << "Cell #" << cid << " (" << (rep.isLand ? "Land" : "Ocean") << ")\n";
  oss << "  elev=" << std::fixed << std::setprecision(0) << rep.elevM << "m"
      << " temp=" << std::setprecision(1) << rep.tempC << "C"
      << " precip=" << std::setprecision(2) << rep.precipM << "m"
      << " aridity=" << std::setprecision(2) << rep.aridity << "\n";
  oss << "  TPI1=" << std::setprecision(0) << rep.tpi1 << "m Relief1=" << rep.relief1 << "m Basin=" << std::setprecision(2) << rep.basin << " Shadow=" << rep.rainShadow
      << " RivOrd=" << std::setprecision(0) << rep.riverOrder << "\n";

  if (!field.targetGraphEval.nodeOutputs.empty())
  {
    oss << "Graph node values:\n";
    for (const auto& kv : field.targetGraphEval.nodeOutputs)
    {
      if (cid < static_cast<int>(kv.second.size()))
        rep.nodeValues.emplace_back(kv.first, kv.second[cid]);
    }
    std::sort(rep.nodeValues.begin(), rep.nodeValues.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (const auto& kv : rep.nodeValues)
      oss << "  " << kv.first << " = " << std::setprecision(3) << kv.second << "\n";
  }

  rep.rankings.reserve(field.nRules);
  for (int k = 0; k < field.nRules; ++k)
  {
    rep.rankings.push_back({
      config.rules[k].landformId,
      field.suits[static_cast<size_t>(k) * nCells + cid],
      field.pass0Probs[static_cast<size_t>(k) * nCells + cid],
      field.probs[static_cast<size_t>(k) * nCells + cid],
    });
  }
  std::sort(rep.rankings.begin(), rep.rankings.end(), [](const auto& a, const auto& b) { return a.prob > b.prob; });
  oss << "Softmax ranking (top 6):\n";
  for (size_t i = 0; i < std::min<size_t>(6, rep.rankings.size()); ++i)
  {
    const auto& r = rep.rankings[i];
    oss << "  " << (i + 1) << ". " << r.landformId << ": P=" << std::setprecision(1) << (r.prob * 100.0) << "% (p0=" << (r.pass0Prob * 100.0) << "%, suit=" << std::setprecision(2)
        << r.suitability << ")\n";
  }
  rep.summary = oss.str();
  return rep;
}
} // namespace Derivia::WorldGen
