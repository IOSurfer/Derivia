#pragma once
#include <Eigen/Core>
#include <array>
#include <cstdint>
#include <vector>

namespace Derivia::World
{
using Vector = Eigen::Vector3d;
struct Plate
{
  Vector center, omega;
  double buoyancy;
};
struct Epoch
{
  int plate;
  double convergence, elevation, hydrothermal, vein;
};
struct Column
{
  Vector normal, magnetic;
  std::array<Epoch, 9> history;
  double iron, copper, silica, sediment, crust, temperature, humidity;
  Eigen::Vector2d wind, current;
  const Epoch& Present() const { return history.back(); }
  bool Ocean() const { return Present().elevation < 0; }
};
enum class Layer
{
  Water,
  Sediment,
  FelsicCrust,
  MaficCrust,
  Mantle
};
Layer Sample(const Column& column, double depthMeters);
class Planet
{
public:
  explicit Planet(std::uint32_t seed, int width = 180);
  int Width() const { return width; }
  int Height() const { return width / 2; }
  const Column& At(int x, int y) const;
  const auto& Plates() const { return plates; }
  const auto& Columns() const { return columns; }

private:
  int width;
  std::vector<Plate> plates;
  std::vector<Column> columns;
  void Climate();
};
} // namespace Derivia::World
