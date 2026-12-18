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

struct CoreInterval
{
  double topDepthMeters, bottomDepthMeters;
  double temperatureC, pressureGPa;
  MetamorphicFacies facies;
  LithologyClass lithology;
  DepositClass deposit;
  double enrichmentFactor;
  Stratum stratum;
};

struct DrillCore
{
  double eastMeters, northMeters, surfaceMeters, totalDepthMeters;
  std::vector<CoreInterval> intervals;
};

/// Classify crustal P-T metamorphic facies from midpoint temperature (deg C) and pressure (GPa).
MetamorphicFacies ClassifyFacies(double temperatureC, double pressureGPa);

/// Extract a vertical drill core top-down through a subcell's stratigraphic column up to maxDepthMeters.
DrillCore SampleCore(const Subcell& subcell, double maxDepthMeters, const Catalog& catalog = {}, std::span<const Event> events = {}, const ThermalProfile& thermal = {});
} // namespace Derivia::Geo
