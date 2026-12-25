#pragma once

#include "DeriviaCore/Geoscience/Biosphere.hpp"
#include "DeriviaCore/Geoscience/Civilization.hpp"
#include "DeriviaCore/Geoscience/Surface.hpp"
#include "DeriviaCore/Math/Sphere/Grid.hpp"
#include "DeriviaCore/WorldGen/PlanetPostProcess.hpp"
#include "DeriviaCore/WorldGen/RuleGraph.hpp"
#include "DeriviaCore/WorldGen/WorldCatalog.hpp"
#include "DeriviaCore/WorldGen/WorldProjection.hpp"

#include <Eigen/Core>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace Derivia::WorldGen
{
/// Blended local terrain synthesis parameters interpolated across neighboring dual cells.
struct BlendedStrategy
{
  std::string id = "temperate_granite_highlands";
  std::string name = "Temperate Granite Highlands";
  double ridgeWeight = 0.72;
  double ridgePower = 1.50;
  double terraceStrength = 0.20;
  double terraceStepM = 14.0; ///< Terrace step height (m).
  double mesaPower = 1.0;
  double canyonDepthM = 20.0; ///< Canyon carve depth (m).
  double karstWeight = 0.15;
  double glacierCarve = 0.10;
  double valleyFlatness = 0.52;
  double reliefAmpM = 108.0; ///< Relief amplitude (m).
  double snowlineM = 96.0;   ///< Fallback snowline height (m).

  float surfaceR = 0.29f, surfaceG = 0.59f, surfaceB = 0.31f;
  float rockR = 0.44f, rockG = 0.43f, rockB = 0.42f;
  float cliffR = 0.31f, cliffG = 0.31f, cliffB = 0.33f;
  float snowR = 0.92f, snowG = 0.95f, snowB = 0.99f;
  float shoreR = 0.72f, shoreG = 0.65f, shoreB = 0.50f;

  double pineDensity = 0.60;
  double broadleafDensity = 0.85;
  double boulderDensity = 0.55;
  double crystalDensity = 0.42;
  std::string crystalKind = "crystal_cluster_gold";
};

/// Authoritative continuous surface sample at a local tangent coordinate (wx, wz).
struct SampleDetail
{
  double height = 0.0;              ///< Playable surface elevation (m).
  double macroElevM = 0.0;          ///< Unscaled planetary elevation (m).
  double riverWaterY = 0.0;         ///< Playable monotonic river water surface elevation (m).
  double lakeWaterY = -1.0e6;       ///< Playable Great Lake water surface elevation (m), or < -1e5 when absent.
  float lakeMask = 0.0f;            ///< Smooth Soft-Voronoi lake basin weight in [0, 1] (no hard hex-border cuts).
  double snowlineSimM = 3200.0;     ///< Unscaled local equilibrium snowline (m).
  double snowlinePlayableY = 640.0; ///< Scaled playable snowline height (m).
  float riverMask = 0.0f;
  float valleyMask = 0.0f; ///< Smooth fluvial valley corridor mask for post-rule-graph river optimization.
  int riverOrder = 1;      ///< Dominant Strahler order of the active river corridor.
  float roadMask = 0.0f;
  bool isOcean = false;
  int cell = 0;
  int shaderPattern = 3;
  float weathering01 = 0.45f;
  std::string lithologyId = "granite";
  std::string landformId = "granite_highlands";
  std::string biomeId = "temperate_forest";
  std::string wonderId;
  std::string wonderName;
  std::string wonderScaleTier;
  std::string wonderStrata;
  double wonderRadiusM = 0.0; ///< Active wonder footprint radius (m).
  float wonderBlend = 0.0f;
  int wonderShaderId = 0;
  float wonderFxStrength = 0.0f;
  double microTempOffsetC = 0.0; ///< Local microclimate offset (deg C).
  double microPrecipMult = 1.0;
  bool hasWonderSurface = false;
  float wonderSurfR = 0.5f, wonderSurfG = 0.5f, wonderSurfB = 0.5f;
  bool hasWonderCliff = false;
  float wonderCliffR = 0.4f, wonderCliffG = 0.4f, wonderCliffB = 0.4f;
  float feFactor = 0.0f, cuFactor = 0.0f, sFactor = 0.0f, mnFactor = 0.0f, auFactor = 0.0f;
  int altId = 0;
  float altStrength = 0.0f;
  int veinId = 0;
  float veinStrength = 0.0f;
  std::string settlementId;
  float settlementPadBlend = 0.0f;
  std::string structureId;
  float structurePadBlend = 0.0f;
  float grainScale = 0.50f;
  float foldIntensity = 0.35f;
  float faultIntensity = 0.35f;
  float diffusivity = 0.45f;
  float tectonicStrain = 0.45f;
  float crustAgeNorm = 0.50f;
  float coastalDistNorm = 0.50f;
  float riverFlowX = 1.0f;
  float riverFlowZ = 0.0f;
  float riverSignedDistM = 1e5f;
  float riverDischargeM3S = 0.0f;
  float windX = 0.88f;
  float windZ = 0.47f;
  float windSpeedMS = 6.5f;
  float strikeX = 0.0f;
  float strikeZ = 1.0f;
  float localTempC = 14.0f;
  float iceThicknessM = 0.0f;
  float iceMask = 0.0f;
  std::array<float, 3> waterTintRgb{ 0.11f, 0.48f, 0.68f }; ///< Smooth biome-driven river/lake water color (sRGB).
  int groundFabricId = 0;                                   ///< Procedural flat-ground fabric ID in [0, 7].
  float groundWetness = 0.0f;                               ///< Local surface cover wetness in [0, 1].
  float soilDepthM = 0.8f;                                  ///< Local biome-driven soil depth (m).
  float rockExposureBias = 0.0f;                            ///< Local surface cover rock exposure adjustment in [-0.5, 0.5].
  float snowBias = 0.0f;                                    ///< Local snow cover offset in [-0.5, 0.5].
  double waterSurfaceY = -1.0e9;                            ///< Authoritative volumetric free-surface elevation W(x,z) (playable m; <= -1e8 if dry).
  float waterDepthM = 0.0f;                                 ///< True 3D water depth max(0, W - B) (playable m).
  float waterSalinity01 = 0.0f;                             ///< 0 = freshwater river/lake/pond, 1 = open marine ocean.
  float waterTurbidity01 = 0.25f;                           ///< 0 = crystal-clear alpine/coral, 1 = sediment-laden river/marsh.
  float waterFlowVelX = 0.0f;                               ///< Volumetric water surface flow velocity X (m/s).
  float waterFlowVelZ = 0.0f;                               ///< Volumetric water surface flow velocity Z (m/s).
  std::uint8_t waterType = 0;                               ///< 0=None, 1=Ocean, 2=River, 3=Lake, 4=Pond, 5=Marsh.
  double landformPrimaryWeight = 1.0;
  struct LandformBlendWeight
  {
    std::string landformId;
    double weight = 0.0;
  };
  int landformBlendCount = 0;
  std::array<LandformBlendWeight, 4> landformBlends{};
  struct BiomeBlendWeight
  {
    std::string biomeId;
    double weight = 0.0;
  };
  int biomeBlendCount = 0;
  std::array<BiomeBlendWeight, 4> biomeBlends{};
  BlendedStrategy strategy{};
};

/// Read-only planetary sampling context passed to authoritative surface and chunk builders.
struct WorldTerrainContext
{
  const Math::SurfaceGrid* grid = nullptr;
  const Geo::PlanetarySurface* surface = nullptr;
  double radiusMeters = 6371200.0; ///< Planet radius (m).
  const std::vector<Geo::BiosphereCellState>* bioCells = nullptr;
  const std::vector<Geo::RoadLink>* roads = nullptr;
  const std::vector<double>* eqSnowlineM = nullptr; ///< Optional equilibrium snowline elevation per cell (m).
  const std::vector<TerrainRule>* rules = nullptr;
  double horizontalScale = 50.0; ///< World meters per playable meter.
  double verticalScale = 5.0;    ///< World meters per playable vertical meter.
  const WorldGenCatalogs* worldgen = nullptr;
  const PlanetDerivedData* derived = nullptr;
  bool enableWonders = true;     ///< Stamp Layer 4 wonders & wonder structures.
  bool enableSettlements = true; ///< Stamp Layer 5 settlement plateaus.
  bool enableRoads = true;       ///< Stamp civilization road ribbons.
  bool enableFloraProps = true;  ///< Populate flora, outcrops, vibe props, and canopy impostors.
  bool enableStructures = true;  ///< Stamp StructureSystem Beardifier pads & spline abutments.
};

/// Deterministic spawn instance (flora, rock outcrop, vibe prop, wonder structure, or ore vein).
struct ChunkSpawnInstance
{
  std::string kind;
  double lx = 0.0; ///< Chunk-local X coordinate (m).
  double y = 0.0;  ///< Playable world Y coordinate including sink offset (m).
  double lz = 0.0; ///< Chunk-local Z coordinate (m).
  double scale = 1.0;
  bool hasScaleVec = false;
  double scaleX = 1.0, scaleY = 1.0, scaleZ = 1.0;
  double yaw = 0.0; ///< Heading angle around vertical axis (rad).
  bool hasTilt = false;
  double tiltX = 0.0, tiltZ = 0.0; ///< Slope/wind lean angles (rad).
  bool hasRockMeta = false;
  std::array<float, 4> rockMeta{ 0.0f, 0.0f, 0.0f, 0.0f };
  std::array<float, 4> elemMeta{ 0.0f, 0.0f, 0.0f, 0.0f };
  bool hasInteractable = false;
  std::string category;
  std::string interactId;
  std::string lithology;
  std::string tool;
  std::string wonderId;
  std::vector<std::string> roles;
  double maturity = 1.0;
  double yieldMult = 1.0;
  double weathering = 0.45;
};

/// Compact far-field woody canopy impostor instance for GPU-instanced LOD0/LOD1/LOD2 forests.
struct ChunkImpostorInstance
{
  std::string speciesId;
  float lx = 0.0f;      ///< Chunk-local X (m).
  float y = 0.0f;       ///< World Y grounded with slope sink (m).
  float lz = 0.0f;      ///< Chunk-local Z (m).
  float heightM = 6.0f; ///< Rendered canopy height (m).
  float radiusM = 3.0f; ///< Rendered canopy half-width (m).
  float yaw = 0.0f;     ///< World heading around vertical axis (rad).
  float tint = 0.5f;    ///< Per-instance variation seed in [0, 1].
};

/// Compact near-field GPU groundcover tuft (meadow grass / steppe tuft / forest fern / moss-sedge) generated in C++.
struct ChunkGroundcoverInstance
{
  float lx = 0.0f;        ///< Chunk-local X (m).
  float y = 0.0f;         ///< World Y grounded on terrain surface (m).
  float lz = 0.0f;        ///< Chunk-local Z (m).
  float scale = 1.0f;     ///< Tuft scale multiplier.
  float yaw = 0.0f;       ///< World heading around vertical axis (rad).
  float r = 0.30f;        ///< Biome-tinted sRGB red in [0, 1].
  float g = 0.58f;        ///< Biome-tinted sRGB green in [0, 1].
  float b = 0.26f;        ///< Biome-tinted sRGB blue in [0, 1].
  std::uint8_t style = 0; ///< 0=meadow_grass, 1=steppe_tuft, 2=forest_fern, 3=moss_sedge.
};

/// Engine-agnostic chunk heightfield, per-vertex attributes, and deterministic spawn list.
struct ChunkData
{
  int cx = 0;
  int cz = 0;
  int resolution = 24;
  int stride = 25;
  double chunkSizeM = 128.0; ///< Chunk horizontal edge length (m).
  double stepM = 0.0;        ///< Vertex grid spacing (m).
  double x0 = 0.0;           ///< Chunk world-space origin X (m).
  double z0 = 0.0;           ///< Chunk world-space origin Z (m).

  std::vector<double> heights;
  std::vector<Eigen::Vector3f> smoothNormals;
  std::vector<int> cellIds;
  std::vector<float> riverMasks;
  std::vector<float> valleyMasks;
  std::vector<float> roadMasks;
  std::vector<float> settlePadBlends;
  std::vector<double> riverWaterYs;
  std::vector<double> snowlineYs;
  std::vector<int> shaderPats;
  std::vector<float> weatherVals;
  std::vector<std::uint8_t> wonderSurfFlags;
  std::vector<std::array<float, 3>> wonderSurfRgb;
  std::vector<std::uint8_t> wonderCliffFlags;
  std::vector<std::array<float, 3>> wonderCliffRgb;
  std::vector<int> wonderShaderIds;
  std::vector<float> wonderFxStrengths;
  std::vector<float> feVals;
  std::vector<float> cuVals;
  std::vector<float> sVals;
  std::vector<float> mnVals;
  std::vector<float> auVals;
  std::vector<int> altIds;
  std::vector<float> altStrs;
  std::vector<int> veinIds;
  std::vector<float> veinStrs;
  std::vector<float> grainScales;
  std::vector<float> foldVals;
  std::vector<float> faultVals;
  std::vector<float> diffVals;
  std::vector<BlendedStrategy> strats;
  std::vector<std::string> lfIds;
  std::vector<double> lfPrimaryWeights;
  std::vector<double> macroElevs;
  std::vector<float> riverFlowXs;
  std::vector<float> riverFlowZs;
  std::vector<float> riverSignedDists;
  std::vector<float> riverDischarges;
  std::vector<float> wonderBlends;
  std::vector<float> windXs;
  std::vector<float> windZs;
  std::vector<float> windSpeeds;
  std::vector<float> iceMasks;
  std::vector<float> localTempsC;
  std::vector<std::array<float, 3>> waterTints;
  std::vector<int> groundFabricIds;
  std::vector<float> groundWetnesses;
  std::vector<float> soilDepthsM;
  std::vector<float> rockExposureBiases;
  std::vector<float> snowBiases;
  std::vector<double> waterSurfaceYs;
  std::vector<float> waterDepthsM;
  std::vector<float> waterSalinities;
  std::vector<float> waterTurbidities;
  std::vector<float> waterFlowVelXs;
  std::vector<float> waterFlowVelZs;
  std::vector<std::uint8_t> waterTypes;

  int midCell = 0;
  SampleDetail midDetail{};
  std::vector<ChunkSpawnInstance> spawns;
  std::vector<ChunkImpostorInstance> impostors;
  std::vector<ChunkGroundcoverInstance> groundcover;
};

/// Compute biome- & landform-aware river/lake water tint (sRGB, harmonious with shallow ocean).
std::array<float, 3> ComputeBiomeWaterTint(const std::string& biomeId, const std::string& landformId, double tempC, double precipM);

/// Interpolate legacy terrain rule parameters around dirUnit using inverse-cube weights.
BlendedStrategy EvaluateBlendedStrategy(const Math::SurfaceGrid& grid,
                                        const Geo::PlanetarySurface& surface,
                                        const std::vector<Geo::BiosphereCellState>* bioCells,
                                        const std::vector<TerrainRule>& rules,
                                        const Math::Vec& dirUnit,
                                        int* outCell = nullptr);

/// Interpolate local equilibrium snowline elevation (m) across centerCell and its 1-ring neighbors.
double ComputeBlendedSnowlineM(const WorldTerrainContext& ctx, const Math::Vec& dirUnit, int centerCell);

/// Sample full surface height, biome/lithology, hydrology, roads, wonders, and settlement pads at (wx, wz).
SampleDetail SampleWorldSurface(const WorldTerrainContext& ctx, const TangentFrame& frame, double wx, double wz, double reliefScale, std::uint64_t regionSeed);

/// Discrete water body classification for physics, rendering, and gameplay interaction.
enum class WaterBodyType : std::uint8_t
{
  None = 0,
  Ocean = 1,
  River = 2,
  Lake = 3,
  Pond = 4,
  Marsh = 5,
};

/// Authoritative 3D volumetric water query result at a world (wx, wz) point (bit-exact with rendered water mesh).
struct WaterSample
{
  bool hasWater = false;
  bool isFrozen = false;
  WaterBodyType type = WaterBodyType::None;
  double waterSurfaceY = 0.0; ///< Free-surface elevation W(x,z) (playable m).
  double bedY = 0.0;          ///< Terrain bed elevation B(x,z) (playable m).
  double depthM = 0.0;        ///< True 3D water column depth max(0, W - B) (playable m).
  float flowVelX = 0.0f;      ///< Surface current velocity X (m/s).
  float flowVelZ = 0.0f;      ///< Surface current velocity Z (m/s).
  float salinity01 = 0.0f;    ///< 0 = fresh, 1 = marine.
  float turbidity01 = 0.25f;  ///< 0 = crystal clear, 1 = turbid.
  float tempC = 14.0f;
  std::array<float, 3> tintRgb{ 0.11f, 0.48f, 0.68f };
};

/// Sample authoritative surface detail including multi-landform rule-graph height and water-mask blending at (wx, wz).
SampleDetail SampleAuthoritativeSurface(const WorldTerrainContext& ctx, const TangentFrame& frame, double wx, double wz, double reliefScale, std::uint64_t regionSeed);

/// Query authoritative 3D volumetric water depth, free-surface elevation, flow vector, salinity, and turbidity at (wx, wz).
WaterSample SampleWaterAt(const WorldTerrainContext& ctx, const TangentFrame& frame, double wx, double wz, double reliefScale, std::uint64_t regionSeed);

/// Convenience wrapper returning only playable surface height (m) and optional cell/strategy outputs.
double SampleWorldHeight(const WorldTerrainContext& ctx,
                         const TangentFrame& frame,
                         double wx,
                         double wz,
                         double reliefScale,
                         std::uint64_t regionSeed,
                         int* outCell = nullptr,
                         BlendedStrategy* outStrategy = nullptr);

/// Build a MacroSampleFn binding RuleGraphEngine evaluation to the authoritative planetary surface.
MacroSampleFn MakeRuleGraphMacroSampler(const WorldTerrainContext& ctx, const TangentFrame& frame, std::uint64_t regionSeed);

/// Apply planetary tectonic GeoEdifices (sparse volcanoes, calderas, 1D island arcs, guyot chains, Darwinian atolls) at (wx, wz).
void ApplyGeoEdificesToPoint(const WorldTerrainContext& ctx,
                             const TangentFrame& frame,
                             double wx,
                             double wz,
                             double macroElevM,
                             double& ioHeight,
                             float& ioRiverMask,
                             float& ioLakeMask,
                             double& ioLakeWaterY,
                             float settlementPadBlend = 0.0f,
                             float wonderBlend = 0.0f);

/// Generate deterministic chunk heightfield, seamless border normals, attributes, and spawn/impostor instances.
ChunkData BuildChunkData(const WorldTerrainContext& ctx,
                         const TangentFrame& frame,
                         int cx,
                         int cz,
                         double chunkSizeM,
                         int resolution,
                         double reliefScale,
                         std::uint64_t regionSeed,
                         bool includeSpawns,
                         bool includeImpostors = false);

/// Populate deterministic chunk spawns (flora, outcrops, vibe props, wonder props) from an already-sampled ChunkData heightgrid.
void PopulateChunkSpawns(const WorldTerrainContext& ctx, const TangentFrame& frame, ChunkData& cd, double reliefScale, std::uint64_t regionSeed);

/// Populate far-field octahedral canopy impostors aligned with competitive stand exclusion.
void PopulateChunkImpostors(const WorldTerrainContext& ctx, const TangentFrame& frame, ChunkData& cd, std::uint64_t regionSeed, bool includeSpawns);

/// Populate lightweight near-field GPU instanced groundcover tufts (grass / ferns / moss) for LOD0 chunks.
void PopulateChunkGroundcover(const WorldTerrainContext& ctx, ChunkData& cd, std::uint64_t regionSeed);
} // namespace Derivia::WorldGen
