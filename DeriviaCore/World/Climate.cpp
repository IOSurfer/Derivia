#include "Planet.hpp"
#include <cmath>
#include <Eigen/Geometry>
#include <algorithm>

namespace Derivia::World
{
void Planet::Climate()
{
  for (int y = 0; y < Height(); ++y)
    for (int x = 0; x < width; ++x)
    {
      auto& c = columns[y * width + x];
      double z = c.normal.z(), lat = std::asin(z);
      c.wind = { -8 * std::cos(6 * lat), -3 * std::sin(6 * lat) };
      c.current.setZero();
      if (c.Ocean())
      {
        c.current = 0.04 * Eigen::Rotation2Dd(-0.7 * z).toRotationMatrix() * c.wind;
        if (!At(x + (c.current.x() > 0 ? 1 : -1), y).Ocean())
          c.current.x() = 0;
        int row = y + (c.current.y() > 0 ? -1 : 1);
        if (row < 0 || row >= Height() || !At(x, row).Ocean())
          c.current.y() = 0;
      }
      c.temperature = 29 - 57 * z * z - 0.006 * std::max(0., c.Present().elevation);
      c.humidity = c.Ocean() ? 0.95 : 0.2;
    }
  std::vector<Eigen::Vector2d> buffer(columns.size());
  for (int step = 0; step < width / 6; ++step)
  {
    for (int y = 0; y < Height(); ++y)
      for (int x = 0; x < width; ++x)
      {
        auto& c = At(x, y);
        auto upstream = [&](Eigen::Vector2d v, bool water)
        {
          const auto& a = At(x - (v.x() > 0 ? 1 : -1), y);
          const auto& b = At(x, std::clamp(y + (v.y() > 0 ? 1 : -1), 0, Height() - 1));
          double u = std::abs(v.x()), w = std::abs(v.y());
          auto value = [&](const Column& source)
          {
            if (water)
              return source.Ocean() ? source.temperature : c.temperature;
            double rise = std::max(0., c.Present().elevation - source.Present().elevation);
            return source.humidity * std::exp(-rise / 2500);
          };
          return (u * value(a) + w * value(b)) / std::max(1e-10, u + w);
        };
        double heat = c.Ocean() ? 0.25 * c.current.norm() * (upstream(c.current, true) - c.temperature) : 0;
        double moisture = c.Ocean() ? 0.95 : 0.025 + 0.9 * upstream(c.wind, false);
        buffer[y * width + x] = { c.temperature + heat, moisture };
      }
    for (size_t i = 0; i < columns.size(); ++i)
    {
      columns[i].temperature = buffer[i].x();
      columns[i].humidity = buffer[i].y();
    }
  }
}
} // namespace Derivia::World
