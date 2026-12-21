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
struct Stratum
{
  int parcel, plate;
  double thicknessMeters, topDepthMeters, bottomDepthMeters;
  Layer layer;
};
struct DepositSite
{
  int parcel, plate;
  Reservoir reservoir;
  bool outcrop;
  double topDepthMeters, bottomDepthMeters;
  Layer layer;
};
struct Subcell
{
  int eastIndex, northIndex;
  int dominantParcel, dominantPlate;
  bool plateBoundary;
  Vec center;
  double eastMeters, northMeters, areaM2;
  double thicknessMeters, surfaceMeters;
  std::vector<Column> columns;
  std::vector<Stratum> strata;
  std::vector<DepositSite> deposits;
};
struct LocalChunk
{
  int cell, resolution;
  Math::TangentFrame frame;
  double areaM2, timeMyr;
  double minSurfaceMeters, maxSurfaceMeters;
  std::vector<Subcell> subcells;
};
/// Immutable snapshot for lazy, independent fixed-cell generation.
class ChunkIndex
{
public:
  ChunkIndex(const Math::SurfaceGrid& grid, const State& state, double radiusMeters);
  double RadiusMeters() const { return radiusMeters; }
  const Math::Remap& Weights() const { return rows; }
  const State& Snapshot() const { return snapshot; }
  Chunk Generate(int cell) const;
  LocalChunk Subdivide(int cell, int resolution) const;

private:
  Math::Remap rows;
  std::vector<Vec> centers;
  std::vector<double> solidAngles;
  std::vector<double> areas;
  std::vector<std::vector<Vec>> polygons;
  std::vector<Vec> sites;
  State snapshot;
  double radiusMeters;
  double radiusSquared;
};

/// Recompute stratum thicknesses and depths, surface elevation, parcel columns and deposit sites.
void SyncSubcell(Subcell& subcell, double baseElevationMeters);
} // namespace Derivia::Geo
