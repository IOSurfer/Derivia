#pragma once

#include "DeriviaCore/Geoscience/Surface.hpp"
#include "DeriviaCore/Math/Sphere/Grid.hpp"
#include "DeriviaCore/WorldGen/RuleGraph.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace Derivia::WorldGen
{
struct EnvPredicate
{
  bool hasMinTemp = false, hasMaxTemp = false;
  double minTempC = -999.0, maxTempC = 999.0;
  bool hasMinPrecip = false, hasMaxPrecip = false;
  double minPrecipM = 0.0, maxPrecipM = 999.0;
  bool hasMinElev = false, hasMaxElev = false;
  double minElevM = -99999.0, maxElevM = 99999.0;
  double maxSlopeDeg = 90.0;
  double minSoilM = 0.0;
  std::vector<std::string> lithologies;
};

struct LandformRuleSpec
{
  std::string id;
  std::string landformId;
  int priority = 0;
  double weight = 1.0;
  double tempMarginC = 5.0;    ///< Soft fade width outside temperature envelope (deg C).
  double precipMarginM = 0.25; ///< Soft fade width outside precipitation envelope (m / yr).
  double elevMarginM = 220.0;  ///< Soft fade width outside elevation envelope (m).
  double lithologyFloor = 0.12;
  bool hasMinWeathering = false, hasMaxWeathering = false;
  double minWeathering = 0.0, maxWeathering = 1.0;
  bool hasMaxCoastal = false;
  double maxCoastal = 1.0;
  double coherenceMult = 1.0;
  std::string domain = "land"; ///< Competition domain: "land", "ocean", or "any".
  std::string distGraphFile;   ///< Optional filename relative to distributions/.
  std::string distGraphJson;   ///< Optional spherical distribution rule graph JSON.
  EnvPredicate pred;
};

struct LandformAdjacency
{
  std::string fromId;
  std::string toId;
  double bonus = 0.0; ///< Logit bonus when neighbor cell holds toId (negative penalizes adjacency).
};

struct LandformCompetitionConfig
{
  double competitionTemp = 0.28; ///< Softmax temperature tau.
  double coherenceFreq = 2.6;    ///< 3D spherical coherence tie-breaker frequency.
  int mrfIterations = 2;         ///< Mean-field Potts / adjacency relaxation passes.
  double mrfCoherence = 1.35;    ///< Same-landform neighbor logit coupling strength.
  double mrfAdjacencyStrength = 0.65;
  std::vector<LandformRuleSpec> rules;
  std::vector<LandformAdjacency> adjacencies;
};

struct RiverCellLink
{
  int fromCell = 0;
  int toCell = 0;
  int strahlerOrder = 1;
  double discharge = 0.0; ///< Stream discharge (m^3 / s).
};

/// Precomputed global & neighborhood spherical topology fields (one entry per SurfaceGrid cell).
struct PlanetTopologyFields
{
  std::vector<double> coastalDistNorm; ///< Normalized BFS distance from ocean in [0, 1].
  std::vector<double> tpi1Ring;        ///< 1-ring Topographic Position Index (m).
  std::vector<double> tpi3Ring;        ///< 3-ring Topographic Position Index (m).
  std::vector<double> relief1Ring;     ///< 1-ring elevation range max - min (m).
  std::vector<double> basinEnclosure;  ///< Fraction of 1-ring neighbors above center cell.
  std::vector<double> riverOrder;      ///< Maximum incident Strahler order.
  std::vector<double> riverDischarge;  ///< Maximum incident discharge (m^3 / s).
  std::vector<double> latitudeAbs;     ///< Absolute latitude (deg).
  std::vector<double> rainShadow;      ///< Upwind barrier rain-shadow index in [0, 1].
};

struct SingleCellCompetition
{
  int primaryRuleIdx = -1;
  int secondaryRuleIdx = -1;
  double primaryBlendWeight = 1.0;
  std::vector<double> suits;
  std::vector<double> probs;
  std::vector<double> coherentScores;
};

struct PlanetLandformField
{
  int nCells = 0;
  int nRules = 0;
  /// Flattened [ruleIdx * nCells + cellIdx].
  std::vector<double> suits;
  std::vector<double> probs;
  std::vector<double> pass0Probs;
  std::vector<int> primaryRule;
  std::vector<int> secondaryRule;
  std::vector<double> primaryBlendWeight;
  std::vector<double> weights;
  PlanetGraphEvalResult targetGraphEval;
  double evalMs = 0.0; ///< Total evaluation time across all rules and MRF passes (ms).
};

struct CellRankingEntry
{
  std::string landformId;
  double suitability = 0.0;
  double pass0Prob = 0.0;
  double prob = 0.0;
};

struct CellCompetitionReport
{
  bool ok = false;
  int cellId = -1;
  bool isLand = false;
  double elevM = 0.0;
  double tempC = 0.0;
  double precipM = 0.0;
  double tpi1 = 0.0;
  double relief1 = 0.0;
  double basin = 0.0;
  double rainShadow = 0.0;
  double riverOrder = 0.0;
  double aridity = 0.0;
  double oceanDepthM = 0.0;
  std::vector<std::pair<std::string, double>> nodeValues;
  std::vector<CellRankingEntry> rankings;
  std::string summary;
};

/// Compute global and 1-/3-ring spherical topology fields over a SurfaceGrid.
PlanetTopologyFields ComputePlanetTopology(const Math::SurfaceGrid& grid, const Geo::PlanetarySurface& surface, const std::vector<RiverCellLink>& rivers);

/// Soft envelope suitability in [0, 1] for fallback rules without a .dist.json DAG.
double
ComputeLandformRuleSuitability(const LandformRuleSpec& rule, double tempC, double precipM, double elevM, const std::string& lithology, double weathering01, double coastalDistNorm);

/// Independent single-cell probabilistic competition (used as fallback when no cached global field exists).
SingleCellCompetition ComputeSingleCellCompetition(const LandformCompetitionConfig& config,
                                                   double tempC,
                                                   double precipM,
                                                   double elevM,
                                                   const std::string& lithology,
                                                   double weathering01,
                                                   double coastalDistNorm,
                                                   const Eigen::Vector3d& dirUnit,
                                                   std::uint64_t seed,
                                                   bool computeVectors = false,
                                                   int overrideRuleIdx = -1,
                                                   const LandformRuleSpec* overrideRule = nullptr,
                                                   double overrideTemp = -1.0);

/// Full-planet landform competition: evaluates each rule's distribution DAG (or soft fallback),
/// computes initial Softmax probabilities, and runs Potts/MRF + cross-landform adjacency relaxation.
PlanetLandformField ComputePlanetLandformField(const LandformCompetitionConfig& config,
                                               const PlanetCellInputs& planet,
                                               std::uint64_t seed,
                                               int overrideRuleIdx = -1,
                                               const LandformRuleSpec* overrideRule = nullptr,
                                               const std::string* overrideGraphJson = nullptr,
                                               double overrideTemp = -1.0,
                                               int overrideMrfIters = -1);

/// Format causal topology, graph node values, and Softmax competition ranking for a single planet cell.
CellCompetitionReport ExplainPlanetCell(const LandformCompetitionConfig& config, const PlanetLandformField& field, const PlanetCellInputs& planet, int cellId);
} // namespace Derivia::WorldGen
