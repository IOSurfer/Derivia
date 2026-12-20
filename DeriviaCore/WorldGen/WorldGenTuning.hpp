#pragma once

#include <string>
#include <vector>

namespace Derivia::WorldGen
{
/// Tunable parameters for Barnes (2014) Priority-Flood hydrology and Strahler ordering.
struct HydrologyTuning
{
  double breachStepM = 0.05;             ///< Minimum downstream elevation step when breaching depressions (m).
  double minCellRunoffM3S = 12.0;        ///< Baseline headwater runoff floor (m^3 / s).
  double precipToRunoffScale = 185.0;    ///< Multiplier converting precipitation (m / yr) to runoff (m^3 / s).
  double minKeepDischargeM3S = 40.0;     ///< Minimum discharge retained for Strahler order-1 links (m^3 / s).
  int minOrder1ChainCells = 2;           ///< Minimum cell chain length for order-1 headwater links.
  int deltaMinOrder = 3;                 ///< Minimum Strahler order eligible for delta mouth tagging.
  double deltaMaxElevM = 220.0;          ///< Maximum elevation for inland/coastal delta mouth tagging (m).
  int maxTerrainRivers = 2400;           ///< Cap on river links retained for local terrain carving.
  int maxDisplayRivers = 550;            ///< Cap on trunk river links sent to planetary map overlays.
  double displayMinDischargeM3S = 140.0; ///< Minimum discharge for order-1 display river overlays (m^3 / s).
  int maxStrahlerOrder = 6;              ///< Upper clamp on computed Strahler stream orders.
  double trunkMinFallbackElevM = 80.0;   ///< Elevation threshold when selecting a fallback trunk sample cell (m).
  double domainWarpFreqPerM = 0.0022;    ///< World-space river meander warp frequency (1 / m).
  double domainWarpAmpM = 38.0;          ///< World-space river meander warp amplitude (m).
  double headwaterTaperFraction = 0.45;  ///< Fraction of headwater segment used to taper spring width.
  double baseOrderWidthM = 4.2;          ///< Base river half-width offset (m).
  double orderWidthScaleM = 4.8;         ///< Strahler order half-width multiplier (m).
  double orderWidthExponent = 1.72;      ///< Nonlinear Strahler order half-width exponent.
  double dischargeWidthScaleM = 8.5;     ///< Half-width growth per decade of discharge (m).
  double minRiverHalfWidthM = 9.0;       ///< Minimum river half-width clamp (m).
  double maxRiverHalfWidthM = 115.0;     ///< Maximum river half-width clamp (m).
  double valleyWidthMultiplier = 2.8;    ///< Ratio of outer carved valley half-width to channel half-width.
  double minValleyHalfWidthM = 38.0;     ///< Minimum outer valley half-width (m).
  double channelBaseDepthM = 4.0;        ///< Base incised channel depth at unit vertical norm (m).
  double channelDischargeDepthM = 3.5;   ///< Additional incised depth scaled by log10 discharge (m).
  double waterSurfaceBelowLandM = 1.5;   ///< Playable river surface drop below smoothed macro land datum (m).
};

/// Tunable parameters for coarse host-rock guessing, weathering, geochemistry, and alteration signatures.
struct GeochemistryTuning
{
  double gneissMinElevM = 2200.0;      ///< Elevation above which host rock defaults to Gneiss (m).
  double basaltMinOceanFrac = 0.55;    ///< Ocean fraction above which host rock defaults to Basaltic.
  double gabbroMinElevM = 900.0;       ///< Elevation threshold for Gabbroic transition (m).
  double gabbroMinOceanFrac = 0.25;    ///< Ocean fraction threshold for Gabbroic transition.
  double limestoneMaxElevM = 950.0;    ///< Maximum elevation for carbonate platform heuristic (m).
  double limestoneMinPrecipM = 0.72;   ///< Minimum precipitation for carbonate platform heuristic (m / yr).
  double limestoneMaxOceanFrac = 0.30; ///< Maximum ocean fraction for carbonate platform heuristic.
  double sedMaxPrecipM = 0.45;         ///< Precipitation ceiling for arid sedimentary heuristic (m / yr).

  double weatheringBase = 0.15;
  double weatheringPrecipWeight = 0.30;
  double weatheringTempWeight = 0.25;
  double weatheringAgeWeight = 0.30;
  double weatheringPrecipNormM = 3.0;   ///< Precipitation normalization scale (m / yr).
  double weatheringTempOffsetC = 5.0;   ///< Temperature offset before normalization (deg C).
  double weatheringTempNormC = 48.0;    ///< Temperature normalization span (deg C).
  double weatheringAgeNormMyr = 1200.0; ///< Crustal age normalization scale (Myr).

