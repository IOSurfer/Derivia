#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

namespace Derivia::WorldGen
{
/// Typed wire categories enforced by the DAG validator.
enum class PinType
{
  Scalar,
  Category,
  Points,
  Grammar
};

struct PinDef
{
  std::string name;
  PinType type = PinType::Scalar;
};

struct ParamDef
{
  std::string name;
  std::string type; ///< "float", "int", "bool", "string", or "enum".
  double defaultDouble = 0.0;
  int defaultInt = 0;
  bool defaultBool = false;
  std::string defaultString;
  double minVal = -1e9;
  double maxVal = 1e9;
  std::vector<std::string> enumValues;
};

struct NodeDef
{
  std::string type;
  std::string category;
  std::string title;
  std::string description;
  std::vector<PinDef> inputs;
  std::vector<PinDef> outputs;
  std::vector<ParamDef> params;
};

/// Engine-agnostic macro planetary cell sample supplied by a host adapter.
struct MacroCellSample
{
  double macroElevM = 450.0;      ///< Macro bedrock elevation above sea level (m).
  double tempC = 14.0;            ///< Surface air temperature (deg C).
  double precipM = 1.2;           ///< Mean annual precipitation (m / yr).
  double riverMask = 0.0;         ///< Normalized river proximity mask in [0, 1].
  double valleyMask = 0.0;        ///< Smooth fluvial valley corridor mask in [0, 1].
  double snowlineM = 1800.0;      ///< Local equilibrium snowline elevation (m).
  double playableY = 90.0;        ///< Scaled playable land elevation clamped >= 2.5 (m).
  double signedPlayableY = 90.0;  ///< Unclamped signed playable elevation relative to sea level (m; < 0 in ocean).
  double riverWaterY = 85.0;      ///< Scaled river water surface height (m).
  double weathering01 = 0.45;     ///< Chemical/physical weathering index in [0, 1].
  double tectonicStrain = 0.45;   ///< Normalized tectonic strain index in [0, 1].
  double crustAgeNorm = 0.50;     ///< Normalized crustal age in [0, 1].
  double coastalDistNorm = 0.50;  ///< Normalized BFS distance from ocean in [0, 1].
  double riverFlowX = 1.0;        ///< Local unit downstream flow vector X.
  double riverFlowZ = 0.0;        ///< Local unit downstream flow vector Z.
  double riverSignedDistM = 1e5;  ///< Signed cross-track distance to macro river spline (m; 1e5 if none).
  double riverDischargeM3S = 0.0; ///< Dominant incident river discharge (m^3 / s).
  double sedimentIndex = 0.35;    ///< Alluvial sediment / regolith accumulation index in [0, 1].
  double windX = 0.88;            ///< Local unit horizontal prevailing wind vector X.
  double windZ = 0.47;            ///< Local unit horizontal prevailing wind vector Z.
  double windSpeedMS = 6.5;       ///< Horizontal surface wind speed (m / s).
  double slopeDirX = 1.0;         ///< Regional downhill / seaward unit direction X.
  double slopeDirZ = 0.0;         ///< Regional downhill / seaward unit direction Z.
  double strikeX = 0.0;           ///< Regional contour / tectonic strike unit direction X.
  double strikeZ = 1.0;           ///< Regional contour / tectonic strike unit direction Z.
  float surfR = 0.34f, surfG = 0.62f, surfB = 0.35f;
  float rockR = 0.48f, rockG = 0.46f, rockB = 0.44f;
  float cliffR = 0.38f, cliffG = 0.36f, cliffB = 0.37f;
  float snowR = 0.94f, snowG = 0.97f, snowB = 1.0f;
  float shoreR = 0.84f, shoreG = 0.76f, shoreB = 0.56f;
  std::string biomeId = "temperate_forest";
  std::string lithology = "Granite";
  int shaderPattern = 2;
};

using MacroSampleFn = std::function<MacroCellSample(double wx, double wz)>;

struct PointCandidate
{
  std::uint64_t hashId = 0;
  double wx = 0.0; ///< World-space X coordinate (m).
  double wz = 0.0; ///< World-space Z coordinate (m).
  double y = 0.0;  ///< Sampled surface height (m).
  double scale = 1.0;
  double yaw = 0.0; ///< Heading angle (rad).
  double maturity = 0.85;
  double fitness = 1.0;
  int clusterId = 0;
  std::string speciesId = "pine_generic";
  std::string category = "flora";
  bool alive = true;
  std::string rejectReason;
};

struct FunnelEntry
{
  std::string nodeId;
  std::string nodeType;
  std::string ruleName;
  int inCount = 0;
  int outCount = 0;
};

struct BiomeScoreEntry
{
  std::string biomeId;
  double score = 0.0;
};

struct NearbyCandidateEntry
{
  std::string speciesId;
  double distanceM = 0.0; ///< Horizontal distance to query point (m).
  bool alive = false;
  double fitness = 0.0;
  std::string reason;
};

struct ValidationReport
{
  bool ok = false;
  int nodeCount = 0;
  int edgeCount = 0;
  std::vector<std::string> errors;
  std::vector<std::string> warnings;
  std::vector<std::string> topoOrder;
};

struct HeatmapData
{
  std::string label;
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> rgbBytes; ///< Packed RGB8 image (width * height * 3 bytes).
  double minVal = 0.0;
  double maxVal = 1.0;
  double meanVal = 0.0;
  std::array<int, 16> histogram{};
};

struct GraphEvalResult
{
  bool ok = false;
  std::vector<std::string> errors;
  std::vector<std::string> warnings;
  double evalMs = 0.0; ///< Total evaluation duration (ms).
  int originCellId = 0;
  double x0 = 0.0;    ///< Minimum world-space X corner (m).
  double z0 = 0.0;    ///< Minimum world-space Z corner (m).
  double spanM = 0.0; ///< Patch edge length (m).
  int res = 0;        ///< Grid subdivisions per axis.
  int stride = 0;     ///< Vertices per axis (res + 1).

