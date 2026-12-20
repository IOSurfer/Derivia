#include "DeriviaCore/WorldGen/WorldProjection.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace Derivia::WorldGen
{
namespace
{
constexpr double kMercatorMaxLatRad = 80.0 * std::numbers::pi / 180.0;

double MaxMercatorY()
{
  return std::asinh(std::tan(kMercatorMaxLatRad));
}
} // namespace

std::uint64_t HashU64(std::uint64_t x)
{
  x ^= x >> 33;
  x *= 0xff51afd7ed558ccdULL;
  x ^= x >> 33;
  x *= 0xc4ceb9fe1a85ec53ULL;
  x ^= x >> 33;
  return x;
}

double Hash01(std::uint64_t seed, int a, int b)
{
  const std::uint64_t h = HashU64(seed ^ (static_cast<std::uint64_t>(a) * 73856093ULL) ^ (static_cast<std::uint64_t>(b) * 19349663ULL));
  return static_cast<double>(h & 0xFFFFFFFFULL) / 4294967296.0;
}

std::uint64_t HashString64(std::string_view text)
{
  std::uint64_t h = 0xcbf29ce484222325ULL;
  for (unsigned char c : text)
  {
    h ^= static_cast<std::uint64_t>(c);
    h *= 0x100000001b3ULL;
  }
  return h;
}

TangentFrame BuildTangentFrame(const Math::SurfaceGrid& grid, int originCellId, double planetRadiusMeters, double horizontalScale)
{
  TangentFrame frame{};
  const int nCells = grid.Size();
  const int safeOrigin = (nCells > 0) ? std::clamp(originCellId, 0, nCells - 1) : 0;
  frame.originDir = (nCells > 0) ? grid.Center(safeOrigin).normalized() : Math::Vec(0.0, 0.0, 1.0);
  const Math::Vec refUp = std::abs(frame.originDir.z()) < 0.9 ? Math::Vec(0.0, 0.0, 1.0) : Math::Vec(1.0, 0.0, 0.0);
  frame.eastAxis = refUp.cross(frame.originDir).normalized();
  frame.northAxis = frame.originDir.cross(frame.eastAxis).normalized();
  frame.playableRadiusM = std::max(1.0, planetRadiusMeters) / std::max(1.0, horizontalScale);
  return frame;
}

Math::Vec LocalToSphereDir(const TangentFrame& frame, double wx, double wz)
{
  const double invR = 1.0 / std::max(1.0, frame.playableRadiusM);
  return (frame.originDir + frame.eastAxis * (wx * invR) + frame.northAxis * (-wz * invR)).normalized();
}

void ProjectSphereToLocal(const TangentFrame& frame, const Math::Vec& dirUnit, double& outX, double& outZ)
{
  const double denom = std::max(0.25, dirUnit.dot(frame.originDir));
  outX = (dirUnit.dot(frame.eastAxis) / denom) * frame.playableRadiusM;
  outZ = -(dirUnit.dot(frame.northAxis) / denom) * frame.playableRadiusM;
}

std::pair<double, double> SphereDirToMercatorUv(const Math::Vec& dir)
{
  if (dir.norm() < 1e-12)
    return { 0.5, 0.5 };
  const Math::Vec nd = dir.normalized();
  const double maxMercY = MaxMercatorY();
  const double lat = std::asin(std::clamp(nd.z(), -1.0, 1.0));
  const double lon = std::atan2(nd.y(), nd.x());
  const double u = (lon / std::numbers::pi + 1.0) * 0.5;
  const double mercY = std::asinh(std::tan(std::clamp(lat, -kMercatorMaxLatRad, kMercatorMaxLatRad)));
  const double v = (1.0 - mercY / maxMercY) * 0.5;
  return { std::clamp(u, 0.0, 1.0), std::clamp(v, 0.0, 1.0) };
}

Math::Vec MercatorUvToSphereDir(double u, double v)
{
  const double lon = (std::clamp(u, 0.0, 1.0) * 2.0 - 1.0) * std::numbers::pi;
  const double maxMercY = MaxMercatorY();
  const double mercY = (1.0 - std::clamp(v, 0.0, 1.0) * 2.0) * maxMercY;
  const double lat = std::atan(std::sinh(mercY));
  return Math::Vec(std::cos(lat) * std::cos(lon), std::cos(lat) * std::sin(lon), std::sin(lat)).normalized();
}

int MercatorUvToCell(const Math::SurfaceGrid& grid, double u, double v)
{
  if (grid.Size() <= 0)
    return 0;
  return grid.Locate(MercatorUvToSphereDir(u, v));
}
} // namespace Derivia::WorldGen