  double feBasePpm = 32000.0;
  double feSpanPpm = 48000.0;
  double cuBasePpm = 40.0;
  double cuSpanPpm = 140.0;
  double sBasePpm = 250.0;
  double sSpanPpm = 1200.0;
  double mnBasePpm = 600.0;
  double mnSpanPpm = 1600.0;
  double auNormPpm = 0.05;
  double hydroCuThresholdPpm = 105.0; ///< Cu anomaly threshold promoting cell to HydrothermalVein (ppm).
  double hydroAuThresholdPpm = 0.028; ///< Au anomaly threshold promoting cell to HydrothermalVein (ppm).
};

/// Tunable parameters for flattened settlement plateau placement and Hermite blending.
struct SettlementPadTuning
{
  int maxPlacedSettlements = 32;
  int minFallbackCandidates = 6;
  int maxFallbackCandidates = 12;
  double fallbackMaxElevM = 2200.0;    ///< Maximum elevation for fallback frontier sites (m).
  double minSettlementAngleRad = 0.14; ///< Minimum angular separation between settlements (rad).
  double minWonderAngleRad = 0.05;     ///< Minimum angular separation from wonders (rad).
  double minPlayableHeightM = 3.6;     ///< Minimum clamped plateau playable elevation (m).
  double maxPlayableHeightM = 520.0;   ///< Maximum clamped plateau playable elevation (m).
  double portPadRadiusM = 148.0;
  double portSkirtM = 68.0;
  double townPadRadiusM = 126.0;
  double townSkirtM = 58.0;
  double villagePadRadiusM = 104.0;
  double villageSkirtM = 48.0;
  double outpostPadRadiusM = 84.0;
  double outpostSkirtM = 42.0;
  double tribePadRadiusM = 72.0;
  double tribeSkirtM = 38.0;
};

/// Tunable parameters for continuous terrain noise synthesis, relief shaping, and roads.
struct TerrainSynthesisTuning
{
  double ridgeFreqPerM = 0.0020;              ///< Ridged multifractal frequency (1 / m).
  double broadFreqPerM = 0.0011;              ///< Broad continent-detail FBM frequency (1 / m).
  double karstFreqPerM = 0.0038;              ///< Billow karst frequency (1 / m).
  double microFreqPerM = 0.018;               ///< High-frequency micro relief FBM frequency (1 / m).
  double troposphericLapseRateCPerM = 0.0065; ///< Atmospheric temperature lapse rate (deg C / m).
  double snowlineFallbackM = 3200.0;          ///< Fallback equilibrium snowline elevation (m).
  double snowlineMaxM = 7500.0;               ///< Upper clamp on snowline elevation (m).
  double seaBlendHalfWidthM = 160.0;          ///< Half-width of coastal ocean-to-land smoothstep blend (m).
  double broadAmpM = 14.0;                    ///< Broad FBM displacement amplitude at unit norm (m).
  double shapedReliefWeight = 0.72;           ///< Scaling factor applied to landform reliefAmpM.
  double microAmpM = 3.2;                     ///< Micro FBM displacement amplitude at unit norm (m).
  double roadBaseHalfWidthM = 7.5;            ///< Base expedition road half-width (m).
  double roadTrafficHalfWidthBonusM = 4.5;    ///< Maximum extra half-width from road traffic (m).
  double roadMaxMeanderM = 95.0;              ///< Maximum lateral meander offset for simulated roads (m).
  double roadMeanderFrac = 0.08;              ///< Road meander fraction relative to segment length.
};

/// Tunable chunk budgets and ecological scattering thresholds.
struct ChunkSpawnTuning
{
  int maxFloraPerChunk = 240;
  int maxOutcropsPerChunk = 6;
  int maxVibePropsPerChunk = 2;
  int selfThinningGridRes = 16;         ///< Cell count per edge for DynamicHashGrid2 self-thinning.
  double wonderSearchRadiusMult = 1.30; ///< Outer multiplier around wonder footprint radius.
  double floraMinAboveWaterM = 1.4;     ///< Minimum height above sea level for flora (m).
  double floraSnowlineBufferM = 8.0;    ///< Clearance below snowline for flora (m).
  double floraStandNoiseRiparian = 0.72;
  double floraStandNoiseMonoculture = 0.44;
  double floraStandNoiseUnderstory = 0.36;
  double floraStandNoiseSparse = 0.62;
  double floraStandNoiseDefault = 0.34;
  double outcropClusterElevMidM = 900.0;    ///< Elevation promoting 2 outcrop clusters per chunk (m).
  double outcropClusterElevHighM = 1800.0;  ///< Elevation promoting 3 outcrop clusters per chunk (m).
  double outcropClusterSlopeMidDeg = 16.0;  ///< Slope promoting 2 outcrop clusters per chunk (deg).
  double outcropClusterSlopeHighDeg = 26.0; ///< Slope promoting 3 outcrop clusters per chunk (deg).
  double vibeMaxSlopeDeg = 18.0;            ///< Maximum terrain slope for ambient vibe props (deg).
  double wonderStructureChance = 0.38;      ///< Per-chunk probability of placing a wonder rim structure.
  std::vector<std::string> clutteredPropSubstrings{ "deadwood", "_log", "dead_log", "nurse_log", "campfire", "ember_camp", "tent", "driftwood", "clue", "signpost", "marker" };
};

/// Top-level data-driven tuning parameters loaded from worldgen_tuning.json.
struct WorldGenTuning
{
  HydrologyTuning hydrology{};
  GeochemistryTuning geochemistry{};
  SettlementPadTuning settlementPads{};
  TerrainSynthesisTuning terrainSynthesis{};
  ChunkSpawnTuning chunkSpawns{};
};

/// Load WorldGenTuning from JSON (supports partial files; missing keys keep calibrated defaults).
WorldGenTuning LoadWorldGenTuningFile(const std::string& jsonPath);

/// Parse WorldGenTuning from a JSON string (throws std::exception on invalid JSON).
WorldGenTuning ParseWorldGenTuningJson(const std::string& jsonText);

/// Serialize WorldGenTuning to canonical pretty-printed JSON matching Data/worldgen_tuning.json.
std::string SerializeWorldGenTuningJson(const WorldGenTuning& tuning);
} // namespace Derivia::WorldGen
