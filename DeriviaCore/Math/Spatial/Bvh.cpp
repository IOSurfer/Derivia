#include "DeriviaCore/Math/Spatial/Bvh.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace Derivia::Math::Spatial
{
namespace
{
constexpr int kSahBins = 16;
constexpr double kTraversalCost = 1.0;
constexpr double kIntersectCost = 1.0;
constexpr int kTraversalStackSize = 64;

struct SahBucket
{
  int count = 0;
  Aabb3 bounds;
};
} // namespace

void Bvh::Clear()
{
  nodes_.clear();
  primIds_.clear();
}

void Bvh::Build(std::span<const BvhPrimitive> primitives, int maxLeafSize)
{
  Clear();
  const int n = static_cast<int>(primitives.size());
  if (n <= 0)
    return;

  const int leafCap = std::max(1, maxLeafSize);
  std::vector<BuildItem> items;
  items.reserve(static_cast<size_t>(n));
  for (const auto& p : primitives)
    items.push_back({ p.bounds, p.centroid, p.id });

  nodes_.reserve(static_cast<size_t>(2 * n));
  primIds_.reserve(static_cast<size_t>(n));
  BuildRecursive(items, 0, n, leafCap);
}

int Bvh::BuildRecursive(std::vector<BuildItem>& items, int start, int end, int maxLeafSize)
{
  const int nodeIdx = static_cast<int>(nodes_.size());
  nodes_.push_back(Node{});

  Aabb3 bounds;
  Aabb3 centroidBounds;
  for (int i = start; i < end; ++i)
  {
    bounds.Expand(items[i].bounds);
    centroidBounds.Expand(items[i].centroid);
  }

  const int count = end - start;
  nodes_[nodeIdx].bounds = bounds;

  auto makeLeaf = [&]()
  {
    nodes_[nodeIdx].rightOrFirst = static_cast<int>(primIds_.size());
    nodes_[nodeIdx].count = count;
    for (int i = start; i < end; ++i)
      primIds_.push_back(items[i].id);
  };

  if (count <= maxLeafSize)
  {
    makeLeaf();
    return nodeIdx;
  }

  const int axis = centroidBounds.LongestAxis();
  const double cMin = centroidBounds.min[axis];
  const double cMax = centroidBounds.max[axis];
  const double cSpan = cMax - cMin;

  nodes_[nodeIdx].splitAxis = axis;
  int mid = (start + end) / 2;

  if (cSpan > 1.0e-12)
  {
    // 16-bucket binned Surface Area Heuristic (Wald 2007).
    std::array<SahBucket, kSahBins> buckets{};
    const double invSpan = static_cast<double>(kSahBins) / cSpan;
    for (int i = start; i < end; ++i)
    {
      const int b = std::clamp(static_cast<int>((items[i].centroid[axis] - cMin) * invSpan), 0, kSahBins - 1);
      buckets[b].count += 1;
      buckets[b].bounds.Expand(items[i].bounds);
    }

    const double rootArea = std::max(bounds.SurfaceArea(), 1.0e-18);
    std::array<double, kSahBins - 1> leftArea{};
    std::array<int, kSahBins - 1> leftCount{};
    Aabb3 accumLeft;
    int cntLeft = 0;
    for (int i = 0; i < kSahBins - 1; ++i)
    {
      accumLeft.Expand(buckets[i].bounds);
      cntLeft += buckets[i].count;
      leftArea[i] = accumLeft.SurfaceArea();
      leftCount[i] = cntLeft;
    }

    double bestCost = static_cast<double>(count) * kIntersectCost;
    int bestSplit = -1;
    Aabb3 accumRight;
    int cntRight = 0;
    for (int i = kSahBins - 2; i >= 0; --i)
    {
      accumRight.Expand(buckets[i + 1].bounds);
      cntRight += buckets[i + 1].count;
      if (leftCount[i] == 0 || cntRight == 0)
        continue;
      const double cost = kTraversalCost + (leftArea[i] * leftCount[i] + accumRight.SurfaceArea() * cntRight) / rootArea * kIntersectCost;
      if (cost < bestCost)
      {
        bestCost = cost;
        bestSplit = i;
      }
    }

    if (bestSplit >= 0)
    {
      auto it = std::partition(items.begin() + start,
                               items.begin() + end,
                               [&](const BuildItem& bi)
                               {
                                 const int b = std::clamp(static_cast<int>((bi.centroid[axis] - cMin) * invSpan), 0, kSahBins - 1);
                                 return b <= bestSplit;
                               });
      mid = static_cast<int>(it - items.begin());
      if (mid == start || mid == end)
        mid = (start + end) / 2;
    }
    else
    {
      // Fall back to centroid median split when SAH finds no strict improvement over a large leaf.
      if (count <= maxLeafSize)
      {
        makeLeaf();
        return nodeIdx;
      }
      std::nth_element(
        items.begin() + start, items.begin() + mid, items.begin() + end, [&](const BuildItem& a, const BuildItem& b) { return a.centroid[axis] < b.centroid[axis]; });
    }
  }
  else
  {
    makeLeaf();
    return nodeIdx;
  }

  nodes_[nodeIdx].count = 0;
  // Left child immediately follows nodeIdx in flat preorder layout.
  BuildRecursive(items, start, mid, maxLeafSize);
  const int rightIdx = BuildRecursive(items, mid, end, maxLeafSize);
  nodes_[nodeIdx].rightOrFirst = rightIdx;
  return nodeIdx;
}

void Bvh::QueryAabb(const Aabb3& box, const std::function<bool(int primId)>& onHit) const
{
  if (nodes_.empty() || !box.IsValid())
    return;
  std::array<int, kTraversalStackSize> stack{};
  int sp = 0;
  stack[sp++] = 0;
  while (sp > 0)
  {
    const int idx = stack[--sp];
    const Node& n = nodes_[idx];
    if (!n.bounds.Overlaps(box))
      continue;
    if (n.count > 0)
    {
      for (int i = 0; i < n.count; ++i)
      {
        if (!onHit(primIds_[n.rightOrFirst + i]))
          return;
      }
    }
    else if (sp + 2 <= kTraversalStackSize)
    {
      stack[sp++] = n.rightOrFirst;
      stack[sp++] = idx + 1;
    }
  }
}

void Bvh::QuerySphere(const Eigen::Vector3d& center, double radius, const std::function<bool(int primId)>& onHit) const
{
  if (nodes_.empty() || radius < 0.0)
    return;
  const double rSq = radius * radius;
  std::array<int, kTraversalStackSize> stack{};
  int sp = 0;
  stack[sp++] = 0;
  while (sp > 0)
  {
    const int idx = stack[--sp];
    const Node& n = nodes_[idx];
    if (!n.bounds.OverlapsSphere(center, rSq))
      continue;
    if (n.count > 0)
    {
      for (int i = 0; i < n.count; ++i)
      {
        if (!onHit(primIds_[n.rightOrFirst + i]))
          return;
      }
    }
    else if (sp + 2 <= kTraversalStackSize)
    {
      stack[sp++] = n.rightOrFirst;
      stack[sp++] = idx + 1;
    }
  }
}

BvhHit Bvh::Raycast(Ray3 ray, const std::function<bool(int primId, const Ray3& r, double& hitT)>& intersectLeaf) const
{
  BvhHit best{};
  if (nodes_.empty())
    return best;

  double rootNear = 0.0, rootFar = 0.0;
  if (!nodes_.front().bounds.IntersectRay(ray, rootNear, rootFar))
    return best;

  std::array<int, kTraversalStackSize> stack{};
  int sp = 0;
  stack[sp++] = 0;
  while (sp > 0)
  {
    const int idx = stack[--sp];
    const Node& n = nodes_[idx];
    double tn = 0.0, tf = 0.0;
    if (!n.bounds.IntersectRay(ray, tn, tf))
      continue;
    if (n.count > 0)
    {
      for (int i = 0; i < n.count; ++i)
      {
        const int pid = primIds_[n.rightOrFirst + i];
        double hitT = ray.tMax;
        if (intersectLeaf(pid, ray, hitT) && hitT >= ray.tMin && hitT < ray.tMax)
        {
          ray.tMax = hitT;
          best.id = pid;
          best.t = hitT;
        }
      }
    }
    else if (sp + 2 <= kTraversalStackSize)
    {
      const int leftIdx = idx + 1;
      const int rightIdx = n.rightOrFirst;
      double lNear = 0.0, lFar = 0.0, rNear = 0.0, rFar = 0.0;
      const bool lHit = nodes_[leftIdx].bounds.IntersectRay(ray, lNear, lFar);
      const bool rHit = nodes_[rightIdx].bounds.IntersectRay(ray, rNear, rFar);
      if (lHit && rHit)
      {
        // Push farther child first so the nearer child is popped and shrinks ray.tMax sooner.
        if (lNear <= rNear)
        {
          stack[sp++] = rightIdx;
          stack[sp++] = leftIdx;
        }
        else
        {
          stack[sp++] = leftIdx;
          stack[sp++] = rightIdx;
        }
      }
      else if (lHit)
      {
        stack[sp++] = leftIdx;
      }
      else if (rHit)
      {
        stack[sp++] = rightIdx;
      }
    }
  }
  return best;
}

std::pair<int, double> Bvh::Nearest(const Eigen::Vector3d& point, const std::function<double(int primId, const Eigen::Vector3d&)>& distSqLeaf, double maxDistSq) const
{
  int bestId = -1;
  double bestDistSq = maxDistSq;
  if (nodes_.empty())
    return { bestId, bestDistSq };

  std::array<int, kTraversalStackSize> stack{};
  int sp = 0;
  stack[sp++] = 0;
  while (sp > 0)
  {
    const int idx = stack[--sp];
    const Node& n = nodes_[idx];
    if (n.bounds.DistanceSqToPoint(point) > bestDistSq)
      continue;
    if (n.count > 0)
    {
      for (int i = 0; i < n.count; ++i)
      {
        const int pid = primIds_[n.rightOrFirst + i];
        const double d2 = distSqLeaf(pid, point);
        if (d2 < bestDistSq)
        {
          bestDistSq = d2;
          bestId = pid;
        }
      }
    }
    else if (sp + 2 <= kTraversalStackSize)
    {
      const int leftIdx = idx + 1;
      const int rightIdx = n.rightOrFirst;
      const double ld = nodes_[leftIdx].bounds.DistanceSqToPoint(point);
      const double rd = nodes_[rightIdx].bounds.DistanceSqToPoint(point);
      if (ld <= rd)
      {
        if (rd <= bestDistSq)
          stack[sp++] = rightIdx;
        if (ld <= bestDistSq)
          stack[sp++] = leftIdx;
      }
      else
      {
        if (ld <= bestDistSq)
          stack[sp++] = leftIdx;
        if (rd <= bestDistSq)
          stack[sp++] = rightIdx;
      }
    }
  }
  return { bestId, bestDistSq };
}
} // namespace Derivia::Math::Spatial
