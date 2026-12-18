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
  double minFoundingHabitability = 0.25;
  void Validate() const;
};

/// Geographic expansion limits and dynamic shrinking time-step bounds.
struct ExpansionParams
{
  int targetFactions = 5;
  double minCapitalDot = 0.65;
  double maxGlobalSettledFraction = 0.72;
  double minExpansionHabitability = 0.30;
  double expansionProbScale = 0.42;
  double stepStartYears = 200.0;
  double stepEndYears = 2.0;
  void Validate() const;
};

/// Data-driven catalog governing habitability, archetypes, tech progression and diplomacy state machines.
struct CivilizationCatalog
{
  HabitabilityParams habitability;
  ExpansionParams expansion;
  std::vector<ArchetypeRule> archetypes;
  StateMachineSpec techProgression;
  StateMachineSpec diplomacyMachine;

  /// Validate sub-configs, unique archetype rules and both state machines.
  void Validate() const;

  /// Match the highest-priority ArchetypeRule satisfying ctx, or nullptr if none match.
  const ArchetypeRule* MatchArchetype(const ConditionContext& ctx) const;

  /// Lookup an archetype rule by stable string identifier, or nullptr.
  const ArchetypeRule* FindArchetype(std::string_view id) const;
};

/// Parse/serialize helpers for canonical string keys used in JSON catalogs and state machines.
TechEra ParseTechEraKey(std::string_view key);
std::string_view TechEraKey(TechEra era);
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

/// Construct the decoupled default civilization DAG: expansion_migration -> tech_culture_economy -> {diplomacy_warfare, artifact_precompute}.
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
