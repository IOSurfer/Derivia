#include "Evolution.hpp"
#include "DeriviaCore/Math/Calculus.hpp"
#include <algorithm>

namespace Derivia::Geo
{
Operator Reconstruction(double reach)
{
  return [reach](const Step& step)
  {
    std::vector<Transfer> result;
    if (reach <= 0)
      return result;
    int size = step.grid.Size();
    std::vector<std::vector<int>> bins(size);
    for (int i = 0; i < size; ++i)
      bins[step.grid.Locate(step.state.parcels[i].normal)].push_back(i);
    double limit = reach * std::sqrt(step.area);
    double radius = std::sqrt(step.area * size / (4 * std::acos(-1.)));
    for (int empty = 0; empty < size; ++empty)
    {
      if (!bins[empty].empty())
        continue;
      int source = -1, selected = -1;
      auto goal = step.grid.Center(empty);
      double best = limit;
      for (int cell : step.grid.Neighbors(empty))
      {
        if (bins[cell].size() < 2)
          continue;
        for (int id : bins[cell])
        {
          double distance = Math::Geodesic(step.state.parcels[id].normal, goal, radius);
          if (distance < best)
          {
            best = distance;
            source = cell;
            selected = id;
          }
        }
      }
      if (selected < 0)
        continue;
      std::erase(bins[source], selected);
      bins[empty].push_back(selected);
      result.push_back({ selected, selected, 0, Process::Relocation, Reservoir::Crust, Reservoir::Crust, 0, empty });
    }
    return result;
  };
}
} // namespace Derivia::Geo