  std::vector<double> heights;   ///< Final surface heights (m), size stride * stride.
  std::vector<double> talusMask; ///< Optional thermal talus mask in [0, 1].
  std::vector<double> flowMask;  ///< Optional stream erosion flow mask in [0, 1].
  std::vector<double> waterMask; ///< Optional inland river / oxbow surface water mask in [0, 1].
  std::vector<MacroCellSample> macroGrid;

  double minHeightM = 0.0;
  double maxHeightM = 0.0;
  double reliefM = 0.0;
  double meanHeightM = 0.0;
  double maxSlopeDeg = 0.0;
  double meanSlopeDeg = 0.0;
  double p90SlopeDeg = 0.0;
  double flatPct = 0.0;
  double cliffPct = 0.0;
  std::array<int, 16> slopeHistogram{};
  std::vector<float> profileHeights; ///< Center east-west cross-section heights (m).
  double profileWaterY = 0.0;
  bool hasTalusMask = false;
  bool hasFlowMask = false;
  bool hasWaterMask = false;
  double talusMean = 0.0;
  double flowMean = 0.0;
  double waterMean = 0.0;

  std::vector<PointCandidate> finalPoints;
  std::vector<FunnelEntry> funnel;
  HeatmapData heatmap;
  std::map<std::string, double> nodeTimingsMs;
};

struct ExplainResult
{
  bool ok = false;
  std::string summary;
  std::map<std::string, double> nodeValues;
  std::vector<BiomeScoreEntry> biomeScores;
  std::vector<NearbyCandidateEntry> nearbyCandidates;
};

/// Vectorized planetary cell inputs passed to spherical distribution DAGs.
struct PlanetCellInputs
{
  int nCells = 0;
  std::vector<std::vector<int>> neighbors;
  std::vector<double> dirX, dirY, dirZ; ///< Unit sphere Cartesian center vectors.
  std::vector<std::uint8_t> isLand;
  std::vector<double> elevM;           ///< Bedrock elevation relative to sea level (m).
  std::vector<double> tempC;           ///< Mean annual surface temperature (deg C).
  std::vector<double> precipM;         ///< Mean annual precipitation (m / yr).
  std::vector<double> weathering01;    ///< Normalized weathering index in [0, 1].
  std::vector<double> tectonicStrain;  ///< Normalized tectonic strain in [0, 1].
  std::vector<double> crustAgeNorm;    ///< Normalized crustal age in [0, 1].
  std::vector<double> coastalDistNorm; ///< Normalized BFS coastal distance in [0, 1].
  std::vector<std::string> lithology;
  std::vector<double> tpi1Ring;        ///< 1-ring Topographic Position Index (m).
  std::vector<double> tpi3Ring;        ///< 3-ring Topographic Position Index (m).
  std::vector<double> relief1Ring;     ///< 1-ring elevation range max - min (m).
  std::vector<double> basinEnclosure;  ///< Fraction of 1-ring neighbors above center cell.
  std::vector<double> riverOrder;      ///< Maximum incident Strahler stream order.
  std::vector<double> riverDischarge;  ///< Maximum incident stream discharge (m^3 / s).
  std::vector<double> latitudeAbs;     ///< Absolute geographic latitude (deg).
  std::vector<double> rainShadow;      ///< Upwind barrier rain-shadow index in [0, 1].
  std::vector<double> sedimentIndex;   ///< Alluvial sediment / regolith accumulation index in [0, 1].
  std::vector<double> snowlineM;       ///< Equilibrium snowline elevation above sea level (m).
  std::vector<double> snowlineExcessM; ///< Bedrock elevation minus equilibrium snowline (m; > 0 glaciated).
  std::vector<double> iceThicknessM;   ///< Equilibrium continental glacier ice thickness (m).
  std::vector<double> windSpeedMS;     ///< Mean horizontal surface wind speed (m / s).
  std::vector<double> subsidenceMS;    ///< Subtropical descending air subsidence speed (m / s; >= 0).
};

struct PlanetGraphEvalResult
{
  bool ok = false;
  std::vector<std::string> errors;
  std::vector<std::string> warnings;
  double evalMs = 0.0; ///< Evaluation duration (ms).
  double outputWeight = 1.0;
  double outputCoherence = 1.0;
  bool hasWeightOverride = false;
  bool hasCoherenceOverride = false;
  std::vector<double> suitability; ///< Land cell suitability clamped to [0, 1] (0 on ocean).
  std::unordered_map<std::string, std::vector<double>> nodeOutputs;
  std::map<std::string, double> nodeTimingsMs;
};

const char* PinTypeToString(PinType t);

/// Engine-agnostic procedural rule-graph DAG evaluator with CustomExpr bytecode VM,
/// reusable *.macro.json subgraphs, 2D geomorphology/PCG nodes, and spherical spatial operators.
class RuleGraphEngine
{
public:
  static void LoadMacroDir(const std::string& dirPath);
  static bool ReloadMacroJson(const std::string& macroJson, std::string* outError = nullptr);
  static std::vector<NodeDef> GetNodeDefs();
  static ValidationReport ValidateGraph(const std::string& graphJson);

