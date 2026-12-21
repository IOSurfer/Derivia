#include "Surface.hpp"
#include "DeriviaCore/Math/Calculus.hpp"
#include <Eigen/IterativeLinearSolvers>
#include <Eigen/Sparse>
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
constexpr double kOmegaRadS = 7.292115e-5;
constexpr double kAirDensityKgM3 = 1.225;
constexpr double kWindDragCoeff = 1.5e-3;
constexpr double kGyreDepthMeters = 400.0;
constexpr double kOmegaScaleMS = 0.02;

struct AtmosphericSample
{
  Vec surfaceWindMS;
  Vec upperWindMS;
  double verticalRawMS;
};

double SaturationMoisture(double tempC)
{
  const double t = std::clamp(tempC, -60.0, 60.0);
  return std::exp(17.67 * t / (t + 243.5)) / std::exp(17.67 * 15.0 / 258.5);
}

AtmosphericSample SampleAtmosphere(Vec center)
{
  const Math::TangentFrame frame = Math::LocalFrame(center);
  const double lat = std::asin(std::clamp(center.z(), -1.0, 1.0));
  const double absLat = std::abs(lat);
  const double signLat = lat >= 0.0 ? 1.0 : -1.0;
  constexpr double deg30 = std::numbers::pi / 6.0;
  constexpr double deg60 = std::numbers::pi / 3.0;
  constexpr double jetWidthRad = 12.0 * std::numbers::pi / 180.0;
  constexpr double polarJetLatRad = 56.0 * std::numbers::pi / 180.0;

  double uEast = 0.0, vNorth = 0.0;
  if (absLat < deg30)
  {
    uEast = -10.0 * std::cos(3.0 * absLat);
    vNorth = -3.0 * signLat * std::sin(6.0 * absLat);
  }
  else if (absLat < deg60)
  {
    const double u = (absLat - deg30) / deg30;
    uEast = 11.0 * std::sin(std::numbers::pi * u);
    vNorth = 2.6 * signLat * std::sin(std::numbers::pi * u);
  }
  else
  {
    const double u = (absLat - deg60) / deg30;
    uEast = -6.5 * std::sin(std::numbers::pi * u);
    vNorth = -2.0 * signLat * std::sin(std::numbers::pi * u);
  }

  const double subJet = 34.0 * std::exp(-std::pow((absLat - deg30) / jetWidthRad, 2));
  const double polarJet = 24.0 * std::exp(-std::pow((absLat - polarJetLatRad) / jetWidthRad, 2));
  const double uUpperEast = subJet + polarJet - 3.5 * std::cos(3.0 * absLat);
  const double vUpperNorth = -vNorth;

  // Cos(6*|lat|) captures ITCZ ascent (+), subtropical subsidence (-), subpolar ascent (+), polar subsidence (-).
  const double verticalRawMS = kOmegaScaleMS * std::cos(6.0 * absLat);
  return { uEast * frame.east + vNorth * frame.north, uUpperEast * frame.east + vUpperNorth * frame.north, verticalRawMS };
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
  if (!std::isfinite(oceanHeatTransport) || oceanHeatTransport < 0.0 || oceanHeatTransport > 10.0)
    throw std::invalid_argument("ocean_heat_transport");
  if (!std::isfinite(atmosphereHeatTransport) || atmosphereHeatTransport < 0.0 || atmosphereHeatTransport > 10.0)
    throw std::invalid_argument("atmosphere_heat_transport");
  if (!std::isfinite(subsidenceDryness) || subsidenceDryness < 0.0 || subsidenceDryness > 0.95)
    throw std::invalid_argument("subsidence_dryness");
  finiteNonNeg(subsidenceWarmingC, "subsidence_warming_c");
  if (!std::isfinite(rainShadowDryness) || rainShadowDryness < 0.0 || rainShadowDryness > 0.95)
    throw std::invalid_argument("rain_shadow_dryness");
  if (!std::isfinite(continentalityDecay) || continentalityDecay < 0.0 || continentalityDecay > 0.90)
    throw std::invalid_argument("continentality_decay");
  if (!std::isfinite(tectonicReliefScale) || tectonicReliefScale < 0.0 || tectonicReliefScale > 3.0)
    throw std::invalid_argument("tectonic_relief_scale");
  if (!std::isfinite(stommelBoundaryFraction) || stommelBoundaryFraction < 0.02 || stommelBoundaryFraction > 0.40)
    throw std::invalid_argument("stommel_boundary_fraction");
}

SurfaceParameters SurfaceParameters::GeologicalCoarse()
{
  SurfaceParameters params;
  params.climateIterations = 12;
  params.stommelBoundaryFraction = 0.12;
  return params;
}

