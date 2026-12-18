#include "Evolution.hpp"
#include <cmath>
#include <stdexcept>

namespace Derivia::Geo
{
void Processes::Validate() const
{
  if (!(diffusion >= 0 && diffusion <= 1000000))
    throw std::invalid_argument("Invalid diffusivity");
  if (!(reach >= 0 && reach <= 4 && mantleKm >= 0 && mantleKm <= 300 && slipRatio > 0 && slipRatio <= 100))
    throw std::invalid_argument("Invalid mantle depth or slip ratio");
  for (double rate : { streamPower, boundaryRate, meltRate, eruptionRate, fluidRate, precipitationRate })
    if (!(rate >= 0 && rate <= 10))
      throw std::invalid_argument("Process rates must be in [0, 10]");
  for (auto& [symbol, d] : partition)
    if (!(d >= 0.001 && d <= 1000))
      throw std::invalid_argument("Invalid partition coefficient for " + symbol);
}

namespace
{
void Move(std::vector<Transfer>& out, const Step& step, int id, Reservoir source, Reservoir target, Process process, double rate)
{
  const auto& stack = step.state.parcels[id].Stack(source);
  if (stack.empty() || rate == 0)
    return;
  double fraction = std::min(0.45, -std::expm1(-rate * step.dtMyr));
  double mass = 0;
  for (auto& layer : stack)
    mass += layer.kg.sum();
  out.push_back({ id, id, mass * fraction, process, source, target });
}
} // namespace
Operator Magmatism(Processes c)
{
  c.Validate();
  return [c](const Step& step)
  {
    std::vector<Transfer> result;
    for (int i = 0; i < step.grid.Size(); ++i)
    {
      auto& p = step.state.parcels[i];
      if (!p.mantle.empty() && p.mantle.back().depositedMyr > 0)
        Move(result, step, i, Reservoir::Mantle, Reservoir::Melt, Process::Melting, c.meltRate);
      Move(result, step, i, Reservoir::Melt, Reservoir::Crust, Process::Emplacement, c.eruptionRate);
    }
    return result;
  };
}

Operator Hydrothermal(Processes c)
{
  c.Validate();
  return [c](const Step& step)
  {
    std::vector<Transfer> result;
    for (int i = 0; i < step.grid.Size(); ++i)
    {
      Move(result, step, i, Reservoir::Melt, Reservoir::Fluid, Process::Leaching, c.fluidRate);
      Move(result, step, i, Reservoir::Fluid, Reservoir::Crust, Process::Precipitation, c.precipitationRate);
    }
    return result;
  };
}
} // namespace Derivia::Geo
