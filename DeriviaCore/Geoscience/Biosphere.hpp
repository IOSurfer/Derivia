#pragma once
#include "Orbital.hpp"
#include "Surface.hpp"
#include <cstdint>
#include <functional>
#include <span>
#include <string>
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

/// Mutable planetary state stepped by BiosphereOperator instances over kyr-scale intervals.
struct BiosphereState
{
  double elapsedKyr = 0.0;
  double radiusMeters = 6371200.0;
  std::uint64_t seed = 42;
  OrbitalState orbit;
  const Math::SurfaceGrid* grid = nullptr;
  const PlanetarySurface* baseSurface = nullptr;
  std::vector<BiosphereCellState> cells;
  std::vector<EraEvent> events;
};

/// Result snapshot emitted after completing the non-geological ecosystem and orbital evolution stage.
struct BiosphereResult
{
  double elapsedKyr = 0.0;
  OrbitalState finalOrbit;
  std::vector<BiosphereCellState> cells;
  std::vector<EraEvent> events;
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

/// Evolve non-geological orbital-biosphere dynamics with kyr time steps and sub-annual seasonal slices.
BiosphereResult RunBiosphereEra(const Math::SurfaceGrid& grid,
                                const PlanetarySurface& surface,
                                double radiusMeters,
                                const OrbitalState& orbit0 = {},
                                int steps = 40,
                                double dtKyr = 5.0,
                                std::uint64_t seed = 42,
                                std::span<const BiosphereOperator> extraOps = {});
} // namespace Derivia::Geo
