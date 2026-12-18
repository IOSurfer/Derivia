#pragma once
#include "Grid.hpp"
namespace Derivia::Math
{
struct Overlap
{
  int source;
  double steradians;
  double fraction;
};
using Remap = std::vector<std::vector<Overlap>>;
/// Intersect moving spherical Voronoi regions with convex minor-arc target cells.
/// Rows are target cells. Each source's extensive fractions sum to one.
Remap ConservativeRemap(const SurfaceGrid& target, std::span<const Vec> sites);
} // namespace Derivia::Math
