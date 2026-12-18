#pragma once
#include "Landscape.hpp"
#include "Surface.hpp"

namespace Derivia::Geo
{
/// Tropical marine carbonate platform growth parameters.
struct ReefParameters
{
  double minTempC = 20.0;            ///< Minimum sea surface temperature for carbonate growth (deg C).
  double maxTempC = 32.0;            ///< Maximum sea surface temperature for carbonate growth (deg C).
  double maxDepthMeters = 60.0;      ///< Euphotic depth limit below sea level (m).
  double maxGrowthMetersMyr = 250.0; ///< Maximum carbonate vertical accretion rate (m / Myr).
  void Validate() const;
};

/// Arid aeolian sand saltation parameters.
struct AeolianParameters
{
  double maxPrecipitationMYr = 0.25;    ///< Precipitation ceiling for arid dune mobility (m / yr).
  double transportRateMetersMyr = 15.0; ///< Downwind mobile sand thickness transport rate (m / Myr).
  double windAzimuthRad = 0.0;          ///< Prevailing wind vector azimuth in radians (0 = +east, pi/2 = +north).
  void Validate() const;
};

/// Local meteorite crater excavation and ejecta redistribution parameters.
struct ImpactParameters
{
  double centerEastMeters = 0.0;  ///< Crater center east offset (m).
  double centerNorthMeters = 0.0; ///< Crater center north offset (m).
  double radiusMeters = 50000.0;  ///< Crater rim radius R (m).
  double depthMeters = 1200.0;    ///< Maximum transient bowl excavation depth (m).
  void Validate() const;
};

/// Evaluate shallow tropical carbonate accretion rate (m / Myr) across a solved PlanetarySurface.
std::vector<double> EvaluateReefGrowth(const PlanetarySurface& surface, const ReefParameters& params = {});

/// Evaluate arid aeolian sand transport potential (m / Myr) across a solved PlanetarySurface.
std::vector<double> EvaluateAeolianPotential(const PlanetarySurface& surface, const AeolianParameters& params = {});

/// Evolve conservative downwind aeolian saltation on a subdivided local chunk.
LocalLandscape ApplyAeolianTransport(const LocalChunk& initial, const AeolianParameters& params = {}, int steps = 8, double dtMyr = 0.05);

/// Excavate a parabolic impact bowl and redistribute 100% of excavated crust mass onto the surrounding ejecta rim.
LocalLandscape ApplyImpactCrater(const LocalChunk& initial, const ImpactParameters& params = {});
} // namespace Derivia::Geo
