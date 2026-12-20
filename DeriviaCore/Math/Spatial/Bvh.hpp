#pragma once

#include "DeriviaCore/Math/Spatial/Aabb.hpp"

#include <functional>
#include <span>
#include <utility>
#include <vector>

namespace Derivia::Math::Spatial
{
/// Input primitive descriptor for static BVH construction.
struct BvhPrimitive
{
  Aabb3 bounds;
  Eigen::Vector3d centroid{ 0.0, 0.0, 0.0 };
  int id = 0; ///< Caller-supplied primitive identifier returned by queries.
};

/// Result returned by Bvh::Raycast and DynamicBvh::Raycast.
struct BvhHit
{
  int id = -1;
  double t = kSpatialInfinity;
};

/// Static 16-bucket Binned-SAH Bounding Volume Hierarchy (Wald 2007 / PBRT-v4 flat preorder layout).
class Bvh
{
public:
  /// Build a flat preorder BVH over primitives using 16-bucket binned SAH with median fallback.
  void Build(std::span<const BvhPrimitive> primitives, int maxLeafSize = 4);

  /// Clear all nodes and primitive indices.
  void Clear();

  bool Empty() const { return nodes_.empty(); }
  int NodeCount() const { return static_cast<int>(nodes_.size()); }
  int PrimitiveCount() const { return static_cast<int>(primIds_.size()); }
  Aabb3 RootBounds() const { return nodes_.empty() ? Aabb3{} : nodes_.front().bounds; }

  /// Visit all primitives whose bounds overlap box; returning false from onHit stops traversal early.
  void QueryAabb(const Aabb3& box, const std::function<bool(int primId)>& onHit) const;

  /// Visit all primitives whose bounds overlap the sphere (center, radius).
  void QuerySphere(const Eigen::Vector3d& center, double radius, const std::function<bool(int primId)>& onHit) const;

  /// Front-to-back iterative raycast invoking intersectLeaf(primId, currentRay, hitT).
  BvhHit Raycast(Ray3 ray, const std::function<bool(int primId, const Ray3& r, double& hitT)>& intersectLeaf) const;

  /// Closest-child-first branch-and-bound nearest query returning (primId, distSq).
  std::pair<int, double> Nearest(const Eigen::Vector3d& point,
                                 const std::function<double(int primId, const Eigen::Vector3d&)>& distSqLeaf,
                                 double maxDistSq = kSpatialInfinity) const;

private:
  struct Node
  {
    Aabb3 bounds;
    int rightOrFirst = -1; ///< Right child index for internal nodes, or first index into primIds_ for leaves.
    int count = 0;         ///< Zero for internal nodes, primitive count for leaves.
    int splitAxis = 0;
  };

  struct BuildItem
  {
    Aabb3 bounds;
    Eigen::Vector3d centroid{ 0.0, 0.0, 0.0 };
    int id = 0;
  };

  int BuildRecursive(std::vector<BuildItem>& items, int start, int end, int maxLeafSize);

  std::vector<Node> nodes_;
  std::vector<int> primIds_;
};
} // namespace Derivia::Math::Spatial
