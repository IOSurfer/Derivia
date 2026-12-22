#pragma once

#include "DeriviaCore/Geoscience/Biosphere.hpp"
#include "DeriviaCore/Geoscience/Surface.hpp"
#include "DeriviaCore/Math/Sphere/Grid.hpp"
#include "DeriviaCore/WorldGen/PlanetPostProcess.hpp"
#include "DeriviaCore/WorldGen/WorldCatalog.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Derivia::WorldGen
{
/// Precomputed 2-ring C2 Wendland spherical spline control grid over an equirectangular lattice.
struct SphericalSplineGrid
{
  std::uint64_t planetKey = 0;
  int w = 0;
  int h = 0;
  std::vector<float> elevM;
  std::vector<float> tempC;
  std::vector<float> precipM;
  std::vector<float> iceM;
  std::vector<float> mineralIdx;
  std::vector<float> biomeR;
  std::vector<float> biomeG;
  std::vector<float> biomeB;
  std::vector<float> convStr;
  std::vector<float> divStr;
  std::vector<float> trenchStr;
  std::vector<float> passiveMargin;
  std::vector<float> lakeDepthM;
  std::vector<float> strikeX;
  std::vector<float> strikeY;
  std::vector<float> strikeZ;
  std::vector<float> motionX;
  std::vector<float> motionY;
  std::vector<float> motionZ;
};

struct MacroSplineSample
{
  double elevM = 0.0;
  double tempC = 15.0;
  double precipM = 1.0;
  double iceM = 0.0;
  double mineralIdx = 0.0;
  double convStr = 0.0;
  double divStr = 0.0;
  double trenchStr = 0.0;
  double passiveMargin = 0.0;
  double lakeDepthM = 0.0;
  Eigen::Vector3d strikeDir{ 0.0, 0.0, 0.0 };
  Eigen::Vector3d motionDir{ 0.0, 0.0, 0.0 };
  float biomeR = 0.30f;
  float biomeG = 0.52f;
  float biomeB = 0.28f;
};

struct GlobePointSample
{
  double elevM = 0.0;
  double macroElevM = 0.0;
  double tempC = 15.0;
  double precipM = 1.0;
  double iceFrac = 0.0;
  double mineralIdx = 0.0;
  double convStr = 0.0;
  double divStr = 0.0;
  double trenchStr = 0.0;
  double passiveMargin = 0.0;
  double lakeDepthM = 0.0;
  float biomeR = 0.30f;
  float biomeG = 0.52f;
  float biomeB = 0.28f;
};

struct RgbFloat
{
  float r = 0.0f;
  float g = 0.0f;
  float b = 0.0f;
};

/// Engine-agnostic equirectangular PBR texture set for physical planetary globes.
struct BakedGlobeAtlas
{
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> albedoRgb;
  std::vector<std::uint8_t> normalRgb;
  std::vector<std::uint8_t> roughnessL8;
};

/// Classify an oceanic cell into its primary marine geomorphic zone.
const char* ClassifyMarineZone(const Geo::CellSurface& cs) noexcept;

/// Canonical biome display RGB color used across globes and maps.
RgbFloat BiomeAtlasColor(Geo::BiomeClass b, bool isOcean, double elevM) noexcept;

/// Build a 480x240 C2 Wendland spherical spline control grid from a solved PlanetarySurface.
std::shared_ptr<SphericalSplineGrid> BuildSphericalSplineGrid(const Math::SurfaceGrid& grid,
                                                              const Geo::PlanetarySurface& surface,
                                                              const std::vector<Geo::BiosphereCellState>* bioCells,
                                                              bool hasEras,
                                                              const Geo::BiomeCatalog& bioCat,
                                                              std::uint64_t planetKey,
                                                              const PlanetDerivedData* derived = nullptr,
                                                              const WorldGenCatalogs* wg = nullptr);

/// Evaluate the periodic uniform cubic B-spline macro fields at (lon, lat) in radians.
MacroSplineSample SampleMacroCubicBSpline(const SphericalSplineGrid& sg, double lon, double lat) noexcept;

/// Sample full-resolution spherical relief with anisotropic cordilleras, transform fracture zones, and organic lakes.
GlobePointSample SampleGlobeSurfacePoint(const SphericalSplineGrid& sg, double lon, double lat, std::uint64_t seed) noexcept;

/// Evaluate Budyko climate-coupled physical globe albedo for terrain, biome, temperature, precipitation, or minerals mode.
RgbFloat EvaluateGlobeAlbedo(const GlobePointSample& gp, const std::string& mode, float reliefContrast) noexcept;

/// Multi-threaded PBR equirectangular globe texture baker (albedo RGB8, tangent-space normal RGB8, roughness L8) with baked trunk rivers & Great Lakes.
BakedGlobeAtlas BakePlanetaryGlobeAtlas(const Math::SurfaceGrid& grid,
                                        const SphericalSplineGrid& sg,
                                        const std::vector<RiverLink>& rivers,
                                        double radiusMeters,
                                        std::uint64_t seed,
                                        const std::string& mode,
                                        int texW,
                                        int texH);

/// Multi-threaded Swiss-hillshaded Mercator RGBA8 map renderer with baked trunk rivers, Great Lakes, coastlines, and contours.
std::vector<std::uint8_t> RenderPlanetaryMercatorRgba(const Math::SurfaceGrid& grid,
                                                      const SphericalSplineGrid& sg,
                                                      const std::vector<RiverLink>& rivers,
                                                      double radiusMeters,
                                                      std::uint64_t seed,
                                                      const std::string& mode,
                                                      int width,
                                                      int height,
                                                      bool showContours);
} // namespace Derivia::WorldGen