  static GraphEvalResult EvaluateGraph(const std::string& graphJson,
                                       int originCellId,
                                       double centerWx,
                                       double centerWz,
                                       double spanM,
                                       int resolution,
                                       std::int64_t seed,
                                       const std::string& inspectNodeId,
                                       const MacroSampleFn& sampleMacro,
                                       double verticalScale);

  static ExplainResult ExplainPoint(const std::string& graphJson,
                                    int originCellId,
                                    double centerWx,
                                    double centerWz,
                                    double spanM,
                                    int resolution,
                                    std::int64_t seed,
                                    double queryWx,
                                    double queryWz,
                                    const MacroSampleFn& sampleMacro,
                                    double verticalScale);

  static bool EvaluateHeightGrid(const std::string& graphJson,
                                 double x0,
                                 double z0,
                                 double spanM,
                                 int res,
                                 std::uint64_t seed,
                                 const MacroSampleFn& sampleMacro,
                                 double verticalScale,
                                 std::vector<double>& outHeights,
                                 int haloCells = 2,
                                 std::vector<double>* outWaterMask = nullptr,
                                 std::vector<double>* outGradXZ = nullptr);

  static PlanetGraphEvalResult EvaluatePlanetGraph(const std::string& graphJson, const PlanetCellInputs& planet, std::uint64_t seed);
};
} // namespace Derivia::WorldGen
