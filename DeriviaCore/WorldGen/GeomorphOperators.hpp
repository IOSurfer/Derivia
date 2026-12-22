#pragma once

#include <cstdint>
#include <string>

/// Analytic, pointwise geomorphology operators used by the local terrain rule graph.
///
/// Every sampler depends only on world-space coordinates (m), smooth macro fields and a
/// seed, never on the chunk origin or grid resolution. This makes all of them seam-exact
/// across chunk borders without any evaluation halo. Heights and depths are playable
/// meters (macro elevation already divided by the vertical scale).
namespace Derivia::WorldGen::Geomorph
{
/// Orientation source for anisotropic features.
enum class AlignMode
{
  None,
  Wind,
  Slope,
  Strike,
  River,
};

/// Optional callback returning the unit alignment vector at an arbitrary world-space
/// tile anchor (px, pz), making flow-aligned operators strictly origin-invariant.
using AxisQueryFn = bool (*)(const void* ctx, double px, double pz, AlignMode mode, double& ax, double& az);

/// Local geographic frame at one sample point.
struct LocalFrame
{
  double wx = 0.0;               ///< World X (m).
  double wz = 0.0;               ///< World Z (m).
  double strikeX = 1.0;          ///< Unit tectonic strike vector X.
  double strikeZ = 0.0;          ///< Unit tectonic strike vector Z.
  double slopeX = 1.0;           ///< Unit regional downhill vector X.
  double slopeZ = 0.0;           ///< Unit regional downhill vector Z.
  double windX = 1.0;            ///< Unit prevailing wind vector X.
  double windZ = 0.0;            ///< Unit prevailing wind vector Z.
  double windSpeed = 0.0;        ///< Wind speed (m / s).
  double riverFlowX = 1.0;       ///< Unit downstream river flow vector X.
  double riverFlowZ = 0.0;       ///< Unit downstream river flow vector Z.
  double riverSignedDistM = 1e5; ///< Signed cross-track distance from curved macro river centerline (m).
  double riverMask = 0.0;        ///< River/valley proximity mask in [0, 1].
  AxisQueryFn axisQuery = nullptr;
  const void* axisCtx = nullptr;
};

AlignMode ParseAlignMode(const std::string& name);

/// Resolve a unit axis from the frame, falling back to `fallbackDeg` (deg) when degenerate.
void ResolveAxis(const LocalFrame& f, AlignMode mode, double fallbackDeg, double& ax, double& az);

/// Resolve a unit axis at a tile anchor `(px, pz)` via `f.axisQuery` when available,
/// falling back to `ResolveAxis(f, ...)` otherwise.
void ResolveAxisAt(const LocalFrame& f, double px, double pz, AlignMode mode, double fallbackDeg, double& ax, double& az);

// ---------------------------------------------------------------------------------------
// Fold belt: strike-parallel anticlines / synclines with plunge and crest crags.
struct FoldParams
{
  double wavelengthM = 520.0;        ///< Anticline-to-anticline spacing across strike (m).
  double reliefM = 140.0;            ///< Crest-to-trough relief (m).
  double asymmetry = 0.25;           ///< 0 symmetric, 1 strongly vergent (steep forelimb).
  double plungeWavelengthM = 1800.0; ///< Along-strike plunge period (m).
  double ridgeSharpness = 1.6;       ///< Crest sharpening exponent.
  double cragAmpM = 18.0;            ///< Ridged crest roughness amplitude (m).
  bool alignToStrike = true;
  double fallbackStrikeDeg = 35.0;
  std::uint64_t seed = 0;
};

struct FoldSample
{
  double height = 0.0; ///< Added relief (m, >= 0).
  double crest = 0.0;  ///< Crest mask [0, 1].
  double valley = 0.0; ///< Syncline valley mask [0, 1].
};

FoldSample SampleFoldRidges(const FoldParams& p, const LocalFrame& f, double ampScale);

// ---------------------------------------------------------------------------------------
// Braided river plain: interweaving shallow channels separated by gravel bars.
struct BraidParams
{
  bool riverBelt = false;           ///< True: braidplain only inside the macro river corridor.
  double channelWidthM = 14.0;      ///< Typical single thread width (m).
  int channelCount = 5;             ///< Threads per lane period.
  double laneWidthM = 70.0;         ///< Mean lateral spacing between threads (m).
  double depthM = 2.4;              ///< Thread depth below bar tops (m).
  double wanderM = 120.0;           ///< Lateral wandering amplitude (m).
  double wanderWavelengthM = 480.0; ///< Downstream wandering wavelength (m).
  double fallbackDeg = 0.0;
  std::uint64_t seed = 0;
};

struct BraidSample
{
  double depth = 0.0;   ///< Incision below bar surface (m, >= 0).
  double channel = 0.0; ///< Active channel mask [0, 1].
  double bar = 0.0;     ///< Exposed bar mask [0, 1].
  double belt = 0.0;    ///< Braidplain extent mask [0, 1].
};

BraidSample SampleBraidedChannels(const BraidParams& p, const LocalFrame& f, double riverMask, double widthScale);

// ---------------------------------------------------------------------------------------
// Distributary fan: alluvial fans (bajada) and river deltas.
struct FanParams
{
  double spacingM = 2400.0;          ///< Mean apex spacing (m).
  double radiusM = 1400.0;           ///< Fan radius from apex to toe (m).
  double apexHeightM = 38.0;         ///< Apex height above the toe (m).
  double profileExp = 1.6;           ///< Radial concavity exponent (> 1 concave).
  double halfAngleDeg = 70.0;        ///< Fan half opening angle (deg).
  int channelCount = 3;              ///< Distributaries at the apex.
  double bifurcationRadiusM = 380.0; ///< Radius at which threads double (m).
  double channelWidthM = 10.0;       ///< Distributary width (m).
  double channelDepthM = 2.2;        ///< Distributary depth (m).
  double meanderM = 40.0;            ///< Lateral thread wandering (m).
  double jitter = 0.7;
  std::uint64_t seed = 0;
};

struct FanSample
{
  double height = 0.0;  ///< Fan surface added height (m), already minus channel incision.
  double channel = 0.0; ///< Distributary mask [0, 1].
  double lobe = 0.0;    ///< Inter-channel lobe mask [0, 1].
  double fan = 0.0;     ///< Fan footprint mask [0, 1].
};

FanSample SampleDistributaryFan(const FanParams& p, const LocalFrame& f, double ampScale);

// ---------------------------------------------------------------------------------------
// Volcanic edifices: stratovolcano, shield, cinder cone.
struct VolcanoParams
{
  double cellSizeM = 3200.0;       ///< Edifice placement cell (m).
  double presence = 0.65;          ///< Probability that a cell hosts an edifice.
  double radiusRatio = 0.42;       ///< Basal radius / cell size.
  double heightM = 320.0;          ///< Summit height above base (m).
  double profileA = 1.0;           ///< h = H (1 - rho^a)^b, a.
  double profileB = 2.0;           ///< h = H (1 - rho^a)^b, b (>= 1 keeps a C1 toe).
  double craterRadiusRatio = 0.12; ///< Crater radius / basal radius.
  double craterDepthM = 40.0;      ///< Crater depth below rim (m).
  int gullyCount = 18;             ///< Radial barranco count.
  double gullyDepthM = 10.0;       ///< Barranco depth (m).
  double lavaLobeAmpM = 8.0;       ///< Lava flow lobe amplitude on lower flanks (m).
  double jitter = 0.7;
  std::uint64_t seed = 0;
};

struct VolcanoSample
{
  double height = 0.0; ///< Added edifice height (m), may be negative inside craters.
  double crater = 0.0; ///< Crater floor mask [0, 1].
  double flank = 0.0;  ///< Edifice flank mask [0, 1].
  double lava = 0.0;   ///< Lava lobe mask [0, 1].
};

VolcanoSample SampleVolcanoCone(const VolcanoParams& p, const LocalFrame& f, double ampScale);

// ---------------------------------------------------------------------------------------
// Dendritic gully network: loess, badlands and dissected plateaus.
struct GullyParams
{
  double spacingM = 180.0;      ///< Trunk gully spacing (m).
  double depthM = 28.0;         ///< Trunk gully depth (m).
  double widthRatio = 0.22;     ///< Valley width relative to spacing.
  double sharpness = 1.8;       ///< V-shape exponent (> 1 sharper floors).
  int orders = 3;               ///< Tributary orders (1..4).
  double anisotropy = 0.55;     ///< Downslope elongation of valleys (0..1).
  double plateauFraction = 0.0; ///< Fraction of interfluves left as flat tablelands (0..0.8).
  double warpM = 60.0;          ///< Domain warp amplitude (m).
  double fallbackDeg = 0.0;
  std::uint64_t seed = 0;
};

struct GullySample
{
  double incision = 0.0;   ///< Depth to subtract (m, >= 0).
  double gully = 0.0;      ///< Gully floor mask [0, 1].
  double interfluve = 0.0; ///< Interfluve / tableland mask [0, 1].
};

GullySample SampleGullyNetwork(const GullyParams& p, const LocalFrame& f, double ampScale);

// ---------------------------------------------------------------------------------------
// Fault blocks: basin-and-range horst/graben or a central rift valley.
struct FaultParams
{
  bool rift = false;          ///< False: basin-and-range; true: single rift axis per spacing.
  double blockWidthM = 900.0; ///< Basin-and-range block width (m).
  double throwM = 120.0;      ///< Maximum block throw (m).
  double tiltFraction = 0.6;  ///< Fraction of the throw expressed as block tilt.
  double scarpWidthM = 40.0;  ///< Horizontal width of a fault scarp (m).
  double riftSpacingM = 7000.0;
  double riftWidthM = 2200.0; ///< Graben floor width (m).
  double riftDepthM = 180.0;  ///< Graben depth below shoulders (m).
  int stepCount = 3;          ///< Step faults on each rift wall.
  double shoulderM = 40.0;    ///< Rift shoulder uplift (m).
  bool alignToStrike = true;
  double fallbackStrikeDeg = 0.0;
  std::uint64_t seed = 0;
};

struct FaultSample
{
  double height = 0.0; ///< Added relief (m), negative in grabens.
  double scarp = 0.0;  ///< Fault scarp mask [0, 1].
  double graben = 0.0; ///< Down-thrown block mask [0, 1].
};

FaultSample SampleFaultBlocks(const FaultParams& p, const LocalFrame& f, double ampScale);

// ---------------------------------------------------------------------------------------
// Ice sheet surface with crevasse fields and nunataks.
struct IceParams
{
  double thicknessM = 160.0; ///< Ice thickness above macro bedrock (m).
  double undulationM = 6.0;  ///< Broad surface undulation (m).
  double undulationWavelengthM = 1800.0;
  double crevasseSpacingM = 36.0;      ///< Crevasse spacing (m).
  double crevasseDepthM = 5.0;         ///< Crevasse depth (m).
  double crevasseFieldFraction = 0.25; ///< Fraction of the sheet in crevasse fields.
  double sastrugiAmpM = 0.4;           ///< Wind-sculpted snow ridges (m).
  std::uint64_t seed = 0;
};

struct IceSample
{
  double height = 0.0;   ///< Final surface (m).
  double crevasse = 0.0; ///< Crevasse mask [0, 1].
  double nunatak = 0.0;  ///< Exposed bedrock mask [0, 1].
  double ice = 0.0;      ///< Ice-covered mask [0, 1].
};

IceSample SampleIceSheet(const IceParams& p, const LocalFrame& f, double bedHeight, double macroBase);

// ---------------------------------------------------------------------------------------
// Generic scattered feature stamps (F-layer landform elements).
enum class StampShape
{
  Cone,   ///< Cinder cone, pingo core, volcanic neck.
  Crater, ///< Maar, impact-like ring with raised rim.
  Bowl,   ///< Sinkhole, doline, kettle, thermokarst lake.
  Dome,   ///< Pingo, drumlin, roche moutonnee, tor dome.
  Column, ///< Hoodoo, sea stack, inselberg tower.
  Mesa,   ///< Butte with flat cap.
  Ridge,  ///< Esker, sinuous ridge (use high elongation + warp).
};

StampShape ParseStampShape(const std::string& name);

struct StampParams
{
  StampShape shape = StampShape::Dome;
  double cellSizeM = 220.0; ///< Placement cell size (m).
  double density = 0.35;    ///< Probability per cell.
  double radiusRatio = 0.3; ///< Footprint radius / cell size.
  double heightM = 12.0;    ///< Height (> 0) or depth (bowls use |heightM|) (m).
  double elongation = 1.0;  ///< Along-axis stretch (1..8).
  double rimRatio = 0.25;   ///< Crater rim height / heightM.
  double craterRatio = 0.0; ///< Summit crater radius ratio for cones.
  double jitter = 0.85;
  double warpM = 0.0; ///< Sinuous warp amplitude (m).
  double sizeVariation = 0.45;
  AlignMode align = AlignMode::None;
  double fallbackDeg = 0.0;
  bool waterFill = false; ///< Flood depressions with a flat water body.
  std::uint64_t seed = 0;
};

struct StampSample
{
  double delta = 0.0; ///< Added height (m).
  double mask = 0.0;  ///< Feature footprint [0, 1].
  double water = 0.0; ///< Standing-water mask [0, 1].
};

StampSample SampleFeatureStamp(const StampParams& p, const LocalFrame& f, double densityScale, double ampScale);

// ---------------------------------------------------------------------------------------
// Additional aeolian patterns used by AeolianDune2D.
struct DunePatternSample
{
  double height = 0.0;
  double slip = 0.0;
  double crest = 0.0;
  double interdune = 0.0;
};

/// Longitudinal (seif) dunes parallel to the resultant wind.
DunePatternSample SampleLinearDune(const LocalFrame& f, double wavelengthM, double heightM, double interduneFlat, std::uint64_t seed);

/// Star dunes: pyramidal peaks with radiating sinuous arms.
DunePatternSample SampleStarDune(const LocalFrame& f, double wavelengthM, double heightM, std::uint64_t seed);

/// Transverse / barchanoid crescent dunes aligned to origin-invariant wind tiles.
struct TransverseDuneParams
{
  double wavelengthM = 88.0;
  double heightM = 24.0;
  double stossRatio = 0.74;
  double crescentBow = 0.45;
  double interduneFlat = 0.28;
  double rippleAmpM = 0.35;
  bool alignToWind = true;
  double fallbackWindDeg = 28.0;
  std::uint64_t seed = 0;
};

DunePatternSample SampleTransverseDune(const TransverseDuneParams& p, const LocalFrame& f);

// ---------------------------------------------------------------------------------------
// Branching curved glacial U-troughs, fjord networks and serrated aretes.
struct GlacialParams
{
  double spacingM = 340.0;
  double halfWidthM = 92.0;
  double depthM = 56.0;
  double uExponent = 2.35;
  double areteHeightM = 34.0;
  double areteSharpness = 1.75;
  double cirqueStrength = 0.72;
  bool alignToSlope = true;
  double fallbackSlopeDeg = 0.0;
  std::uint64_t seed = 0;
};

struct GlacialSample
{
  double height = 0.0;
  double trough = 0.0;
  double arete = 0.0;
  double tarn = 0.0;
  double moraine = 0.0;
};

GlacialSample SampleGlacialTrough(const GlacialParams& p, const LocalFrame& f, double baseH, double iceS);

// ---------------------------------------------------------------------------------------
// Curved, en-echelon plunging tilted-strata cuesta ridges and stepped escarpments.
struct StrataParams
{
  double wavelengthM = 155.0;
  double reliefM = 42.0;
  double dipRatio = 0.78;
  double foldWarpM = 64.0;
  int bedSteps = 4;
  bool alignToStrike = true;
  double fallbackStrikeDeg = 35.0;
  std::uint64_t seed = 0;
};

struct StrataSample
{
  double height = 0.0;
  double scarp = 0.0;
  double dip = 0.0;
  double vale = 0.0;
};

StrataSample SampleTiltedStrata(const StrataParams& p, const LocalFrame& f, double baseH, double strainS);
} // namespace Derivia::WorldGen::Geomorph
