#include "Geodynamics.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>
#include <stdexcept>

namespace Derivia::Geo
{
void PlumeParameters::Validate() const
{
  if (count < 0 || count > 64)
    throw std::invalid_argument("plume_count");
  if (!std::isfinite(radiusDegrees) || radiusDegrees <= 0.0 || radiusDegrees > 90.0)
    throw std::invalid_argument("plume_radius_deg");
  if (!std::isfinite(meltRate) || meltRate < 0.0 || meltRate > 10.0)
    throw std::invalid_argument("plume_melt_rate");
}

int MagneticPolarity(double timeMyr, std::uint32_t seed, double meanChronMyr)
{
  if (!std::isfinite(timeMyr) || timeMyr < 0.0)
    throw std::invalid_argument("Invalid geomagnetic age");
  if (!std::isfinite(meanChronMyr) || !(meanChronMyr > 0.0))
    throw std::invalid_argument("Invalid mean chron duration");

  std::mt19937 rng(seed ^ 0x51a7c9e3u);
  int polarity = 1;
  double elapsed = 0.0;
  while (elapsed < timeMyr)
  {
    const double u = std::max(1.0 / 4294967296.0, (rng() + 0.5) / 4294967296.0);
    const double chron = -meanChronMyr * std::log(u);
    elapsed += chron;
    if (elapsed <= timeMyr)
      polarity = -polarity;
  }
  return polarity;
}

Operator MantlePlumes(const PlumeParameters& params)
{
  params.Validate();
  std::vector<Vec> plumes;
  plumes.reserve(static_cast<size_t>(params.count));
  std::mt19937 rng(params.seed ^ 0x9e3779b9u);
  auto unit = [&]() { return rng() / 4294967296.0; };
  for (int i = 0; i < params.count; ++i)
  {
    const double z = 2.0 * unit() - 1.0;
    const double r = std::sqrt(std::max(0.0, 1.0 - z * z));
    const double angle = 2.0 * std::numbers::pi * unit();
    plumes.emplace_back(r * std::cos(angle), r * std::sin(angle), z);
  }
  const double theta0 = params.radiusDegrees * std::numbers::pi / 180.0;

  return [plumes = std::move(plumes), theta0, meltRate = params.meltRate](const Step& step)
  {
    std::vector<Transfer> result;
    if (plumes.empty() || meltRate == 0.0)
      return result;

    const double cutoff = 2.5 * theta0;
    for (int i = 0; i < step.grid.Size(); ++i)
    {
      const auto& parcel = step.state.parcels[i];
      if (parcel.mantle.empty())
        continue;
      double weight = 0.0;
      for (const auto& plume : plumes)
      {
        const double theta = std::atan2(parcel.normal.cross(plume).norm(), parcel.normal.dot(plume));
        if (theta <= cutoff)
        {
          const double ratio = theta / theta0;
          weight = std::max(weight, std::exp(-ratio * ratio));
        }
      }
      if (weight <= 0.0)
        continue;
      double mass = 0.0;
      for (const auto& layer : parcel.mantle)
        mass += layer.kg.sum();
      const double fraction = std::min(0.25, -std::expm1(-meltRate * weight * step.dtMyr));
      const double kg = mass * fraction;
      if (kg > 0.0)
        result.push_back({ i, i, kg, Process::Melting, Reservoir::Mantle, Reservoir::Melt });
    }
    return result;
  };
}
} // namespace Derivia::Geo
