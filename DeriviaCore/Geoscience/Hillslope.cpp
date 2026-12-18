#include "Evolution.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace Derivia::Geo
{
Operator Hillslope(double km2Myr)
{
  if (!(km2Myr >= 0 && km2Myr <= 1e6))
    throw std::invalid_argument("Invalid diffusivity");
  return [k = km2Myr * 1e6](const Step& step)
  {
    std::vector<Transfer> result;
    if (k == 0)
      return result;
    const auto& parcels = step.state.parcels;
    int n = step.grid.Size();
    std::vector<int> sample(n, -1);
    std::vector<double> height(n), out(n);
    for (int i = 0; i < n; ++i)
    {
      if (step.bins[i].empty())
        continue;
      auto center = step.grid.Center(i);
      int id = *std::max_element(step.bins[i].begin(), step.bins[i].end(), [&](int a, int b) { return center.dot(parcels[a].normal) < center.dot(parcels[b].normal); });
      sample[i] = id;
      height[i] = parcels[id].Height(step.Area(id));
    }
    auto rates = Math::DiffusiveFlux(step.grid, height, k);
    size_t index = 0;
    for (const auto& edge : step.grid.Edges())
    {
      double rate = rates[index++];
      int from = sample[edge.a], to = sample[edge.b];
      if (rate == 0 || from < 0 || to < 0)
        continue;
      if (rate < 0)
        std::swap(from, to);
      double kg = std::abs(rate) * 2700 * step.dtMyr;
      out[from] += kg;
      result.push_back({ from, to, kg, Process::Diffusion });
    }
    // Scale all requests from the same donor together, preserving edge antisymmetry.
    for (int i = 0; i < n; ++i)
      if (out[i] > 0)
        out[i] = std::min(1., 0.1 * parcels[i].Inventory().sum() / out[i]);
    for (auto& request : result)
      request.kg *= out[request.from];
    std::erase_if(result, [](const Transfer& t) { return t.kg == 0; });
    return result;
  };
}
} // namespace Derivia::Geo
