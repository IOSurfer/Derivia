#include "SubsurfaceMesh.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace Derivia::Geo
{
namespace
{
void AppendFacetedBox(SubsurfaceVolume& vol,
                      double cx,
                      double cy,
                      double cz,
                      double hx,
                      double hy,
                      double hz,
                      SubsurfaceFeature feature,
                      LithologyClass lithology,
                      DepositClass deposit,
                      const std::string& label)
{
  const int base = static_cast<int>(vol.vertices.size());
  const std::array<Vec, 8> corners{ {
    { cx - hx, cy - hy, cz - hz },
    { cx + hx, cy - hy, cz - hz },
    { cx + hx, cy + hy, cz - hz },
    { cx - hx, cy + hy, cz - hz },
    { cx - hx, cy - hy, cz + hz },
    { cx + hx, cy - hy, cz + hz },
    { cx + hx, cy + hy, cz + hz },
    { cx - hx, cy + hy, cz + hz },
  } };
  for (const auto& c : corners)
    vol.vertices.push_back({ c.x(), c.y(), c.z() });

  static constexpr std::array<std::array<int, 3>, 12> kTris{ {
    { 0, 2, 1 },
    { 0, 3, 2 }, // bottom
    { 4, 5, 6 },
    { 4, 6, 7 }, // top
    { 0, 1, 5 },
    { 0, 5, 4 }, // south
    { 1, 2, 6 },
    { 1, 6, 5 }, // east
    { 2, 3, 7 },
    { 2, 7, 6 }, // north
    { 3, 0, 4 },
    { 3, 4, 7 } // west
  } };
  for (const auto& t : kTris)
  {
    const auto& p0 = vol.vertices[base + t[0]];
    const auto& p1 = vol.vertices[base + t[1]];
    const auto& p2 = vol.vertices[base + t[2]];
    const Vec v0(p0.eastMeters, p0.northMeters, p0.elevationMeters);
    const Vec v1(p1.eastMeters, p1.northMeters, p1.elevationMeters);
    const Vec v2(p2.eastMeters, p2.northMeters, p2.elevationMeters);
    Vec n = (v1 - v0).cross(v2 - v0);
    const double nLen = n.norm();
    if (nLen > 0.0)
      n /= nLen;
    else
      n = Vec(0.0, 0.0, 1.0);
    vol.triangles.push_back({ base + t[0], base + t[1], base + t[2], n, feature, lithology, deposit, label });
  }
}
} // namespace

SubsurfaceVolume BuildSubsurfaceMesh(const LocalChunk& chunk, const LocalAquifer& aquifer, const Catalog* catalog, std::span<const Event> events, const PetrologyCatalog* rules)
{
  if (aquifer.subcells.size() != chunk.subcells.size())
    throw std::invalid_argument("Subcell count mismatch between LocalChunk and LocalAquifer");

  SubsurfaceVolume vol{};
  vol.cell = chunk.cell;
  const Catalog emptyCat;
  const Catalog& usedCat = catalog ? *catalog : emptyCat;
  const ThermalProfile thermal{};

  for (size_t q = 0; q < chunk.subcells.size(); ++q)
  {
    const auto& sub = chunk.subcells[q];
    const auto& aq = aquifer.subcells[q];
    const double subWidth = std::sqrt(std::max(1.0, sub.areaM2));

    if (aq.conduitBreakthrough || aq.dissolvedMassKg > 0.0)
    {
      const double zCave = sub.surfaceMeters - std::max(40.0, 0.08 * sub.thicknessMeters);
      const double rad = std::clamp(0.18 * subWidth * std::min(1.5, std::max(0.25, aq.porosity * 3.0)), 100.0, 0.4 * subWidth);
      const double hz = std::clamp(25.0 + aq.porosity * 120.0, 15.0, 150.0);
      AppendFacetedBox(vol,
                       sub.eastMeters,
                       sub.northMeters,
                       zCave,
                       rad,
                       rad * 0.7,
                       hz,
                       SubsurfaceFeature::KarstCave,
                       LithologyClass::CarbonatePlatform,
                       DepositClass::UnenrichedHost,
                       "Karst Cave Conduit");
      ++vol.caveChamberCount;
    }

    if (!sub.strata.empty() && sub.thicknessMeters > 1.0)
    {
      const auto core = SampleCore(sub, sub.thicknessMeters, usedCat, events, thermal, rules);
      for (const auto& iv : core.intervals)
      {
        const bool mineralized = iv.deposit != DepositClass::UnenrichedHost || iv.lithology == LithologyClass::HydrothermalVeinRock || iv.lithology == LithologyClass::Granitic;
        if (!mineralized)
          continue;
        const double zMid = sub.surfaceMeters - 0.5 * (iv.topDepthMeters + iv.bottomDepthMeters);
        const double hz = std::clamp(0.35 * (iv.bottomDepthMeters - iv.topDepthMeters), 20.0, 450.0);
        const double hx = 0.28 * subWidth;
        const double hy = iv.lithology == LithologyClass::HydrothermalVeinRock ? 0.09 * subWidth : 0.22 * subWidth;
        const SubsurfaceFeature feat = iv.lithology == LithologyClass::HydrothermalVeinRock ? SubsurfaceFeature::HydrothermalVein : SubsurfaceFeature::OreBody;
        const std::string lbl = iv.deposit != DepositClass::UnenrichedHost ? iv.depositName : iv.rockName;
        AppendFacetedBox(vol, sub.eastMeters, sub.northMeters, zMid, hx, hy, hz, feat, iv.lithology, iv.deposit, lbl);
        ++vol.oreBodyCount;
      }
    }
  }
  return vol;
}

SubsurfaceVolume BuildSeamlessSubsurfaceMesh(const Math::SurfaceGrid& grid,
                                             const ChunkIndex& chunks,
                                             const PlanetarySurface& surface,
                                             int cell,
                                             const LocalAquifer& aquifer,
                                             const Catalog* catalog,
                                             std::span<const Event> events,
                                             const PetrologyCatalog* rules)
{
  const auto chunk = chunks.Subdivide(cell, 4);
  SubsurfaceVolume vol = BuildSubsurfaceMesh(chunk, aquifer, catalog, events, rules);

  const Vec cA = grid.Center(cell);
  const Math::TangentFrame frame = Math::LocalFrame(cA);
  const double radius = chunks.RadiusMeters();
  const auto& csA = surface.cells[cell];
  if (csA.waterDepthMeters > 0.0)
    return vol;

  for (int nb : grid.Neighbors(cell))
  {
    const auto& csB = surface.cells[nb];
    if (csB.waterDepthMeters > 0.0)
      continue;
    const bool karstLink = (csA.precipitationMetersYr > 0.65 && csB.precipitationMetersYr > 0.65) || (vol.caveChamberCount > 0 && csB.elevationMeters >= 0.0);
    const bool oreLink = csA.oceanFraction < 0.6 && csB.oceanFraction < 0.6 && std::abs(csA.elevationMeters - csB.elevationMeters) < 1800.0;
    if (!karstLink && !oreLink)
      continue;

    const Vec cB = grid.Center(nb);
    const Vec mid = (cA + cB).normalized();
    const auto midOff = Math::TangentOffset(frame, mid, radius);
    const double eMid = midOff.x();
    const double nMid = midOff.y();
    const double segLen = std::hypot(eMid, nMid);
    if (!(segLen > 1.0))
      continue;

    const double baseElev = 0.5 * (csA.elevationMeters + csB.elevationMeters);
    if (karstLink)
    {
      const double zPortal = baseElev - 140.0;
      const double hx = std::clamp(0.18 * segLen, 120.0, 4500.0);
      const double hy = std::clamp(0.14 * segLen, 90.0, 3500.0);
      AppendFacetedBox(vol,
                       0.85 * eMid,
                       0.85 * nMid,
                       zPortal,
                       hx,
                       hy,
                       60.0,
                       SubsurfaceFeature::KarstCave,
                       LithologyClass::CarbonatePlatform,
                       DepositClass::UnenrichedHost,
                       "Cross-Chunk Karst Portal");
      ++vol.boundaryPortalCount;
    }
    if (oreLink)
    {
      const double zVein = baseElev - 320.0;
      const double hx = std::clamp(0.16 * segLen, 100.0, 3500.0);
      const double hy = std::clamp(0.08 * segLen, 60.0, 2000.0);
      AppendFacetedBox(vol,
                       0.88 * eMid,
                       0.88 * nMid,
                       zVein,
                       hx,
                       hy,
                       85.0,
                       SubsurfaceFeature::HydrothermalVein,
                       LithologyClass::HydrothermalVeinRock,
                       DepositClass::HydrothermalVein,
                       "Cross-Chunk Vein Connector");
      ++vol.boundaryPortalCount;
    }
  }
  return vol;
}

std::string ExportSubsurfaceOBJ(const SubsurfaceVolume& volume)
{
  std::ostringstream out;
  out << std::setprecision(9);
  out << "# Derivia 3D Subsurface Caves & Ore Bodies (cell " << volume.cell << ")\n";
  for (const auto& v : volume.vertices)
    out << "v " << v.eastMeters << ' ' << v.northMeters << ' ' << v.elevationMeters << '\n';
  for (const auto& tri : volume.triangles)
    out << "vn " << tri.normal.x() << ' ' << tri.normal.y() << ' ' << tri.normal.z() << '\n';

  out << "g karst_caves\n";
  for (size_t i = 0; i < volume.triangles.size(); ++i)
  {
    const auto& tri = volume.triangles[i];
    if (tri.feature != SubsurfaceFeature::KarstCave)
      continue;
    const size_t nIdx = i + 1;
    out << "f " << (tri.v0 + 1) << "//" << nIdx << ' ' << (tri.v1 + 1) << "//" << nIdx << ' ' << (tri.v2 + 1) << "//" << nIdx << '\n';
  }
  out << "g ore_bodies\n";
  for (size_t i = 0; i < volume.triangles.size(); ++i)
  {
    const auto& tri = volume.triangles[i];
    if (tri.feature == SubsurfaceFeature::KarstCave)
      continue;
    const size_t nIdx = i + 1;
    out << "f " << (tri.v0 + 1) << "//" << nIdx << ' ' << (tri.v1 + 1) << "//" << nIdx << ' ' << (tri.v2 + 1) << "//" << nIdx << '\n';
  }
  return out.str();
}
} // namespace Derivia::Geo
