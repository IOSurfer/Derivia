#include "DeriviaCore/Math/Spatial/DynamicBvh.hpp"

#include <algorithm>
#include <array>
#include <cassert>
#include <queue>
#include <utility>

namespace Derivia::Math::Spatial
{
namespace
{
constexpr int kTraversalStackSize = 128;
constexpr double kHugeMarginFactor = 4.0;
constexpr int kAvlRotateThreshold = 1;
} // namespace

DynamicBvh::DynamicBvh(double fatMargin, double displacementMultiplier)
  : fatMargin_(std::max(0.0, fatMargin))
  , displacementMultiplier_(std::max(0.0, displacementMultiplier))
{
}

void DynamicBvh::Clear()
{
  nodes_.clear();
  root_ = kNullNode;
  freeList_ = kNullNode;
  proxyCount_ = 0;
}

int DynamicBvh::AllocateNode()
{
  if (freeList_ != kNullNode)
  {
    const int id = freeList_;
    freeList_ = nodes_[id].parentOrNext;
    nodes_[id].parentOrNext = kNullNode;
    nodes_[id].child1 = kNullNode;
    nodes_[id].child2 = kNullNode;
    nodes_[id].height = 0;
    nodes_[id].userData = 0;
    return id;
  }
  const int id = static_cast<int>(nodes_.size());
  nodes_.push_back(Node{});
  nodes_[id].height = 0;
  return id;
}

void DynamicBvh::FreeNode(int nodeId)
{
  nodes_[nodeId].parentOrNext = freeList_;
  nodes_[nodeId].child1 = kNullNode;
  nodes_[nodeId].child2 = kNullNode;
  nodes_[nodeId].height = -1;
  freeList_ = nodeId;
}

int DynamicBvh::Insert(int userData, const Aabb3& tightBox)
{
  const int proxyId = AllocateNode();
  Aabb3 fat = tightBox;
  fat.ExpandByMargin(fatMargin_);
  nodes_[proxyId].box = fat;
  nodes_[proxyId].userData = userData;
  nodes_[proxyId].height = 0;
  InsertLeaf(proxyId);
  ++proxyCount_;
  return proxyId;
}

void DynamicBvh::Remove(int proxyId)
{
  assert(proxyId >= 0 && proxyId < static_cast<int>(nodes_.size()));
  assert(nodes_[proxyId].IsLeaf());
  RemoveLeaf(proxyId);
  FreeNode(proxyId);
  --proxyCount_;
}

bool DynamicBvh::Update(int proxyId, const Aabb3& tightBox, const Eigen::Vector3d& displacement)
{
  assert(proxyId >= 0 && proxyId < static_cast<int>(nodes_.size()));
  assert(nodes_[proxyId].IsLeaf());

  Aabb3 fat = tightBox;
  fat.ExpandByMargin(fatMargin_);
  const Eigen::Vector3d d = displacement * displacementMultiplier_;
  for (int a = 0; a < 3; ++a)
  {
    if (d[a] < 0.0)
      fat.min[a] += d[a];
    else
      fat.max[a] += d[a];
  }

  const Aabb3& cur = nodes_[proxyId].box;
  if (cur.Contains(tightBox))
  {
    Aabb3 huge = fat;
    huge.ExpandByMargin(kHugeMarginFactor * fatMargin_);
    if (huge.Contains(cur))
      return false;
  }

  RemoveLeaf(proxyId);
  nodes_[proxyId].box = fat;
  InsertLeaf(proxyId);
  return true;
}

int DynamicBvh::UserData(int proxyId) const
{
  return nodes_[proxyId].userData;
}

const Aabb3& DynamicBvh::FatBounds(int proxyId) const
{
  return nodes_[proxyId].box;
}

int DynamicBvh::Height() const
{
  return (root_ == kNullNode) ? 0 : nodes_[root_].height;
}

double DynamicBvh::ComputeSurfaceAreaCost() const
{
  double total = 0.0;
  for (const auto& n : nodes_)
  {
    if (n.height >= 0 && !n.IsLeaf())
      total += n.box.SurfaceArea();
  }
  return total;
}

int DynamicBvh::FindBestSibling(const Aabb3& leafBox) const
{
  const double leafArea = leafBox.SurfaceArea();
  using Candidate = std::pair<double, int>;
  std::priority_queue<Candidate, std::vector<Candidate>, std::greater<Candidate>> pq;

  int bestSibling = root_;
  double bestCost = Union(nodes_[root_].box, leafBox).SurfaceArea();
  pq.push({ 0.0, root_ });

  while (!pq.empty())
  {
    const auto [inheritedCost, idx] = pq.top();
    pq.pop();
    if (inheritedCost + leafArea >= bestCost)
      break;

    const Node& n = nodes_[idx];
    const double combinedArea = Union(n.box, leafBox).SurfaceArea();
    const double directCost = combinedArea;
    const double totalCost = directCost + inheritedCost;
    if (totalCost < bestCost)
    {
      bestCost = totalCost;
      bestSibling = idx;
    }

    if (!n.IsLeaf())
    {
      const double childInherited = inheritedCost + (combinedArea - n.box.SurfaceArea());
      if (childInherited + leafArea < bestCost)
      {
        pq.push({ childInherited, n.child1 });
        pq.push({ childInherited, n.child2 });
      }
    }
  }
  return bestSibling;
}

void DynamicBvh::InsertLeaf(int leafId)
{
  if (root_ == kNullNode)
  {
    root_ = leafId;
    nodes_[root_].parentOrNext = kNullNode;
    return;
  }

  const int sibling = FindBestSibling(nodes_[leafId].box);
  const int oldParent = nodes_[sibling].parentOrNext;
  const int newParent = AllocateNode();
  nodes_[newParent].parentOrNext = oldParent;
  nodes_[newParent].box = Union(nodes_[leafId].box, nodes_[sibling].box);
  nodes_[newParent].height = nodes_[sibling].height + 1;
  nodes_[newParent].child1 = sibling;
  nodes_[newParent].child2 = leafId;

  nodes_[sibling].parentOrNext = newParent;
  nodes_[leafId].parentOrNext = newParent;

  if (oldParent != kNullNode)
  {
    if (nodes_[oldParent].child1 == sibling)
      nodes_[oldParent].child1 = newParent;
    else
      nodes_[oldParent].child2 = newParent;
  }
  else
  {
    root_ = newParent;
  }

  int cur = nodes_[leafId].parentOrNext;
  while (cur != kNullNode)
  {
    cur = Balance(cur);
    const int c1 = nodes_[cur].child1;
    const int c2 = nodes_[cur].child2;
    nodes_[cur].height = 1 + std::max(nodes_[c1].height, nodes_[c2].height);
    nodes_[cur].box = Union(nodes_[c1].box, nodes_[c2].box);
    cur = nodes_[cur].parentOrNext;
  }
}

void DynamicBvh::RemoveLeaf(int leafId)
{
  if (leafId == root_)
  {
    root_ = kNullNode;
    return;
  }

  const int parent = nodes_[leafId].parentOrNext;
  const int grandParent = nodes_[parent].parentOrNext;
  const int sibling = (nodes_[parent].child1 == leafId) ? nodes_[parent].child2 : nodes_[parent].child1;

  if (grandParent != kNullNode)
  {
    if (nodes_[grandParent].child1 == parent)
      nodes_[grandParent].child1 = sibling;
    else
      nodes_[grandParent].child2 = sibling;
    nodes_[sibling].parentOrNext = grandParent;
    FreeNode(parent);

    int cur = grandParent;
    while (cur != kNullNode)
    {
      cur = Balance(cur);
      const int c1 = nodes_[cur].child1;
      const int c2 = nodes_[cur].child2;
      nodes_[cur].box = Union(nodes_[c1].box, nodes_[c2].box);
      nodes_[cur].height = 1 + std::max(nodes_[c1].height, nodes_[c2].height);
      cur = nodes_[cur].parentOrNext;
    }
  }
  else
  {
    root_ = sibling;
    nodes_[sibling].parentOrNext = kNullNode;
    FreeNode(parent);
  }
}

int DynamicBvh::Balance(int iA)
{
  Node& A = nodes_[iA];
  if (A.IsLeaf() || A.height < 2)
    return iA;

  const int iB = A.child1;
  const int iC = A.child2;
  Node& B = nodes_[iB];
  Node& C = nodes_[iC];
  const int balance = C.height - B.height;

  // Rotate C up.
  if (balance > kAvlRotateThreshold)
  {
    const int iF = C.child1;
    const int iG = C.child2;
    Node& F = nodes_[iF];
    Node& G = nodes_[iG];

    C.child1 = iA;
    C.parentOrNext = A.parentOrNext;
    A.parentOrNext = iC;
    if (C.parentOrNext != kNullNode)
    {
      if (nodes_[C.parentOrNext].child1 == iA)
        nodes_[C.parentOrNext].child1 = iC;
      else
        nodes_[C.parentOrNext].child2 = iC;
    }
    else
    {
      root_ = iC;
    }

    if (F.height > G.height)
    {
      C.child2 = iF;
      A.child2 = iG;
      G.parentOrNext = iA;
      A.box = Union(B.box, G.box);
      C.box = Union(A.box, F.box);
      A.height = 1 + std::max(B.height, G.height);
      C.height = 1 + std::max(A.height, F.height);
    }
    else
    {
      C.child2 = iG;
      A.child2 = iF;
      F.parentOrNext = iA;
      A.box = Union(B.box, F.box);
      C.box = Union(A.box, G.box);
      A.height = 1 + std::max(B.height, F.height);
      C.height = 1 + std::max(A.height, G.height);
    }
    return iC;
  }

  // Rotate B up.
  if (balance < -kAvlRotateThreshold)
  {
    const int iD = B.child1;
    const int iE = B.child2;
    Node& D = nodes_[iD];
    Node& E = nodes_[iE];

    B.child1 = iA;
    B.parentOrNext = A.parentOrNext;
    A.parentOrNext = iB;
    if (B.parentOrNext != kNullNode)
    {
      if (nodes_[B.parentOrNext].child1 == iA)
        nodes_[B.parentOrNext].child1 = iB;
      else
        nodes_[B.parentOrNext].child2 = iB;
    }
    else
    {
      root_ = iB;
    }

    if (D.height > E.height)
    {
      B.child2 = iD;
      A.child1 = iE;
      E.parentOrNext = iA;
      A.box = Union(C.box, E.box);
      B.box = Union(A.box, D.box);
      A.height = 1 + std::max(C.height, E.height);
      B.height = 1 + std::max(A.height, D.height);
    }
    else
    {
      B.child2 = iE;
      A.child1 = iD;
      D.parentOrNext = iA;
      A.box = Union(C.box, D.box);
      B.box = Union(A.box, E.box);
      A.height = 1 + std::max(C.height, D.height);
      B.height = 1 + std::max(A.height, E.height);
    }
    return iB;
  }

  return iA;
}

bool DynamicBvh::ValidateNode(int nodeId, int expectedParent) const
{
  if (nodeId == kNullNode)
    return true;
  if (nodeId < 0 || nodeId >= static_cast<int>(nodes_.size()))
    return false;
  const Node& n = nodes_[nodeId];
  if (n.parentOrNext != expectedParent || n.height < 0)
    return false;
  if (n.IsLeaf())
    return n.height == 0 && n.child2 == kNullNode;
  if (n.child1 == kNullNode || n.child2 == kNullNode)
    return false;
  const Node& c1 = nodes_[n.child1];
  const Node& c2 = nodes_[n.child2];
  if (n.height != 1 + std::max(c1.height, c2.height))
    return false;
  if (!n.box.Contains(c1.box) || !n.box.Contains(c2.box))
    return false;
  return ValidateNode(n.child1, nodeId) && ValidateNode(n.child2, nodeId);
}

bool DynamicBvh::Validate() const
{
  return ValidateNode(root_, kNullNode);
}

void DynamicBvh::QueryAabb(const Aabb3& box, const std::function<bool(int userData)>& onHit) const
{
  if (root_ == kNullNode || !box.IsValid())
    return;
  std::array<int, kTraversalStackSize> stack{};
  int sp = 0;
  stack[sp++] = root_;
  while (sp > 0)
  {
    const Node& n = nodes_[stack[--sp]];
    if (!n.box.Overlaps(box))
      continue;
    if (n.IsLeaf())
    {
      if (!onHit(n.userData))
        return;
    }
    else if (sp + 2 <= kTraversalStackSize)
    {
      stack[sp++] = n.child1;
      stack[sp++] = n.child2;
    }
  }
}

void DynamicBvh::QuerySphere(const Eigen::Vector3d& center, double radius, const std::function<bool(int userData)>& onHit) const
{
  if (root_ == kNullNode || radius < 0.0)
    return;
  const double rSq = radius * radius;
  std::array<int, kTraversalStackSize> stack{};
  int sp = 0;
  stack[sp++] = root_;
  while (sp > 0)
  {
    const Node& n = nodes_[stack[--sp]];
    if (!n.box.OverlapsSphere(center, rSq))
      continue;
    if (n.IsLeaf())
    {
      if (!onHit(n.userData))
        return;
    }
    else if (sp + 2 <= kTraversalStackSize)
    {
      stack[sp++] = n.child1;
      stack[sp++] = n.child2;
    }
  }
}

BvhHit DynamicBvh::Raycast(Ray3 ray, const std::function<bool(int userData, const Ray3& r, double& hitT)>& intersectLeaf) const
{
  BvhHit best{};
  if (root_ == kNullNode)
    return best;

  std::array<int, kTraversalStackSize> stack{};
  int sp = 0;
  stack[sp++] = root_;
  while (sp > 0)
  {
    const Node& n = nodes_[stack[--sp]];
    double tn = 0.0, tf = 0.0;
    if (!n.box.IntersectRay(ray, tn, tf))
      continue;
    if (n.IsLeaf())
    {
      double hitT = ray.tMax;
      if (intersectLeaf(n.userData, ray, hitT) && hitT >= ray.tMin && hitT < ray.tMax)
      {
        ray.tMax = hitT;
        best.id = n.userData;
        best.t = hitT;
      }
    }
    else if (sp + 2 <= kTraversalStackSize)
    {
      double lNear = 0.0, lFar = 0.0, rNear = 0.0, rFar = 0.0;
      const bool lHit = nodes_[n.child1].box.IntersectRay(ray, lNear, lFar);
      const bool rHit = nodes_[n.child2].box.IntersectRay(ray, rNear, rFar);
      if (lHit && rHit)
      {
        if (lNear <= rNear)
        {
          stack[sp++] = n.child2;
          stack[sp++] = n.child1;
        }
        else
        {
          stack[sp++] = n.child1;
          stack[sp++] = n.child2;
        }
      }
      else if (lHit)
      {
        stack[sp++] = n.child1;
      }
      else if (rHit)
      {
        stack[sp++] = n.child2;
      }
    }
  }
  return best;
}
} // namespace Derivia::Math::Spatial
