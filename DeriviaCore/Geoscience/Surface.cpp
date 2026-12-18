#include "Surface.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>
#include <queue>
#include <stdexcept>

namespace Derivia::Geo
{
namespace
{
const Mixture kSpecificVolume(1.0 / 2700.0, 1.0 / 2900.0, 1.0 / 3000.0);
constexpr double kSecondsPerYr = 31557600.0;
constexpr double kSecondsPerMyr = 3.15576e13;

double SaturationMoisture(double tempC)
{
  const double t = std::clamp(tempC, -60.0, 60.0);
  return std::exp(17.67 * t / (t + 243.5)) / std::exp(17.67 * 15.0 / 258.5);
}

Vec ZonalWind(Vec center)
{
  const Math::TangentFrame frame = Math::LocalFrame(center);
  const double lat = std::asin(std::clamp(center.z(), -1.0, 1.0));
  const double absLat = std::abs(lat);
  const double signLat = lat >= 0.0 ? 1.0 : -1.0;
  constexpr double deg30 = std::numbers::pi / 6.0;
  constexpr double deg60 = std::numbers::pi / 3.0;

  double uEast = 0.0, uNorth = 0.0;
  if (absLat < deg30)
  {
    uEast = -std::cos(3.0 * absLat);
    uNorth = -0.25 * signLat * std::sin(6.0 * absLat);
  }
  else if (absLat < deg60)
  {
    const double u = (absLat - deg30) / deg30;
    uEast = std::sin(std::numbers::pi * u);
    uNorth = 0.25 * signLat * std::sin(std::numbers::pi * u);
  }
  else
  {
    const double u = (absLat - deg60) / deg30;
    uEast = -0.6 * std::sin(std::numbers::pi * u);
    uNorth = -0.2 * signLat * std::sin(std::numbers::pi * u);
  }
  return uEast * frame.east + uNorth * frame.north;
}

double SolveSeaLevel(std::span<const double> airElev, std::span<const double> area, double loadFactor, double targetVolume)
{
  const size_t n = airElev.size();
  double minZ = airElev[0];
  for (double z : airElev)
    minZ = std::min(minZ, z);
  if (!(targetVolume > 0.0))
    return minZ - 1.0;

  std::vector<size_t> order(n);
  std::iota(order.begin(), order.end(), 0);
  std::ranges::sort(order, [&](size_t a, size_t b) { return airElev[a] < airElev[b]; });

  double submergedArea = 0.0;
  double cumVol = 0.0;
  for (size_t k = 0; k < n; ++k)
  {
    const size_t i = order[k];
    submergedArea += area[i];
    if (k + 1 < n)
    {
      const double dz = airElev[order[k + 1]] - airElev[i];
      const double nextVol = cumVol + loadFactor * submergedArea * dz;
      if (nextVol >= targetVolume)
        return airElev[i] + (targetVolume - cumVol) / (loadFactor * submergedArea);
      cumVol = nextVol;
    }
  }
  return airElev[order.back()] + (targetVolume - cumVol) / (loadFactor * submergedArea);
}
} // namespace

void SurfaceParameters::Validate() const
{
  auto finiteNonNeg = [](double value, const char* key)
  {
    if (!std::isfinite(value) || value < 0.0)
      throw std::invalid_argument(key);
  };
  if (!std::isfinite(mantleDensityKgM3) || mantleDensityKgM3 <= 3000.0 || mantleDensityKgM3 > 6000.0)
    throw std::invalid_argument("mantle_density_kg_m3");
  if (!std::isfinite(waterDensityKgM3) || waterDensityKgM3 < 0.0 || waterDensityKgM3 >= mantleDensityKgM3 - 100.0)
    throw std::invalid_argument("water_density_kg_m3");
  if (!std::isfinite(iceDensityKgM3) || iceDensityKgM3 <= 0.0 || iceDensityKgM3 > waterDensityKgM3)
    throw std::invalid_argument("ice_density_kg_m3");
  finiteNonNeg(ridgeCrustMeters, "ridge_crust_m");
  finiteNonNeg(ridgeDepthMeters, "ridge_depth_m");
  if (!std::isfinite(plateThicknessMeters) || plateThicknessMeters <= 0.0)
    throw std::invalid_argument("plate_thickness_m");
  if (!std::isfinite(thermalDiffusivityM2S) || thermalDiffusivityM2S <= 0.0)
    throw std::invalid_argument("thermal_diffusivity_m2_s");
  finiteNonNeg(asymptoticSubsidenceMeters, "asymptotic_subsidence_m");
  finiteNonNeg(initialOceanAgeMyr, "initial_ocean_age_myr");
  if (!std::isfinite(meanOceanDepthMeters) || meanOceanDepthMeters < 0.0 || meanOceanDepthMeters > 50000.0)
    throw std::invalid_argument("mean_ocean_depth_m");
  if (!std::isfinite(equatorTempC) || !std::isfinite(poleTempDropC) || poleTempDropC < 0.0)
    throw std::invalid_argument("surface_temperature");
  finiteNonNeg(lapseRateCM, "lapse_rate_c_m");
  finiteNonNeg(basePrecipitationMYr, "base_precipitation_m_yr");
  finiteNonNeg(orographicScale, "orographic_scale");
  if (!std::isfinite(glacierTempThresholdC))
    throw std::invalid_argument("glacier_temp_threshold_c");
  finiteNonNeg(glacierMaxMeters, "glacier_max_m");
  if (climateIterations < 1 || climateIterations > 200)
    throw std::invalid_argument("climate_iterations");
}

double ThermalSubsidenceGDH1(double ageMyr, const SurfaceParameters& params)
{
  params.Validate();
  if (!std::isfinite(ageMyr) || ageMyr < 0.0)
    throw std::invalid_argument("Invalid crustal age");
  if (ageMyr == 0.0 || params.asymptoticSubsidenceMeters == 0.0)
    return 0.0;

  const double tauMyr = (params.plateThicknessMeters * params.plateThicknessMeters) / (std::numbers::pi * std::numbers::pi * params.thermalDiffusivityM2S * kSecondsPerMyr);
  double series = 0.0;
  for (int k = 0; k < 16; ++k)
  {
    const double m = 2.0 * k + 1.0;
    series += std::exp(-m * m * ageMyr / tauMyr) / (m * m);
  }
  const double fraction = std::clamp(1.0 - (8.0 / (std::numbers::pi * std::numbers::pi)) * series, 0.0, 1.0);
  return params.asymptoticSubsidenceMeters * fraction;
}

HypsometryReport EvaluateHypsometry(const Math::SurfaceGrid& grid, std::span<const CellSurface> cells, double radiusMeters)
{
  if (static_cast<int>(cells.size()) != grid.Size())
    throw std::invalid_argument("Cell count mismatch in hypsometry");
  constexpr double binSize = 500.0;
  constexpr double minBin = -12000.0;
  constexpr int numBins = 48;
  std::array<double, numBins> landBins{}, oceanBins{};

  double totalArea = 0.0;
  double landArea = 0.0;
  double shelfArea = 0.0;
  double abyssalArea = 0.0;
  double minElev = std::numeric_limits<double>::infinity();
  double maxElev = -std::numeric_limits<double>::infinity();

  for (int i = 0; i < grid.Size(); ++i)
  {
    const double area = grid.CellArea(i, radiusMeters);
    const double elev = cells[i].elevationMeters;
    totalArea += area;
    minElev = std::min(minElev, elev);
    maxElev = std::max(maxElev, elev);
    const int bin = std::clamp(static_cast<int>(std::floor((elev - minBin) / binSize)), 0, numBins - 1);
    if (elev >= 0.0)
    {
      landArea += area;
      landBins[bin] += area;
    }
    else
    {
      oceanBins[bin] += area;
      if (elev >= -200.0)
        shelfArea += area;
      if (elev >= -6000.0 && elev <= -3000.0)
        abyssalArea += area;
    }
  }

  int bestLand = -1, bestOcean = -1;
  for (int b = 0; b < numBins; ++b)
  {
    if (landBins[b] > 0.0 && (bestLand < 0 || landBins[b] > landBins[bestLand]))
      bestLand = b;
    if (oceanBins[b] > 0.0 && (bestOcean < 0 || oceanBins[b] > oceanBins[bestOcean]))
      bestOcean = b;
  }
  const double landMode = bestLand >= 0 ? minBin + (bestLand + 0.5) * binSize : 0.0;
  const double oceanMode = bestOcean >= 0 ? minBin + (bestOcean + 0.5) * binSize : 0.0;
  const double sep = (bestLand >= 0 && bestOcean >= 0) ? (landMode - oceanMode) : 0.0;

  return { landArea / totalArea, shelfArea / totalArea, abyssalArea / totalArea, landMode, oceanMode, sep, minElev, maxElev };
}

PlanetarySurface ComputeSurface(const Math::SurfaceGrid& grid, const ChunkIndex& chunks, const SurfaceParameters& params)
{
  params.Validate();
  const int n = grid.Size();
  const double radius = chunks.RadiusMeters();
  const double loadFactor = params.mantleDensityKgM3 / (params.mantleDensityKgM3 - params.waterDensityKgM3);
  const double zRef = params.ridgeCrustMeters * (params.mantleDensityKgM3 - 3000.0) / params.mantleDensityKgM3 + params.ridgeDepthMeters / loadFactor;

  std::vector<double> area(n), airElev(n), oceanFrac(n), crustalAge(n), thermalSub(n);
  double timeMyr = 0.0;
  double totalArea = 0.0;

  for (int i = 0; i < n; ++i)
  {
    const auto chunk = chunks.Generate(i);
    timeMyr = chunk.timeMyr;
    area[i] = chunk.areaM2;
    totalArea += area[i];

    Mixture kg = Mixture::Zero();
    double ageMassSum = 0.0;
    for (const auto& col : chunk.columns)
    {
      for (const auto& layer : col.crust)
      {
        kg += layer.kg;
        const double mass = layer.kg.sum();
        double layerAge = std::max(0.0, chunk.timeMyr - layer.depositedMyr);
        if (layer.depositedMyr == 0.0)
          layerAge += params.initialOceanAgeMyr;
        ageMassSum += mass * layerAge;
      }
    }
    const double totalMass = kg.sum();
    const double H = kg.dot(kSpecificVolume) / area[i];
    const double rhoC = H > 0.0 ? totalMass / (H * area[i]) : 3000.0;
    oceanFrac[i] = totalMass > 0.0 ? kg[2] / totalMass : 1.0;
    crustalAge[i] = totalMass > 0.0 ? ageMassSum / totalMass : 0.0;
    thermalSub[i] = oceanFrac[i] * ThermalSubsidenceGDH1(crustalAge[i], params);
    airElev[i] = H * (params.mantleDensityKgM3 - rhoC) / params.mantleDensityKgM3 - zRef - thermalSub[i] / loadFactor;
  }

  struct WindLink
  {
    int from;
    double weight;
  };
  std::vector<std::vector<WindLink>> upwind(n);
  std::vector<double> upwindSum(n, 0.0);
  for (const auto& edge : grid.Edges())
  {
    const Vec cA = grid.Center(edge.a);
    const Vec cB = grid.Center(edge.b);
    const Vec mid = (cA + cB).normalized();
    const Vec tangentVec = cB - cB.dot(mid) * mid;
    if (tangentVec.isZero(0))
      continue;
    const Vec tangent = tangentVec.normalized();
    const double v = ZonalWind(mid).dot(tangent) * edge.width;
    if (v > 0.0)
    {
      upwind[edge.b].push_back({ edge.a, v });
      upwindSum[edge.b] += v;
    }
    else if (v < 0.0)
    {
      upwind[edge.a].push_back({ edge.b, -v });
      upwindSum[edge.a] += -v;
    }
  }

  std::vector<double> elevRelSL(n), waterDepth(n), tempC(n), precip(n), ice(n), lat(n);
  for (int i = 0; i < n; ++i)
    lat[i] = std::asin(std::clamp(grid.Center(i).z(), -1.0, 1.0));

  auto evaluateClimate = [&](double seaLevel)
  {
    for (int i = 0; i < n; ++i)
    {
      if (airElev[i] >= seaLevel)
      {
        waterDepth[i] = 0.0;
        elevRelSL[i] = airElev[i] - seaLevel;
      }
      else
      {
        waterDepth[i] = loadFactor * (seaLevel - airElev[i]);
        elevRelSL[i] = -waterDepth[i];
      }
      const double sLat = std::sin(lat[i]);
      tempC[i] = params.equatorTempC - params.poleTempDropC * sLat * sLat - params.lapseRateCM * std::max(0.0, elevRelSL[i]);
    }

    std::vector<double> q(n), qNext(n);
    for (int i = 0; i < n; ++i)
      q[i] = SaturationMoisture(tempC[i]) * (waterDepth[i] > 0.0 ? 0.85 : 0.45);

    for (int iter = 0; iter < params.climateIterations; ++iter)
    {
      for (int i = 0; i < n; ++i)
      {
        double qIn = q[i], hUp = std::max(0.0, elevRelSL[i]);
        if (upwindSum[i] > 0.0)
        {
          double weightedQ = 0.0, weightedH = 0.0;
          for (const auto& link : upwind[i])
          {
            weightedQ += link.weight * q[link.from];
            weightedH += link.weight * std::max(0.0, elevRelSL[link.from]);
          }
          qIn = weightedQ / upwindSum[i];
          hUp = weightedH / upwindSum[i];
        }
        const double qs = SaturationMoisture(tempC[i]);
        if (waterDepth[i] > 0.0)
        {
          const double recharged = 0.65 * qIn + 0.35 * (0.9 * qs);
          const double excess = std::max(0.0, recharged - qs);
          precip[i] = params.basePrecipitationMYr * (0.45 * recharged + 0.55 * excess);
          qNext[i] = std::min(recharged, qs);
        }
        else
        {
          const double liftKm = std::max(0.0, elevRelSL[i] - hUp) / 1000.0;
          const double cond = std::max(0.0, qIn - qs) + params.orographicScale * 0.22 * liftKm * qIn;
          const double bg = 0.12 * qIn;
          const double loss = std::min(0.85 * qIn, cond + bg);
          precip[i] = params.basePrecipitationMYr * (loss / 0.25);
          qNext[i] = std::max(0.0, qIn - loss);
        }
      }
      q.swap(qNext);
    }

    double rawIceVolume = 0.0;
    for (int i = 0; i < n; ++i)
    {
      if (waterDepth[i] == 0.0 && tempC[i] < params.glacierTempThresholdC && precip[i] > 0.0 && params.glacierMaxMeters > 0.0)
      {
        const double coldFactor = (params.glacierTempThresholdC - tempC[i]) / 10.0;
        ice[i] = std::min(params.glacierMaxMeters, 900.0 * std::sqrt(std::max(0.0, precip[i] * coldFactor)));
      }
      else
        ice[i] = 0.0;
      rawIceVolume += area[i] * ice[i];
    }
    return rawIceVolume;
  };

  const double targetTotalWaterVolume = params.meanOceanDepthMeters * totalArea;
  double seaLevel = SolveSeaLevel(airElev, area, loadFactor, targetTotalWaterVolume);
  double rawIceVolume = evaluateClimate(seaLevel);

  double iceScale = 1.0;
  double iceVolume = 0.0;
  if (targetTotalWaterVolume > 0.0 && rawIceVolume > 0.0)
  {
    const double iceWaterEquiv = rawIceVolume * (params.iceDensityKgM3 / params.waterDensityKgM3);
    const double maxIceWater = 0.85 * targetTotalWaterVolume;
    if (iceWaterEquiv > maxIceWater)
      iceScale = maxIceWater / iceWaterEquiv;
    const double effectiveOceanTarget = targetTotalWaterVolume - iceWaterEquiv * iceScale;
    seaLevel = SolveSeaLevel(airElev, area, loadFactor, effectiveOceanTarget);
    rawIceVolume = evaluateClimate(seaLevel);
    const double adjustedWaterEquiv = rawIceVolume * (params.iceDensityKgM3 / params.waterDensityKgM3);
    if (adjustedWaterEquiv > maxIceWater)
      iceScale = maxIceWater / adjustedWaterEquiv;
    else
      iceScale = 1.0;
    for (int i = 0; i < n; ++i)
    {
      ice[i] *= iceScale;
      iceVolume += area[i] * ice[i];
    }
    // Re-solve exact ocean volume after final ice volume is fixed so ocean + ice water-equiv is exact.
    const double finalIceEquiv = iceVolume * (params.iceDensityKgM3 / params.waterDensityKgM3);
    seaLevel = SolveSeaLevel(airElev, area, loadFactor, std::max(0.0, targetTotalWaterVolume - finalIceEquiv));
    for (int i = 0; i < n; ++i)
    {
      if (airElev[i] >= seaLevel)
      {
        waterDepth[i] = 0.0;
        elevRelSL[i] = airElev[i] - seaLevel;
      }
      else
      {
        waterDepth[i] = loadFactor * (seaLevel - airElev[i]);
        elevRelSL[i] = -waterDepth[i];
      }
      const double sLat = std::sin(lat[i]);
      tempC[i] = params.equatorTempC - params.poleTempDropC * sLat * sLat - params.lapseRateCM * std::max(0.0, elevRelSL[i]);
    }
  }
  else
  {
    std::fill(ice.begin(), ice.end(), 0.0);
  }

  // Barnes et al. (2014) Priority-Flood depression filling and acyclic routing.
  struct HeapNode
  {
    double filled;
    int hops;
    int cell;
    bool operator>(const HeapNode& other) const
    {
      if (filled != other.filled)
        return filled > other.filled;
      if (hops != other.hops)
        return hops > other.hops;
      return cell > other.cell;
    }
  };

  std::priority_queue<HeapNode, std::vector<HeapNode>, std::greater<>> pq;
  std::vector<bool> visited(n, false);
  std::vector<double> filled(n), lakeDepth(n, 0.0), drainage(n, 0.0), discharge(n, 0.0);
  std::vector<int> downstream(n, -1), hops(n, 0);

  int oceanCells = 0;
  for (int i = 0; i < n; ++i)
  {
    if (waterDepth[i] > 0.0)
    {
      visited[i] = true;
      filled[i] = elevRelSL[i];
      pq.push({ filled[i], 0, i });
      ++oceanCells;
    }
  }
  if (oceanCells == 0)
  {
    int minCell = 0;
    for (int i = 1; i < n; ++i)
      if (elevRelSL[i] < elevRelSL[minCell])
        minCell = i;
    visited[minCell] = true;
    filled[minCell] = elevRelSL[minCell];
    pq.push({ filled[minCell], 0, minCell });
  }

  while (!pq.empty())
  {
    const auto top = pq.top();
    pq.pop();
    for (int nb : grid.Neighbors(top.cell))
    {
      if (visited[nb])
        continue;
      visited[nb] = true;
      downstream[nb] = top.cell;
      filled[nb] = std::max(elevRelSL[nb], top.filled);
      lakeDepth[nb] = filled[nb] - elevRelSL[nb];
      hops[nb] = top.hops + 1;
      pq.push({ filled[nb], hops[nb], nb });
    }
  }

  for (int i = 0; i < n; ++i)
  {
    if (waterDepth[i] > 0.0 || lakeDepth[i] > 0.0)
      continue;
    double bestSlope = 0.0;
    for (int nb : grid.Neighbors(i))
    {
      if (!(filled[nb] < filled[i]))
        continue;
      const double arc = std::atan2(grid.Center(i).cross(grid.Center(nb)).norm(), grid.Center(i).dot(grid.Center(nb)));
      if (!(arc > 0.0))
        continue;
      const double slope = (filled[i] - filled[nb]) / arc;
      if (slope > bestSlope)
      {
        bestSlope = slope;
        downstream[i] = nb;
      }
    }
  }

  std::vector<int> order(n);
  std::iota(order.begin(), order.end(), 0);
  std::ranges::sort(order,
                    [&](int a, int b)
                    {
                      if (filled[a] != filled[b])
                        return filled[a] > filled[b];
                      if (hops[a] != hops[b])
                        return hops[a] > hops[b];
                      return a > b;
                    });

  for (int i = 0; i < n; ++i)
  {
    if (waterDepth[i] == 0.0)
    {
      drainage[i] = area[i];
      discharge[i] = area[i] * precip[i] / kSecondsPerYr;
    }
  }
  for (int i : order)
  {
    if (waterDepth[i] > 0.0)
      continue;
    const int sink = downstream[i];
    if (sink >= 0)
    {
      drainage[sink] += drainage[i];
      discharge[sink] += discharge[i];
    }
  }

  PlanetarySurface result{};
  result.timeMyr = timeMyr;
  result.seaLevelMeters = seaLevel;
  result.iceVolumeM3 = iceVolume;
  result.cells.resize(n);

  double landArea = 0.0, oceanArea = 0.0, landElevSum = 0.0, oceanDepthSum = 0.0, precipSum = 0.0;
  for (int i = 0; i < n; ++i)
  {
    result.cells[i] = { airElev[i], elevRelSL[i], waterDepth[i], thermalSub[i], crustalAge[i], oceanFrac[i], tempC[i],
                        precip[i],  ice[i],       filled[i],     lakeDepth[i],  downstream[i], drainage[i],  discharge[i] };
    precipSum += area[i] * precip[i];
    if (waterDepth[i] > 0.0)
    {
      oceanArea += area[i];
      oceanDepthSum += area[i] * waterDepth[i];
    }
    else
    {
      landArea += area[i];
      landElevSum += area[i] * elevRelSL[i];
    }
  }
  result.oceanVolumeM3 = oceanDepthSum;
  result.landFraction = landArea / totalArea;
  result.meanLandElevationMeters = landArea > 0.0 ? landElevSum / landArea : 0.0;
  result.meanOceanDepthMeters = oceanArea > 0.0 ? oceanDepthSum / oceanArea : 0.0;
  result.meanPrecipitationMetersYr = precipSum / totalArea;
  result.hypsometry = EvaluateHypsometry(grid, result.cells, radius);
  return result;
}

PlanetarySurface ComputeSurface(const Math::SurfaceGrid& grid, const State& state, double radiusMeters, const SurfaceParameters& params)
{
  const ChunkIndex chunks(grid, state, radiusMeters);
  return ComputeSurface(grid, chunks, params);
}
} // namespace Derivia::Geo
