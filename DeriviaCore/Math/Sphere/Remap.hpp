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

/// Right-handed local East-North-Up basis on the unit sphere.
struct TangentFrame
{
  Vec east, north, up;
};
TangentFrame LocalFrame(Vec direction);
/// Gnomonic tangent-plane offset (east, north) for a direction in the open hemisphere of frame.up.
Eigen::Vector2d TangentOffset(const TangentFrame& frame, Vec direction, double scale = 1.0);

/// Counter-clockwise unit boundary vertices for every cell of a convex minor-arc grid.
std::vector<std::vector<Vec>> CellPolygons(const SurfaceGrid& grid);

struct SubcellPatch
{
  int eastIndex, northIndex;
  Vec center;
  double solidAngle;
  std::vector<Vec> boundary;
  std::vector<Overlap> overlaps;
};
/// Partition one convex spherical cell along a resolution x resolution gnomonic great-circle grid
/// and intersect each subcell with the cell's contributing spherical Voronoi territories.
std::vector<SubcellPatch> SubdivideCell(std::span<const Vec> cellBoundary,
                                        Vec cellCenter,
                                        double cellSolidAngle,
                                        int resolution,
                                        std::span<const Vec> sites,
                                        std::span<const Overlap> cellOverlaps);
std::vector<SubcellPatch> SubdivideCell(const SurfaceGrid& target, int cell, int resolution, std::span<const Vec> sites, std::span<const Overlap> cellOverlaps);
} // namespace Derivia::Math
