#pragma once
#include "Chunks.hpp"
#include <cstdint>

namespace Derivia::Geo
{
/// Parameters for coupled Darcy groundwater flow and Kozeny-Carman karst dissolution feedback.
struct HydrogeologyParameters
{
  int steps = 20;                      ///< Number of hydrogeological reactive-transport steps.
  double dtYr = 200.0;                 ///< Step duration in years.
  double initialPorosity = 0.08;       ///< Mean host matrix porosity phi_0 in (0, 0.7).
  double grainDiameterMeters = 2.0e-3; ///< Representative grain or fracture-throat diameter (m).
  double dissolutionRateS = 1.5e-7;    ///< First-order carbonate dissolution rate constant (1 / s).
  double equilibriumConcKgM3 = 0.25;   ///< Dissolved carbonate saturation concentration C_eq (kg / m^3).
  double rechargeMetersYr = 1.0;       ///< Surface meteoric recharge rate (m / yr).
  double carbonateFraction = 1.0;      ///< Soluble carbonate mass fraction in [0, 1].
  double perturbationAmplitude = 0.15; ///< Initial relative heterogeneity amplitude across subcells.
  std::uint32_t seed = 42;
  void Validate() const;
};

struct SubcellAquifer
{
  double headMeters;        ///< Hydraulic head (m).
  double porosity;          ///< Evolved matrix porosity phi.
  double permeabilityM2;    ///< Kozeny-Carman intrinsic permeability (m^2).
  double darcySpeedMS;      ///< Area-averaged Darcy velocity magnitude (m / s).
  double dissolvedConcKgM3; ///< Dissolved carbonate solute concentration (kg / m^3).
  double dissolvedMassKg;   ///< Cumulative dissolved rock mass in this subcell (kg).
  double travertineMeters;  ///< Spring-outlet precipitated travertine thickness (m).
  bool conduitBreakthrough; ///< True when permeability gained at least 5x over initial matrix value.
};

struct LocalAquifer
{
  int cell, resolution;
  double elapsedYr;
  double totalDissolvedKg;
  double maxPermeabilityGain;
  int breakthroughCount;
  std::vector<SubcellAquifer> subcells;
};

/// Evolve finite-volume Darcy head, reactive transport and Kozeny-Carman karst conduit formation on a LocalChunk.
LocalAquifer EvolveAquifer(const LocalChunk& chunk, const HydrogeologyParameters& params = {});
} // namespace Derivia::Geo
