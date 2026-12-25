#pragma once

#include "DeriviaCore/Math/Sphere/Grid.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace Derivia::Geo
{
struct PlanetarySurface;
}

namespace Derivia::WorldGen
{
struct PlanetDerivedData;
struct SampleDetail;
struct TangentFrame;
struct WorldGenCatalogs;
struct WorldTerrainContext;

/// High-level category for a deterministically placed planetary structure.
enum class StructureKind : std::uint8_t
{
  Template = 0,   ///< Tier-A modular 1890s functional building template with Sims-4 cutaway layers.
  Spline = 1,     ///< Terrain-adaptive curved linear engineering structure (promenade, viaduct, walkway).
  Settlement = 2, ///< Multi-building settlement plateau anchor (bridged from placedSettlements).
  Ruin = 3,       ///< Wilderness POI / weathered historical ruin (strictly tagged `#ancient_ruin` when historic).
};

/// Terrain adaptation mode inspired by Minecraft Jigsaw Beardifier.
enum class BeardifierMode : std::uint8_t
{
  None = 0,           ///< No terrain height modification.
  Bury = 1,           ///< Embedded subterranean/cliffside anchor.
  BeardThin = 2,      ///< Gentle thin skirt flattening under small structures/foundations.
  BeardBox = 3,       ///< Full flat rounded-box pad with C1 Hermite skirt blend.
  SplineAbutment = 4, ///< Flat abutment pads ONLY at spline endpoints + corridor flora clearance (preserves rivers!).
};

/// Simulation LOD tier for autonomous NPCs & SmartObjects hosted inside a structure.
enum class SimTier : std::uint8_t
{
  WildernessCoarse = 0,
  TownFine = 1,
};

/// Data-driven structure placement rule defining site constraints, Beardifier pad, and /locate tags.
struct StructureRuleDef
{
  std::string id;
  std::string name;
  std::string nameZh;
  StructureKind kind = StructureKind::Template;
  std::string templateId;
  SimTier simTier = SimTier::WildernessCoarse;
  BeardifierMode beardifier = BeardifierMode::BeardThin;
  double footprintHalfW = 7.0;  ///< Local half-width in playable meters (m).
  double footprintHalfD = 6.0;  ///< Local half-depth in playable meters (m).
  double blendSkirtM = 10.0;    ///< C1 Hermite transition skirt outside footprint (m).
  double minElevM = -100.0;     ///< Minimum planetary cell elevation (m).
  double maxElevM = 6000.0;     ///< Maximum planetary cell elevation (m).
  double minRelief1RingM = 0.0; ///< Minimum 1-ring macro relief (m).
  double maxRelief1RingM = 9000.0;
  bool requireRiver = false;
  bool requireCoast = false;
  bool requireSlope = false;
  bool allowOcean = false;
  std::vector<std::string> preferredBiomes;
  std::vector<std::string> preferredLandforms;
  std::vector<std::string> excludeBiomes;
  std::vector<std::string> tags;
  int maxInstances = 8;
  double minSpacingPlayM = 3800.0; ///< Minimum playable-surface spacing between same-rule instances (m).
  std::uint64_t salt = 0x18900001ULL;
  double weight = 1.0;
  int splineControlCount = 5;
  double splineSpanM = 60.0;   ///< Target arc span for curved spline structures (m).
  double deckClearanceM = 9.5; ///< Target viaduct deck clearance above water surface (m).
};

/// Deterministically placed planetary structure anchored on the unit sphere with Beardifier metadata.
struct PlacedStructure
{
  std::string instanceId;
  std::string ruleId;
  std::string name;
  std::string nameZh;
  StructureKind kind = StructureKind::Template;
  std::string templateId;
  std::string regionPreset = "coastal_limestone"; ///< coastal_limestone | alpine_boreal | sandstone_oasis | bamboo_highland.
  SimTier simTier = SimTier::WildernessCoarse;
  BeardifierMode beardifier = BeardifierMode::BeardThin;
  int cellId = 0;
  std::uint64_t seed = 0;
  Math::Vec sphereDir{ 0.0, 0.0, 1.0 }; ///< Unit sphere anchor direction.
  double yawRad = 0.0;                  ///< Heading angle around vertical Y axis in local tangent frame (rad).
  double anchorPlayY = 4.0;             ///< Target playable elevation of foundation/deck anchor (m).
  double footprintHalfW = 7.0;          ///< Local half-width in playable meters (m).
  double footprintHalfD = 6.0;          ///< Local half-depth in playable meters (m).
  double blendSkirtM = 10.0;            ///< C1 Hermite transition skirt width (m).
  double boundingRadiusM = 20.0;        ///< Conservative 2D horizontal reach including skirt/spline span (m).
  std::string biomeId;
  std::string landformId;
  std::string lithologyId;
  std::vector<std::string> tags;
  std::vector<Math::Vec> splineControlDirs; ///< Ordered unit-sphere control points for spline archetypes.
  std::vector<double> splineControlPlayY;   ///< Playable Y elevation at each spline control point (m).
};

/// Unified result row returned by Minecraft-style /locate queries across structures, settlements, and wonders.
struct StructureLocateHit
{
  std::string instanceId;
  std::string ruleId;
  std::string name;
  std::string nameZh;
  std::string category = "structure"; ///< "structure", "settlement", or "wonder".
  std::string templateId;
  std::string regionPreset;
  int cellId = 0;
  Math::Vec sphereDir{ 0.0, 0.0, 1.0 };
  double anchorPlayY = 0.0;
  double distancePlayM = 0.0; ///< Great-circle playable surface distance from query origin (m).
  std::vector<std::string> tags;
};

/// Return the curated 1890s Belle Epoque & Scientific Expedition structure rule catalog (11 archetypes).
std::vector<StructureRuleDef> BuildDefaultStructureCatalog();

/// Parse structure placement rules from a JSON text buffer (returns empty vector on invalid/missing rules).
std::vector<StructureRuleDef> LoadStructureRulesJson(const std::string& jsonText);

/// Load structure placement rules from JSON (structure_sets.json), falling back to defaults if empty/invalid.
std::vector<StructureRuleDef> LoadStructureRulesFile(const std::string& jsonPath);

/// Map local biome, lithology, climate, and elevation to one of the 4 Phase 0 regional 1890s palettes.
std::string Resolve1890sRegionPreset(const std::string& biomeId, const std::string& lithologyId, double tempC, double precipM, double elevM);

/// Deterministically place templates, curved splines, and expedition ruins across the planet and rebuild indices.
void PopulatePlanetStructures(const Math::SurfaceGrid& grid,
                              const Geo::PlanetarySurface& surface,
                              double radiusMeters,
                              double horizontalScale,
                              double verticalScale,
                              std::uint64_t seed,
                              const WorldGenCatalogs* wg,
                              PlanetDerivedData& derived);

/// Apply a single placed structure's Beardifier terrain pad / spline abutment & flora clearance mask at (wx, wz).
void ApplySingleStructureBeardifier(const PlacedStructure& ps,
                                    const TangentFrame& frame,
                                    double wx,
                                    double wz,
                                    double& ioHeight,
                                    float& ioPadBlend,
                                    std::string& ioStructureId,
                                    SampleDetail* ioDetail = nullptr);

/// Apply all nearby placed structures' Beardifier pads via the prebuilt 3D KD-tree index at (wx, wz).
void ApplyStructureBeardifierToPoint(const WorldTerrainContext& ctx,
                                     const TangentFrame& frame,
                                     double wx,
                                     double wz,
                                     double& ioHeight,
                                     float& ioPadBlend,
                                     std::string& ioStructureId,
                                     SampleDetail* ioDetail = nullptr);

/// Query placed structure indices whose conservative footprint may intersect the sphere disk around centerDir.
std::vector<int> QueryStructuresInRadius(const PlanetDerivedData& derived, const Math::Vec& centerDir, double radiusPlayM, double playableRadiusM);

/// Locate nearest placed structures, settlements, and wonders matching queryOrTag (case-insensitive, supports `#tags`).
std::vector<StructureLocateHit> LocateStructures(const PlanetDerivedData& derived,
                                                 const Math::Vec& originDir,
                                                 double playableRadiusM,
                                                 const std::string& queryOrTag,
                                                 int maxResults = 12);

/// Return sorted unique list of searchable `#tags` present across placed structures, settlements, and wonders.
std::vector<std::string> CollectPlanetStructureTags(const PlanetDerivedData& derived);
} // namespace Derivia::WorldGen
