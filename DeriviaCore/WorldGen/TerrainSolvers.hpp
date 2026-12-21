#pragma once

#include <cstdint>
#include <string>
#include <vector>

/// Physically-based PDE and Graph-Theory geomorphology solvers for RuleGraphEngine
/// and whole-cell / connected-cell / river-coupled planetary terrain simulation.
namespace Derivia::WorldGen::Solvers
{
// ---------------------------------------------------------------------------------------
// 1. Implicit O(N) Braun & Willett (2013) Fastscape Stream-Power + Hillslope Diffusion PDE:
//      dh/dt = U - K * A^m * |grad(h)|^n + D * laplacian(h)
struct StreamPowerParams
{
  int iterations = 24;
  double dt = 0.35;
  double upliftRate = 0.35;    ///< Uplift per unit time (m / step).
  double erodibilityK = 0.045; ///< Fluvial erodibility coefficient K.
  double areaExpM = 0.5;       ///< Drainage area exponent m.
  double slopeExpN = 1.0;      ///< Local slope exponent n.
  double diffusionD = 0.08;    ///< Hillslope creep diffusivity D.
  bool pinBoundary = true;     ///< Keep grid perimeter pinned to initial elevation.
  double seaLevelM = 0.0;      ///< Base level below which fluvial incision halts (m).
};

struct StreamPowerResult
{
  std::vector<double> height;
  std::vector<double> drainageArea; ///< Normalized log10 drainage area in [0, 1].
  std::vector<double> erosionMask;  ///< Normalized net incision depth in [0, 1].
  std::vector<double> ridgeMask;    ///< Convex drainage-divide mask in [0, 1].
  std::vector<double> streamOrder;  ///< Strahler stream order (0..8).
  double meanErosionM = 0.0;
  int maxStrahlerOrder = 0;
};

StreamPowerResult SolveStreamPowerPDE(const std::vector<double>& initialH,
                                      int stride,
                                      double stepM,
                                      const StreamPowerParams& p,
                                      const std::vector<double>* upliftMod = nullptr,
                                      const std::vector<double>* erodibilityMod = nullptr);

// ---------------------------------------------------------------------------------------
// 2. Nonlinear & Anisotropic Hillslope Diffusion PDE (Linear / Roering / Perona-Malik / Anisotropic)
enum class DiffusionMode
{
  Linear,
  Roering,
  PeronaMalik,
  Anisotropic
};

DiffusionMode ParseDiffusionMode(const std::string& name);

struct NonlinearDiffusionParams
{
  DiffusionMode mode = DiffusionMode::Roering;
  int iterations = 20;
  double dt = 0.25;
  double diffusivity = 1.0;       ///< Scaled diffusivity factor.
  double criticalSlopeDeg = 32.0; ///< Critical slope Sc for Roering / Perona-Malik (deg).
  double anisotropy = 0.65;       ///< Along- vs cross-strike ratio for Anisotropic mode [0, 0.95].
  double strikeDeg = 30.0;        ///< Strike orientation for Anisotropic mode (deg).
  bool pinBoundary = true;
};

struct NonlinearDiffusionResult
{
  std::vector<double> height;
  std::vector<double> fluxMag;   ///< Normalized sediment flux magnitude [0, 1].
  std::vector<double> curvature; ///< Normalized Laplacian curvature [-1, 1].
};

NonlinearDiffusionResult SolveNonlinearDiffusionPDE(const std::vector<double>& initialH,
                                                    int stride,
                                                    double stepM,
                                                    const NonlinearDiffusionParams& p,
                                                    const std::vector<double>* diffMod = nullptr);

// ---------------------------------------------------------------------------------------
// 3. 2D Shallow-Water Hydrodynamic Pipe-Model Erosion & Sediment Transport PDE (Mei et al. 2007)
struct ShallowWaterParams
{
  int iterations = 32;
  double dt = 0.12;
  double rainRate = 0.025;       ///< Rainfall added per step (m).
  double evapRate = 0.03;        ///< Evaporation fraction per step.
  double sedimentCapacity = 1.8; ///< Carrying capacity Kc.
  double dissolveRate = 0.28;    ///< Bedrock erosion rate Ks.
  double depositRate = 0.24;     ///< Alluvial deposition rate Kd.
  double gravity = 9.81;         ///< Gravity (m / s^2).
  bool pinBoundary = true;
};

struct ShallowWaterResult
{
  std::vector<double> height;
  std::vector<double> waterDepth;      ///< Standing / flowing water depth (m).
  std::vector<double> flowSpeed;       ///< Flow speed magnitude (m / s).
  std::vector<double> sedimentDeposit; ///< Net alluvial deposition (m, >= 0).
  std::vector<double> erosionDepth;    ///< Net fluvial erosion (m, >= 0).
};

ShallowWaterResult SolveShallowWaterPDE(const std::vector<double>& initialH, int stride, double stepM, const ShallowWaterParams& p, const std::vector<double>* rainMod = nullptr);

// ---------------------------------------------------------------------------------------
// 4. Gray-Scott Reaction-Diffusion Turing Pattern PDE
struct ReactionDiffusionParams
{
  int iterations = 60;
  double dt = 1.0;
  double feedF = 0.037;
  double killK = 0.060;
  double diffU = 0.16;
  double diffV = 0.08;
  double ampM = 18.0;
  double seedFreq = 0.012;
  std::uint64_t seed = 0;
};

struct ReactionDiffusionResult
{
  std::vector<double> fieldU;
  std::vector<double> fieldV;
  std::vector<double> heightDelta;
};

ReactionDiffusionResult SolveReactionDiffusionPDE(int stride, double x0, double z0, double stepM, const ReactionDiffusionParams& p, const std::vector<double>* feedMod = nullptr);

// ---------------------------------------------------------------------------------------
// 5. Graph-Theory Hydrology: Priority-Flood + D8 DAG + Strahler Stream Order + Watersheds
struct RiverPolylinePoint
{
  double wx = 0.0;
  double wz = 0.0;
  double y = 0.0;
  int order = 1;
  double areaNorm = 0.0;
};

struct RiverPolyline
{
  int order = 1;
  std::vector<RiverPolylinePoint> points;
};

struct DrainageGraphParams
{
  double carveDepthM = 14.0;    ///< Maximum river incision depth at highest order (m).
  double carveWidthExp = 0.45;  ///< Channel half-width scaling with Strahler order.
  int minOrder = 2;             ///< Minimum Strahler order treated as active river channel.
  double valleySpreadM = 120.0; ///< Valley-wall widening influence radius (m).
  bool fillDepressions = true;  ///< Apply Barnes (2014) Priority-Flood depression filling.
  double lakeThresholdM = 0.6;  ///< Minimum filled depth flagged as lake / pond basin (m).
  double seaLevelM = 0.0;       ///< Sea-level outlet threshold (m).
};

struct DrainageGraphResult
{
  std::vector<double> height;
  std::vector<double> strahlerOrder; ///< Exact Strahler stream order per vertex.
  std::vector<double> drainageArea;  ///< Normalized log10 drainage area [0, 1].
  std::vector<double> riverMask;     ///< Active river channel mask [0, 1].
  std::vector<double> lakeMask;      ///< Priority-Flood lake depression mask [0, 1].
  std::vector<double> watershedId;   ///< Normalized watershed basin ID [0, 1].
  std::vector<double> distToRiver;   ///< Geodesic distance to nearest active channel (m).
  std::vector<RiverPolyline> polylines;
  int maxStrahlerOrder = 0;
  int basinCount = 0;
  double totalRiverLengthM = 0.0;
  double lakeFraction = 0.0;
};

DrainageGraphResult SolveDrainageGraph(const std::vector<double>& initialH, int stride, double x0, double z0, double stepM, const DrainageGraphParams& p);

// ---------------------------------------------------------------------------------------
// 6. Graph-Theory Planar Ridge Skeleton (MST + Gabriel/RNG Loops -> Branching / Hair-Bundle Ridges)
struct RidgeSkeletonParams
{
  double nodeSpacingM = 480.0;    ///< Control-node spacing for planar graph (m).
  double branchFactor = 0.72;     ///< Probability / density of secondary branching spurs [0.1, 1.0].
  double loopRatio = 0.18;        ///< Extra non-tree Gabriel edges (0 = pure diverging tree).
  double trunkHeightM = 140.0;    ///< Primary summit/trunk height above base (m).
  double taperExp = 0.85;         ///< Height taper exponent from roots toward tips.
  double ridgeWidthM = 220.0;     ///< Half-width of main trunk ridge (m).
  double profileSharpness = 1.45; ///< Cross-sectional crest sharpness (>1 sharper aretes).
  double warpM = 95.0;            ///< Organic world-space domain warp amplitude (m).
  double strikeDeg = 30.0;        ///< Preferred structural anisotropy angle (deg).
  double anisotropy = 0.45;       ///< Edge-weight preference along strike [0, 1].
  std::uint64_t seed = 0;
};

struct RidgeSkeletonResult
{
  std::vector<double> height;
  std::vector<double> ridgeMask;
  std::vector<double> orderField;  ///< Normalized hierarchical trunk order [0, 1].
  std::vector<double> nodeMask;    ///< Summit / junction node proximity mask [0, 1].
  std::vector<double> distToRidge; ///< Distance to nearest skeleton ridge edge (m).
};

RidgeSkeletonResult SolveRidgeSkeletonGraph(int stride, double x0, double z0, double stepM, const RidgeSkeletonParams& p, const std::vector<double>* ampMod = nullptr);

// ---------------------------------------------------------------------------------------
// 7. Graph-Theory Dijkstra Least-Cost Geodesic Paths (Meandering Gorges / Fault Valleys / Braids)
struct GeodesicPathParams
{
  int pathCount = 4;            ///< Number of portal-to-outlet geodesic paths.
  double costSlopeWeight = 3.2; ///< Penalty for traversing steep slopes.
  double costNoiseWeight = 1.6; ///< Organic meander cost perturbation weight.
  double carveDepthM = 24.0;    ///< Canyon / valley incision depth (m).
  double channelWidthM = 65.0;  ///< Channel half-width (m).
  double meanderFreq = 0.0025;  ///< Spatial frequency of cost-field meanders (1 / m).
  std::uint64_t seed = 0;
};

struct GeodesicPathResult
{
  std::vector<double> height;
  std::vector<double> pathMask;
  std::vector<double> costField;
  std::vector<double> distToPath;
};

GeodesicPathResult SolveGeodesicPathGraph(const std::vector<double>& initialH, int stride, double x0, double z0, double stepM, const GeodesicPathParams& p);
} // namespace Derivia::WorldGen::Solvers
