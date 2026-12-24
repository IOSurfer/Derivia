#pragma once

#include "DeriviaCore/WorldGen/PlanetPostProcess.hpp"
#include "DeriviaCore/WorldGen/RuleGraph.hpp"
#include "DeriviaCore/WorldGen/WorldCatalog.hpp"

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace Derivia::WorldGen
{
/// Parse optional `micro_site` block from a .flora.dist.json document, falling back cleanly to rule defaults.
FloraMicroSiteConfig ParseFloraMicroSiteConfig(const std::string& distGraphJson, const FloraBindingRule* fallbackRule = nullptr);

/// Planetary evaluation result for a flora ecological guild distribution rule graph (.flora.dist.json).
struct FloraPlanetEvalResult
{
  bool ok = false;
  std::string ruleId;
  std::string domain = "land";
  double evalMs = 0.0; ///< Evaluation duration (ms).
  std::vector<std::string> errors;
  std::vector<std::string> warnings;
  std::vector<double> suitability;         ///< Per-cell niche suitability in [0, 1].
  std::vector<double> guildShare;          ///< Per-cell normalized share among all active flora guilds in [0, 1].
  std::vector<double> inspectedNodeValues; ///< Optional intermediate node vector for lab inspection.
  std::string matchedNodeKey;
  int domainCells = 0;
  int suitableCells = 0; ///< Cells with suitability >= 0.25.
  int dominantCells = 0; ///< Cells where this guild holds highest suitability among active guilds.
  int bestSampleCell = -1;
  double meanSuitability = 0.0;
  double coveragePct = 0.0;
  double dominantPct = 0.0;
  std::vector<std::pair<std::string, double>> topCooccurringGuilds;
};

struct FloraGuildRankEntry
{
  std::string ruleId;
  double suitability = 0.0;
  double guildShare = 0.0;
  double effectiveDensity = 0.0;
};

/// Detailed per-cell ecological guild explanation for WorldGenLab inspection.
struct FloraCellExplainResult
{
  bool ok = false;
  int cellId = 0;
  std::string summary;
  std::map<std::string, double> nodeValues;
  std::vector<FloraGuildRankEntry> rankings;
};

/// Local sub-chunk candidate site conditions passed to EvaluateMicroFloraSite.
struct FloraMicroSiteInput
{
  double wx = 0.0;
  double wz = 0.0;
  double heightM = 10.0;         ///< Local terrain playable Y (m).
  double waterSurfaceM = 0.0;    ///< Local water surface Y (m).
  double waterDepthM = 0.0;      ///< Local water column depth (m; > 0 underwater).
  double slopeDeg = 5.0;         ///< Local surface slope angle (deg).
  double localElevM = 100.0;     ///< Real-world altitude above sea level (m).
  double localTempC = 14.0;      ///< Altitude-lapsed temperature (deg C).
  double snowlineY = 250.0;      ///< Playable snowline Y (m).
  double riverMask = 0.0;        ///< River channel mask in [0, 1].
  double nearWaterMask = 0.0;    ///< Local shoreline / riverbank proximity mask in [0, 1].
  double valleyMask = 0.0;       ///< Valley corridor mask in [0, 1].
  double iceMask = 0.0;          ///< Frozen ice cover mask in [0, 1].
  double groundWetness = 0.35;   ///< Surface wetness in [0, 1].
  double soilDepthM = 0.8;       ///< Local soil depth (m).
  double rockExposure = 0.15;    ///< Exposed bedrock fraction in [0, 1].
  double vegCover = 0.55;        ///< Biome surface vegetation cover in [0, 1].
  double macroSuitability = 1.0; ///< Precomputed planetary rule-graph suitability in [0, 1].
  std::uint64_t seed = 42;
};

struct FloraMicroSiteEval
{
  bool pass = false;
  double score = 0.0; ///< Combined suitability score in [0, 1].
  double standNoise = 0.5;
  std::string rejectReason;
};

/// Precompute planetary macro suitability [ruleIdx][cellId] for all flora guilds in WorldGenCatalogs.
void RecomputePlanetFloraSuitability(const Math::SurfaceGrid& grid,
                                     const Geo::PlanetarySurface& surface,
                                     std::uint64_t seed,
                                     const WorldGenCatalogs& wg,
                                     PlanetDerivedData& derived);

/// Evaluate a target flora guild distribution DAG across the full planetary grid alongside all peer guilds.
FloraPlanetEvalResult EvaluatePlanetFloraDistGraph(const WorldGenCatalogs& wg,
                                                   const PlanetCellInputs& pi,
                                                   std::uint64_t seed,
                                                   const std::string& targetRuleId,
                                                   const std::string& graphJsonOverride = "",
                                                   const std::string& inspectNodeId = "");

/// Explain flora guild suitability ranking and intermediate node outputs at a single planetary cell.
FloraCellExplainResult ExplainPlanetFloraCell(const WorldGenCatalogs& wg,
                                              const PlanetCellInputs& pi,
                                              std::uint64_t seed,
                                              const std::string& targetRuleId,
                                              const std::string& graphJsonOverride,
                                              int cellId);

/// Evaluate local sub-chunk micro-site suitability (slope, soil, wetness, snowline, water depth, riparian/canopy affinity, stand noise).
FloraMicroSiteEval EvaluateMicroFloraSite(const FloraBindingRule& rule, const FloraMicroSiteInput& in);
} // namespace Derivia::WorldGen