SurfaceParameters SurfaceParameters::RegionalFine()
{
  SurfaceParameters params;
  params.climateIterations = 40;
  params.stommelBoundaryFraction = 0.05;
  return params;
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
  std::vector<int> plateId(n, 0);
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
    double bestPlateArea = -1.0;
    int domPlate = 0;
    for (const auto& col : chunk.columns)
    {
      if (col.areaM2 > bestPlateArea)
      {
        bestPlateArea = col.areaM2;
        domPlate = col.plate;
      }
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
    plateId[i] = domPlate;
    const double totalMass = kg.sum();
    const double H = kg.dot(kSpecificVolume) / area[i];
    const double rhoC = H > 0.0 ? totalMass / (H * area[i]) : 3000.0;
    oceanFrac[i] = totalMass > 0.0 ? kg[2] / totalMass : 1.0;
    crustalAge[i] = totalMass > 0.0 ? ageMassSum / totalMass : 0.0;
    thermalSub[i] = oceanFrac[i] * ThermalSubsidenceGDH1(crustalAge[i], params);
    airElev[i] = H * (params.mantleDensityKgM3 - rhoC) / params.mantleDensityKgM3 - zRef - thermalSub[i] / loadFactor;
  }

  // Extract resolution-independent plate-boundary tectonic geomorphology:
  // linear cordilleras & collision belts, foreland basins, deep subduction trenches,
  // volcanic island arcs, mid-ocean ridges with axial rifts, continental rifts,
  // transform fracture zones, and asymmetric active vs wide passive continental shelves.
  std::vector<double> convStrength(n, 0.0), divStrength(n, 0.0), transStrength(n, 0.0);
  std::vector<double> trenchStrength(n, 0.0), passiveMarginScore(n, 0.0);
  std::vector<Vec> tectonicStrike(n, Vec::Zero()), tectonicMotion(n, Vec::Zero());
  {
    const auto& snapOmega = chunks.Snapshot().omega;
    const int nPlates = static_cast<int>(snapOmega.size());

    struct BoundarySeed
    {
      int cell = -1;
      double intensity = 0.0;
      Vec strike = Vec::Zero();
      Vec motion = Vec::Zero();
      int kind = 0; // 1=cordillera, 2=trench, 3=island_arc, 4=mid_ocean_ridge, 5=cont_rift, 6=transform
    };

    std::vector<BoundarySeed> convSeeds, divSeeds, transSeeds;
    std::vector<int> trenchCells, arcCells, riftCells, ridgeCells, passiveCoastOceanCells;
    std::vector<double> seedCord(n, 0.0), seedTrench(n, 0.0), seedArc(n, 0.0), seedRidge(n, 0.0), seedRift(n, 0.0), seedTrans(n, 0.0);

    for (const auto& edge : grid.Edges())
    {
      const int a = edge.a;
      const int b = edge.b;
      const int pA = plateId[a];
      const int pB = plateId[b];
      if (pA == pB || pA < 0 || pB < 0 || pA >= nPlates || pB >= nPlates)
        continue;
      const Vec cA = grid.Center(a);
      const Vec cB = grid.Center(b);
      Vec mid = cA + cB;
      Vec diff = cB - cA;
      if (mid.squaredNorm() < 1e-12 || diff.squaredNorm() < 1e-12)
        continue;
      mid.normalize();
      const Vec axis = (diff - diff.dot(mid) * mid).normalized();
      const Vec tangent = mid.cross(axis).normalized();
      // Relative velocity in cm/yr (omega in rad/Myr -> v in m/Myr -> / 10000 = cm/yr)
      const Vec vRel = (snapOmega[pB] - snapOmega[pA]).cross(mid) * (radius / 10000.0);
      const double vOpen = vRel.dot(axis);
      const double vSlip = std::abs(vRel.dot(tangent));
      const bool contA = oceanFrac[a] < 0.50;
      const bool contB = oceanFrac[b] < 0.50;

      if (-vOpen > 0.30 * vSlip && -vOpen > 0.15)
      {
        const double inten = std::clamp(-vOpen / 5.5, 0.30, 1.45);
        if (contA && contB)
        {
          // Continent-continent collision (Himalayan-Alpine orogeny)
          seedCord[a] = std::max(seedCord[a], inten * 1.25);
          seedCord[b] = std::max(seedCord[b], inten * 1.25);
          convSeeds.push_back({ a, inten * 1.25, tangent, axis, 1 });
          convSeeds.push_back({ b, inten * 1.25, tangent, axis, 1 });
        }
        else if (contA != contB)
        {
          // Continent-ocean subduction (Andean cordillera + deep trench)
          const int cCell = contA ? a : b;
          const int oCell = contA ? b : a;
          seedCord[cCell] = std::max(seedCord[cCell], inten);
          seedTrench[oCell] = std::max(seedTrench[oCell], inten);
          convSeeds.push_back({ cCell, inten, tangent, axis, 1 });
          convSeeds.push_back({ oCell, inten, tangent, axis, 2 });
        }
        else
        {
          // Ocean-ocean subduction (trench on older plate + volcanic island arc on overriding plate)
          const int trenchC = (crustalAge[a] >= crustalAge[b]) ? a : b;
          const int arcC = (trenchC == a) ? b : a;
          seedTrench[trenchC] = std::max(seedTrench[trenchC], inten * 0.95);
          seedArc[arcC] = std::max(seedArc[arcC], inten);
          convSeeds.push_back({ trenchC, inten * 0.95, tangent, axis, 2 });
          convSeeds.push_back({ arcC, inten, tangent, axis, 3 });
        }
      }
      else if (vOpen > 0.30 * vSlip && vOpen > 0.15)
      {
        const double inten = std::clamp(vOpen / 5.5, 0.30, 1.40);
        if (contA && contB)
        {
          seedRift[a] = std::max(seedRift[a], inten);
          seedRift[b] = std::max(seedRift[b], inten);
          divSeeds.push_back({ a, inten, tangent, axis, 5 });
          divSeeds.push_back({ b, inten, tangent, axis, 5 });
        }
        else
        {
          seedRidge[a] = std::max(seedRidge[a], inten);
          seedRidge[b] = std::max(seedRidge[b], inten);
          divSeeds.push_back({ a, inten, tangent, axis, 4 });
          divSeeds.push_back({ b, inten, tangent, axis, 4 });
        }
      }
      else if (vSlip > 0.35)
      {
        const double inten = std::clamp(vSlip / 6.0, 0.25, 1.20);
        seedTrans[a] = std::max(seedTrans[a], inten);
        seedTrans[b] = std::max(seedTrans[b], inten);
        transSeeds.push_back({ a, inten, tangent, axis, 6 });
        transSeeds.push_back({ b, inten, tangent, axis, 6 });
      }
    }

    struct BfsNode
    {
      double dist;
      int cell;
      bool operator>(const BfsNode& o) const { return dist > o.dist; }
    };

    auto propagateField = [&](const std::vector<BoundarySeed>& seeds,
                              double maxRad,
                              std::vector<double>& outDist,
                              std::vector<double>& outInten,
                              std::vector<int>& outKind,
                              std::vector<Vec>& outStrike,
                              std::vector<Vec>& outMotion)
    {
      outDist.assign(n, 1.0e9);
      outInten.assign(n, 0.0);
      outKind.assign(n, 0);
      outStrike.assign(n, Vec::Zero());
      outMotion.assign(n, Vec::Zero());
      std::priority_queue<BfsNode, std::vector<BfsNode>, std::greater<BfsNode>> pq;
      for (const auto& s : seeds)
      {
        if (s.intensity > outInten[s.cell])
        {
          outDist[s.cell] = 0.0;
          outInten[s.cell] = s.intensity;
          outKind[s.cell] = s.kind;
          outStrike[s.cell] = s.strike;
          outMotion[s.cell] = s.motion;
          pq.push({ 0.0, s.cell });
        }
      }
      while (!pq.empty())
      {
        const auto [d, u] = pq.top();
        pq.pop();
        if (d > outDist[u] + 1e-12 || d >= maxRad)
          continue;
        for (int nb : grid.Neighbors(u))
        {
          const double stepArc = std::acos(std::clamp(grid.Center(u).dot(grid.Center(nb)), -1.0, 1.0));
          const double nd = d + stepArc;
          if (nd < maxRad && nd + 1e-12 < outDist[nb])
          {
            outDist[nb] = nd;
            outInten[nb] = outInten[u];
            outKind[nb] = outKind[u];
            outStrike[nb] = outStrike[u];
            outMotion[nb] = outMotion[u];
            pq.push({ nd, nb });
          }
        }
      }
    };

    std::vector<double> cDist, cInten, dDist, dInten, tDist, tInten;
    std::vector<int> cKind, dKind, tKind;
    std::vector<Vec> cStrike, cMotion, dStrike, dMotion, tStrike, tMotion;

    propagateField(convSeeds, 0.145, cDist, cInten, cKind, cStrike, cMotion);
    propagateField(divSeeds, 0.135, dDist, dInten, dKind, dStrike, dMotion);
    propagateField(transSeeds, 0.075, tDist, tInten, tKind, tStrike, tMotion);

    // Passive continental shelf propagation: offshore cells adjacent to continental crust NOT near active subduction
    std::vector<double> passiveDist(n, 1.0e9);
    {
      std::priority_queue<BfsNode, std::vector<BfsNode>, std::greater<BfsNode>> pq;
      for (const auto& edge : grid.Edges())
      {
        const bool contA = oceanFrac[edge.a] < 0.50;
        const bool contB = oceanFrac[edge.b] < 0.50;
        if (contA == contB)
          continue;
        const int oCell = contA ? edge.b : edge.a;
        const int cCell = contA ? edge.a : edge.b;
        // Same plate & away from convergent subduction => passive margin!
        if (plateId[oCell] == plateId[cCell] && cDist[oCell] > 0.045)
        {
          if (passiveDist[oCell] > 0.0)
          {
            passiveDist[oCell] = 0.0;
            pq.push({ 0.0, oCell });
          }
        }
      }
      const double maxShelfRad = 0.078; // ~500 km wide passive continental shelf
      while (!pq.empty())
      {
        const auto [d, u] = pq.top();
        pq.pop();
        if (d > passiveDist[u] + 1e-12 || d >= maxShelfRad)
          continue;
        for (int nb : grid.Neighbors(u))
        {
          if (oceanFrac[nb] < 0.50 || cDist[nb] < 0.032)
            continue;
          const double stepArc = std::acos(std::clamp(grid.Center(u).dot(grid.Center(nb)), -1.0, 1.0));
          const double nd = d + stepArc;
          if (nd < maxShelfRad && nd + 1e-12 < passiveDist[nb])
          {
            passiveDist[nb] = nd;
            pq.push({ nd, nb });
          }
        }
      }
    }

    const double reliefScale = params.tectonicReliefScale * std::clamp((static_cast<double>(n) - 100.0) / 800.0, 0.35, 1.0);
    const double meanCellArc = std::sqrt(4.0 * std::numbers::pi / static_cast<double>(std::max(1, n)));
    // Keep tectonic belts physically narrow (~150-320 km) across L2..L7 without bloating coarse grids.
    const double wScale = std::clamp(meanCellArc / 0.045, 0.85, 1.50);

    std::vector<double> deltaElevArr(n, 0.0);
    double contDeltaSum = 0.0, contAreaSum = 0.0;
    double oceanDeltaSum = 0.0, oceanAreaSum = 0.0;

    for (int i = 0; i < n; ++i)
    {
      const double cs = (cDist[i] < 0.145) ? std::clamp(cInten[i] * std::exp(-cDist[i] / (0.036 * wScale)), 0.0, 1.0) : 0.0;
      const double ds = (dDist[i] < 0.135) ? std::clamp(dInten[i] * std::exp(-dDist[i] / (0.044 * wScale)), 0.0, 1.0) : 0.0;
      const double ts = (tDist[i] < 0.075) ? std::clamp(tInten[i] * std::exp(-tDist[i] / (0.022 * wScale)), 0.0, 1.0) : 0.0;
      convStrength[i] = cs;
      divStrength[i] = ds;
      transStrength[i] = ts;
      if (passiveDist[i] < 0.078)
        passiveMarginScore[i] = std::clamp(std::exp(-passiveDist[i] / (0.036 * wScale)), 0.0, 1.0);

      // Select dominant tectonic strike & relative motion vector for downstream anisotropic sculpting
      if (cs >= ds && cs >= ts && cs > 0.01)
      {
        tectonicStrike[i] = cStrike[i];
        tectonicMotion[i] = cMotion[i];
      }
      else if (ds >= ts && ds > 0.01)
      {
        tectonicStrike[i] = dStrike[i];
        tectonicMotion[i] = dMotion[i];
      }
      else if (ts > 0.01)
      {
        tectonicStrike[i] = tStrike[i];
        tectonicMotion[i] = tMotion[i];
      }

      if (reliefScale <= 0.0)
        continue;

      double deltaElev = 0.0;
      const bool isCont = oceanFrac[i] < 0.50;

      // 1) Convergent margins: Narrow Andean/Himalayan Cordilleras + Foreland basins + Deep trenches + Island arcs
      if (cDist[i] < 0.145)
      {
        const double d = cDist[i];
        const double inten = cInten[i];
        if (isCont && cKind[i] == 1)
        {
          // Sharp linear cordillera belt (~120-260 km wide) with depressed foreland basin behind
          const double peakArc = 0.018 * wScale;
          const double beltW = 0.020 * wScale;
          const double ridgeEnv = std::exp(-std::pow((d - peakArc) / beltW, 2));
          const double sutureEnv = std::exp(-std::pow(d / (0.012 * wScale), 2));
          const double forelandArc = 0.068 * wScale;
          const double forelandEnv = std::exp(-std::pow((d - forelandArc) / (0.028 * wScale), 2));
          deltaElev += inten * (1750.0 * ridgeEnv + 600.0 * sutureEnv - 360.0 * forelandEnv);
        }
        else if (!isCont && cKind[i] == 2)
        {
          // Continuous, sweeping deep subduction trench along the oceanic subduction boundary
          const double trEnv = std::exp(-std::pow(d / (0.025 * wScale), 2));
          trenchStrength[i] = std::clamp(inten * trEnv, 0.0, 1.0);
          deltaElev -= inten * 2450.0 * trEnv / loadFactor;
        }
        else if (!isCont && cKind[i] == 3)
        {
          // Volcanic island arc chain ~130 km behind ocean-ocean trench (with beaded along-strike spacing)
          const double arcPeak = 0.022 * wScale;
          const double arcEnv = std::exp(-std::pow((d - arcPeak) / (0.014 * wScale), 2));
          const Vec p = grid.Center(i);
          const double bead = 0.55 + 0.45 * std::sin(p.dot(cStrike[i]) * 58.0 + p.z() * 19.0);
          deltaElev += inten * 2350.0 * arcEnv * bead / loadFactor;
        }
      }

      // 2) Divergent margins: Mid-Ocean Ridges (with central axial rift) & Continental Rifts
      if (dDist[i] < 0.135)
      {
        const double d = dDist[i];
        const double inten = dInten[i];
        if (!isCont && dKind[i] == 4)
        {
          const double ridgeBroad = std::exp(-d / (0.044 * wScale));
          const double axialRift = std::exp(-std::pow(d / (0.009 * wScale), 2));
          deltaElev += inten * (1250.0 * ridgeBroad - 360.0 * axialRift) / loadFactor;
        }
        else if (isCont && dKind[i] == 5)
        {
          // Red-Sea / East-African linear rift valley + uplifted rift shoulders
          const double trough = std::exp(-std::pow(d / (0.015 * wScale), 2));
          const double shoulder = std::exp(-std::pow((d - 0.032 * wScale) / (0.016 * wScale), 2));
          deltaElev += inten * (-1150.0 * trough + 420.0 * shoulder);
        }
      }

      // 3) Asymmetric passive continental shelves (wide gently-sloping shallow seas off passive coasts)
      if (!isCont && passiveMarginScore[i] > 0.05 && trenchStrength[i] < 0.10)
      {
        const double shelfLift = passiveMarginScore[i] * passiveMarginScore[i] * 820.0 / loadFactor;
        deltaElev += shelfLift;
      }

      deltaElevArr[i] = deltaElev * reliefScale;
      if (isCont)
      {
        contDeltaSum += area[i] * deltaElevArr[i];
        contAreaSum += area[i];
      }
      else
      {
        oceanDeltaSum += area[i] * deltaElevArr[i];
        oceanAreaSum += area[i];
      }
    }

    // Zero-mean isostatic redistribution per crustal domain preserves broad cratonic lowlands and global sea-level balance.
    if (reliefScale > 0.0)
    {
      const double meanCont = contAreaSum > 0.0 ? (contDeltaSum / contAreaSum) : 0.0;
      const double meanOcean = oceanAreaSum > 0.0 ? (oceanDeltaSum / oceanAreaSum) : 0.0;
      for (int i = 0; i < n; ++i)
      {
        const bool isCont = oceanFrac[i] < 0.50;
        airElev[i] += deltaElevArr[i] - (isCont ? meanCont : meanOcean);
      }
    }
  }

  struct NeighborLink
  {
    int cell;
    double width;
    double distance;
  };
  struct AdvectLink
  {
    int from;
    double inflowRate;
  };

  std::vector<Vec> surfaceWind(n), upperWind(n);
  std::vector<double> verticalWind(n, 0.0), windCurl(n, 0.0), seaLevelPressureHPa(n, 1013.25), surfacePressureHPa(n, 1013.25);
  double verticalMean = 0.0;
  for (int i = 0; i < n; ++i)
  {
    const auto atm = SampleAtmosphere(grid.Center(i));
    surfaceWind[i] = atm.surfaceWindMS;
    upperWind[i] = atm.upperWindMS;
    verticalWind[i] = atm.verticalRawMS;
    verticalMean += area[i] * atm.verticalRawMS;
  }
  if (totalArea > 0.0)
  {
    verticalMean /= totalArea;
    for (int i = 0; i < n; ++i)
      verticalWind[i] -= verticalMean;
  }

  std::vector<std::vector<NeighborLink>> adj(n);
  std::vector<std::vector<AdvectLink>> upwind(n);
  std::vector<double> upwindSum(n, 0.0);
  for (const auto& edge : grid.Edges())
  {
    adj[edge.a].push_back({ edge.b, edge.width, edge.distance });
    adj[edge.b].push_back({ edge.a, edge.width, edge.distance });
  }

  std::vector<double> elevRelSL(n), waterDepth(n), radTemp(n), tempC(n), tempAnomaly(n), oceanPsi(n, 0.0), precip(n), ice(n), lat(n), lon(n);
  std::vector<Vec> oceanCurrent(n, Vec::Zero());
  for (int i = 0; i < n; ++i)
  {
    const Vec c = grid.Center(i);
    lat[i] = std::asin(std::clamp(c.z(), -1.0, 1.0));
    lon[i] = std::atan2(c.y(), c.x());
  }

  std::vector<double> pPrev(n, 1013.25);
  std::vector<double> psiPrev(n, 0.0);
  auto updatePressureAndWind = [&]()
  {
    // Solve symmetric finite-volume screened Poisson (A - L_p^2 div grad) p_SL = A * p_target
    // blending zonal bands with Rodwell-Hoskins land-sea forcing.
    constexpr double deg30 = std::numbers::pi / 6.0;
    constexpr double deg60 = std::numbers::pi / 3.0;
    constexpr double lpSq = 0.24 * 0.24;
    std::vector<Eigen::Triplet<double>> pTriplets;
    pTriplets.reserve(static_cast<size_t>(n) * 7);
    Eigen::VectorXd pRhs = Eigen::VectorXd::Zero(n);

    for (int i = 0; i < n; ++i)
    {
      const double absLat = std::abs(lat[i]);
      const double pZonal = 1013.25 - 7.5 * std::cos(6.0 * absLat) - 3.5 * std::cos(2.0 * absLat) + 2.0 * std::sin(absLat) * std::sin(absLat);
      const double subtropBand = std::exp(-std::pow((absLat - deg30) / (18.0 * std::numbers::pi / 180.0), 2));
      const double subpolBand = std::exp(-std::pow((absLat - deg60) / (16.0 * std::numbers::pi / 180.0), 2));
      double pForcing = 0.0;
      if (waterDepth[i] > 0.0)
      {
        pForcing += 10.5 * subtropBand * (1.0 + 0.35 * std::sin(2.0 * lon[i] + 0.6));
        pForcing -= 6.0 * subpolBand * (1.0 + 0.25 * std::cos(2.0 * lon[i]));
      }
      else
      {
        pForcing -= 8.5 * std::cos(1.35 * absLat);
        pForcing += 6.5 * std::clamp((absLat - 0.90) / 0.45, 0.0, 1.0);
        if (elevRelSL[i] > 1200.0)
          pForcing -= 4.5 * std::clamp((elevRelSL[i] - 1200.0) / 2500.0, 0.0, 1.0);
      }
      const double solidAngle = grid.SolidAngle(i);
      pRhs[i] = solidAngle * (pZonal + pForcing);

      double diag = solidAngle;
      for (const auto& nb : adj[i])
      {
        const double coeff = lpSq * nb.width / nb.distance;
        diag += coeff;
        pTriplets.emplace_back(i, nb.cell, -coeff);
      }
      pTriplets.emplace_back(i, i, diag);
    }

    Eigen::SparseMatrix<double> pMat(n, n);
    pMat.setFromTriplets(pTriplets.begin(), pTriplets.end());
    Eigen::ConjugateGradient<Eigen::SparseMatrix<double>, Eigen::Lower | Eigen::Upper> pSolver;
    pSolver.setTolerance(1.0e-6);
    pSolver.setMaxIterations(std::max(160, static_cast<int>(std::sqrt(static_cast<double>(n)) * 4.5)));
    pSolver.compute(pMat);
    if (pSolver.info() == Eigen::Success)
    {
      Eigen::VectorXd pGuess = Eigen::Map<const Eigen::VectorXd>(pPrev.data(), n);
      const Eigen::VectorXd pSol = pSolver.solveWithGuess(pRhs, pGuess);
      if ((pSolver.info() == Eigen::Success || pSolver.error() < 1.0e-2) && pSol.allFinite())
      {
        for (int i = 0; i < n; ++i)
          seaLevelPressureHPa[i] = pPrev[i] = pSol[i];
      }
    }

    constexpr double kEkmanFriction = 3.2e-5;
    for (int i = 0; i < n; ++i)
    {
      const Vec cI = grid.Center(i);
      const Math::TangentFrame frame = Math::LocalFrame(cI);
      double xx = 0.0, xy = 0.0, yy = 0.0, bx = 0.0, by = 0.0;
      for (const auto& nb : adj[i])
      {
        const Vec dc = (grid.Center(nb.cell) - cI) * radius;
        const double dx = dc.dot(frame.east);
        const double dy = dc.dot(frame.north);
        const double dist2 = dx * dx + dy * dy;
        if (!(dist2 > 0.0))
          continue;
        const double w = 1.0 / dist2;
        const double dP = (seaLevelPressureHPa[nb.cell] - seaLevelPressureHPa[i]) * 100.0;
        xx += w * dx * dx;
        xy += w * dx * dy;
        yy += w * dy * dy;
        bx += w * dx * dP;
        by += w * dy * dP;
      }
      double gx = 0.0, gy = 0.0;
      const double det = xx * yy - xy * xy;
      if (det > 1e-24 * (xx + yy + 1.0))
      {
        gx = (yy * bx - xy * by) / det;
        gy = (xx * by - xy * bx) / det;
      }
      const double f = 2.0 * kOmegaRadS * std::sin(lat[i]);
      const double denom = kAirDensityKgM3 * (f * f + kEkmanFriction * kEkmanFriction);
      double uEk = (-kEkmanFriction * gx - f * gy) / denom;
      double vEk = (f * gx - kEkmanFriction * gy) / denom;
      const double ekSpd = std::hypot(uEk, vEk);
      if (ekSpd > 22.0)
      {
        uEk *= 22.0 / ekSpd;
        vEk *= 22.0 / ekSpd;
      }

      const auto atm = SampleAtmosphere(cI);
      const double baseE = atm.surfaceWindMS.dot(frame.east);
      const double baseN = atm.surfaceWindMS.dot(frame.north);
      const double uE = 0.80 * uEk + 0.20 * baseE;
      const double vN = 0.80 * vEk + 0.20 * baseN;
      surfaceWind[i] = uE * frame.east + vN * frame.north;
      const double uUpE = atm.upperWindMS.dot(frame.east);
      upperWind[i] = uUpE * frame.east - vN * frame.north;
      surfacePressureHPa[i] = seaLevelPressureHPa[i] * std::exp(-std::max(0.0, elevRelSL[i]) / 8400.0);
    }

    std::fill(windCurl.begin(), windCurl.end(), 0.0);
    for (int i = 0; i < n; ++i)
    {
      upwind[i].clear();
      upwindSum[i] = 0.0;
    }
    for (const auto& edge : grid.Edges())
    {
      const Vec cA = grid.Center(edge.a);
      const Vec cB = grid.Center(edge.b);
      const Vec mid = (cA + cB).normalized();
      const Vec uMid = 0.5 * (surfaceWind[edge.a] + surfaceWind[edge.b]);
      const Vec tau = (kAirDensityKgM3 * kWindDragCoeff * uMid.norm()) * uMid;
      const Vec dVec = edge.end - edge.start;
      const double orientA = (edge.start - cA).cross(edge.end - cA).dot(cA) >= 0.0 ? 1.0 : -1.0;
      const double circ = orientA * tau.dot(dVec) * radius;
      windCurl[edge.a] += circ;
      windCurl[edge.b] -= circ;

      const Vec tangentVec = cB - cB.dot(mid) * mid;
      if (tangentVec.isZero(0))
        continue;
      const double v = uMid.dot(tangentVec.normalized()) * edge.width * radius;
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
    for (int i = 0; i < n; ++i)
      windCurl[i] = area[i] > 0.0 ? windCurl[i] / area[i] : 0.0;
  };

  auto solveOceanGyres = [&]()
  {
    std::fill(oceanPsi.begin(), oceanPsi.end(), 0.0);
    std::fill(oceanCurrent.begin(), oceanCurrent.end(), Vec::Zero());
    int oceanCount = 0;
    for (double wd : waterDepth)
      if (wd > 0.0)
        ++oceanCount;
    if (oceanCount == 0)
      return;

    const double deltaS = params.stommelBoundaryFraction;
    const double rhsScale = -(1.0e-6 * radius * radius) / (2.0 * kOmegaRadS * std::max(1.0, params.waterDensityKgM3));

    std::vector<Eigen::Triplet<double>> triplets;
    triplets.reserve(static_cast<size_t>(n) * 8);
    Eigen::VectorXd rhs = Eigen::VectorXd::Zero(n);

    for (int i = 0; i < n; ++i)
    {
      if (waterDepth[i] <= 0.0)
      {
        triplets.emplace_back(i, i, 1.0);
        continue;
      }

      const Vec cI = grid.Center(i);
      const Math::TangentFrame frame = Math::LocalFrame(cI);
      const double solidAngle = grid.SolidAngle(i);
      const double cosLat = std::max(0.05, std::hypot(cI.x(), cI.y()));
      double diag = oceanCount == n ? 0.05 : 1.0e-4;

      double denomX = 0.0;
      std::vector<std::pair<int, double>> eastTerms;
      eastTerms.reserve(adj[i].size());
      for (const auto& nb : adj[i])
      {
        const Vec dc = grid.Center(nb.cell) - cI;
        const double dx = dc.dot(frame.east);
        const Vec dir = dc - dc.dot(cI) * cI;
        const double dNorm = dir.norm();
        const double eComp = dNorm > 0.0 ? dir.dot(frame.east) / dNorm : 0.0;
        if (eComp > 0.0 && dx > 0.0)
        {
          const double w = eComp * nb.width;
          eastTerms.emplace_back(nb.cell, w);
          denomX += w * dx;
        }
        const double diffCoeff = 0.18 * deltaS * nb.width / (solidAngle * nb.distance);
        diag += diffCoeff;
        if (waterDepth[nb.cell] > 0.0)
          triplets.emplace_back(i, nb.cell, -diffCoeff);
      }
      if (denomX > 0.0)
      {
        for (const auto& et : eastTerms)
        {
          const double betaCoeff = cosLat * (et.second / denomX);
          diag += betaCoeff;
          if (waterDepth[et.first] > 0.0)
            triplets.emplace_back(i, et.first, -betaCoeff);
        }
      }
      triplets.emplace_back(i, i, diag);
      rhs[i] = rhsScale * windCurl[i];
    }

    Eigen::SparseMatrix<double> mat(n, n);
    mat.setFromTriplets(triplets.begin(), triplets.end());
    Eigen::BiCGSTAB<Eigen::SparseMatrix<double>> solver;
    solver.setTolerance(1.0e-6);
    solver.setMaxIterations(std::max(260, static_cast<int>(std::sqrt(static_cast<double>(n)) * 7.5)));
    solver.compute(mat);
    if (solver.info() != Eigen::Success)
      throw std::runtime_error("Stommel ocean streamfunction decomposition failed");
    Eigen::VectorXd psiGuess = Eigen::Map<const Eigen::VectorXd>(psiPrev.data(), n);
    const Eigen::VectorXd sol = solver.solveWithGuess(rhs, psiGuess);
    if ((solver.info() != Eigen::Success && solver.error() > 5.0e-2) || !sol.allFinite())
      throw std::runtime_error("Stommel ocean streamfunction solve failed");

    for (int i = 0; i < n; ++i)
      if (waterDepth[i] > 0.0)
        oceanPsi[i] = psiPrev[i] = sol[i];

    // Precompute western/eastern basin boundary proximity for thermohaline overturning (THC).
    std::vector<double> westWt(n, 0.0), eastWt(n, 0.0);
    if (params.oceanHeatTransport > 0.0)
    {
      for (int i = 0; i < n; ++i)
      {
        if (waterDepth[i] <= 0.0)
          continue;
        const Vec cI = grid.Center(i);
        const Math::TangentFrame frame = Math::LocalFrame(cI);
        for (const auto& nb : adj[i])
        {
          if (waterDepth[nb.cell] > 0.0)
            continue;
          const double eComp = (grid.Center(nb.cell) - cI).dot(frame.east);
          if (eComp < 0.0)
            westWt[i] = 1.0;
          else if (eComp > 0.0)
            eastWt[i] = 1.0;
        }
      }
      for (int hop = 0; hop < 3; ++hop)
      {
        std::vector<double> nw = westWt, ne = eastWt;
        for (int i = 0; i < n; ++i)
        {
          if (waterDepth[i] <= 0.0)
            continue;
          for (const auto& nb : adj[i])
          {
            if (waterDepth[nb.cell] > 0.0)
            {
              nw[i] = std::max(nw[i], 0.62 * westWt[nb.cell]);
              ne[i] = std::max(ne[i], 0.62 * eastWt[nb.cell]);
            }
          }
        }
        westWt.swap(nw);
        eastWt.swap(ne);
      }
    }

    for (int i = 0; i < n; ++i)
    {
      if (waterDepth[i] <= 0.0)
        continue;
      const Vec cI = grid.Center(i);
      const Math::TangentFrame frame = Math::LocalFrame(cI);
      double xx = 0.0, xy = 0.0, yy = 0.0, bx = 0.0, by = 0.0;
      for (const auto& nb : adj[i])
      {
        const Vec dc = (grid.Center(nb.cell) - cI) * radius;
        const double dx = dc.dot(frame.east);
        const double dy = dc.dot(frame.north);
        const double dist2 = dx * dx + dy * dy;
        if (!(dist2 > 0.0))
          continue;
        const double w = 1.0 / dist2;
        const double dPsiM3S = (oceanPsi[nb.cell] - oceanPsi[i]) * 1.0e6;
        xx += w * dx * dx;
        xy += w * dx * dy;
        yy += w * dy * dy;
        bx += w * dx * dPsiM3S;
        by += w * dy * dPsiM3S;
      }
      Vec u = Vec::Zero();
      const double det = xx * yy - xy * xy;
      if (det > 1e-24 * (xx + yy + 1.0))
      {
        const double gx = (yy * bx - xy * by) / det;
        const double gy = (xx * by - xy * bx) / det;
        u = (-gy * frame.east + gx * frame.north) / kGyreDepthMeters;
      }
      if (params.oceanHeatTransport > 0.0)
      {
        // Baroclinic meridional thermohaline overturning: warm poleward western flank, cool equatorward eastern return.
        const double absLat = std::abs(lat[i]);
        const double signLat = lat[i] >= 0.0 ? 1.0 : -1.0;
        const double thcEnvelope = std::sin(std::clamp(2.2 * absLat, 0.0, std::numbers::pi));
        const double vThc = signLat * ((0.18 * westWt[i] + 0.03) - 0.14 * eastWt[i]) * thcEnvelope;
        u += vThc * frame.north;
      }
      const double spd = u.norm();
      if (spd > 2.5)
        u *= 2.5 / spd;
      oceanCurrent[i] = u;
    }
  };

  auto updateThermalField = [&](double seaLevel)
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
      radTemp[i] = params.equatorTempC - params.poleTempDropC * sLat * sLat - params.lapseRateCM * std::max(0.0, elevRelSL[i]);
    }

    updatePressureAndWind();
    solveOceanGyres();

    if (params.oceanHeatTransport == 0.0 && params.atmosphereHeatTransport == 0.0 && params.subsidenceWarmingC == 0.0)
    {
      tempC = radTemp;
      std::fill(tempAnomaly.begin(), tempAnomaly.end(), 0.0);
      return;
    }

    std::vector<double> sst = radTemp;
    if (params.oceanHeatTransport > 0.0)
    {
      std::vector<std::vector<AdvectLink>> oceanUpwind(n);
      for (const auto& edge : grid.Edges())
      {
        if (waterDepth[edge.a] <= 0.0 || waterDepth[edge.b] <= 0.0)
          continue;
        const Vec cA = grid.Center(edge.a);
        const Vec cB = grid.Center(edge.b);
        const Vec mid = (cA + cB).normalized();
        const Vec tVec = cB - cB.dot(mid) * mid;
        if (tVec.isZero(0))
          continue;
        const Vec uMid = 0.5 * (oceanCurrent[edge.a] + oceanCurrent[edge.b]);
        const double flux = uMid.dot(tVec.normalized()) * edge.width * radius;
        if (flux > 0.0)
          oceanUpwind[edge.b].push_back({ edge.a, flux });
        else if (flux < 0.0)
          oceanUpwind[edge.a].push_back({ edge.b, -flux });
      }

      constexpr double kRelaxOcean = 5.0e-8;
      const double diffScaleOcean = 0.04 * radius * radius * kRelaxOcean * params.oceanHeatTransport;
      std::vector<double> sstNext = sst;
      for (int iter = 0; iter < params.climateIterations; ++iter)
      {
        for (int i = 0; i < n; ++i)
        {
          if (waterDepth[i] <= 0.0)
            continue;
          const double relaxW = kRelaxOcean * area[i];
          double num = relaxW * radTemp[i];
          double den = relaxW;
          for (const auto& lk : oceanUpwind[i])
          {
            const double w = params.oceanHeatTransport * lk.inflowRate;
            num += w * sst[lk.from];
            den += w;
          }
          for (const auto& nb : adj[i])
          {
            if (waterDepth[nb.cell] <= 0.0)
              continue;
            const double w = diffScaleOcean * (nb.width / nb.distance);
            num += w * sst[nb.cell];
            den += w;
          }
          sstNext[i] = num / den;
        }
        sst.swap(sstNext);
      }
    }

    constexpr double kRelaxAtm = 1.5e-6;
    const double diffScaleAtm = 0.03 * radius * radius * kRelaxAtm * params.atmosphereHeatTransport;
    tempC = radTemp;
    std::vector<double> tempNext(n);
    for (int iter = 0; iter < params.climateIterations; ++iter)
    {
      for (int i = 0; i < n; ++i)
      {
        const double subNorm = std::clamp(-verticalWind[i] / kOmegaScaleMS, 0.0, 1.0);
        const double adiabatic = params.subsidenceWarmingC * subNorm;
        const double baseTarget = (waterDepth[i] > 0.0 ? (0.25 * radTemp[i] + 0.75 * sst[i]) : radTemp[i]) + adiabatic;
        const double relaxW = kRelaxAtm * area[i];
        double num = relaxW * baseTarget;
        double den = relaxW;
        if (params.atmosphereHeatTransport > 0.0)
        {
          for (const auto& lk : upwind[i])
          {
            const double w = params.atmosphereHeatTransport * lk.inflowRate;
            num += w * tempC[lk.from];
            den += w;
          }
          for (const auto& nb : adj[i])
          {
            const double w = diffScaleAtm * (nb.width / nb.distance);
            num += w * tempC[nb.cell];
            den += w;
          }
        }
        tempNext[i] = num / den;
      }
      tempC.swap(tempNext);
    }

    for (int i = 0; i < n; ++i)
      tempAnomaly[i] = tempC[i] - radTemp[i];
  };

  auto evaluateClimate = [&](double seaLevel)
  {
    updateThermalField(seaLevel);

    std::vector<double> q(n), qNext(n);
    for (int i = 0; i < n; ++i)
      q[i] = SaturationMoisture(tempC[i]) * (waterDepth[i] > 0.0 ? 0.85 : 0.42);

    // Resolution-invariant moisture advection sweep count so L5-L7 continents dry properly inland.
    const double gridSweepScale = std::clamp(std::sqrt(static_cast<double>(std::max(1, n)) / 2562.0), 1.0, 4.0);
    const int moistureSweeps = std::clamp(static_cast<int>(std::round(params.climateIterations * gridSweepScale)), params.climateIterations, 140);
    // Normalize per-hop inland depletion by grid spacing so continentality length scale (~2200 km) is resolution-invariant.
    const double hopScale = 1.0 / gridSweepScale;

    for (int iter = 0; iter < moistureSweeps; ++iter)
    {
      for (int i = 0; i < n; ++i)
      {
        double qIn = q[i], hUp = std::max(0.0, elevRelSL[i]);
        if (upwindSum[i] > 0.0)
        {
          double weightedQ = 0.0, weightedH = 0.0;
          for (const auto& link : upwind[i])
          {
            weightedQ += link.inflowRate * q[link.from];
            weightedH += link.inflowRate * std::max(0.0, elevRelSL[link.from]);
          }
          qIn = weightedQ / upwindSum[i];
          hUp = weightedH / upwindSum[i];
        }
        const double qs = SaturationMoisture(tempC[i]);
        const double sub = std::clamp(-verticalWind[i] / kOmegaScaleMS, 0.0, 1.0);
        const double asc = std::clamp(verticalWind[i] / kOmegaScaleMS, 0.0, 1.0);
        // Stronger 16-35 deg Hadley subtropical subsidence desert belt + ITCZ convective ascent boost
        const double subProfile = std::pow(sub, 0.70);
        const double landSubBoost = (waterDepth[i] == 0.0) ? std::min(0.92, params.subsidenceDryness * 1.18) : params.subsidenceDryness;
        const double vertFactor = std::max(0.04, 1.0 - landSubBoost * subProfile + 0.60 * params.subsidenceDryness * asc);
        if (waterDepth[i] > 0.0)
        {
          const double recharged = 0.65 * qIn + 0.35 * (0.90 * qs);
          const double excess = std::max(0.0, recharged - qs);
          precip[i] = params.basePrecipitationMYr * (0.45 * recharged + 0.55 * excess) * vertFactor;
          qNext[i] = std::min(recharged, qs);
        }
        else
        {
          const double liftKm = std::max(0.0, elevRelSL[i] - hUp) / 1000.0;
          const double dropKm = std::max(0.0, hUp - elevRelSL[i]) / 1000.0;
          // Windward orographic condensation wrings moisture out; leeward Foehn descent suppresses rain shadow
          const double foehnDry = std::exp(-params.rainShadowDryness * 1.15 * dropKm);
          const double cond = std::max(0.0, qIn - qs) + params.orographicScale * 0.28 * liftKm * qIn;
          const double bg = (0.12 + 0.14 * params.continentalityDecay) * hopScale * qIn;
          const double loss = std::min(0.86 * qIn, cond + bg);
          precip[i] = params.basePrecipitationMYr * (loss / std::max(0.05, 0.16 * hopScale + 0.03)) * vertFactor * foehnDry;
          // Soil-moisture-coupled evapotranspiration recycling: humid forests recycle moisture; dry continental interiors stay arid
          const double soilMoist = std::clamp(precip[i] / std::max(0.25, params.basePrecipitationMYr), 0.0, 1.0);
          const double recycle = (0.012 + 0.058 * soilMoist * (1.0 - 0.55 * params.continentalityDecay)) * hopScale * std::min(qs, 0.32) * (tempC[i] > 0.0 ? 1.0 : 0.1);
          // Subtropical descending dry air also entrains dry upper air into the boundary layer
          const double subDryDrain = 1.0 - 0.22 * params.subsidenceDryness * subProfile * hopScale;
          qNext[i] = std::max(0.0, (qIn - loss) * subDryDrain) + recycle;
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
    updateThermalField(seaLevel);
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

  std::vector<double> filled(n), lakeDepth(n, 0.0), drainage(n, 0.0), discharge(n, 0.0);
  std::vector<int> downstream(n, -1), hops(n, 0);

  auto runPriorityFlood = [&]()
  {
    std::priority_queue<HeapNode, std::vector<HeapNode>, std::greater<>> pq;
    std::vector<bool> visited(n, false);
    std::fill(lakeDepth.begin(), lakeDepth.end(), 0.0);
    std::fill(drainage.begin(), drainage.end(), 0.0);
    std::fill(discharge.begin(), discharge.end(), 0.0);
    std::fill(downstream.begin(), downstream.end(), -1);
    std::fill(hops.begin(), hops.end(), 0);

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
  };

  runPriorityFlood();

  // Fluvial erosion-deposition relaxation builds wide lowland alluvial plains and coastal deltas
  // strictly above sea level while preserving ocean volume and land-sea boundaries.
  for (int pass = 0; pass < 3; ++pass)
  {
    for (int i = 0; i < n; ++i)
    {
      if (waterDepth[i] > 0.0 || downstream[i] < 0)
        continue;
      const int sink = downstream[i];
      const double sinkElev = waterDepth[sink] > 0.0 ? 0.0 : elevRelSL[sink];
      const double drop = elevRelSL[i] - sinkElev;
      if (drop <= 180.0)
        continue;
      const double erode = std::min(0.20 * drop, 55.0 * std::sqrt(std::max(1.0, discharge[i]) / 8.0e3));
      elevRelSL[i] = std::max(0.0, elevRelSL[i] - erode);
      if (waterDepth[sink] == 0.0 && elevRelSL[sink] < 900.0)
      {
        const double aggrade = std::min(drop * 0.35, erode * (area[i] / std::max(1.0, area[sink])) * 0.70);
        elevRelSL[sink] = std::min(elevRelSL[i], elevRelSL[sink] + aggrade);
      }
    }
    runPriorityFlood();
  }

  PlanetarySurface result{};
  result.timeMyr = timeMyr;
  result.seaLevelMeters = seaLevel;
  result.iceVolumeM3 = iceVolume;
  result.cells.resize(n);

  double landArea = 0.0, oceanArea = 0.0, landElevSum = 0.0, oceanDepthSum = 0.0, precipSum = 0.0;
  for (int i = 0; i < n; ++i)
  {
    result.cells[i] = { airElev[i],     elevRelSL[i],     waterDepth[i],     thermalSub[i],         crustalAge[i],     oceanFrac[i],          radTemp[i], tempC[i],
                        tempAnomaly[i], surfaceWind[i],   upperWind[i],      verticalWind[i],       oceanPsi[i],       oceanCurrent[i],       precip[i],  ice[i],
                        filled[i],      lakeDepth[i],     downstream[i],     drainage[i],           discharge[i],      surfacePressureHPa[i], plateId[i], convStrength[i],
                        divStrength[i], transStrength[i], trenchStrength[i], passiveMarginScore[i], tectonicStrike[i], tectonicMotion[i] };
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

Operator ClimateCoupledErosion(double baseMetersMyr, double streamPower, double glacialBoost, SurfaceParameters surfaceParams)
{
  if (!std::isfinite(baseMetersMyr) || baseMetersMyr < 0.0 || !std::isfinite(streamPower) || streamPower < 0.0)
    throw std::invalid_argument("Invalid climate-coupled erosion rates");
  if (!std::isfinite(glacialBoost) || glacialBoost < 1.0)
    throw std::invalid_argument("Invalid glacial erosion boost");
  surfaceParams.Validate();

  return [baseMetersMyr, streamPower, glacialBoost, surfaceParams](const Step& step)
  {
    const auto surface = ComputeSurface(step.grid, step.state, step.radius, surfaceParams);
    const auto& parcels = step.state.parcels;
    const auto& buckets = step.bins;
    const int n = step.grid.Size();
    const double precipNorm = std::max(0.05, surfaceParams.basePrecipitationMYr);

    std::vector<double> drainage(n, 0.0), height(n, 0.0);
    for (int i = 0; i < n; ++i)
    {
      drainage[i] = step.Area(i);
      height[i] = parcels[i].Height(step.Area(i));
    }

    std::vector<int> downstream(n), order(n);
    std::iota(order.begin(), order.end(), 0);
    downstream = order;
    for (int i = 0; i < n; ++i)
    {
      const int cell = step.cells[i];
      if (height[i] <= 0.0 || surface.cells[cell].waterDepthMeters > 0.0)
        continue;
      int sink = i;
      auto stencil = step.grid.Neighbors(cell);
      std::vector<int> adjacent(stencil.begin(), stencil.end());
      adjacent.push_back(cell);
      for (int j : adjacent)
        for (int k : buckets[j])
          if (height[k] < height[sink])
            sink = k;
      downstream[i] = sink;
    }

    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return height[a] > height[b]; });
    std::vector<Transfer> result;
    for (int i : order)
    {
      const int sink = downstream[i];
      if (i == sink)
        continue;
      drainage[sink] += drainage[i];
      const int cell = step.cells[i];
      const auto& cs = surface.cells[cell];
      if (cs.waterDepthMeters > 0.0)
        continue;

      const double rainFactor = std::clamp(cs.precipitationMetersYr / precipNorm, 0.2, 3.0);
      const double iceFactor = cs.iceThicknessMeters > 50.0 ? glacialBoost : 1.0;
      const double factor = rainFactor * iceFactor;
      const double relief = height[i] - height[sink];
      double depth = std::min({ baseMetersMyr * factor * step.dtMyr, height[i], 0.25 * relief });
      if (streamPower > 0.0)
      {
        const double length = std::max(Math::Geodesic(parcels[i].normal, parcels[sink].normal, step.radius), 0.25 * std::sqrt(step.Area(i)));
        depth = std::min(depth, -relief * std::expm1(-streamPower * factor * step.dtMyr * std::sqrt(drainage[i]) / length));
      }
      if (depth > 0.0)
        result.push_back({ i, sink, depth * step.Area(i) * 2700.0, Process::Erosion, Reservoir::Crust, Reservoir::Crust });
    }
    return result;
  };
}
} // namespace Derivia::Geo
