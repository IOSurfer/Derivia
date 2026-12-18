#pragma once
#include "Sphere.hpp"

namespace Derivia::Math
{
/// Oriented from a to b. Lengths are central angles on the unit sphere.
struct SharedEdge
{
  int a, b;
  Vec start, end;
  double width, distance;
};

class SurfaceGrid
{
public:
  virtual ~SurfaceGrid() = default;
  virtual int Size() const = 0;
  virtual Vec Center(int cell) const = 0;
  virtual int Locate(Vec direction) const = 0;
  virtual double SolidAngle(int cell) const = 0;
  virtual std::span<const int> Neighbors(int cell) const = 0;
  virtual std::span<const SharedEdge> Edges() const = 0;
  double CellArea(int cell, double radius) const;
};

/// Midpoint subdivision with circumcentric spherical Voronoi cells.
class Icosphere final : public SurfaceGrid
{
public:
  explicit Icosphere(int level);
  int Size() const override { return static_cast<int>(sites.size()); }
  Vec Center(int cell) const override { return sites.at(cell); }
  int Locate(Vec direction) const override;
  double SolidAngle(int cell) const override { return areas.at(cell); }
  std::span<const int> Neighbors(int cell) const override { return levels.back().at(cell); }
  std::span<const SharedEdge> Edges() const override { return edges; }

private:
  std::vector<Vec> sites;
  std::vector<std::vector<std::vector<int>>> levels;
  std::vector<double> areas;
  std::vector<SharedEdge> edges;
};

/// Integrated outward rate per edge for an intensive field. Diffusivity is area per time.
std::vector<double> DiffusiveFlux(const SurfaceGrid& grid, std::span<const double> field, double diffusivity);
/// Net extensive gain per cell per time. One signed rate per shared edge.
std::vector<double> NetInflow(const SurfaceGrid& grid, std::span<const double> rates);
} // namespace Derivia::Math
