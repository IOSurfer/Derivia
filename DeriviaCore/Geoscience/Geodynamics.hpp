#pragma once
#include "Evolution.hpp"
#include <cstdint>

namespace Derivia::Geo
{
/// Stationary hotspot plume parameters in the mantle reference frame.
struct PlumeParameters
{
  std::uint32_t seed = 42;
  int count = 4;              ///< Number of active mantle plumes.
  double radiusDegrees = 8.0; ///< Angular Gaussian conduit radius in degrees.
  double meltRate = 0.08;     ///< Mantle melting rate coefficient per Myr.
  void Validate() const;
};

/// Deterministic geomagnetic polarity (+1 normal, -1 reversed) at elapsed time in Myr.
int MagneticPolarity(double timeMyr, std::uint32_t seed, double meanChronMyr = 0.6);

/// Stationary mantle plumes melting drifting lithosphere overhead via Mantle -> Melt transfers.
Operator MantlePlumes(const PlumeParameters& params = {});
} // namespace Derivia::Geo
