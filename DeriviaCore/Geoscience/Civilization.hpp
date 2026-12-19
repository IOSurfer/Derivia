#pragma once
#include "Biosphere.hpp"
#include "Chunks.hpp"
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace Derivia::Geo
{
/// Geographically conditioned civilization archetypes.
enum class CivArchetype
{
  RiverAgrarian,
  MaritimeTrade,
  SteppePastoral,
  HighlandTerraced,
  BorealIndustrial
};

/// Historical technological progression terminating in the pre-computer 1930s-1940s era.
enum class TechEra
{
  Neolithic = 0,
  Bronze = 1,
  Iron = 2,
  Medieval = 3,
  Industrial = 4,
  EarlyModern1930s = 5
};

/// Centralized polity scale ascending with territory, population, infrastructure and technology.
enum class PolityScale
{
  Tribe = 0,
  Settlement = 1,
  CityState = 2,
  Kingdom = 3,
  Empire = 4
};

enum class DiplomacyRelation
{
  Unmet,
  Neutral,
  Allied,
  Rival,
  War
};

enum class CivEventType
{
  Founding,
  TechAdvance,
  TradeRoute,
  Migration,
  WarDeclared,
  PeaceTreaty,
  Industrialization,
  ClimateFamine
};

/// Behavioral propensity weights differentiating multi-agent civilization decision-making.
struct CivTraits
{
  double expansionism = 1.0;
  double mercantilism = 1.0;
  double militarism = 1.0;
  double scientificCuriosity = 1.0;
  double maritimeAffinity = 1.0;
  double agrarianFocus = 1.0;
};

/// Node in the data-driven civilization technology discovery DAG.
struct TechNodeSpec
{
  std::string id;
  std::string name;
  TechEra unlocksEra = TechEra::Neolithic;
  std::vector<std::string> prerequisites;
  double minPopulation = 0.0;
  double minCulture = 0.0;
  std::string requiredTag; ///< Optional environmental/agent tag e.g. "coastal" or "high_mineral".
  double expansionBonus = 1.0;
  double maritimeRangeRad = 0.0;
  double economyBonus = 1.0;
};

/// Declarative rule selecting and parameterizing a civilization archetype from regional conditions.
struct ArchetypeRule
{
  std::string id;
  std::string namePrefix;
  CivArchetype legacyArchetype = CivArchetype::RiverAgrarian;
  int priority = 0;
  ConditionSpec when;
  double growthBonus = 1.0;
  double tradeBonus = 1.0;
  double miningBonus = 1.0;
  CivTraits traits;
};

/// Environmental habitability thresholds for regional settlement scoring.
struct HabitabilityParams
{
  double maxElevationM = 3600.0;
  double maxIceM = 5.0;
  double optimalTempC = 15.0;
  double tempSigmaC = 11.0;
  double optimalPrecipMYr = 0.85;
  double riverBonusCap = 0.35;
  double minFoundingHabitability = 0.22;
  void Validate() const;
};

/// Geographic expansion limits and dynamic shrinking time-step bounds.
struct ExpansionParams
{
  int targetFactions = 6;
  double minCapitalDot = 0.55;
  double maxGlobalSettledFraction = 0.68;
  double minExpansionHabitability = 0.20;
  double expansionProbScale = 0.68;
  double stepStartYears = 200.0;
  double stepEndYears = 2.0;
  void Validate() const;
};

/// Data-driven catalog governing habitability, archetypes, tech tree DAG and diplomacy state machines.
struct CivilizationCatalog
{
  HabitabilityParams habitability;
  ExpansionParams expansion;
  std::vector<ArchetypeRule> archetypes;
  std::vector<TechNodeSpec> techTree;
  StateMachineSpec techProgression;
  StateMachineSpec diplomacyMachine;

  /// Validate sub-configs, unique archetype rules, acyclic tech tree and both state machines.
  void Validate() const;

  /// Match the highest-priority ArchetypeRule satisfying ctx, or nullptr if none match.
  const ArchetypeRule* MatchArchetype(const ConditionContext& ctx) const;

  /// Lookup an archetype rule by stable string identifier, or nullptr.
  const ArchetypeRule* FindArchetype(std::string_view id) const;
};

/// Parse/serialize helpers for canonical string keys used in JSON catalogs and state machines.
TechEra ParseTechEraKey(std::string_view key);
std::string_view TechEraKey(TechEra era);
PolityScale ParsePolityScaleKey(std::string_view key);
std::string_view PolityScaleKey(PolityScale scale);
DiplomacyRelation ParseDiplomacyKey(std::string_view key);
std::string_view DiplomacyKey(DiplomacyRelation rel);
CivArchetype ParseArchetypeKey(std::string_view key);
std::string_view ArchetypeKey(CivArchetype arch);

/// Built-in default civilization catalog matching Data/civilization.json.
CivilizationCatalog DefaultCivilizationCatalog();

struct Settlement
{
  int id = 0;
  int cell = 0;
  int factionId = 0;
  int tier = 1; ///< 1 = Tribe, 2 = Village, 3 = Town, 4 = City, 5 = Industrial Metropolis.
  std::string name;
  CivArchetype archetype = CivArchetype::RiverAgrarian;
  double population = 0.0;
  double wealth = 0.0;
  bool coastal = false;
  std::string archetypeId;
};

struct RoadLink
{
  int fromCell = 0;
  int toCell = 0;
  int factionId = 0;
  bool maritime = false;
  double traffic = 0.0;
};

/// Four-tier cognitive exploration state recorded per polity agent.
enum class ExplorationTier : std::uint8_t
{
  Unknown = 0,
  Rumored = 1,
  Surveyed = 2,
  Detailed = 3
};

struct FactionState
{
  int id = 0;
  std::string name;
  CivArchetype archetype = CivArchetype::RiverAgrarian;
  TechEra era = TechEra::Neolithic;
  int capitalCell = 0;
  double treasury = 0.0;
  double totalPopulation = 0.0;
  double cultureScore = 0.0;
  std::string archetypeId;
  std::string eraId = "Neolithic";
  PolityScale scale = PolityScale::Tribe;
  std::string scaleId = "Tribe";
  CivTraits traits{};
  double controlRadiusRad = 0.25;
  double maritimeRangeRad = 0.0;
  int exploredCount = 0;
  int detailedCount = 0;
  int surveyedCount = 0;
  int rumoredCount = 0;
  std::vector<std::string> discoveredTechs;
};

/// Geographic or technological milestone recorded by a polity agent during exploration and advancement.
struct NaturalDiscovery
{
  double year = 0.0;
  int factionId = 0;
  int cell = 0;
  std::string category;
  std::string summary;
};

/// Historical snapshot of territorial ownership and polity hierarchy for Atlas timeline playback.
struct CivHistoryFrame
{
  double year = 0.0;
  int stepIndex = 0;
  double settledLandFraction = 0.0;
  std::vector<int> ownerFaction;
  std::vector<std::string> factionScales;
  std::vector<std::string> factionEras;
  std::vector<double> factionPopulations;
  int settlementCount = 0;
  int roadCount = 0;
};

/// Precomputed artifact distribution and preservation map (deferred binding to concrete inventory items).
struct ArtifactFieldCell
{
  int cell = 0;
  double density = 0.0;
  double culturalDepthYears = 0.0;
  double preservationScore = 0.0;
  int dominantEra = 0;
};

struct CivEvent
{
  double year = 0.0;
  int factionId = 0;
  int cell = 0;
  CivEventType type = CivEventType::Founding;
  std::string summary;
};

/// Full planetary state stepped by MechanismGraph<CivState> or CivilizationOperator using dynamic shrinking steps.
struct CivState
{
  double elapsedYears = 0.0;
  double radiusMeters = 6371200.0;
  std::uint64_t seed = 42;
  int stepIndex = 0;
  int totalSteps = 36;
  const Math::SurfaceGrid* grid = nullptr;
  const PlanetarySurface* surface = nullptr;
  const BiosphereResult* biosphere = nullptr;

  double landFraction = 0.0;
  double settledLandFraction = 0.0;
  std::vector<double> habitability;
  std::vector<double> mineralRichness;
  std::vector<int> ownerFaction; ///< -1 for uninhabited land/ocean, else factionId.
  std::vector<Settlement> settlements;
  std::vector<RoadLink> roads;
  std::vector<FactionState> factions;
  std::vector<std::vector<DiplomacyRelation>> diplomacy;
  std::vector<ArtifactFieldCell> artifactField;
  std::vector<CivEvent> events;
  const CivilizationCatalog* catalog = nullptr;
  std::unordered_map<std::string, double> customMetrics;
  const EventCatalog* eventCatalog = nullptr;
  std::unordered_map<std::string, int> ruleCooldowns;
  std::vector<FiredEvent> customEvents;

  std::vector<std::vector<std::uint8_t>> agentExplored; ///< Per-agent cognitive ExplorationTier [faction][cell] in {0, 1, 2, 3}.
  std::vector<std::uint8_t> maxExplorationTier;         ///< Highest ExplorationTier achieved across all polities per cell.
  std::vector<int> coastalCells;                        ///< Precomputed coastal land cell indices for O(coastal) maritime scans.
  std::vector<double> wildnessIndex;                    ///< Cell wildness score in [0, 1] (1 = untamed wilderness).
  std::vector<double> civilizationIndex;                ///< Cell civilization development index in [0, 1] (1 - wildnessIndex).
  std::vector<NaturalDiscovery> discoveries;
  std::vector<CivHistoryFrame> history;
};

using CivilizationOperator = std::function<void(CivState&, double dtYears)>;

/// Dynamic shrinking time-step schedule (yr) decreasing monotonically toward pre-computer endgame.
double DynamicStepYears(double normalizedProgress, double startYears = 200.0, double endYears = 2.0);

/// Compute cell habitability in [0, 1] from elevation, climate, river discharge and biome constraints.
double ComputeHabitability(const CellSurface& cellSurf, const BiosphereCellState& bio, const HabitabilityParams& params = {});

/// Built-in operator managing geographically constrained gradual territorial expansion and migrations.
CivilizationOperator ExpansionMigrationOperator();

/// Built-in operator advancing pre-computer tech, mining/agricultural economy and road/sea trade networks.
CivilizationOperator TechCultureEconomyOperator();

/// Built-in operator updating faction diplomacy, border conflicts, treaties and climate famine coupling.
CivilizationOperator DiplomacyWarfareOperator();

/// Built-in operator accumulating precomputed artifact density, cultural depth and preservation probability.
CivilizationOperator ArtifactPrecomputeOperator();

/// Construct the decoupled default multi-agent civilization DAG.
MechanismGraph<CivState> DefaultCivilizationPipeline();

/// Run civilization evolution using a caller-supplied MechanismGraph<CivState>, CivilizationCatalog and EventCatalog.
CivState RunCivilizationEra(const Math::SurfaceGrid& grid,
                            const ChunkIndex& chunks,
                            const PlanetarySurface& surface,
                            const BiosphereResult& biosphere,
                            int steps,
                            std::uint64_t seed,
                            const MechanismGraph<CivState>& pipeline,
                            const CivilizationCatalog* catalog = nullptr,
                            const EventCatalog* eventCatalog = nullptr);

/// Run civilization evolution over fixed dynamic-step progression from Neolithic to EarlyModern1930s.
CivState RunCivilizationEra(const Math::SurfaceGrid& grid,
                            const ChunkIndex& chunks,
                            const PlanetarySurface& surface,
                            const BiosphereResult& biosphere,
                            int steps = 36,
                            std::uint64_t seed = 42,
                            std::span<const CivilizationOperator> extraOps = {});
} // namespace Derivia::Geo
