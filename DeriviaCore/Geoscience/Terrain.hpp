#pragma once
#include "Biosphere.hpp"
#include "Chunks.hpp"
#include "Petrology.hpp"
#include "Surface.hpp"
#include <array>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace Derivia::Geo
{
/// Vertex of a hierarchical low-poly terrain patch in local East-North-Up coordinates.
struct TerrainVertex
{
  double eastMeters;      ///< Local east coordinate relative to cell center (m).
  double northMeters;     ///< Local north coordinate relative to cell center (m).
  double elevationMeters; ///< Layered hierarchical elevation (m relative to local water datum).
  bool boundary;          ///< True on patch perimeter (held unjittered for watertight stitching).
};

/// Relative vegetation cover weights in [0, 1] assigned to a regional terrain facet.
struct FloraWeights
{
  double canopy = 0.0;
  double shrub = 0.0;
  double grass = 0.0;
  double wetland = 0.0;
};

/// Flat-shaded triangle carrying physical slope, rock, fluvial/coastal geomorphology and biome metadata.
struct TerrainTriangle
{
  int v0, v1, v2;           ///< Counter-clockwise vertex indices into LowPolyTerrain::vertices.
  Math::Vec normal;         ///< Upward unit surface normal in East-North-Up space.
  double slopeRadians;      ///< Face inclination acos(normal.z) in [0, pi / 2] (rad).
  LithologyClass lithology; ///< Outcrop lithology sampled from nearest underlying subcell.
  MetamorphicFacies facies; ///< Metamorphic grade at shallow outcrop depth.
  BiomeClass biome;         ///< Ecological biome classified from local altitude, slope and climate.
  double soilDepthMeters;   ///< Estimated regolith / soil thickness over bedrock (m).
  double riverDischargeM3S; ///< Routed channel discharge at facet centroid (m^3 / s).
  bool isWater;             ///< True when triangle centroid sits below waterLevelMeters.
  bool isIce;               ///< True when glacial cover blankets subaerial rock.
  bool isOutcrop;           ///< True when primary crystalline or faulted rock is exposed at surface.
  bool isPlateBoundary;     ///< True when triangle overlies a multi-plate subcell suture.
  bool isRiver;             ///< True when triangle overlaps an incised fluvial channel.
  bool isWaterfall;         ///< True on high-slope fluvial knickpoints.
  bool isAlluvialFan;       ///< True at mountain-front slope breaks with sediment fanning.
  bool isCoastalCliff;      ///< True on steep rocky coastal escarpments.
  bool isBeach;             ///< True on low-gradient sedimentary shoreline facets.
  FloraWeights flora;       ///< Per-facet canopy/shrub/grass/wetland flora weights.
  std::string biomeId;      ///< Stable string identifier of the matched BiomeRule.
};

/// Coarse-to-fine parameters coupling planetary slope with subcell relief into a low-poly mesh.
struct LowPolyParameters
{
  int resolution = 24;                 ///< Quad subdivisions per axis along chunk bounds.
  double coarseElevationMeters = 0.0;  ///< Planetary mean elevation at fixed cell center (m).
  double coarseSlopeEast = 0.0;        ///< Low-frequency planetary East gradient from neighbor plane fit (dimensionless).
  double coarseSlopeNorth = 0.0;       ///< Low-frequency planetary North gradient from neighbor plane fit (dimensionless).
  double detailAmplitudeMeters = 1.0;  ///< Multiplier applied to subcell high-frequency relief deviations.
  double waterLevelMeters = 0.0;       ///< Local water surface elevation for marine/lacustrine tagging (m).
  double iceThicknessMeters = 0.0;     ///< Planetary glacier cover thickness on parent cell (m).
  double temperatureC = 15.0;          ///< Parent cell surface air temperature (deg C).
  double precipitationMetersYr = 1.0;  ///< Parent cell annual precipitation (m / yr).
  double lithologyReliefMeters = 18.0; ///< Deterministic rock-hardness facet relief scale (m).
  double vertexJitterFraction = 0.28;  ///< Interior grid jitter as a fraction of vertex spacing in [0, 0.45].
  uint64_t seed = 1;                   ///< Deterministic hash seed for jitter and micro-relief.
  void Validate() const;
};

/// Hierarchical faceted low-poly mesh ready for downstream game rendering or Wavefront OBJ export.
struct LowPolyTerrain
{
  int cell;
  int resolution;
  double minElevationMeters;
  double maxElevationMeters;
  double meanSlopeRadians;
  std::vector<TerrainVertex> vertices;
  std::vector<TerrainTriangle> triangles;
};

/// Derive coarse low-frequency datum and planetary slopes for one fixed cell from global SurfaceGrid results.
LowPolyParameters MakeLowPolyParameters(const Math::SurfaceGrid& grid, const PlanetarySurface& surface, int cell, double radiusMeters, uint64_t seed = 1);

/// Synthesize a layered low-poly mesh combining coarse planetary trends with fine LocalChunk strata and outcrops.
LowPolyTerrain BuildLowPolyTerrain(const LocalChunk& chunk,
                                   const LowPolyParameters& params = {},
                                   const Catalog* catalog = nullptr,
                                   std::span<const Event> events = {},
                                   const BiomeCatalog* biomeCatalog = nullptr);

/// Sample a compactly supported, seam-consistent world-space surface elevation (m) at unit direction dirUnit.
double SampleSeamlessSurfaceElevation(const Math::SurfaceGrid& grid,
                                      const PlanetarySurface& surface,
                                      Math::Vec dirUnit,
                                      double radiusMeters,
                                      double lithologyReliefMeters,
                                      std::uint64_t seed = 1);

/// Synthesize a seamless LowPolyTerrain patch whose shared Voronoi edge points match neighboring chunks exactly.
LowPolyTerrain BuildSeamlessLowPolyTerrain(const Math::SurfaceGrid& grid,
                                           const ChunkIndex& chunks,
                                           const PlanetarySurface& surface,
                                           int cell,
                                           const LowPolyParameters& params = {},
                                           const Catalog* catalog = nullptr,
                                           std::span<const Event> events = {},
                                           const BiomeCatalog* biomeCatalog = nullptr);

/// Export a LowPolyTerrain mesh to standard Wavefront OBJ text (East, North, Up vertices and face normals).
std::string ExportLowPolyOBJ(const LowPolyTerrain& terrain);

/// Whole-planet faceted low-poly icosphere mesh displaced radially by isostatic elevation and ice cover.
struct PlanetaryLowPolyMesh
{
  double radiusMeters = 6371200.0;
  double radialExaggeration = 18.0;
  std::vector<Math::Vec> vertices;
  std::vector<std::array<int, 3>> triangles;
  std::vector<Math::Vec> normals;
  std::vector<BiomeClass> triangleBiomes;
  std::vector<bool> triangleIsOcean;
};

/// Build a whole-planet 3D low-poly mesh from fixed SurfaceGrid cells and PlanetarySurface relief.
PlanetaryLowPolyMesh BuildPlanetaryLowPolyMesh(const Math::SurfaceGrid& grid,
                                               const PlanetarySurface& surface,
                                               double radiusMeters,
                                               double radialExaggeration = 18.0,
                                               bool clampOceanToSeaLevel = true,
                                               const BiomeCatalog* biomeCatalog = nullptr);

/// Export a PlanetaryLowPolyMesh to grouped Wavefront OBJ text in kilometers (`g land`, `g ocean`).
std::string ExportPlanetaryLowPolyOBJ(const PlanetaryLowPolyMesh& mesh);
} // namespace Derivia::Geo
