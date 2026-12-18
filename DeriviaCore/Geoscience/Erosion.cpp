#include "Evolution.hpp"
#include <stdexcept>
#include <cmath>

namespace Derivia::Geo
{
Operator Erosion(double rate)
{
  if (!(rate >= 0 && std::isfinite(rate)))
    throw std::invalid_argument("Invalid erosion rate");
  return [rate](const Step& step)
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
      double depth = std::min({ rate * step.dtMyr, height[i], 0.25 * (height[i] - height[sink]) });
      if (depth > 0)
        result.push_back({ i, sink, depth * step.area * 2700 });
    }
    return result;
  };
}
} // namespace Derivia::Geo
