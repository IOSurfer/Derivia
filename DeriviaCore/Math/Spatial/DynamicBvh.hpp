#pragma once

#include "DeriviaCore/Math/Spatial/Aabb.hpp"
#include "DeriviaCore/Math/Spatial/Bvh.hpp"

#include <functional>
#include <vector>

namespace Derivia::Math::Spatial
{
/// Fat-AABB Dynamic BVH with branch-and-bound SAH insertion and AVL rotations (Erin Catto, Box2D GDC 2019).
class DynamicBvh
{
public:
  static constexpr int kNullNode = -1;

  /// Construct a dynamic BVH with configurable fat-AABB margin (length units) and displacement prediction multiplier.
  explicit DynamicBvh(double fatMargin = 0.25, double displacementMultiplier = 2.0);

  /// Clear all proxies and reset the free-list pool.
  void Clear();

  /// Insert a proxy with caller userData and tight bounds; returns its persistent proxyId.
  int Insert(int userData, const Aabb3& tightBox);

  /// Remove an existing proxyId and rebalance ancestor nodes.
  void Remove(int proxyId);

  /// Update tight bounds with optional predicted displacement; returns false if tightBox stayed inside its fat AABB.
  bool Update(int proxyId, const Aabb3& tightBox, const Eigen::Vector3d& displacement = Eigen::Vector3d::Zero());

  /// Retrieve caller userData associated with proxyId.
  int UserData(int proxyId) const;

  /// Retrieve the current fat AABB stored for proxyId.
  const Aabb3& FatBounds(int proxyId) const;

  int ProxyCount() const { return proxyCount_; }
  int Height() const;
  double ComputeSurfaceAreaCost() const;

  /// Validate parent/child links, leaf heights, and ancestor fat-AABB enclosure invariants.
  bool Validate() const;

  /// Visit all leaf proxies whose fat AABBs overlap box; returning false stops traversal early.
  void QueryAabb(const Aabb3& box, const std::function<bool(int userData)>& onHit) const;

  /// Visit all leaf proxies whose fat AABBs overlap sphere (center, radius).
  void QuerySphere(const Eigen::Vector3d& center, double radius, const std::function<bool(int userData)>& onHit) const;

  /// Front-to-back iterative raycast invoking intersectLeaf(userData, currentRay, hitT).
  BvhHit Raycast(Ray3 ray, const std::function<bool(int userData, const Ray3& r, double& hitT)>& intersectLeaf) const;

private:
  struct Node
  {
    Aabb3 box;
    int parentOrNext = kNullNode; ///< Parent index when allocated, or next free node when in free-list.
    int child1 = kNullNode;
    int child2 = kNullNode;
    int height = -1; ///< 0 for leaves, -1 for free nodes, >0 for internal nodes.
    int userData = 0;

    bool IsLeaf() const { return child1 == kNullNode; }
  };

  int AllocateNode();
  void FreeNode(int nodeId);
  void InsertLeaf(int leafId);
  void RemoveLeaf(int leafId);
  int FindBestSibling(const Aabb3& leafBox) const;
  int Balance(int nodeId);
  bool ValidateNode(int nodeId, int expectedParent) const;

  double fatMargin_ = 0.25;
  double displacementMultiplier_ = 2.0;
  std::vector<Node> nodes_;
  int root_ = kNullNode;
  int freeList_ = kNullNode;
  int proxyCount_ = 0;
};
} // namespace Derivia::Math::Spatial
