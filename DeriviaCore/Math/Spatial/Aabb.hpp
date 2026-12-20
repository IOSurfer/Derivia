#pragma once

#include <Eigen/Core>

#include <algorithm>
#include <cmath>
#include <limits>

namespace Derivia::Math::Spatial
{
/// Large finite sentinel distance used for unbounded raycasts and empty AABBs.
inline constexpr double kSpatialInfinity = 1.0e30;

/// 3D ray with precomputed reciprocal direction for fast slab intersection tests.
struct Ray3
{
  Eigen::Vector3d origin{ 0.0, 0.0, 0.0 };
  Eigen::Vector3d dir{ 1.0, 0.0, 0.0 };
  Eigen::Vector3d invDir{ 1.0, kSpatialInfinity, kSpatialInfinity };
  double tMin = 0.0;
  double tMax = kSpatialInfinity;

  /// Construct a ray safely guarding zero direction components against divide-by-zero.
  static Ray3 FromOriginDir(const Eigen::Vector3d& o, const Eigen::Vector3d& d, double minT = 0.0, double maxT = kSpatialInfinity)
  {
    Ray3 r{};
    r.origin = o;
    r.dir = d;
    r.tMin = minT;
    r.tMax = maxT;
    for (int a = 0; a < 3; ++a)
    {
      const double c = d[a];
      r.invDir[a] = (std::abs(c) > 1.0e-18) ? (1.0 / c) : (std::signbit(c) ? -kSpatialInfinity : kSpatialInfinity);
    }
    return r;
  }
};

/// Axis-aligned 3D bounding box (double precision).
struct Aabb3
{
  Eigen::Vector3d min{ kSpatialInfinity, kSpatialInfinity, kSpatialInfinity };
  Eigen::Vector3d max{ -kSpatialInfinity, -kSpatialInfinity, -kSpatialInfinity };

  /// True if min <= max on every axis.
  bool IsValid() const { return min.x() <= max.x() && min.y() <= max.y() && min.z() <= max.z(); }

  /// Geometric midpoint of the box.
  Eigen::Vector3d Center() const { return 0.5 * (min + max); }

  /// Edge lengths along (X, Y, Z).
  Eigen::Vector3d Extent() const { return max - min; }

  /// Surface area used by Surface Area Heuristic (SAH) cost models.
  double SurfaceArea() const
  {
    if (!IsValid())
      return 0.0;
    const Eigen::Vector3d d = max - min;
    return 2.0 * (d.x() * d.y() + d.y() * d.z() + d.z() * d.x());
  }

  /// Index of the widest axis in {0, 1, 2}.
  int LongestAxis() const
  {
    const Eigen::Vector3d d = max - min;
    if (d.x() >= d.y() && d.x() >= d.z())
      return 0;
    return (d.y() >= d.z()) ? 1 : 2;
  }

  /// Expand box to enclose point p.
  void Expand(const Eigen::Vector3d& p)
  {
    min = min.cwiseMin(p);
    max = max.cwiseMax(p);
  }

  /// Expand box to enclose another box.
  void Expand(const Aabb3& other)
  {
    if (!other.IsValid())
      return;
    min = min.cwiseMin(other.min);
    max = max.cwiseMax(other.max);
  }

  /// Inflate all six faces outward by margin (same length units as coordinates).
  void ExpandByMargin(double margin)
  {
    const Eigen::Vector3d m(margin, margin, margin);
    min -= m;
    max += m;
  }

  /// Closed-interval overlap test against another box.
  bool Overlaps(const Aabb3& other) const
  {
    return (min.x() <= other.max.x() && max.x() >= other.min.x()) && (min.y() <= other.max.y() && max.y() >= other.min.y())
           && (min.z() <= other.max.z() && max.z() >= other.min.z());
  }

  /// Closed-interval point containment test.
  bool Contains(const Eigen::Vector3d& p) const
  {
    return (p.x() >= min.x() && p.x() <= max.x()) && (p.y() >= min.y() && p.y() <= max.y()) && (p.z() >= min.z() && p.z() <= max.z());
  }

  /// True when other lies completely inside this box.
  bool Contains(const Aabb3& other) const
  {
    return min.x() <= other.min.x() && min.y() <= other.min.y() && min.z() <= other.min.z() && max.x() >= other.max.x() && max.y() >= other.max.y() && max.z() >= other.max.z();
  }

  /// Squared Euclidean distance from point p to the nearest point inside or on this box (0 when contained).
  double DistanceSqToPoint(const Eigen::Vector3d& p) const
  {
    double d2 = 0.0;
    for (int a = 0; a < 3; ++a)
    {
      if (p[a] < min[a])
      {
        const double d = min[a] - p[a];
        d2 += d * d;
      }
      else if (p[a] > max[a])
      {
        const double d = p[a] - max[a];
        d2 += d * d;
      }
    }
    return d2;
  }

  /// True if a sphere centered at center with squared radius radiusSq intersects this box.
  bool OverlapsSphere(const Eigen::Vector3d& center, double radiusSq) const { return DistanceSqToPoint(center) <= radiusSq; }

  /// Branchless Williams/Kay-Kajiya slab ray-AABB intersection within [ray.tMin, ray.tMax].
  bool IntersectRay(const Ray3& ray, double& outTNear, double& outTFar) const
  {
    double tNear = ray.tMin;
    double tFar = ray.tMax;
    for (int a = 0; a < 3; ++a)
    {
      double t0 = (min[a] - ray.origin[a]) * ray.invDir[a];
      double t1 = (max[a] - ray.origin[a]) * ray.invDir[a];
      if (t0 > t1)
        std::swap(t0, t1);
      tNear = std::max(tNear, t0);
      tFar = std::min(tFar, t1);
      if (tNear > tFar)
        return false;
    }
    outTNear = tNear;
    outTFar = tFar;
    return true;
  }
};

/// Return the tight bounding box enclosing both a and b.
inline Aabb3 Union(const Aabb3& a, const Aabb3& b)
{
  Aabb3 out = a;
  out.Expand(b);
  return out;
}
} // namespace Derivia::Math::Spatial
