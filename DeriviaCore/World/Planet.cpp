#include "Planet.hpp"
#include <Eigen/Geometry>
#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>
#include <stdexcept>

namespace Derivia::World
{
namespace
{
constexpr double pi = std::numbers::pi;
double Unit(double x)
{
  return std::clamp(x, 0., 1.);
}
Vector Sphere(double lon, double z)
{
  double r = std::sqrt(std::max(0., 1 - z * z));
  return { r * std::cos(lon), r * std::sin(lon), z };
}

Epoch Evolve(const std::vector<Plate>& plates, const Vector& p, double relief, const Epoch& last, double copper)
{
  int first = 0, second = 1;
  if (plates[1].center.dot(p) > plates[0].center.dot(p))
    std::swap(first, second);
  for (int i = 2; i < static_cast<int>(plates.size()); ++i)
  {
    double score = plates[i].center.dot(p);
    if (score > plates[first].center.dot(p))
    {
      second = first;
      first = i;
    }
    else if (score > plates[second].center.dot(p))
      second = i;
  }
  const auto& a = plates[first];
  const auto& b = plates[second];
  Vector axis = (b.center - a.center).normalized();
  double proximity = std::exp(-std::abs(axis.dot(p)) * 24);
  Vector relative = (a.omega - b.omega).cross(p);
  double strain = proximity * relative.norm() / 0.014;
  double convergence = proximity * relative.dot(axis) / 0.014;
  double base = 2600 * a.buoyancy + 2100 * relief - 850;
  double elevation = 0.76 * last.elevation + 0.24 * base + 1380 * convergence;
  double fluids = Unit(strain * (0.7 + 0.3 * Unit(-convergence)) + 0.3 * last.hydrothermal);
  return { first, convergence, elevation, fluids, Unit(last.vein + 0.65 * fluids * strain * copper) };
}
} // namespace

Planet::Planet(std::uint32_t seed, int width)
  : width(width)
{
  if (width < 16 || width > 720 || width % 2)
    throw std::invalid_argument("Width must be even and in [16, 720]");
  std::mt19937 engine(seed);
  auto uniform = [&]() { return static_cast<double>(engine()) / 4294967296.; };
  auto direction = [&]()
  {
    double lon = 2 * pi * uniform();
    return Sphere(lon, 2 * uniform() - 1);
  };
  for (int i = 0; i < 14; ++i)
  {
    Vector center = direction();
    Vector pole = direction();
    plates.push_back({ center, pole * (0.003 + 0.009 * uniform()), 2 * uniform() - 1 });
  }
  struct Wave
  {
    Vector k;
    double phase;
  };
  std::array<Wave, 32> waves;
  for (int i = 0; i < 32; ++i)
    waves[i] = { direction() * std::pow(2., 1.7 + i / 6.), 2 * pi * uniform() };
  auto noise = [&](const Vector& p)
  {
    double v = 0;
    for (auto& w : waves)
      v += std::sin(w.k.dot(p) + w.phase) / std::sqrt(w.k.norm());
    return std::tanh(v * 0.8);
  };
  Vector dipole = Sphere(2 * pi * uniform(), std::cos(0.19));
  columns.resize(width * Height());
  std::vector<double> relief;
  for (int y = 0; y < Height(); ++y)
    for (int x = 0; x < width; ++x)
    {
      auto& c = columns[y * width + x];
      const Vector p = Sphere(2 * pi * ((x + 0.5) / width - 0.5), std::cos(pi * (y + 0.5) / Height()));
      c.normal = p;
      c.magnetic = 30 * (3 * p.dot(dipole) * p - dipole);
      relief.push_back(noise(p));
      c.copper = 0.5 + 0.5 * noise(1.7 * p + Vector::UnitX());
    }
  for (int t = 0; t < 9; ++t)
  {
    if (t)
      for (auto& plate : plates)
      {
        Vector v = plate.omega;
        plate.center = Eigen::AngleAxisd(5 * v.norm(), v.normalized()) * plate.center;
      }
    for (size_t i = 0; i < columns.size(); ++i)
    {
      auto& c = columns[i];
      c.history[t] = Evolve(plates, c.normal, relief[i], t ? c.history[t - 1] : Epoch{}, c.copper);
    }
  }
  for (auto& c : columns)
  {
    auto& e = c.Present();
    c.iron = Unit(0.55 - 0.35 * plates[e.plate].buoyancy + 0.1 * e.hydrothermal);
    c.silica = Unit(1 - c.iron + 0.1 * e.convergence);
    c.crust = 8000 + 30000 * c.silica + std::max(0., e.elevation);
    c.sediment = 100 + std::max(0., -e.elevation) * 0.22 + 300 * (1 - e.hydrothermal);
  }
  Climate();
}

const Column& Planet::At(int x, int y) const
{
  if (y < 0 || y >= Height())
    throw std::out_of_range("Invalid latitude row");
  return columns[y * width + (x % width + width) % width];
}

Layer Sample(const Column& c, double depth)
{
  if (depth < 0 || !std::isfinite(depth))
    throw std::invalid_argument("Invalid depth");
  depth -= std::max(0., -c.Present().elevation);
  if (depth < 0)
    return Layer::Water;
  if (depth < c.sediment)
    return Layer::Sediment;
  if (depth >= c.crust)
    return Layer::Mantle;
  return depth < c.crust * c.silica ? Layer::FelsicCrust : Layer::MaficCrust;
}
} // namespace Derivia::World
