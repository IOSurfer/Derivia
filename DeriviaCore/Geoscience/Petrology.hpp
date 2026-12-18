#pragma once
#include "Chunks.hpp"
#include <span>

namespace Derivia::Geo
{
/// Crustal geothermal and lithostatic pressure parameters.
struct ThermalProfile
{
  double surfaceTempC = 15.0;          ///< Surface temperature reference (deg C).
  double geothermalGradientCKm = 25.0; ///< Conductive continental geotherm (deg C / km).
  double gravityMS2 = 9.81;            ///< Surface gravitational acceleration (m / s^2).
  void Validate() const;
};

enum class MetamorphicFacies
{
  Unmetamorphosed,
  Zeolite,
  Greenschist,
  Amphibolite,
  Granulite,
  Blueschist,
  Eclogite
};

enum class LithologyClass
{
  SedimentaryFelsic,
  Granitic,
  MetamorphicGneiss,
  Basaltic,
  Gabbroic,
  HydrothermalVeinRock,
  CarbonatePlatform,
  ImpactBreccia
};

enum class DepositClass
{
  UnenrichedHost,
  PorphyryCu,
  HydrothermalVein,
  MagmaticNiCu,
  PegmatiteRareMetal,
  PlacerConcentration
};

struct ElementCriterion
{
  std::string symbol;
  double minEnrichment = 1.0; ///< Minimum ratio against bulk catalog concentration.
  double minPpm = 0.0;        ///< Minimum absolute concentration (ppm).
};

struct RockRule
{
  std::string name;
  LithologyClass lithology = LithologyClass::Basaltic;
  std::vector<std::string> minerals;
  std::vector<Process> processes;
  double minUcc = 0.0, maxUcc = 1.0;
  double minLcc = 0.0, maxLcc = 1.0;
  double minMorb = 0.0, maxMorb = 1.0;
  double minTempC = -200.0, maxTempC = 2000.0;
  double minPressureGPa = 0.0, maxPressureGPa = 10.0;
  int priority = 0;
};

struct DepositRule
{
  std::string name;
  DepositClass deposit = DepositClass::UnenrichedHost;
  std::vector<std::string> oreMinerals;
  std::vector<Process> processes;
  std::vector<ElementCriterion> elements;
  double minTempC = -200.0, maxTempC = 2000.0;
  double minPressureGPa = 0.0, maxPressureGPa = 10.0;
  int priority = 0;
};

/// Data-driven rock assemblage and metallogenic deposit classification catalog.
struct PetrologyCatalog
{
  std::vector<RockRule> rocks;
  std::vector<DepositRule> deposits;
  void Validate() const;
};

struct CoreInterval
{
  double topDepthMeters, bottomDepthMeters;
  double temperatureC, pressureGPa;
  MetamorphicFacies facies;
  LithologyClass lithology;
  DepositClass deposit;
  double enrichmentFactor;
  std::string rockName;
  std::vector<std::string> minerals;
  std::string depositName;
  std::vector<std::string> oreMinerals;
  Stratum stratum;
};

struct DrillCore
{
  double eastMeters, northMeters, surfaceMeters, totalDepthMeters;
  std::vector<CoreInterval> intervals;
};

/// Built-in default rock and ore classification rules mirroring Data/petrology.json.
PetrologyCatalog DefaultPetrologyCatalog();

/// Classify crustal P-T metamorphic facies from midpoint temperature (deg C) and pressure (GPa).
MetamorphicFacies ClassifyFacies(double temperatureC, double pressureGPa);

/// Extract a vertical drill core top-down through a subcell's stratigraphic column up to maxDepthMeters.
DrillCore SampleCore(const Subcell& subcell,
                     double maxDepthMeters,
                     const Catalog& catalog = {},
                     std::span<const Event> events = {},
                     const ThermalProfile& thermal = {},
                     const PetrologyCatalog* rules = nullptr);
} // namespace Derivia::Geo
