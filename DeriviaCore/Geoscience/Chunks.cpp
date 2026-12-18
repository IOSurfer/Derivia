#include "Chunks.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace Derivia::Geo
{
namespace
{
const Mixture kSpecificVolume(1.0 / 2700.0, 1.0 / 2900.0, 1.0 / 3000.0);
constexpr double kCrustDatumMeters = 12000.0;

std::vector<Layer> ScaleStack(std::vector<Layer> stack, double fraction)
{
  for (auto& layer : stack)
  {
    layer.kg *= fraction;
    layer.elements *= fraction;
  }
  return stack;
}

Column MakeColumn(const Parcel& parcel, const Math::Overlap& overlap, double radiusSquared)
{
  return { overlap.source,
           parcel.plate,
           overlap.steradians * radiusSquared,
           ScaleStack(parcel.layers, overlap.fraction),
           ScaleStack(parcel.mantle, overlap.fraction),
           ScaleStack(parcel.melt, overlap.fraction),
           ScaleStack(parcel.fluid, overlap.fraction) };
}
} // namespace

ChunkIndex::ChunkIndex(const Math::SurfaceGrid& grid, const State& state, double radius)
  : polygons(Math::CellPolygons(grid))
  , snapshot(state)
  , radiusMeters(radius)
  , radiusSquared(radius * radius)
{
  if (!std::isfinite(radius) || !(radius > 0))
    throw std::invalid_argument("Invalid radius");
  sites.reserve(state.parcels.size());
  for (const auto& p : state.parcels)
    sites.push_back(p.normal);
  rows = Math::ConservativeRemap(grid, sites);
  centers.reserve(grid.Size());
  solidAngles.reserve(grid.Size());
  areas.reserve(grid.Size());
  for (int i = 0; i < grid.Size(); ++i)
  {
    centers.push_back(grid.Center(i));
    solidAngles.push_back(grid.SolidAngle(i));
    areas.push_back(grid.CellArea(i, radius));
  }
}

Chunk ChunkIndex::Generate(int cell) const
{
  Chunk result{ cell, centers.at(cell), areas.at(cell), snapshot.timeMyr, {} };
  for (const auto& e : rows.at(cell))
    result.columns.push_back(MakeColumn(snapshot.parcels[e.source], e, radiusSquared));
  return result;
}

LocalChunk ChunkIndex::Subdivide(int cell, int resolution) const
{
  const Vec center = centers.at(cell);
  const auto& polygon = polygons.at(cell);
  const double solidAngle = solidAngles.at(cell);
  const auto patches = Math::SubdivideCell(polygon, center, solidAngle, resolution, sites, rows.at(cell));
  const Math::TangentFrame frame = Math::LocalFrame(center);

  LocalChunk result{ cell, resolution, frame, areas.at(cell), snapshot.timeMyr, std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(), {} };
  result.subcells.reserve(patches.size());

  for (const auto& patch : patches)
  {
    const Eigen::Vector2d offset = Math::TangentOffset(frame, patch.center, radiusMeters);
    const double subcellArea = patch.solidAngle * radiusSquared;

    Subcell subcell{};
    subcell.eastIndex = patch.eastIndex;
    subcell.northIndex = patch.northIndex;
    subcell.center = patch.center;
    subcell.eastMeters = offset.x();
    subcell.northMeters = offset.y();
    subcell.areaM2 = subcellArea;

    const Math::Overlap* dominant = nullptr;
    for (const auto& ov : patch.overlaps)
    {
      if (!dominant || ov.steradians > dominant->steradians || (ov.steradians == dominant->steradians && ov.source < dominant->source))
        dominant = &ov;
      const auto& parcel = snapshot.parcels[ov.source];
      if (!subcell.columns.empty() && parcel.plate != subcell.columns.front().plate)
        subcell.plateBoundary = true;
      subcell.columns.push_back(MakeColumn(parcel, ov, radiusSquared));
    }
    subcell.dominantParcel = dominant->source;
    subcell.dominantPlate = snapshot.parcels[dominant->source].plate;

    for (const auto& col : subcell.columns)
      for (const auto& layer : col.crust)
      {
        const double h = layer.kg.dot(kSpecificVolume) / subcellArea;
        subcell.strata.push_back({ col.parcel, col.plate, h, 0.0, 0.0, layer });
      }

    std::ranges::sort(subcell.strata,
                      [](const Stratum& a, const Stratum& b)
                      {
                        if (a.layer.origin != b.layer.origin)
                          return a.layer.origin < b.layer.origin;
                        return a.parcel < b.parcel;
                      });

    double depth = 0.0;
    for (size_t i = subcell.strata.size(); i > 0; --i)
    {
      auto& s = subcell.strata[i - 1];
      s.topDepthMeters = depth;
      depth += s.thicknessMeters;
      s.bottomDepthMeters = depth;
    }
    subcell.thicknessMeters = depth;
    subcell.surfaceMeters = depth - kCrustDatumMeters;

    for (size_t i = subcell.strata.size(); i > 0; --i)
    {
      const auto& s = subcell.strata[i - 1];
      if (s.layer.elements.size() > 0)
        subcell.deposits.push_back({ s.parcel, s.plate, Reservoir::Crust, i == subcell.strata.size(), s.topDepthMeters, s.bottomDepthMeters, s.layer });
    }
    for (Reservoir res : { Reservoir::Fluid, Reservoir::Melt })
    {
      for (const auto& col : subcell.columns)
      {
        const auto& stack = res == Reservoir::Fluid ? col.fluid : col.melt;
        for (size_t i = stack.size(); i > 0; --i)
        {
          const auto& layer = stack[i - 1];
          if (layer.elements.size() > 0)
            subcell.deposits.push_back({ col.parcel, col.plate, res, false, depth, depth, layer });
        }
      }
    }

    result.minSurfaceMeters = std::min(result.minSurfaceMeters, subcell.surfaceMeters);
    result.maxSurfaceMeters = std::max(result.maxSurfaceMeters, subcell.surfaceMeters);
    result.subcells.push_back(std::move(subcell));
  }

  return result;
}

void SyncSubcell(Subcell& subcell, double baseElevationMeters)
{
  if (!std::isfinite(subcell.areaM2) || !(subcell.areaM2 > 0.0))
    throw std::invalid_argument("Invalid subcell area");

  double depth = 0.0;
  for (size_t i = subcell.strata.size(); i > 0; --i)
  {
    auto& st = subcell.strata[i - 1];
    st.thicknessMeters = st.layer.kg.dot(kSpecificVolume) / subcell.areaM2;
    st.topDepthMeters = depth;
    depth += st.thicknessMeters;
    st.bottomDepthMeters = depth;
  }
  subcell.thicknessMeters = depth;
  subcell.surfaceMeters = baseElevationMeters + depth;

  for (auto& col : subcell.columns)
    col.crust.clear();
  for (const auto& st : subcell.strata)
  {
    auto it = std::ranges::find_if(subcell.columns, [&](const Column& c) { return c.parcel == st.parcel && c.plate == st.plate; });
    if (it == subcell.columns.end())
      subcell.columns.push_back({ st.parcel, st.plate, 0.0, { st.layer }, {}, {}, {} });
    else
      it->crust.push_back(st.layer);
  }

  std::vector<DepositSite> updatedDeposits;
  for (size_t i = subcell.strata.size(); i > 0; --i)
  {
    const auto& st = subcell.strata[i - 1];
    if (st.layer.elements.size() > 0)
      updatedDeposits.push_back({ st.parcel, st.plate, Reservoir::Crust, i == subcell.strata.size(), st.topDepthMeters, st.bottomDepthMeters, st.layer });
  }
  for (Reservoir res : { Reservoir::Fluid, Reservoir::Melt })
  {
    for (const auto& col : subcell.columns)
    {
      const auto& stack = res == Reservoir::Fluid ? col.fluid : col.melt;
      for (size_t i = stack.size(); i > 0; --i)
      {
        const auto& layer = stack[i - 1];
        if (layer.elements.size() > 0)
          updatedDeposits.push_back({ col.parcel, col.plate, res, false, depth, depth, layer });
      }
    }
  }
  subcell.deposits = std::move(updatedDeposits);
}
} // namespace Derivia::Geo
