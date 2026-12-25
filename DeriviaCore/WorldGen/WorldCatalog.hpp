#pragma once

#include "DeriviaCore/Geoscience/Surface.hpp"
#include "DeriviaCore/WorldGen/FloraRegistries.hpp"
#include "DeriviaCore/WorldGen/LandformCompetition.hpp"
#include "DeriviaCore/WorldGen/StructureSystem.hpp"
#include "DeriviaCore/WorldGen/WorldGenTuning.hpp"

#include <array>
#include <string>
#include <utility>
#include <vector>

namespace Derivia::WorldGen
{
/// Legacy terrain strategy rule loaded from terrain_rules.json (fallback when worldgen catalogs are absent).
struct TerrainRule
{
  std::string id = "temperate_granite_highlands";
  std::string name = "Temperate Granite Highlands";
  int priority = 0;
  bool hasMinTemp = false, hasMaxTemp = false;
  double minTempC = -999.0, maxTempC = 999.0;
  bool hasMinPrecip = false, hasMaxPrecip = false;
  double minPrecipM = 0.0, maxPrecipM = 999.0;
  bool hasMinElev = false, hasMaxElev = false;
  double minElevM = -99999.0, maxElevM = 99999.0;
  std::vector<std::string> biomeIds;
  std::vector<std::string> lithologies;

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

/// Bedrock lithology catalog entry with procedural rock texture operator parameters.
struct LithologyDef
{
  std::string id;
  std::string name;
  std::string sourceLithology = "Granitic";
  int shaderPattern = 3;
  float baseR = 0.52f, baseG = 0.50f, baseB = 0.48f;
  float cliffR = 0.36f, cliffG = 0.35f, cliffB = 0.35f;
  double weatheringSens = 0.50;
  float feR = 0.62f, feG = 0.30f, feB = 0.16f;
  float cuR = 0.20f, cuG = 0.64f, cuB = 0.52f;
  float sR = 0.88f, sG = 0.80f, sB = 0.24f;
  float mnR = 0.24f, mnG = 0.20f, mnB = 0.26f;
  float auR = 0.96f, auG = 0.78f, auB = 0.24f;
  float grainScale = 0.50f;
  float foldSusceptibility = 0.45f;
  float faultSusceptibility = 0.55f;
  float porosityDiffusivity = 0.45f;
  float bumpStrength = 0.48f;
  float dipDeg = 12.0f; ///< Bedding dip angle (deg).
  std::string outcropArchetype = "blocky_granite_tor";
  std::vector<std::string> tags;
  std::vector<std::string> roles;
  std::string tool = "rock_hammer";
  double hardness = 5.0;
  std::vector<std::string> specimenPool;
};

/// Landform morphology definition with optional bound terrain rule graph JSON.
struct LandformDef
{
  std::string id;
  std::string name;
  double ridgeWeight = 0.65;
  double ridgePower = 1.38;
  double terraceStrength = 0.18;
  double terraceStepM = 14.0; ///< Terrace step height (m).
  double mesaPower = 1.0;
  double canyonDepthM = 18.0; ///< Canyon carve depth (m).
  double karstWeight = 0.12;
  double glacierCarve = 0.08;
  double duneWeight = 0.0;
  double calderaWeight = 0.0;
  double flatness = 0.50;
  double reliefAmpM = 96.0; ///< Relief amplitude (m).
  std::string terrainGraphFile;
  std::string terrainGraphJson;
  std::string domain = "land"; ///< Competition domain: "land" or "ocean".
  std::vector<std::string> tags;
};

/// Biome climate envelope and surface palette definition.
struct BiomeDef
{
  std::string id;
  std::string name;
  std::string koppenCode;
  int priority = 0;
  bool hasMinTemp = false, hasMaxTemp = false;
  double minTempC = -999.0, maxTempC = 999.0; ///< Temperature envelope (deg C).
  bool hasMinPrecip = false, hasMaxPrecip = false;
  double minPrecipM = 0.0, maxPrecipM = 999.0; ///< Precipitation envelope (m / yr).
  bool hasMinElev = false, hasMaxElev = false;
  double minElevM = -99999.0, maxElevM = 99999.0; ///< Elevation envelope (m).
  double soilDepthM = 0.8;                        ///< Mean soil depth (m).
  float surfaceR = 0.30f, surfaceG = 0.60f, surfaceB = 0.32f;
  float shoreR = 0.82f, shoreG = 0.74f, shoreB = 0.52f;
  float snowR = 0.94f, snowG = 0.97f, snowB = 1.0f;
  bool hasWaterTint = false;
  float waterTintR = 0.11f, waterTintG = 0.48f, waterTintB = 0.68f;
  int groundFabricId = 0;      ///< Procedural flat-ground fabric ID in [0, 7].
  std::string domain = "land"; ///< Competition domain: "land" or "ocean".
  std::string distGraphFile;
  std::string distGraphJson;
  std::string surfaceGraphFile;
  std::string surfaceGraphJson;
  std::vector<std::string> tags;
};

/// Flora species catalog entry with optional procedural morphology DAG (.flora.morph.json).
struct FloraDef
{
  std::string id;
  std::string name;
  std::string grammar;
  double heightM = 4.0; ///< Nominal mature height (m).
  std::vector<std::string> tags;
  std::vector<std::string> roles;
  double minMaturity = 0.50;
  double maxMaturity = 1.50;
  std::string tool = "axe";
  std::vector<std::string> yieldPool;
  std::string morphGraphFile;
  std::string morphGraphJson;
  bool preferMorphGraph = false;
  std::string wildOrigin = "wild_native"; ///< "wild_native", "wild_progenitor", or "cultivated_only".
  bool wildSpawnEnabled = true;           ///< False for cultivated_only domesticated crops (never spawned in wild chunks).
  bool morphGraphIsFallback = false;      ///< True when morphGraphJson was synthesized from the grammar family.
  std::array<float, 3> trunkRgb{ 0.36f, 0.24f, 0.16f };
  std::array<float, 3> foliageRgb{ 0.22f, 0.50f, 0.30f };
  std::array<float, 3> accentRgb{ 0.30f, 0.58f, 0.34f };
  std::vector<std::string> functionalGroups;
};

/// Return true when a species' climate tags are compatible with a site temperature (deg C) and precipitation (m / yr).
bool FloraClimateCompatible(const FloraDef& f, double tempC, double precipM);

/// Ambient vibe prop catalog entry.
struct PropDef
{
  std::string id;
  std::string name;
  std::string archetype;
  double minScale = 0.85;
  double maxScale = 1.35;
  std::vector<std::string> tags;
  std::string tool = "inspect";
  std::vector<std::string> cluePool;
};

/// Holistic 7-pillar geographic wonder catalog entry.
struct WonderDef
{
  std::string id;
  std::string name;
  std::string sdfStamp;
  std::string scaleTier = "landmark";
  double radiusM = 640.0; ///< Footprint radius (m).
  double reliefM = 120.0; ///< Vertical relief target (m).
  int maxInstances = 2;
  double minSpacingKm = 900.0; ///< Minimum spacing between wonders (km).
  bool requireLand = true;
  std::vector<std::string> requiredLithologies;
  bool hasMinElev = false, hasMaxElev = false;
  double minElevM = -99999.0, maxElevM = 99999.0; ///< Elevation envelope (m).
  bool hasMinTemp = false, hasMaxTemp = false;
  double minTempC = -999.0, maxTempC = 999.0; ///< Temperature envelope (deg C).
  bool hasMinPrecip = false, hasMaxPrecip = false;
  double minPrecipM = 0.0, maxPrecipM = 999.0; ///< Precipitation envelope (m / yr).
  double minDischargeM3S = 0.0;                ///< Minimum river discharge (m^3 / s).
  bool hasMaxCrustAge = false;
  double maxCrustAgeMyr = 1e9; ///< Maximum crustal age (Myr).
  std::string biomeOverride;
  bool hasSurfaceRgb = false;
  float surfaceR = 0.5f, surfaceG = 0.5f, surfaceB = 0.5f;
  bool hasCliffRgb = false;
  float cliffR = 0.4f, cliffG = 0.4f, cliffB = 0.4f;
  std::string poiLabel;
  std::vector<std::string> tags;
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

/// Local sub-chunk micro-site suitability configuration attached to a flora distribution rule or .flora.dist.json.
struct FloraMicroSiteConfig
{
  std::string domain = "land"; ///< "land", "freshwater", "shoreline", or "ocean".
  double maxSlopeDeg = 35.0;
  double optSlopeDeg = 6.0;
  double minHeightAboveWaterM = 0.6;
  double maxHeightAboveWaterM = 1.0e5;
  double minWaterDepthM = 0.0; ///< Water depth minimum (m; > 0 for submerged ocean or freshwater flora).
  double maxWaterDepthM = 0.0; ///< Water depth maximum (m; > 0 for submerged ocean, freshwater, or shoreline flora).
  double minWetness = 0.0;
  double maxWetness = 1.0;
  double minSoilDepthM = 0.0;
  double maxRockExposure = 1.0;
  double minSnowlineMarginM = 8.0;
  double riverAffinity = 0.0;       ///< > 0 prefers riverbanks/valleys; < 0 avoids floodplains.
  double canopyShadeAffinity = 0.0; ///< > 0 understory prefers dense forest vegCover; < 0 sun-loving pioneer.
  double patchScaleM = 58.0;
  double patchThreshold = 0.0; ///< Minimum coherent stand noise in [0, 1].
  double minSpacingM = 4.0;    ///< Self-thinning minimum distance (m).
  double macroThreshold = 0.12;
  bool allowFloating = false; ///< True for freshwater guilds supporting floating surface-anchored flora (lotus, waterlily).
};

/// Flora ecological distribution binding rule (macro planetary .flora.dist.json + micro-site evaluator).
struct FloraBindingRule
{
  std::string id;
  std::string name;
  std::string domain = "land";              ///< "land", "freshwater", "shoreline", or "ocean".
  std::string stratum = "canopy";           ///< "canopy", "understory", "groundcover", "aquatic", "marine", or "specialty".
  std::string exclusiveGroup;               ///< Competitive exclusion group (e.g. "canopy_dominant", "marine_benthic").
  std::vector<std::string> preferredBiomes; ///< Biomes granting strong macro competitive advantage to this guild.
  std::vector<std::string> targetTagsAll;
  std::vector<std::string> targetTagsAny;
  std::vector<std::string> excludeTags;
  EnvPredicate pred;
  double densityPerChunk = 8.0;
  std::string distributionMode = "clustered_stand";
  double minSpacingM = 4.0;    ///< Minimum self-thinning spacing (m).
  double patchScaleM = 58.0;   ///< Stand/grove noise patch scale (m).
  double standScaleM = 420.0;  ///< Macro competitive stand territory scale (m).
  double dominantShare = 0.82; ///< Fraction of placements assigned to the stand's primary dominant species.
  int maxSpeciesPerChunk = 2;  ///< Hard cap on unique species spawned by this rule in a single chunk.
  std::string distGraphFile;
  std::string distGraphJson;
  FloraMicroSiteConfig microSite{};
  bool hasMicroSite = false;
};

/// Per-biome flora suppression and species multiplier override.
struct BiomeFloraOverride
{
  std::string biomeId;
  std::vector<std::string> suppressTags;
  std::vector<std::pair<std::string, double>> speciesMultipliers;
};

/// Ambient vibe prop binding rule.
struct PropVibeRule
{
  std::string id;
  std::vector<std::string> targetTagsAll;
  std::vector<std::string> targetTagsAny;
  EnvPredicate pred;
  double densityPerChunk = 2.0;
};

/// Interactable rock outcrop binding rule.
struct OutcropRule
{
  std::string id;
  std::string lithologyId;
  EnvPredicate pred;
  double densityPerChunk = 2.0;
  double minWeathering = 0.0;
  double maxWeathering = 1.0;
};

/// Complete engine-agnostic 4-layer world generation catalog set.
struct WorldGenCatalogs
{
  std::vector<LithologyDef> lithologies;
  std::vector<LandformDef> landforms;
  std::vector<BiomeDef> biomes;
  std::vector<FloraDef> flora;
  std::vector<PropDef> props;
  std::vector<WonderDef> wonders;
  LandformCompetitionConfig competition;
  LandformCompetitionConfig biomeCompetition;
  std::vector<FloraBindingRule> floraRules;
  std::vector<BiomeFloraOverride> biomeFloraOverrides;
  std::vector<PropVibeRule> propRules;
  std::vector<OutcropRule> outcropRules;
  std::vector<StructureRuleDef> structureRules;
  FloraSpeciesRegistry floraSpeciesRegistry;
  FloraDistributionRegistry floraDistributionRegistry;
  FloraModelRegistry floraModelRegistry;
  WorldGenTuning tuning{};
  std::string contentHash; ///< Deterministic 64-bit FNV-1a hex digest across catalogs, graphs, rules, and tuning.
  std::string sourceDir;
};

/// Compute a deterministic 16-character lowercase hex FNV-1a content hash for worldgen synchronization checks.
std::string ComputeWorldGenContentHash(const WorldGenCatalogs& wg);

/// Parse legacy terrain_rules.json sorted descending by priority.
std::vector<TerrainRule> LoadTerrainRulesFile(const std::string& rulesPath);

/// Load all worldgen catalogs, macros, terrain DAGs, distribution DAGs, and binding rules.
WorldGenCatalogs LoadWorldGenDir(const std::string& worldgenDir);

/// Return true if tag appears in tags.
bool HasTag(const std::vector<std::string>& tags, const std::string& tag);

/// Test environmental envelope predicate against local conditions.
bool MatchesEnv(const EnvPredicate& p, double tempC, double precipM, double elevM, double slopeDeg, double soilM, const std::string& lith);

/// Infer a coarse host lithology class name from planetary cell surface state.
std::string CellLithologyGuess(const Geo::CellSurface& cs, const GeochemistryTuning* tuning = nullptr);

/// Deterministically select a lithology catalog entry matching srcLith for cellId.
const LithologyDef* FindLithologyForCell(const WorldGenCatalogs& wg, const std::string& srcLith, int cellId);

/// Select the default lithology catalog entry matching srcLith.
const LithologyDef* FindLithologyForSource(const WorldGenCatalogs& wg, const std::string& srcLith);

/// Find a landform catalog entry by ID (falling back to the first entry if present).
const LandformDef* FindLandformById(const WorldGenCatalogs& wg, const std::string& id);

/// Find a biome catalog entry by ID (returns nullptr if absent).
const BiomeDef* FindBiomeById(const WorldGenCatalogs& wg, const std::string& id);

/// Match the highest-priority biome envelope for a planetary cell surface.
const BiomeDef* MatchWorldgenBiome(const WorldGenCatalogs& wg, const Geo::CellSurface& cs);

/// Match the highest-priority legacy terrain rule for a planetary cell surface.
const TerrainRule& MatchTerrainRule(const std::vector<TerrainRule>& rules, const Geo::CellSurface& cs, const std::string& biomeId, const std::string& lith);
} // namespace Derivia::WorldGen
