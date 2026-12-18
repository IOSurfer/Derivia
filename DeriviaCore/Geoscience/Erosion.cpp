#include "Evolution.hpp"
#include <stdexcept>
#include <cmath>
#include <numbers>
#include <numeric>
#include <algorithm>
#include "DeriviaCore/Math/Calculus.hpp"

namespace Derivia::Geo
{
Operator Erosion(double rate, double power)
{
  if (!(rate >= 0 && std::isfinite(rate) && power >= 0 && std::isfinite(power)))
    throw std::invalid_argument("Invalid erosion rate");
  return [rate, power](const Step& step)
  {
    const auto& parcels = step.state.parcels;
    std::vector<std::vector<int>> buckets(step.grid.Size());
    std::vector<double> height;
    for (int i = 0; i < step.grid.Size(); ++i)
    {
      buckets[step.grid.Locate(parcels[i].normal)].push_back(i);
      height.push_back(parcels[i].Height(step.area));
    }
    std::vector<Transfer> result;
    std::vector<int> downstream(step.grid.Size()), order(step.grid.Size());
    std::iota(order.begin(), order.end(), 0);
    downstream = order;
    std::vector<double> drainage(step.grid.Size(), step.area);
    for (int i = 0; i < step.grid.Size(); ++i)
    {
      if (height[i] <= 0)
        continue;
      int cell = step.grid.Locate(parcels[i].normal);
      int sink = i;
      auto adjacent = step.grid.Neighbors(cell);
      adjacent.push_back(cell);
      for (int j : adjacent)
        for (int k : buckets[j])
          if (height[k] < height[sink])
            sink = k;
      downstream[i] = sink;
    }
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return height[a] > height[b]; });
    double radius = std::sqrt(step.area * step.grid.Size() / (4 * std::numbers::pi));
    for (int i : order)
    {
      int sink = downstream[i];
      if (i == sink)
        continue;
      drainage[sink] += drainage[i];
      double relief = height[i] - height[sink];
      double depth = std::min({ rate * step.dtMyr, height[i], 0.25 * relief });
      if (power > 0)
      {
        double length = std::max(Math::Geodesic(parcels[i].normal, parcels[sink].normal, radius), 0.25 * std::sqrt(step.area));
        depth = std::min(depth, -relief * std::expm1(-power * step.dtMyr * std::sqrt(drainage[i]) / length));
      }
      if (depth > 0)
        result.push_back({ i, sink, depth * step.area * 2700 });
    }
    return result;
  };
}
} // namespace Derivia::Geo
