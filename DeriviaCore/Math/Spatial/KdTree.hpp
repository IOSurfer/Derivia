#pragma once

#include "DeriviaCore/Math/Spatial/Aabb.hpp"

#include <Eigen/Core>

#include <functional>
#include <span>
#include <vector>

namespace Derivia::Math::Spatial
{
/// Nearest-neighbor result containing original point index and squared Euclidean distance.
struct KdNearestResult
{
  int index = -1;
  double distSq = kSpatialInfinity;
};

/// Flat cache-friendly 2D KD-Tree using sliding-midpoint splitting (Maneewongvatana & Mount 1999 / nanoflann style).
class KdTree2
{
public:
  void Build(std::span<const Eigen::Vector2d> points, int maxLeafSize = 10);
  void Clear();

  bool Empty() const { return nodes_.empty(); }
  int PointCount() const { return static_cast<int>(points_.size()); }
  int NodeCount() const { return static_cast<int>(nodes_.size()); }

  /// Zero-allocation iterative nearest-neighbor query.
  KdNearestResult Nearest(const Eigen::Vector2d& query) const;

  /// Bounded max-heap k-nearest-neighbor query returning results sorted ascending by distSq.
  std::vector<KdNearestResult> KNearest(const Eigen::Vector2d& query, int k) const;

  /// Exact radius query visiting all points within Euclidean distance <= radius.
  void RadiusSearch(const Eigen::Vector2d& query, double radius, const std::function<bool(int index, double distSq)>& onHit) const;

private:
  struct Node
  {
    int rightOrFirst = -1; ///< Right child index for internal nodes, or start index in indices_ for leaves.
    int count = 0;         ///< Zero for internal nodes, point count for leaves.
    int axis = 0;
    double split = 0.0;
  };

  int BuildRecursive(int start, int end, int maxLeafSize);

  std::vector<Eigen::Vector2d> points_;
  std::vector<int> indices_;
  std::vector<Node> nodes_;
};

/// Flat cache-friendly 3D KD-Tree using sliding-midpoint splitting (Maneewongvatana & Mount 1999 / nanoflann style).
class KdTree3
{
public:
  void Build(std::span<const Eigen::Vector3d> points, int maxLeafSize = 10);
  void Clear();

  bool Empty() const { return nodes_.empty(); }
  int PointCount() const { return static_cast<int>(points_.size()); }
  int NodeCount() const { return static_cast<int>(nodes_.size()); }

  /// Zero-allocation iterative nearest-neighbor query.
  KdNearestResult Nearest(const Eigen::Vector3d& query) const;

  /// Bounded max-heap k-nearest-neighbor query returning results sorted ascending by distSq.
  std::vector<KdNearestResult> KNearest(const Eigen::Vector3d& query, int k) const;

  /// Exact radius query visiting all points within Euclidean distance <= radius.
  void RadiusSearch(const Eigen::Vector3d& query, double radius, const std::function<bool(int index, double distSq)>& onHit) const;

private:
  struct Node
  {
    int rightOrFirst = -1; ///< Right child index for internal nodes, or start index in indices_ for leaves.
    int count = 0;         ///< Zero for internal nodes, point count for leaves.
    int axis = 0;
    double split = 0.0;
  };

  int BuildRecursive(int start, int end, int maxLeafSize);

  std::vector<Eigen::Vector3d> points_;
  std::vector<int> indices_;
  std::vector<Node> nodes_;
};
} // namespace Derivia::Math::Spatial
