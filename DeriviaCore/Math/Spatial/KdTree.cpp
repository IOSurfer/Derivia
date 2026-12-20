#include "DeriviaCore/Math/Spatial/KdTree.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <utility>

namespace Derivia::Math::Spatial
{
namespace
{
constexpr int kKdStackSize = 96;

template <typename Vec, int Dim>
struct KdNodeData
{
  int rightOrFirst = -1;
  int count = 0;
  int axis = 0;
  double split = 0.0;
};

template <typename Vec, int Dim>
struct KdBuildResult
{
  int nodeIdx = 0;
};

template <typename Vec, int Dim, typename NodeT>
int BuildKdRecursive(std::vector<NodeT>& nodes, const std::vector<Vec>& points, std::vector<int>& indices, int start, int end, int maxLeafSize)
{
  const int nodeIdx = static_cast<int>(nodes.size());
  nodes.push_back(NodeT{});
  const int count = end - start;
  if (count <= maxLeafSize)
  {
    nodes[nodeIdx].rightOrFirst = start;
    nodes[nodeIdx].count = count;
    return nodeIdx;
  }

  Vec lo = points[indices[start]];
  Vec hi = lo;
  for (int i = start + 1; i < end; ++i)
  {
    lo = lo.cwiseMin(points[indices[i]]);
    hi = hi.cwiseMax(points[indices[i]]);
  }

  int axis = 0;
  double maxSpan = hi[0] - lo[0];
  for (int a = 1; a < Dim; ++a)
  {
    const double span = hi[a] - lo[a];
    if (span > maxSpan)
    {
      maxSpan = span;
      axis = a;
    }
  }

  if (maxSpan <= 1.0e-15)
  {
    nodes[nodeIdx].rightOrFirst = start;
    nodes[nodeIdx].count = count;
    return nodeIdx;
  }

  // Sliding-midpoint split (Maneewongvatana & Mount 1999).
  double cut = 0.5 * (lo[axis] + hi[axis]);
  auto midIt = std::partition(indices.begin() + start, indices.begin() + end, [&](int idx) { return points[idx][axis] < cut; });
  int mid = static_cast<int>(midIt - indices.begin());

  if (mid == start)
  {
    // All points fell >= cut: slide plane to minimum coordinate and place one extreme on the left.
    auto minIt = std::min_element(indices.begin() + start, indices.begin() + end, [&](int a, int b) { return points[a][axis] < points[b][axis]; });
    std::iter_swap(indices.begin() + start, minIt);
    cut = points[indices[start]][axis];
    mid = start + 1;
  }
  else if (mid == end)
  {
    // All points fell < cut: slide plane to maximum coordinate and place one extreme on the right.
    auto maxIt = std::max_element(indices.begin() + start, indices.begin() + end, [&](int a, int b) { return points[a][axis] < points[b][axis]; });
    std::iter_swap(indices.begin() + (end - 1), maxIt);
    cut = points[indices[end - 1]][axis];
    mid = end - 1;
  }

  nodes[nodeIdx].count = 0;
  nodes[nodeIdx].axis = axis;
  nodes[nodeIdx].split = cut;
  // Left child immediately follows nodeIdx in preorder layout.
  BuildKdRecursive<Vec, Dim, NodeT>(nodes, points, indices, start, mid, maxLeafSize);
  const int rightIdx = BuildKdRecursive<Vec, Dim, NodeT>(nodes, points, indices, mid, end, maxLeafSize);
  nodes[nodeIdx].rightOrFirst = rightIdx;
  return nodeIdx;
}

template <typename Vec, typename NodeT>
KdNearestResult QueryNearestImpl(const std::vector<NodeT>& nodes, const std::vector<Vec>& points, const std::vector<int>& indices, const Vec& query)
{
  KdNearestResult best{};
  if (nodes.empty())
    return best;

  struct Frame
  {
    int idx;
    double planeDistSq;
  };
  std::array<Frame, kKdStackSize> stack{};
  int sp = 0;
  stack[sp++] = { 0, 0.0 };

  while (sp > 0)
  {
    const Frame f = stack[--sp];
    if (f.planeDistSq >= best.distSq)
      continue;

    const NodeT& n = nodes[f.idx];
    if (n.count > 0)
    {
      for (int i = 0; i < n.count; ++i)
      {
        const int pid = indices[n.rightOrFirst + i];
        const double d2 = (points[pid] - query).squaredNorm();
        if (d2 < best.distSq)
        {
          best.distSq = d2;
          best.index = pid;
        }
      }
      continue;
    }

    const double diff = query[n.axis] - n.split;
    const double diffSq = diff * diff;
    const int nearChild = (diff < 0.0) ? (f.idx + 1) : n.rightOrFirst;
    const int farChild = (diff < 0.0) ? n.rightOrFirst : (f.idx + 1);
    if (sp + 2 <= kKdStackSize)
    {
      if (diffSq < best.distSq)
        stack[sp++] = { farChild, diffSq };
      stack[sp++] = { nearChild, 0.0 };
    }
  }
  return best;
}

template <typename Vec, typename NodeT>
std::vector<KdNearestResult> QueryKNearestImpl(const std::vector<NodeT>& nodes, const std::vector<Vec>& points, const std::vector<int>& indices, const Vec& query, int k)
{
  std::vector<KdNearestResult> heap;
  if (nodes.empty() || k <= 0)
    return heap;
  heap.reserve(static_cast<size_t>(k));
  auto maxHeapCmp = [](const KdNearestResult& a, const KdNearestResult& b) { return a.distSq < b.distSq; };

  struct Frame
  {
    int idx;
    double planeDistSq;
  };
  std::array<Frame, kKdStackSize> stack{};
  int sp = 0;
  stack[sp++] = { 0, 0.0 };

  double worstDistSq = kSpatialInfinity;
  while (sp > 0)
  {
    const Frame f = stack[--sp];
    if (static_cast<int>(heap.size()) == k && f.planeDistSq >= worstDistSq)
      continue;

    const NodeT& n = nodes[f.idx];
    if (n.count > 0)
    {
      for (int i = 0; i < n.count; ++i)
      {
        const int pid = indices[n.rightOrFirst + i];
        const double d2 = (points[pid] - query).squaredNorm();
        if (static_cast<int>(heap.size()) < k)
        {
          heap.push_back({ pid, d2 });
          std::push_heap(heap.begin(), heap.end(), maxHeapCmp);
          if (static_cast<int>(heap.size()) == k)
            worstDistSq = heap.front().distSq;
        }
        else if (d2 < worstDistSq)
        {
          std::pop_heap(heap.begin(), heap.end(), maxHeapCmp);
          heap.back() = { pid, d2 };
          std::push_heap(heap.begin(), heap.end(), maxHeapCmp);
          worstDistSq = heap.front().distSq;
        }
      }
      continue;
    }

    const double diff = query[n.axis] - n.split;
    const double diffSq = diff * diff;
    const int nearChild = (diff < 0.0) ? (f.idx + 1) : n.rightOrFirst;
    const int farChild = (diff < 0.0) ? n.rightOrFirst : (f.idx + 1);
    if (sp + 2 <= kKdStackSize)
    {
      if (static_cast<int>(heap.size()) < k || diffSq < worstDistSq)
        stack[sp++] = { farChild, diffSq };
      stack[sp++] = { nearChild, 0.0 };
    }
  }

  std::sort(heap.begin(),
            heap.end(),
            [](const KdNearestResult& a, const KdNearestResult& b)
            {
              if (a.distSq != b.distSq)
                return a.distSq < b.distSq;
              return a.index < b.index;
            });
  return heap;
}

template <typename Vec, typename NodeT>
void QueryRadiusImpl(const std::vector<NodeT>& nodes,
                     const std::vector<Vec>& points,
                     const std::vector<int>& indices,
                     const Vec& query,
                     double radius,
                     const std::function<bool(int index, double distSq)>& onHit)
{
  if (nodes.empty() || radius < 0.0)
    return;
  const double rSq = radius * radius;
  std::array<int, kKdStackSize> stack{};
  int sp = 0;
  stack[sp++] = 0;

  while (sp > 0)
  {
    const int idx = stack[--sp];
    const NodeT& n = nodes[idx];
    if (n.count > 0)
    {
      for (int i = 0; i < n.count; ++i)
      {
        const int pid = indices[n.rightOrFirst + i];
        const double d2 = (points[pid] - query).squaredNorm();
        if (d2 <= rSq)
        {
          if (!onHit(pid, d2))
            return;
        }
      }
      continue;
    }

    const double diff = query[n.axis] - n.split;
    const int nearChild = (diff < 0.0) ? (idx + 1) : n.rightOrFirst;
    const int farChild = (diff < 0.0) ? n.rightOrFirst : (idx + 1);
    if (sp + 2 <= kKdStackSize)
    {
      if (diff * diff <= rSq)
        stack[sp++] = farChild;
      stack[sp++] = nearChild;
    }
  }
}
} // namespace

// --- KdTree2 ---

void KdTree2::Clear()
{
  points_.clear();
  indices_.clear();
  nodes_.clear();
}

void KdTree2::Build(std::span<const Eigen::Vector2d> points, int maxLeafSize)
{
  Clear();
  const int n = static_cast<int>(points.size());
  if (n <= 0)
    return;
  points_.assign(points.begin(), points.end());
  indices_.resize(static_cast<size_t>(n));
  std::iota(indices_.begin(), indices_.end(), 0);
  nodes_.reserve(static_cast<size_t>(2 * n));
  BuildRecursive(0, n, std::max(1, maxLeafSize));
}

int KdTree2::BuildRecursive(int start, int end, int maxLeafSize)
{
  return BuildKdRecursive<Eigen::Vector2d, 2, Node>(nodes_, points_, indices_, start, end, maxLeafSize);
}

KdNearestResult KdTree2::Nearest(const Eigen::Vector2d& query) const
{
  return QueryNearestImpl(nodes_, points_, indices_, query);
}

std::vector<KdNearestResult> KdTree2::KNearest(const Eigen::Vector2d& query, int k) const
{
  return QueryKNearestImpl(nodes_, points_, indices_, query, k);
}

void KdTree2::RadiusSearch(const Eigen::Vector2d& query, double radius, const std::function<bool(int index, double distSq)>& onHit) const
{
  QueryRadiusImpl(nodes_, points_, indices_, query, radius, onHit);
}

// --- KdTree3 ---

void KdTree3::Clear()
{
  points_.clear();
  indices_.clear();
  nodes_.clear();
}

void KdTree3::Build(std::span<const Eigen::Vector3d> points, int maxLeafSize)
{
  Clear();
  const int n = static_cast<int>(points.size());
  if (n <= 0)
    return;
  points_.assign(points.begin(), points.end());
  indices_.resize(static_cast<size_t>(n));
  std::iota(indices_.begin(), indices_.end(), 0);
  nodes_.reserve(static_cast<size_t>(2 * n));
  BuildRecursive(0, n, std::max(1, maxLeafSize));
}

int KdTree3::BuildRecursive(int start, int end, int maxLeafSize)
{
  return BuildKdRecursive<Eigen::Vector3d, 3, Node>(nodes_, points_, indices_, start, end, maxLeafSize);
}

KdNearestResult KdTree3::Nearest(const Eigen::Vector3d& query) const
{
  return QueryNearestImpl(nodes_, points_, indices_, query);
}

std::vector<KdNearestResult> KdTree3::KNearest(const Eigen::Vector3d& query, int k) const
{
  return QueryKNearestImpl(nodes_, points_, indices_, query, k);
}

void KdTree3::RadiusSearch(const Eigen::Vector3d& query, double radius, const std::function<bool(int index, double distSq)>& onHit) const
{
  QueryRadiusImpl(nodes_, points_, indices_, query, radius, onHit);
}
} // namespace Derivia::Math::Spatial
