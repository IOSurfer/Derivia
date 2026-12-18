#include "Evolution.hpp"
#include "DeriviaCore/Math/Calculus.hpp"
#include <Eigen/Geometry>
#include <cmath>
#include <optional>

namespace Derivia::Geo
{
Operator Tectonics(Processes c)
{
  c.Validate();
  return [c](const Step& s)
  {
    std::vector<Transfer> result;
    if (c.boundaryRate == 0)
      return result;
    int count = s.grid.Size();
    auto& parcels = s.state.parcels;
    std::vector<std::vector<int>> bins(count);
    for (int i = 0; i < count; ++i)
      bins[s.grid.Locate(parcels[i].normal)].push_back(i);
    double radius = std::sqrt(s.area * count / (4 * std::acos(-1.)));
    std::vector<std::optional<Transfer>> strongest(count);
    for (int i = 0; i < count; ++i)
    {
      const auto& a = parcels[i];
      int cell = s.grid.Locate(a.normal);
      auto adjacent = s.grid.Neighbors(cell);
      adjacent.push_back(cell);
      for (int n : adjacent)
        for (int j : bins[n])
        {
          const auto& b = parcels[j];
          if (j <= i || a.plate == b.plate)
            continue;
          Vec midpoint = a.normal + b.normal;
          if (midpoint.norm() < 1e-10 || (b.normal - a.normal).norm() < 1e-10)
            continue;
          midpoint.normalize();
          Vec axis = (b.normal - a.normal).normalized();
          Vec relative = (s.state.omega[b.plate] - s.state.omega[a.plate]).cross(midpoint) * radius;
          double opening = relative.dot(axis);
          double slip = std::abs(relative.dot(midpoint.cross(axis)));
          double speed = std::max(std::abs(opening), slip);
          if (speed < 1e-8)
            continue;
          if (slip > c.slipRatio * std::abs(opening))
          {
            result.push_back({ i, j, 0, Process::Transform, Reservoir::Crust, Reservoir::Crust, slip / 10000 });
            continue;
          }
          double distance = Math::Geodesic(a.normal, b.normal, radius);
          double strain = std::abs(opening) * s.dtMyr / std::max(distance, 0.25 * std::sqrt(s.area));
          double fraction = std::min(0.2, -std::expm1(-strain * c.boundaryRate));
          int from = i, to = j;
          auto source = Reservoir::Crust, destination = Reservoir::Crust;
          Process kind = Process::Collision;
          if (opening > 0)
          {
            kind = Process::Rifting;
            source = Reservoir::Mantle;
            destination = Reservoir::Melt;
            if (a.mantle.empty() || (!b.mantle.empty() && b.mantle.back().kg.sum() > a.mantle.back().kg.sum()))
              std::swap(from, to);
          }
          else
          {
            if (a.Height(s.area) > b.Height(s.area))
              std::swap(from, to);
            if (parcels[from].Height(s.area) < 0)
            {
              kind = Process::Subduction;
              destination = Reservoir::Mantle;
            }
          }
          const auto& stack = parcels[from].Stack(source);
          if (stack.empty())
            continue;
          double mass = 0;
          for (auto& layer : stack)
            mass += layer.kg.sum();
          Transfer request{ from, to, mass * fraction, kind, source, destination, opening / 10000 };
          auto& slot = strongest[from];
          if (!slot || std::abs(slot->speedCmYr) < std::abs(request.speedCmYr))
            slot = request;
        }
    }
    for (auto& item : strongest)
      if (item)
        result.push_back(*item);
    return result;
  };
}
} // namespace Derivia::Geo
