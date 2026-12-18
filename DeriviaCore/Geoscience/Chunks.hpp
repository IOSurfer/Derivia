#pragma once
#include "Evolution.hpp"
#include "DeriviaCore/Math/Sphere/Remap.hpp"
namespace Derivia::Geo
{
struct Column
{
  int parcel, plate;
  double areaM2;
  std::vector<Layer> crust, mantle, melt, fluid;
};
struct Chunk
{
  int cell;
  Vec center;
  double areaM2, timeMyr;
  std::vector<Column> columns;
};
/// Immutable snapshot for lazy, independent fixed-cell generation.
class ChunkIndex
{
public:
  ChunkIndex(const Math::SurfaceGrid& grid, const State& state, double radiusMeters);
  const Math::Remap& Weights() const { return rows; }
  Chunk Generate(int cell) const;

private:
  Math::Remap rows;
  std::vector<Vec> centers;
  std::vector<double> areas;
  State snapshot;
  double radiusSquared;
};
} // namespace Derivia::Geo
