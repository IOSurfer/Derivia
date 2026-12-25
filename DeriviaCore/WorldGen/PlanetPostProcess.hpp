#pragma once

#include "DeriviaCore/Geoscience/Civilization.hpp"
#include "DeriviaCore/Geoscience/Surface.hpp"
#include "DeriviaCore/Math/Spatial/KdTree.hpp"
#include "DeriviaCore/Math/Sphere/Grid.hpp"
#include "DeriviaCore/WorldGen/LandformCompetition.hpp"
#include "DeriviaCore/WorldGen/StructureSystem.hpp"
#include "DeriviaCore/WorldGen/WorldCatalog.hpp"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace Derivia::WorldGen
{
/// Directed river segment linking dual cells with Strahler order and C1 spline neighbors.
struct RiverLink
{
  int fromCell = 0;
  int toCell = 0;
  double discharge = 0.0; ///< Accumulated runoff discharge (m^3 / s).
  int strahlerOrder = 1;
  int prevCell = -1;
  int nextCell = -1;
  bool isDeltaMouth = false;
  bool isHeadwater = false;
  double elevFromM = 0.0; ///< Upstream cell elevation (m).
  double elevToM = 0.0;   ///< Downstream cell elevation (m).
};

/// Persistent continental Great Lake or endorheic sea derived from Priority-Flood depressions.
struct PlanetaryLake
{
  int id = 0;
  int anchorCell = 0;
  double waterElevM = 0.0; ///< Flat lake surface elevation relative to sea level (m).
  double maxDepthM = 0.0;  ///< Maximum bathymetric depression depth (m).
  double areaKm2 = 0.0;    ///< Total lake surface area (km^2).
  bool isEndorheic = false;
  std::vector<int> cells;
};

/// Planetary river network, Great Lakes, and 2-ring incident cell index derived from Priority-Flood drainage.
struct HydrologyNetwork
{
  std::vector<RiverLink> rivers;        ///< Display subset (scales with grid level).
  std::vector<RiverLink> terrainRivers; ///< Terrain carving subset (scales with grid level).
  std::vector<std::vector<int>> cellRivers;
  std::vector<PlanetaryLake> lakes;     ///< Persistent Great Lakes and endorheic seas.
  std::vector<double> cellLakeSurfaceM; ///< Per-cell lake surface elevation (m), or -1e9 when dry.
  int maxStrahler = 1;
  int continentalTrunks = 0;
  int maxChainCells = 0;
  int deltaMouths = 0;
  int deltaSampleCell = -1;
  int trunkSampleCell = -1;
  std::map<int, int> orderCounts;
};

/// Deterministically placed planetary wonder instance with unit sphere anchor.
struct PlacedWonder
{
  std::string wonderId;
  std::string name;
  std::string sdfStamp;
  std::string scaleTier = "landmark";
  int cellId = 0;
  double elevM = 0.0;     ///< Macro cell elevation (m).
  double radiusM = 640.0; ///< Footprint radius (m).
  double reliefM = 120.0; ///< Target relief (m).
  std::string biomeOverride;
  bool hasSurfaceRgb = false;
  float surfaceR = 0.5f, surfaceG = 0.5f, surfaceB = 0.5f;
  bool hasCliffRgb = false;
  float cliffR = 0.4f, cliffG = 0.4f, cliffB = 0.4f;
  std::string poiLabel;
  std::string reason;
  Math::Vec sphereDir{ 0.0, 0.0, 1.0 };
  double microTempOffsetC = 0.0; ///< Local microclimate temperature offset (deg C).
  double microPrecipMult = 1.0;
  int wonderShaderId = 0;
  std::string strataSummary;
  double oreDensity = 0.40;
  std::vector<std::string> orePropKinds;
  std::vector<std::string> structureKinds;
  std::vector<std::string> floraBoostTags;
  double floraDensityMult = 1.0;
  double innerClearRadiusNorm = 0.35;
  std::vector<std::string> propKinds;
};

/// Flattened settlement plateau anchor placed from civilization simulation or fallback sites.
struct PlacedSettlementPad
{
  std::string settlementId;
  std::string name;
  std::string settlementType; ///< port_city, town, village, outpost, or tribe.
  int cellId = 0;
  int tier = 1;
  bool isCapital = false;
  bool isCoastal = false;
  Math::Vec sphereDir{ 0.0, 0.0, 1.0 };
  double padRadiusM = 110.0; ///< Inner flat plateau radius (m).
  double blendSkirtM = 55.0; ///< Outer Hermite blend skirt width (m).
  double targetPlayY = 12.0; ///< Scaled playable plateau height (m).
  std::string biomeId;
  std::string lithologyId;
};

/// Discrete tectonic-coupled planetary geological edifice category (replaces dense cellular volcano/atoll grids).
enum class GeoEdificeKind : std::uint8_t
{
  Stratovolcano = 0,    ///< Asymmetric composite stratovolcano massif with rift arms & optional sector collapse.
  Caldera = 1,          ///< Large irregular collapse caldera with ignimbrite apron, resurgent dome & central lake.
  ShieldVolcano = 2,    ///< Ultra-broad Hawaiian basaltic shield with dual rift zones.
  IslandArcVolcano = 3, ///< Emergent volcanic island along a 1D subduction arc spine with submerged connecting ridge.
  SeamountGuyot = 4,    ///< Age-progressive 1D hotspot seamount / flat-topped guyot along plate motion track.
  CoralAtoll = 5,       ///< Darwinian organic broken-ring coral atoll / Bora-Bora barrier reef with tidal passes.
};

/// Deterministically placed macro geological edifice or 1D arc-chain node anchored on the unit sphere.
struct PlacedGeoEdifice
{
  GeoEdificeKind kind = GeoEdificeKind::Stratovolcano;
  int cellId = 0;
  std::uint64_t seed = 0;
  Math::Vec sphereDir{ 0.0, 0.0, 1.0 }; ///< Unit sphere anchor direction.
  Math::Vec axisDir{ 1.0, 0.0, 0.0 };   ///< Tangent tectonic strike / rift / motion unit vector on sphere.
  double radiusM = 3400.0;              ///< Outer footprint radius in playable meters.
  double heightM = 180.0;               ///< Peak vertical relief or target emergent rim height (playable m).
  double elongation = 1.25;             ///< Elliptical / rift-zone elongation ratio in [1.0, 2.8].
  double craterRatio = 0.14;            ///< Summit crater or caldera inner radius ratio in [0.0, 0.72].
  double craterDepthM = 28.0;           ///< Crater / caldera collapse depth (playable m).
  double breachAngleRad = 0.0;          ///< Azimuth of flank sector collapse or primary tidal pass (rad).
  double breachStrength = 0.0;          ///< Sector collapse / rim breach intensity in [0.0, 1.0].
  double ageProgress01 = 0.0;           ///< Evolutionary age in [0, 1] (0 = young cone, 1 = flat guyot / mature atoll).
  double ridgeLinkWidthM = 0.0;         ///< Half-width of submarine arc/hotspot connecting ridge (playable m).
  Math::Vec linkNextDir{ 0.0, 0.0, 0.0 };
  bool hasLinkNext = false;
  bool hasCalderaLake = false;
  bool hasCentralIsland = false; ///< Barrier-reef stage with eroded central volcanic island.
};

/// Complete engine-agnostic derived planetary dataset shared by clients and headless servers.
struct PlanetDerivedData
{
  HydrologyNetwork hydro;
  std::vector<std::vector<int>> cellRoads;
  PlanetTopologyFields topology;
  std::vector<double> cellWeathering;
  std::vector<double> cellFePpm;
  std::vector<double> cellCuPpm;
  std::vector<double> cellSPpm;
  std::vector<double> cellMnPpm;
  std::vector<double> cellAuPpm;
  std::vector<int> cellAltId;
  std::vector<float> cellAltStrength;
  std::vector<int> cellVeinId;
  std::vector<float> cellVeinStrength;
  std::vector<std::string> cellSourceLith;
  std::vector<int> cellLandformPrimary;
  std::vector<int> cellLandformSecondary;
  std::vector<double> cellLandformPrimaryWeight;
  std::vector<int> cellBiomePrimary;
  std::vector<int> cellBiomeSecondary;
  std::vector<double> cellBiomePrimaryWeight;
  std::vector<std::vector<float>> cellFloraRuleSuitability; ///< Precomputed planetary suitability [ruleIdx][cellId] in [0, 1].
  std::vector<PlacedWonder> placedWonders;
  std::vector<PlacedSettlementPad> placedSettlements;
  std::vector<PlacedGeoEdifice> placedEdifices;
  std::vector<PlacedStructure> placedStructures;
  std::map<std::string, int> wonderCandidateCounts;
  Math::Spatial::KdTree3 wonderIndex;     ///< Prebuilt 3D KD-tree over placedWonders sphere directions.
  Math::Spatial::KdTree3 settlementIndex; ///< Prebuilt 3D KD-tree over placedSettlements sphere directions.
  Math::Spatial::KdTree3 edificeIndex;    ///< Prebuilt 3D KD-tree over placedEdifices sphere directions.
  Math::Spatial::KdTree3 structureIndex;  ///< Prebuilt 3D KD-tree over placedStructures sphere directions.
  double maxWonderRadiusM = 0.0;          ///< Maximum wonder footprint radius for conservative sphere queries (m).
  double maxSettlementOuterRadiusM = 0.0; ///< Maximum settlement plateau + skirt radius (m).
  double maxEdificeRadiusM = 0.0;         ///< Maximum geological edifice footprint + ridge reach (m).
  double maxStructureRadiusM = 0.0;       ///< Maximum placed structure bounding radius including skirt/spline span (m).
};

/// Rebuild wonder, settlement, and geological edifice 3D KD-tree spatial indices on derived data.
void RebuildPlanetSpatialIndices(PlanetDerivedData& derived);

/// Deterministically place sparse tectonic volcanoes, calderas, 1D island arcs, hotspot chains, and Darwinian coral atolls.
void RebuildPlanetGeoEdifices(const Math::SurfaceGrid& grid,
                              const Geo::PlanetarySurface& surface,
                              double radiusMeters,
                              std::uint64_t seed,
                              const WorldGenCatalogs& wg,
                              PlanetDerivedData& derived);

/// Extract Barnes (2014) Priority-Flood hydrology, Strahler orders (1..6), and 2-ring incident index.
HydrologyNetwork BuildHydrologyNetwork(const Math::SurfaceGrid& grid, const Geo::PlanetarySurface& surface, const HydrologyTuning* tuning = nullptr);

/// Build a deduplicated 1-ring incident cell index for non-maritime road links.
std::vector<std::vector<int>> BuildRoadCellIndex(const Math::SurfaceGrid& grid, const std::vector<Geo::RoadLink>& roads);

/// Assemble flat PlanetCellInputs arrays for spherical rule-graph and MRF Softmax evaluation.
PlanetCellInputs BuildPlanetCellInputs(const Math::SurfaceGrid& grid, const Geo::PlanetarySurface& surface, const PlanetDerivedData& derived, const WorldGenCatalogs* wg = nullptr);

/// Run full-planet landform competition and update primary/secondary winner arrays in derived.
void RecomputePlanetLandforms(const Math::SurfaceGrid& grid, const Geo::PlanetarySurface& surface, std::uint64_t seed, const WorldGenCatalogs& wg, PlanetDerivedData& derived);

/// Run full-planet terrestrial + marine biome competition and update primary/secondary winner arrays in derived.
void RecomputePlanetBiomes(const Math::SurfaceGrid& grid, const Geo::PlanetarySurface& surface, std::uint64_t seed, const WorldGenCatalogs& wg, PlanetDerivedData& derived);

/// Populate topology, weathering, geochemistry, alteration/vein signatures, landforms, wonders, and settlement pads.
void PopulatePlanetDerivedData(const Math::SurfaceGrid& grid,
                               const Geo::PlanetarySurface& surface,
                               const Geo::CivState* civ,
                               bool hasEras,
                               int capitalCell,
                               double radiusMeters,
                               double verticalScale,
                               std::uint64_t seed,
                               const WorldGenCatalogs* wg,
                               PlanetDerivedData& derived,
                               double horizontalScale = 50.0);
} // namespace Derivia::WorldGen
