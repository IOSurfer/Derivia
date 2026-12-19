#include "Terrain.hpp"
#include "DeriviaCore/Math/Noise.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <numbers>
#include <sstream>
#include <stdexcept>

namespace Derivia::Geo
{
namespace
{
struct SubcellSurfaceTag
{
  LithologyClass lithology = LithologyClass::Basaltic;
  MetamorphicFacies facies = MetamorphicFacies::Unmetamorphosed;
  double roughness = 0.6;
  bool isOutcrop = false;
};

double RoughnessForLithology(LithologyClass lithology)
{
  switch (lithology)
  {
    case LithologyClass::SedimentaryFelsic: return 0.35;
    case LithologyClass::CarbonatePlatform: return 0.45;
    case LithologyClass::ImpactBreccia: return 0.85;
    case LithologyClass::Basaltic: return 0.70;
    case LithologyClass::Gabbroic: return 0.90;
    case LithologyClass::Granitic: return 1.05;
    case LithologyClass::MetamorphicGneiss: return 1.20;
    case LithologyClass::HydrothermalVeinRock: return 1.10;
  }
  return 0.6;
}
} // namespace

void LowPolyParameters::Validate() const
{
  if (resolution < 2 || resolution > 256)
    throw std::invalid_argument("terrain_resolution");
  auto checkFinite = [](double value, const char* key)
  {
    if (!std::isfinite(value))
      throw std::invalid_argument(key);
  };
  checkFinite(coarseElevationMeters, "coarse_elevation_m");
  checkFinite(coarseSlopeEast, "coarse_slope_east");
  checkFinite(coarseSlopeNorth, "coarse_slope_north");
  checkFinite(waterLevelMeters, "water_level_m");
  if (!std::isfinite(detailAmplitudeMeters) || detailAmplitudeMeters < 0.0 || detailAmplitudeMeters > 100.0)
    throw std::invalid_argument("detail_amplitude_m");
  if (!std::isfinite(iceThicknessMeters) || iceThicknessMeters < 0.0)
    throw std::invalid_argument("ice_thickness_m");
  if (!std::isfinite(temperatureC) || !std::isfinite(precipitationMetersYr) || precipitationMetersYr < 0.0)
    throw std::invalid_argument("terrain_climate");
  if (!std::isfinite(lithologyReliefMeters) || lithologyReliefMeters < 0.0)
    throw std::invalid_argument("lithology_relief_m");
  if (!std::isfinite(vertexJitterFraction) || vertexJitterFraction < 0.0 || vertexJitterFraction > 0.45)
    throw std::invalid_argument("vertex_jitter_fraction");
}

LowPolyParameters MakeLowPolyParameters(const Math::SurfaceGrid& grid, const PlanetarySurface& surface, int cell, double radiusMeters, uint64_t seed)
{
  if (cell < 0 || cell >= grid.Size() || static_cast<int>(surface.cells.size()) != grid.Size())
    throw std::invalid_argument("Invalid cell index or surface size mismatch in MakeLowPolyParameters");
  if (!std::isfinite(radiusMeters) || radiusMeters <= 0.0)
    throw std::invalid_argument("Invalid planetary radius in MakeLowPolyParameters");

  LowPolyParameters out;
  out.seed = seed;
  out.coarseElevationMeters = surface.cells[cell].elevationMeters;
  out.iceThicknessMeters = surface.cells[cell].iceThicknessMeters;
  out.temperatureC = surface.cells[cell].temperatureC;
  out.precipitationMetersYr = surface.cells[cell].precipitationMetersYr;
  out.waterLevelMeters = 0.0;

  const Vec c0 = grid.Center(cell);
  const Math::TangentFrame frame = Math::LocalFrame(c0);
  double xx = 0.0, xy = 0.0, yy = 0.0, bx = 0.0, by = 0.0;
  for (int nb : grid.Neighbors(cell))
  {
    const Vec dc = (grid.Center(nb) - c0) * radiusMeters;
    const double de = dc.dot(frame.east);
    const double dn = dc.dot(frame.north);
    const double dist2 = de * de + dn * dn;
    if (!(dist2 > 0.0))
      continue;
    const double w = 1.0 / dist2;
    const double dz = surface.cells[nb].elevationMeters - out.coarseElevationMeters;
    xx += w * de * de;
    xy += w * de * dn;
    yy += w * dn * dn;
    bx += w * de * dz;
    by += w * dn * dz;
  }
  const double det = xx * yy - xy * xy;
  if (det > 1e-24 * (xx + yy + 1.0))
  {
    out.coarseSlopeEast = (yy * bx - xy * by) / det;
    out.coarseSlopeNorth = (xx * by - xy * bx) / det;
  }
  return out;
}

LowPolyTerrain BuildLowPolyTerrain(const LocalChunk& chunk,
                                   const LowPolyParameters& params,
                                   const Catalog* catalog,
                                   std::span<const Event> events,
                                   const BiomeCatalog* biomeCatalog)
{
  params.Validate();
  if (chunk.subcells.empty())
    throw std::invalid_argument("LocalChunk has no subcells");
  const BiomeCatalog defaultBiomeCat = DefaultBiomeCatalog();
  const BiomeCatalog& activeBiomes = biomeCatalog ? *biomeCatalog : defaultBiomeCat;

  const size_t nSub = chunk.subcells.size();
  double minE = std::numeric_limits<double>::infinity();
  double maxE = -std::numeric_limits<double>::infinity();
  double minN = std::numeric_limits<double>::infinity();
  double maxN = -std::numeric_limits<double>::infinity();
  double meanSurface = 0.0;
  double subAreaSum = 0.0;

  std::vector<SubcellSurfaceTag> subTags(nSub);
  const Catalog emptyCatalog;
  const Catalog& usedCatalog = catalog ? *catalog : emptyCatalog;
  const ThermalProfile thermal{};

  for (size_t q = 0; q < nSub; ++q)
  {
    const auto& sub = chunk.subcells[q];
    minE = std::min(minE, sub.eastMeters);
    maxE = std::max(maxE, sub.eastMeters);
    minN = std::min(minN, sub.northMeters);
    maxN = std::max(maxN, sub.northMeters);
    meanSurface += sub.areaM2 * sub.surfaceMeters;
    subAreaSum += sub.areaM2;

    if (!sub.strata.empty())
    {
      const double depth = std::max(1.0, std::min(500.0, 0.5 * sub.thicknessMeters));
      const auto core = SampleCore(sub, depth, usedCatalog, events, thermal);
      if (!core.intervals.empty())
      {
        const auto& top = core.intervals.front();
        subTags[q].lithology = top.lithology;
        subTags[q].facies = top.facies;
        subTags[q].roughness = RoughnessForLithology(top.lithology);
        subTags[q].isOutcrop = top.stratum.layer.origin != 0 || top.lithology != LithologyClass::SedimentaryFelsic;
      }
    }
  }
  meanSurface = subAreaSum > 0.0 ? meanSurface / subAreaSum : 0.0;

  const double defaultHalf = 0.5 * std::sqrt(std::max(1.0, chunk.areaM2));
  if (!(maxE - minE > 1.0))
  {
    minE = chunk.subcells.front().eastMeters - defaultHalf;
    maxE = chunk.subcells.front().eastMeters + defaultHalf;
  }
  if (!(maxN - minN > 1.0))
  {
    minN = chunk.subcells.front().northMeters - defaultHalf;
    maxN = chunk.subcells.front().northMeters + defaultHalf;
  }

  const int R = params.resolution;
  const double spanE = maxE - minE;
  const double spanN = maxN - minN;
  const double stepE = spanE / R;
  const double stepN = spanN / R;
  const double invSigma2 = 1.0 / std::max(1.0, chunk.areaM2 / static_cast<double>(nSub));

  LowPolyTerrain terrain{};
  terrain.cell = chunk.cell;
  terrain.resolution = R;
  terrain.minElevationMeters = std::numeric_limits<double>::infinity();
  terrain.maxElevationMeters = -std::numeric_limits<double>::infinity();

  const int stride = R + 1;
  terrain.vertices.reserve(static_cast<size_t>(stride) * stride);

  auto nearestSubcell = [&](double e, double n) -> size_t
  {
    size_t best = 0;
    double bestD2 = std::numeric_limits<double>::infinity();
    for (size_t q = 0; q < nSub; ++q)
    {
      const double de = e - chunk.subcells[q].eastMeters;
      const double dn = n - chunk.subcells[q].northMeters;
      const double d2 = de * de + dn * dn;
      if (d2 < bestD2)
      {
        bestD2 = d2;
        best = q;
      }
    }
    return best;
  };

  const double reliefScale = std::max(1.0, std::max(spanE, spanN) * 0.25);
  const Math::FractalParameters noiseParams{ .octaves = 3, .frequency = 1.0, .lacunarity = 2.0, .gain = 0.5, .ridgePower = 2.0, .basis = Math::NoiseBasis::Simplex };

  for (int iy = 0; iy <= R; ++iy)
  {
    for (int ix = 0; ix <= R; ++ix)
    {
      const bool boundary = (ix == 0 || ix == R || iy == 0 || iy == R);
      double e = minE + (static_cast<double>(ix) / R) * spanE;
      double n = minN + (static_cast<double>(iy) / R) * spanN;
      if (!boundary && params.vertexJitterFraction > 0.0)
      {
        e += (2.0 * Math::Hash01(Math::Hash3D(ix, iy, chunk.cell, params.seed ^ 1ULL)) - 1.0) * params.vertexJitterFraction * stepE;
        n += (2.0 * Math::Hash01(Math::Hash3D(ix, iy, chunk.cell, params.seed ^ 2ULL)) - 1.0) * params.vertexJitterFraction * stepN;
      }

      double wSum = 0.0, reliefSum = 0.0, roughSum = 0.0;
      for (size_t q = 0; q < nSub; ++q)
      {
        const double de = e - chunk.subcells[q].eastMeters;
        const double dn = n - chunk.subcells[q].northMeters;
        const double w = std::exp(-0.5 * (de * de + dn * dn) * invSigma2);
        wSum += w;
        reliefSum += w * (chunk.subcells[q].surfaceMeters - meanSurface);
        roughSum += w * subTags[q].roughness;
      }
      const double localDetail = wSum > 0.0 ? params.detailAmplitudeMeters * (reliefSum / wSum) : 0.0;
      const double roughness = wSum > 0.0 ? roughSum / wSum : 0.6;
      const double nx = e / reliefScale;
      const double ny = n / reliefScale;
      const LithologyClass domLith = subTags[nearestSubcell(e, n)].lithology;
      double proceduralSignal = 0.0;
      if (domLith == LithologyClass::Granitic || domLith == LithologyClass::MetamorphicGneiss || domLith == LithologyClass::HydrothermalVeinRock)
      {
        const Eigen::Vector2d warped = Math::DomainWarp2D(nx, ny, 0.35, params.seed, noiseParams);
        proceduralSignal = 2.0 * Math::Ridged2D(warped.x(), warped.y(), params.seed, noiseParams) - 1.0;
      }
      else if (domLith == LithologyClass::Basaltic || domLith == LithologyClass::Gabbroic || domLith == LithologyClass::ImpactBreccia)
      {
        const double fbm = Math::Fbm2D(nx, ny, params.seed, noiseParams);
        const double crag = std::clamp(2.0 * Math::Worley2D(nx * 1.6, ny * 1.6, params.seed).edge - 1.0, -1.0, 1.0);
        proceduralSignal = 0.6 * fbm + 0.4 * crag;
      }
      else
      {
        proceduralSignal = Math::Fbm2D(nx * 0.75, ny * 0.75, params.seed, noiseParams);
      }
      const double facetJitter = proceduralSignal * params.lithologyReliefMeters * roughness;
      const double elev = params.coarseElevationMeters + params.coarseSlopeEast * e + params.coarseSlopeNorth * n + localDetail + facetJitter;

      terrain.vertices.push_back({ e, n, elev, boundary });
    }
  }

  // Fine-lattice D8 fluvial drainage, channel incision, waterfalls, alluvial fans and coastal morphology.
  const size_t nVerts = terrain.vertices.size();
  std::vector<int> downV(nVerts, -1);
  std::vector<double> slopeV(nVerts, 0.0), drainArea(nVerts, stepE * stepN), dischargeV(nVerts, 0.0);
  std::vector<bool> shoreV(nVerts, false);

  for (int iy = 0; iy <= R; ++iy)
  {
    for (int ix = 0; ix <= R; ++ix)
    {
      const int idx = iy * stride + ix;
      const auto& v = terrain.vertices[idx];
      if (v.elevationMeters < params.waterLevelMeters)
        continue;
      double bestSlope = 0.0;
      for (int dy = -1; dy <= 1; ++dy)
      {
        for (int dx = -1; dx <= 1; ++dx)
        {
          if (dx == 0 && dy == 0)
            continue;
          const int nxIdx = ix + dx, nyIdx = iy + dy;
          if (nxIdx < 0 || nxIdx > R || nyIdx < 0 || nyIdx > R)
            continue;
          const int nb = nyIdx * stride + nxIdx;
          if (terrain.vertices[nb].elevationMeters < params.waterLevelMeters)
            shoreV[idx] = true;
          const double dist = std::hypot(terrain.vertices[nb].eastMeters - v.eastMeters, terrain.vertices[nb].northMeters - v.northMeters);
          if (!(dist > 0.0))
            continue;
          const double s = (v.elevationMeters - terrain.vertices[nb].elevationMeters) / dist;
          if (s > bestSlope)
          {
            bestSlope = s;
            downV[idx] = nb;
          }
        }
      }
      slopeV[idx] = bestSlope;
    }
  }

  std::vector<int> vOrder(nVerts);
  for (size_t i = 0; i < nVerts; ++i)
    vOrder[i] = static_cast<int>(i);
  std::sort(vOrder.begin(), vOrder.end(), [&](int a, int b) { return terrain.vertices[a].elevationMeters > terrain.vertices[b].elevationMeters; });
  for (int idx : vOrder)
  {
    if (downV[idx] >= 0)
      drainArea[downV[idx]] += drainArea[idx];
    dischargeV[idx] = drainArea[idx] * params.precipitationMetersYr / 31557600.0;
  }

  const double maxQ = *std::max_element(dischargeV.begin(), dischargeV.end());
  const double riverThresh = 0.14 * maxQ;
  std::vector<bool> riverV(nVerts, false), waterfallV(nVerts, false), fanV(nVerts, false);
  for (size_t idx = 0; idx < nVerts; ++idx)
  {
    if (terrain.vertices[idx].elevationMeters >= params.waterLevelMeters && dischargeV[idx] > riverThresh && riverThresh > 0.0)
    {
      riverV[idx] = true;
      if (slopeV[idx] > 0.08)
        waterfallV[idx] = true;
      if (!terrain.vertices[idx].boundary && params.precipitationMetersYr > 0.05)
      {
        const double incise = std::min(35.0, 8.0 * std::sqrt(dischargeV[idx] / std::max(1.0, riverThresh)));
        terrain.vertices[idx].elevationMeters = std::max(params.waterLevelMeters + 0.5, terrain.vertices[idx].elevationMeters - incise);
      }
      if (downV[idx] >= 0 && slopeV[idx] > 0.05 && slopeV[downV[idx]] < 0.015)
        fanV[downV[idx]] = true;
    }
  }

  terrain.minElevationMeters = std::numeric_limits<double>::infinity();
  terrain.maxElevationMeters = -std::numeric_limits<double>::infinity();
  for (const auto& v : terrain.vertices)
  {
    terrain.minElevationMeters = std::min(terrain.minElevationMeters, v.elevationMeters);
    terrain.maxElevationMeters = std::max(terrain.maxElevationMeters, v.elevationMeters);
  }

  terrain.triangles.reserve(static_cast<size_t>(R) * R * 2);
  double slopeSum = 0.0;
  auto pushTri = [&](int a, int b, int c)
  {
    const auto& p0 = terrain.vertices[a];
    const auto& p1 = terrain.vertices[b];
    const auto& p2 = terrain.vertices[c];
    const Vec v0(p0.eastMeters, p0.northMeters, p0.elevationMeters);
    const Vec v1(p1.eastMeters, p1.northMeters, p1.elevationMeters);
    const Vec v2(p2.eastMeters, p2.northMeters, p2.elevationMeters);
    Vec nVec = (v1 - v0).cross(v2 - v0);
    if (nVec.z() < 0.0)
    {
      std::swap(b, c);
      nVec = -nVec;
    }
    const double nNorm = nVec.norm();
    const Vec unitN = nNorm > 0.0 ? (nVec / nNorm).eval() : Vec(0.0, 0.0, 1.0);
    const double slope = std::acos(std::clamp(unitN.z(), -1.0, 1.0));
    slopeSum += slope;

    const double ce = (p0.eastMeters + p1.eastMeters + p2.eastMeters) / 3.0;
    const double cn = (p0.northMeters + p1.northMeters + p2.northMeters) / 3.0;
    const double cz = (p0.elevationMeters + p1.elevationMeters + p2.elevationMeters) / 3.0;
    const size_t q = nearestSubcell(ce, cn);
    const bool isWater = cz < params.waterLevelMeters;
    const bool isIce = !isWater && params.iceThicknessMeters > 1.0;

    const bool isRiver = !isWater && !isIce && (riverV[a] || riverV[b] || riverV[c]);
    const bool isWaterfall = isRiver && (waterfallV[a] || waterfallV[b] || waterfallV[c] || slope > 0.14);
    const bool isFan = !isWater && !isIce && (fanV[a] || fanV[b] || fanV[c]);
    const bool nearCoast = !isWater && !isIce && (shoreV[a] || shoreV[b] || shoreV[c]);
    const bool hardCoastRock = subTags[q].lithology != LithologyClass::SedimentaryFelsic && subTags[q].lithology != LithologyClass::CarbonatePlatform;
    const bool isCliff = nearCoast && (slope > 0.08 || hardCoastRock);
    const bool isBeach = nearCoast && !isCliff;

    const double qMean = (dischargeV[a] + dischargeV[b] + dischargeV[c]) / 3.0;
    const double tLocal = params.temperatureC - 0.0065 * std::max(0.0, cz - params.waterLevelMeters);
    const double relElev = cz - params.waterLevelMeters;
    const BiomeRule* biomeRule = isIce ? activeBiomes.Find("ice_sheet") : activeBiomes.Classify(tLocal, params.precipitationMetersYr, relElev, slope);
    const BiomeClass biome = biomeRule ? biomeRule->legacyClass : (isIce ? BiomeClass::IceSheet : ClassifyBiome(tLocal, params.precipitationMetersYr, relElev, slope));
    const std::string biomeId = biomeRule ? biomeRule->id : std::string(BiomeClassKey(biome));

    const double baseSoil = biomeRule ? std::max(0.2, biomeRule->soilDepthM) : 0.35;
    const double soilDepth = (isWater || isIce) ? 0.05 : std::clamp(baseSoil * (1.0 - std::min(0.85, slope * 1.4)) + (isFan ? 0.8 : 0.0), 0.05, 3.5);
    FloraWeights flora{};
    if (!isWater && !isIce)
    {
      if (biomeRule)
      {
        flora.canopy = std::clamp(biomeRule->canopy - 0.5 * slope, 0.0, 1.0);
        flora.shrub = std::clamp(biomeRule->shrub - 0.35 * slope, 0.0, 1.0);
        flora.grass = std::clamp(biomeRule->grass - 0.30 * slope, 0.0, 1.0);
      }
      if (isRiver || isFan)
        flora.wetland = std::clamp(0.55 - slope, 0.0, 1.0);
    }

    terrain.triangles.push_back({ a,
                                  b,
                                  c,
                                  unitN,
                                  slope,
                                  subTags[q].lithology,
                                  subTags[q].facies,
                                  biome,
                                  soilDepth,
                                  qMean,
                                  isWater,
                                  isIce,
                                  subTags[q].isOutcrop && !isWater && !isIce,
                                  chunk.subcells[q].plateBoundary,
                                  isRiver,
                                  isWaterfall,
                                  isFan,
                                  isCliff,
                                  isBeach,
                                  flora,
                                  biomeId });
  };

  for (int iy = 0; iy < R; ++iy)
  {
    for (int ix = 0; ix < R; ++ix)
    {
      const int v00 = iy * stride + ix;
      const int v10 = iy * stride + ix + 1;
      const int v01 = (iy + 1) * stride + ix;
      const int v11 = (iy + 1) * stride + ix + 1;
      if ((ix + iy) % 2 == 0)
      {
        pushTri(v00, v10, v11);
        pushTri(v00, v11, v01);
      }
      else
      {
        pushTri(v00, v10, v01);
        pushTri(v10, v11, v01);
      }
    }
  }
  terrain.meanSlopeRadians = terrain.triangles.empty() ? 0.0 : slopeSum / static_cast<double>(terrain.triangles.size());
  return terrain;
}

std::string ExportLowPolyOBJ(const LowPolyTerrain& terrain)
{
  std::ostringstream out;
  out << std::setprecision(9);
  out << "# Derivia Hierarchical Low-Poly Terrain (cell " << terrain.cell << ", resolution " << terrain.resolution << ")\n";
  for (const auto& v : terrain.vertices)
    out << "v " << v.eastMeters << ' ' << v.northMeters << ' ' << v.elevationMeters << '\n';
  for (const auto& tri : terrain.triangles)
    out << "vn " << tri.normal.x() << ' ' << tri.normal.y() << ' ' << tri.normal.z() << '\n';
  for (size_t i = 0; i < terrain.triangles.size(); ++i)
  {
    const auto& tri = terrain.triangles[i];
    const size_t nIdx = i + 1;
    out << "f " << (tri.v0 + 1) << "//" << nIdx << ' ' << (tri.v1 + 1) << "//" << nIdx << ' ' << (tri.v2 + 1) << "//" << nIdx << '\n';
  }
  return out.str();
}

PlanetaryLowPolyMesh BuildPlanetaryLowPolyMesh(const Math::SurfaceGrid& grid,
                                               const PlanetarySurface& surface,
                                               double radiusMeters,
                                               double radialExaggeration,
                                               bool clampOceanToSeaLevel,
                                               const BiomeCatalog* biomeCatalog)
{
  const int n = grid.Size();
  if (static_cast<int>(surface.cells.size()) != n)
    throw std::invalid_argument("Surface cell count mismatch in BuildPlanetaryLowPolyMesh");
  if (!std::isfinite(radiusMeters) || radiusMeters <= 0.0 || !std::isfinite(radialExaggeration) || radialExaggeration < 0.0)
    throw std::invalid_argument("Invalid radius or exaggeration in BuildPlanetaryLowPolyMesh");

  const BiomeCatalog defaultBio = DefaultBiomeCatalog();
  const BiomeCatalog& activeBiomes = biomeCatalog ? *biomeCatalog : defaultBio;

  PlanetaryLowPolyMesh mesh{};
  mesh.radiusMeters = radiusMeters;
  mesh.radialExaggeration = radialExaggeration;
  mesh.vertices.resize(n);
  for (int i = 0; i < n; ++i)
  {
    const auto& cs = surface.cells[i];
    const double effElev = (clampOceanToSeaLevel && cs.waterDepthMeters > 0.0) ? 0.0 : (cs.elevationMeters + cs.iceThicknessMeters);
    const double r = std::max(0.2 * radiusMeters, radiusMeters + radialExaggeration * effElev);
    mesh.vertices[i] = r * grid.Center(i);
  }

  for (int a = 0; a < n; ++a)
  {
    const auto nbsA = grid.Neighbors(a);
    for (size_t i = 0; i < nbsA.size(); ++i)
    {
      const int b = nbsA[i];
      if (b <= a)
        continue;
      const auto nbsB = grid.Neighbors(b);
      for (size_t j = 0; j < nbsA.size(); ++j)
      {
        const int c = nbsA[j];
        if (c <= b)
          continue;
        if (std::find(nbsB.begin(), nbsB.end(), c) == nbsB.end())
          continue;

        int v1 = b, v2 = c;
        const Math::Vec pa = mesh.vertices[a];
        Math::Vec pb = mesh.vertices[v1];
        Math::Vec pc = mesh.vertices[v2];
        Math::Vec nrm = (pb - pa).cross(pc - pa);
        const Math::Vec centroid = pa + pb + pc;
        if (nrm.dot(centroid) < 0.0)
        {
          std::swap(v1, v2);
          std::swap(pb, pc);
          nrm = -nrm;
        }
        const double len = nrm.norm();
        mesh.triangles.push_back({ a, v1, v2 });
        mesh.normals.push_back(len > 0.0 ? (nrm / len) : grid.Center(a));

        const bool ocean = surface.cells[a].waterDepthMeters > 0.0 && surface.cells[v1].waterDepthMeters > 0.0 && surface.cells[v2].waterDepthMeters > 0.0;
        mesh.triangleIsOcean.push_back(ocean);

        const double meanT = (surface.cells[a].temperatureC + surface.cells[v1].temperatureC + surface.cells[v2].temperatureC) / 3.0;
        const double meanP = (surface.cells[a].precipitationMetersYr + surface.cells[v1].precipitationMetersYr + surface.cells[v2].precipitationMetersYr) / 3.0;
        const double meanE = (surface.cells[a].elevationMeters + surface.cells[v1].elevationMeters + surface.cells[v2].elevationMeters) / 3.0;
        const BiomeRule* br = activeBiomes.Classify(meanT, meanP, meanE);
        mesh.triangleBiomes.push_back(br ? br->legacyClass : ClassifyBiome(meanT, meanP, meanE));
      }
    }
  }
  return mesh;
}

std::string ExportPlanetaryLowPolyOBJ(const PlanetaryLowPolyMesh& mesh)
{
  std::ostringstream out;
  out << std::setprecision(9);
  out << "# Derivia Whole-Planet Low-Poly Mesh (triangles " << mesh.triangles.size() << ", exaggeration " << mesh.radialExaggeration << "x)\n";
  for (const auto& v : mesh.vertices)
    out << "v " << (v.x() * 0.001) << ' ' << (v.y() * 0.001) << ' ' << (v.z() * 0.001) << '\n';
  for (const auto& n : mesh.normals)
    out << "vn " << n.x() << ' ' << n.y() << ' ' << n.z() << '\n';

  auto emitGroup = [&](const char* name, bool wantOcean)
  {
    out << "g " << name << '\n';
    for (size_t i = 0; i < mesh.triangles.size(); ++i)
    {
      if (mesh.triangleIsOcean[i] != wantOcean)
        continue;
      const auto& tri = mesh.triangles[i];
      const size_t nIdx = i + 1;
      out << "f " << (tri[0] + 1) << "//" << nIdx << ' ' << (tri[1] + 1) << "//" << nIdx << ' ' << (tri[2] + 1) << "//" << nIdx << '\n';
    }
  };
  emitGroup("land", false);
  emitGroup("ocean", true);
  return out.str();
}

namespace
{
struct SeamlessSample
{
  double elevationMeters = 0.0;
  double tempC = 15.0;
  double precipMYr = 1.0;
  double dischargeM3S = 0.0;
  double iceMeters = 0.0;
};

SeamlessSample SampleSeamlessFields(const Math::SurfaceGrid& grid, const PlanetarySurface& surface, Math::Vec dirUnit, double lithologyReliefMeters, std::uint64_t seed)
{
  const Math::Vec u = dirUnit.normalized();
  const int home = grid.Locate(u);
  const double meanSpacing = std::sqrt(4.0 * std::numbers::pi / static_cast<double>(std::max(1, grid.Size())));
  const double supportRad = 1.12 * meanSpacing;

  double wSum = 0.0;
  SeamlessSample out{};
  auto accumulate = [&](int cid)
  {
    const double arc = std::acos(std::clamp(u.dot(grid.Center(cid)), -1.0, 1.0));
    if (arc >= supportRad)
      return;
    const double t = 1.0 - arc / supportRad;
    const double w = t * t * (3.0 - 2.0 * t);
    const auto& cs = surface.cells[static_cast<size_t>(cid)];
    wSum += w;
    out.elevationMeters += w * cs.elevationMeters;
    out.tempC += w * cs.temperatureC;
    out.precipMYr += w * cs.precipitationMetersYr;
    out.dischargeM3S += w * cs.dischargeM3S;
    out.iceMeters += w * cs.iceThicknessMeters;
  };
  accumulate(home);
  for (int nb : grid.Neighbors(home))
    accumulate(nb);

  if (wSum > 0.0)
  {
    out.elevationMeters /= wSum;
    out.tempC /= wSum;
    out.precipMYr /= wSum;
    out.dischargeM3S /= wSum;
    out.iceMeters /= wSum;
  }
  else
  {
    const auto& cs = surface.cells[static_cast<size_t>(home)];
    out = { cs.elevationMeters, cs.temperatureC, cs.precipitationMetersYr, cs.dischargeM3S, cs.iceThicknessMeters };
  }

  const Math::FractalParameters noiseParams{ .octaves = 3, .frequency = 1.0, .lacunarity = 2.0, .gain = 0.5, .ridgePower = 2.0, .basis = Math::NoiseBasis::Simplex };
  out.elevationMeters += Math::Fbm3D(u * 28.0, seed, noiseParams) * lithologyReliefMeters;
  return out;
}
} // namespace

double SampleSeamlessSurfaceElevation(const Math::SurfaceGrid& grid,
                                      const PlanetarySurface& surface,
                                      Math::Vec dirUnit,
                                      double /*radiusMeters*/,
                                      double lithologyReliefMeters,
                                      std::uint64_t seed)
{
  return SampleSeamlessFields(grid, surface, dirUnit, lithologyReliefMeters, seed).elevationMeters;
}

LowPolyTerrain BuildSeamlessLowPolyTerrain(const Math::SurfaceGrid& grid,
                                           const ChunkIndex& chunks,
                                           const PlanetarySurface& surface,
                                           int cell,
                                           const LowPolyParameters& params,
                                           const Catalog* catalog,
                                           std::span<const Event> events,
                                           const BiomeCatalog* biomeCatalog)
{
  params.Validate();
  const auto chunk = chunks.Subdivide(cell, 4);
  LowPolyTerrain terrain = BuildLowPolyTerrain(chunk, params, catalog, events, biomeCatalog);

  const Math::Vec cCenter = grid.Center(cell);
  const Math::TangentFrame frame = Math::LocalFrame(cCenter);
  const double radius = chunks.RadiusMeters();
  const BiomeCatalog defaultBio = DefaultBiomeCatalog();
  const BiomeCatalog& activeBiomes = biomeCatalog ? *biomeCatalog : defaultBio;

  terrain.minElevationMeters = std::numeric_limits<double>::infinity();
  terrain.maxElevationMeters = -std::numeric_limits<double>::infinity();
  for (auto& v : terrain.vertices)
  {
    const Math::Vec dir = (cCenter + frame.east * (v.eastMeters / radius) + frame.north * (v.northMeters / radius)).normalized();
    const auto s = SampleSeamlessFields(grid, surface, dir, params.lithologyReliefMeters, params.seed);
    v.elevationMeters = s.elevationMeters;
    terrain.minElevationMeters = std::min(terrain.minElevationMeters, v.elevationMeters);
    terrain.maxElevationMeters = std::max(terrain.maxElevationMeters, v.elevationMeters);
  }

  double slopeSum = 0.0;
  for (auto& tri : terrain.triangles)
  {
    const auto& p0 = terrain.vertices[tri.v0];
    const auto& p1 = terrain.vertices[tri.v1];
    const auto& p2 = terrain.vertices[tri.v2];
    const Math::Vec a(p0.eastMeters, p0.northMeters, p0.elevationMeters);
    const Math::Vec b(p1.eastMeters, p1.northMeters, p1.elevationMeters);
    const Math::Vec c(p2.eastMeters, p2.northMeters, p2.elevationMeters);
    Math::Vec n = (b - a).cross(c - a);
    const double nLen = n.norm();
    tri.normal = nLen > 0.0 ? (n / nLen) : Math::Vec(0.0, 0.0, 1.0);
    if (tri.normal.z() < 0.0)
      tri.normal = -tri.normal;
    tri.slopeRadians = std::acos(std::clamp(tri.normal.z(), 0.0, 1.0));
    slopeSum += tri.slopeRadians;

    const double centE = (p0.eastMeters + p1.eastMeters + p2.eastMeters) / 3.0;
    const double centN = (p0.northMeters + p1.northMeters + p2.northMeters) / 3.0;
    const Math::Vec centDir = (cCenter + frame.east * (centE / radius) + frame.north * (centN / radius)).normalized();
    const auto sf = SampleSeamlessFields(grid, surface, centDir, params.lithologyReliefMeters, params.seed);
    const double centElev = (p0.elevationMeters + p1.elevationMeters + p2.elevationMeters) / 3.0;
    tri.isWater = centElev < params.waterLevelMeters;
    tri.isIce = !tri.isWater && sf.iceMeters > 5.0;
    tri.riverDischargeM3S = std::max(tri.riverDischargeM3S, sf.dischargeM3S);
    if (const BiomeRule* br = activeBiomes.Classify(sf.tempC, sf.precipMYr, centElev))
    {
      tri.biome = br->legacyClass;
      tri.biomeId = br->id;
    }
  }
  terrain.meanSlopeRadians = terrain.triangles.empty() ? 0.0 : slopeSum / static_cast<double>(terrain.triangles.size());
  return terrain;
}
} // namespace Derivia::Geo
