#pragma once
#include "DeriviaCore/Math/Sphere/Sphere.hpp"
#include <cstdint>

namespace Derivia::Geo
{
/// Gravitational heliocentric orbital state (distance in AU, time in Julian years, GM_sun = 4 pi^2 AU^3 / yr^2).
struct OrbitalState
{
  double timeYears = 0.0;
  Math::Vec positionAU{ 1.0, 0.0, 0.0 };
  Math::Vec velocityAUYr{ 0.0, 6.283185307179586, 0.0 };
  double muAU3Yr2 = 39.47841760435743; ///< Standard gravitational parameter (4 * pi^2 for 1 solar mass).
  double meanObliquityDeg = 23.44;
  double obliquityAmpDeg = 1.25;
  double obliquityPeriodYr = 41000.0;
  double precessionPeriodYr = 25772.0;
  double moonPhaseRad = 0.0;
  double moonPeriodDays = 27.321661;
  double solarConstantWM2 = 1361.0;
  void Validate() const;
};

/// Advance OrbitalState using a 4th-order Forest-Ruth / Yoshida symplectic integrator preserving energy and angular momentum.
OrbitalState IntegrateOrbit(OrbitalState state, double dtYears, int substeps = 12);

/// Specific mechanical energy (v^2 / 2 - mu / r) in AU^2 / yr^2.
double SpecificOrbitalEnergy(const OrbitalState& state);

/// Specific orbital angular momentum |r x v| in AU^2 / yr.
double SpecificAngularMomentum(const OrbitalState& state);

/// Instantaneous axial tilt including Milankovitch obliquity oscillation (radians).
double InstantaneousObliquityRad(const OrbitalState& state);

/// Combined lunar-solar normalized tidal forcing amplitude in [0.7, 1.4].
double TidalForcingFactor(const OrbitalState& state);

/// Daily-mean top-of-atmosphere insolation (W / m^2) at latitude latRad and orbital phase slice [0, slicesPerYear).
double SeasonalInsolation(double latRad, int seasonIndex, int slicesPerYear, const OrbitalState& state);

/// Data-driven planetary orbital, climate baseline and multi-era progression envelope matching Data/planet.json.
struct PlanetProfile
{
  OrbitalState orbit;
  double baseTempEquatorC = 28.0;
  double baseTempPoleC = -22.0;
  double basePrecipMYr = 1.0;
  double meanOceanDepthMeters = 3200.0;
  int biosphereSteps = 24;
  double biosphereDtKyr = 5.0;
  int civilizationSteps = 32;
  int equilibriumMonths = 120;

  /// Validate finite orbital, climatic and multi-era step controls.
  void Validate() const;
};

/// Built-in Earth-like PlanetProfile matching Data/planet.json.
PlanetProfile DefaultPlanetProfile();
} // namespace Derivia::Geo
