#pragma once
#include "Mechanism.hpp"
#include "Orbital.hpp"
#include "Surface.hpp"
#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace Derivia::Geo
{
/// Ecological biome classes mapped from seasonal temperature, rainfall, elevation and substrate.
enum class BiomeClass
{
  IceSheet,
  PolarTundra,
  BorealTaiga,
  TemperateRainforest,
  TemperateForest,
  TemperateSteppe,
  MediterraneanScrub,
  SubtropicalDesert,
  TropicalSavanna,
  TropicalRainforest,
  CoastalShelf,
  DeepOcean
};

/// Data-driven biome envelope, condition, vegetation weight and color specification.
struct BiomeRule
{
  std::string id;
  std::string name;
  BiomeClass legacyClass = BiomeClass::TemperateForest;
  int priority = 0;
  double minTempC = -80.0;
  double maxTempC = 60.0;
  double minPrecipMYr = 0.0;
  double maxPrecipMYr = 20.0;
  double minElevM = -15000.0;
  double maxElevM = 15000.0;
  double maxSlopeRad = 1.6;
  ConditionSpec extraConditions;
  double soilDepthM = 0.5;
  double canopy = 0.0;
  double shrub = 0.0;
  double grass = 0.0;
  double nppScale = 1.0;
  std::array<int, 3> rgb{ 128, 128, 128 };
};

/// Collection of prioritized biome rules and optional succession state machine.
struct BiomeCatalog
{
  std::vector<BiomeRule> biomes;
  StateMachineSpec succession; ///< Optional local succession state machine; empty states skips FSM transitions.

  /// Validate biome envelopes, uniqueness, weights, RGB bounds and optional succession FSM.
  void Validate() const;

  /// Classify cell/facet conditions into the highest-priority matching biome rule (with nearest-envelope fallback).
  const BiomeRule* Classify(double tempC, double precipMYr, double elevationM, double slopeRad = 0.0, const ConditionContext* extraCtx = nullptr) const;

  /// Lookup a biome rule by stable string identifier, or nullptr.
  const BiomeRule* Find(std::string_view id) const;
};

/// Tunable parameters and climate regime state machine for non-geological biosphere evolution.
struct EcologyCatalog
{
  double orbitalSubstepsPerKyr = 24.0;
  double tempRelaxation = 0.35;
  double precipRelaxation = 0.30;
  double vegAlbedoFeedbackC = 1.2;
  double monsoonAmplitude = 0.15;
  double monsoonPeriodKyr = 23.0;
  double nppMaxKgCM2Yr = 1.5;
  double biomassTurnoverYr = 14.0;
  double successionRatePerKyr = 0.25;
  double soilRelaxationScale = 0.35;
  double volcanicCoolingC = 0.8;
  double pulseIntervalKyr = 25.0;
  double pulseVolcanicDropC = 2.2;
  StateMachineSpec regimeMachine;

  /// Validate positive physical time constants and regime state machine rules.
  void Validate() const;
};

/// Parse a canonical biome class key (e.g., "temperate_forest") into BiomeClass.
BiomeClass ParseBiomeClassKey(std::string_view key);

/// Convert a BiomeClass enum value into its canonical snake_case string key.
std::string_view BiomeClassKey(BiomeClass b);

/// Built-in 12-biome Whittaker catalog matching Data/biomes.json.
BiomeCatalog DefaultBiomeCatalog();

/// Built-in default ecology parameter and climate regime catalog matching Data/ecology.json.
EcologyCatalog DefaultEcologyCatalog();

/// Dynamic ecosystem and hydrological state on one fixed SurfaceGrid cell during the non-geological era.
struct BiosphereCellState
{
  BiomeClass biome = BiomeClass::DeepOcean;
  double meanTempC = 15.0;
  double seasonalTempAmpC = 4.0;
  double meanPrecipMYr = 1.0;
  double biomassKgCM2 = 0.0;
  double nppKgCM2Yr = 0.0;
  double soilDepthMeters = 0.2;
  double vegetationCover = 0.0;
  std::string biomeId;
};

/// Category of major ecological, climatic or hydrological milestone recorded in Atlas.
enum class EraEventType
{
  GlaciationOnset,
  BiomeShift,
  MonsoonShift,
  VolcanicWinter,
  MegaFlood,
  ReefExpansion
};

struct EraEvent
{
  double timeKyr = 0.0;
  int cell = 0;
  EraEventType type = EraEventType::BiomeShift;
  std::string summary;
};

/// Mutable planetary state stepped by MechanismGraph<BiosphereState> or BiosphereOperator over kyr-scale intervals.
struct BiosphereState
{
  double elapsedKyr = 0.0;
  double radiusMeters = 6371200.0;
  std::uint64_t seed = 42;
  int stepIndex = 0;
  OrbitalState orbit;
  const Math::SurfaceGrid* grid = nullptr;
  const PlanetarySurface* baseSurface = nullptr;
  std::vector<BiosphereCellState> cells;
  std::vector<EraEvent> events;
  std::string regimeState = "Interglacial";
  std::unordered_map<std::string, double> customMetrics;
  const BiomeCatalog* biomeCatalog = nullptr;
  const EcologyCatalog* ecologyCatalog = nullptr;
  const EventCatalog* eventCatalog = nullptr;
  std::unordered_map<std::string, int> ruleCooldowns;
  std::vector<FiredEvent> customEvents;
};

/// Result snapshot emitted after completing the non-geological ecosystem and orbital evolution stage.
struct BiosphereResult
{
  double elapsedKyr = 0.0;
  OrbitalState finalOrbit;
  std::vector<BiosphereCellState> cells;
  std::vector<EraEvent> events;
  std::string finalRegimeState = "Interglacial";
  std::vector<FiredEvent> customEvents;
};

using BiosphereOperator = std::function<void(BiosphereState&, double dtKyr)>;

/// Classify a terrestrial or marine biome from mean annual climate, elevation and local slope.
BiomeClass ClassifyBiome(double tempC, double precipMYr, double elevationM, double slopeRad = 0.0);

/// Built-in operator advancing orbital insolation, seasonal thermal response and monsoon precipitation.
BiosphereOperator SeasonalOrbitalClimateOp(double volcanicCoolingC = 0.0);

/// Built-in operator advancing NPP, standing biomass, vegetation cover and organic soil buildup.
BiosphereOperator BiomeSuccessionOp();

/// Built-in operator emitting periodic geological perturbation pulses (volcanic winters / flood peaks).
BiosphereOperator GeologicalPulseOp(double intervalKyr = 25.0, double volcanicDropC = 2.5);

/// Construct the decoupled default biosphere mechanism DAG: orbital_climate -> geological_pulse -> biome_succession -> regime_state_machine.
MechanismGraph<BiosphereState> DefaultBiospherePipeline(const EcologyCatalog& ecology = DefaultEcologyCatalog());

/// Evolve non-geological orbital-biosphere dynamics using a caller-supplied MechanismGraph<BiosphereState> and catalogs.
BiosphereResult RunBiosphereEra(const Math::SurfaceGrid& grid,
                                const PlanetarySurface& surface,
                                double radiusMeters,
                                const OrbitalState& orbit0,
                                int steps,
                                double dtKyr,
                                std::uint64_t seed,
                                const MechanismGraph<BiosphereState>& pipeline,
                                const BiomeCatalog* biomeCatalog = nullptr,
                                const EcologyCatalog* ecologyCatalog = nullptr,
                                const EventCatalog* eventCatalog = nullptr);

/// Evolve non-geological orbital-biosphere dynamics with kyr time steps and optional extra operators.
BiosphereResult RunBiosphereEra(const Math::SurfaceGrid& grid,
                                const PlanetarySurface& surface,
                                double radiusMeters,
                                const OrbitalState& orbit0 = {},
                                int steps = 40,
                                double dtKyr = 5.0,
                                std::uint64_t seed = 42,
                                std::span<const BiosphereOperator> extraOps = {});
} // namespace Derivia::Geo
