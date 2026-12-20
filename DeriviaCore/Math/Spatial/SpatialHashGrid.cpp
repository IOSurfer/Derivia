#include "DeriviaCore/Math/Spatial/SpatialHashGrid.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace Derivia::Math::Spatial
{
namespace
{
std::uint32_t NextPowerOfTwo(std::uint32_t v)
{
  std::uint32_t p = 1;
  while (p < v && p < (1u << 30))
    p <<= 1;
  return p;
}

std::int64_t FloorCell(double v, double invCellSize)
{
  return static_cast<std::int64_t>(std::floor(v * invCellSize));
}

bool BucketSeen(std::span<const std::uint32_t> seen, std::uint32_t h)
{
  for (std::uint32_t s : seen)
    if (s == h)
      return true;
  return false;
}
} // namespace

// --- CompactHashGrid2 ---

std::uint32_t CompactHashGrid2::HashCell(std::int64_t cx, std::int64_t cy) const
{
  const std::uint64_t h = (static_cast<std::uint64_t>(cx) * kSpatialHashPrimeX) ^ (static_cast<std::uint64_t>(cy) * kSpatialHashPrimeY);
  return static_cast<std::uint32_t>(h & tableMask_);
}

void CompactHashGrid2::Clear()
{
  points_.clear();
  cellStart_.clear();
  denseIndices_.clear();
  invCellSize_ = 1.0;
  tableMask_ = 0;
}

void CompactHashGrid2::Build(std::span<const Eigen::Vector2d> points, double cellSize, int tableSize)
{
  Clear();
  const int n = static_cast<int>(points.size());
  if (n <= 0)
    return;

  invCellSize_ = 1.0 / std::max(cellSize, 1.0e-9);
  const std::uint32_t req = (tableSize > 0) ? static_cast<std::uint32_t>(tableSize) : static_cast<std::uint32_t>(std::max(16, n * 2));
  const std::uint32_t pow2 = NextPowerOfTwo(req);
  tableMask_ = pow2 - 1;

  points_.assign(points.begin(), points.end());
  cellStart_.assign(static_cast<size_t>(pow2) + 1, 0);
  denseIndices_.assign(static_cast<size_t>(n), 0);

  // Pass 1: count points per hashed bucket.
  for (int i = 0; i < n; ++i)
  {
    const std::uint32_t h = HashCell(FloorCell(points_[i].x(), invCellSize_), FloorCell(points_[i].y(), invCellSize_));
    cellStart_[h] += 1;
  }

  // Exclusive/inclusive prefix sum.
  int sum = 0;
  for (std::uint32_t b = 0; b <= pow2; ++b)
  {
    sum += cellStart_[b];
    cellStart_[b] = sum;
  }

  // Pass 2: scatter dense point indices backwards into CSR ranges.
  for (int i = 0; i < n; ++i)
  {
    const std::uint32_t h = HashCell(FloorCell(points_[i].x(), invCellSize_), FloorCell(points_[i].y(), invCellSize_));
    const int dst = --cellStart_[h];
    denseIndices_[dst] = i;
  }
}

void CompactHashGrid2::QueryRadius(const Eigen::Vector2d& center, double radius, const std::function<bool(int index, double distSq)>& onHit) const
{
  if (points_.empty() || radius < 0.0)
    return;
  const double rSq = radius * radius;
  const std::int64_t minX = FloorCell(center.x() - radius, invCellSize_);
  const std::int64_t maxX = FloorCell(center.x() + radius, invCellSize_);
  const std::int64_t minY = FloorCell(center.y() - radius, invCellSize_);
  const std::int64_t maxY = FloorCell(center.y() + radius, invCellSize_);

  std::array<std::uint32_t, 64> smallSeen{};
  int smallCount = 0;
  std::vector<std::uint32_t> largeSeen;
  const bool useSmall = ((maxX - minX + 1) * (maxY - minY + 1)) <= static_cast<std::int64_t>(smallSeen.size());

  for (std::int64_t cy = minY; cy <= maxY; ++cy)
  {
    for (std::int64_t cx = minX; cx <= maxX; ++cx)
    {
      const std::uint32_t h = HashCell(cx, cy);
      if (useSmall)
      {
        if (BucketSeen(std::span<const std::uint32_t>(smallSeen.data(), static_cast<size_t>(smallCount)), h))
          continue;
        smallSeen[smallCount++] = h;
      }
      else
      {
        if (BucketSeen(largeSeen, h))
          continue;
        largeSeen.push_back(h);
      }

      const int start = cellStart_[h];
      const int end = cellStart_[h + 1];
      for (int k = start; k < end; ++k)
      {
        const int idx = denseIndices_[k];
        const double d2 = (points_[idx] - center).squaredNorm();
        if (d2 <= rSq)
        {
          if (!onHit(idx, d2))
            return;
        }
      }
    }
  }
}

// --- CompactHashGrid3 ---

std::uint32_t CompactHashGrid3::HashCell(std::int64_t cx, std::int64_t cy, std::int64_t cz) const
{
  const std::uint64_t h =
    (static_cast<std::uint64_t>(cx) * kSpatialHashPrimeX) ^ (static_cast<std::uint64_t>(cy) * kSpatialHashPrimeY) ^ (static_cast<std::uint64_t>(cz) * kSpatialHashPrimeZ);
  return static_cast<std::uint32_t>(h & tableMask_);
}

void CompactHashGrid3::Clear()
{
  points_.clear();
  cellStart_.clear();
  denseIndices_.clear();
  invCellSize_ = 1.0;
  tableMask_ = 0;
}

void CompactHashGrid3::Build(std::span<const Eigen::Vector3d> points, double cellSize, int tableSize)
{
  Clear();
  const int n = static_cast<int>(points.size());
  if (n <= 0)
    return;

  invCellSize_ = 1.0 / std::max(cellSize, 1.0e-9);
  const std::uint32_t req = (tableSize > 0) ? static_cast<std::uint32_t>(tableSize) : static_cast<std::uint32_t>(std::max(16, n * 2));
  const std::uint32_t pow2 = NextPowerOfTwo(req);
  tableMask_ = pow2 - 1;

  points_.assign(points.begin(), points.end());
  cellStart_.assign(static_cast<size_t>(pow2) + 1, 0);
  denseIndices_.assign(static_cast<size_t>(n), 0);

  for (int i = 0; i < n; ++i)
  {
    const std::uint32_t h = HashCell(FloorCell(points_[i].x(), invCellSize_), FloorCell(points_[i].y(), invCellSize_), FloorCell(points_[i].z(), invCellSize_));
    cellStart_[h] += 1;
  }

  int sum = 0;
  for (std::uint32_t b = 0; b <= pow2; ++b)
  {
    sum += cellStart_[b];
    cellStart_[b] = sum;
  }

  for (int i = 0; i < n; ++i)
  {
    const std::uint32_t h = HashCell(FloorCell(points_[i].x(), invCellSize_), FloorCell(points_[i].y(), invCellSize_), FloorCell(points_[i].z(), invCellSize_));
    const int dst = --cellStart_[h];
    denseIndices_[dst] = i;
  }
}

void CompactHashGrid3::QueryRadius(const Eigen::Vector3d& center, double radius, const std::function<bool(int index, double distSq)>& onHit) const
{
  if (points_.empty() || radius < 0.0)
    return;
  const double rSq = radius * radius;
  const std::int64_t minX = FloorCell(center.x() - radius, invCellSize_);
  const std::int64_t maxX = FloorCell(center.x() + radius, invCellSize_);
  const std::int64_t minY = FloorCell(center.y() - radius, invCellSize_);
  const std::int64_t maxY = FloorCell(center.y() + radius, invCellSize_);
  const std::int64_t minZ = FloorCell(center.z() - radius, invCellSize_);
  const std::int64_t maxZ = FloorCell(center.z() + radius, invCellSize_);

  std::array<std::uint32_t, 64> smallSeen{};
  int smallCount = 0;
  std::vector<std::uint32_t> largeSeen;
  const bool useSmall = ((maxX - minX + 1) * (maxY - minY + 1) * (maxZ - minZ + 1)) <= static_cast<std::int64_t>(smallSeen.size());

  for (std::int64_t cz = minZ; cz <= maxZ; ++cz)
  {
    for (std::int64_t cy = minY; cy <= maxY; ++cy)
    {
      for (std::int64_t cx = minX; cx <= maxX; ++cx)
      {
        const std::uint32_t h = HashCell(cx, cy, cz);
        if (useSmall)
        {
          if (BucketSeen(std::span<const std::uint32_t>(smallSeen.data(), static_cast<size_t>(smallCount)), h))
            continue;
          smallSeen[smallCount++] = h;
        }
        else
        {
          if (BucketSeen(largeSeen, h))
            continue;
          largeSeen.push_back(h);
        }

        const int start = cellStart_[h];
        const int end = cellStart_[h + 1];
        for (int k = start; k < end; ++k)
        {
          const int idx = denseIndices_[k];
          const double d2 = (points_[idx] - center).squaredNorm();
          if (d2 <= rSq)
          {
            if (!onHit(idx, d2))
              return;
          }
        }
      }
    }
  }
}

// --- DynamicHashGrid2 ---

int DynamicHashGrid2::CoordToBin(double v, double origin) const
{
  return std::clamp(static_cast<int>((v - origin) * invCellSize_), 0, gridRes_ - 1);
}

void DynamicHashGrid2::Reset(double originX, double originZ, double spanM, double cellSizeM)
{
  originX_ = originX;
  originZ_ = originZ;
  const double safeSpan = std::max(1.0e-3, spanM);
  const double safeCell = std::max(1.0e-3, cellSizeM);
  gridRes_ = std::clamp(static_cast<int>(std::ceil(safeSpan / safeCell)), 1, 256);
  invCellSize_ = static_cast<double>(gridRes_) / safeSpan;
  maxInsertedRadius_ = 0.0;
  heads_.assign(static_cast<size_t>(gridRes_ * gridRes_), -1);
  entries_.clear();
}

void DynamicHashGrid2::Insert(double x, double z, double radius, int userData)
{
  const int bx = CoordToBin(x, originX_);
  const int bz = CoordToBin(z, originZ_);
  const int cell = CellIndex(bx, bz);
  const int entryIdx = static_cast<int>(entries_.size());
  entries_.push_back({ x, z, std::max(0.0, radius), userData, heads_[cell] });
  heads_[cell] = entryIdx;
  if (radius > maxInsertedRadius_)
    maxInsertedRadius_ = radius;
}

bool DynamicHashGrid2::HasConflict(double x, double z, double minRadius, double pairRadiusBlend) const
{
  if (entries_.empty())
    return false;
  const double reach = std::max(0.0, pairRadiusBlend) * (std::max(0.0, minRadius) + maxInsertedRadius_);
  const int minBx = CoordToBin(x - reach, originX_);
  const int maxBx = CoordToBin(x + reach, originX_);
  const int minBz = CoordToBin(z - reach, originZ_);
  const int maxBz = CoordToBin(z + reach, originZ_);

  for (int bz = minBz; bz <= maxBz; ++bz)
  {
    for (int bx = minBx; bx <= maxBx; ++bx)
    {
      for (int idx = heads_[CellIndex(bx, bz)]; idx != -1; idx = entries_[idx].next)
      {
        const Entry& e = entries_[idx];
        const double req = pairRadiusBlend * (minRadius + e.radius);
        const double dx = x - e.x;
        const double dz = z - e.z;
        if (dx * dx + dz * dz < req * req)
          return true;
      }
    }
  }
  return false;
}

void DynamicHashGrid2::QueryRadius(double x, double z, double radius, const std::function<bool(int userData, double distSq)>& onHit) const
{
  if (entries_.empty() || radius < 0.0)
    return;
  const double rSq = radius * radius;
  const int minBx = CoordToBin(x - radius, originX_);
  const int maxBx = CoordToBin(x + radius, originX_);
  const int minBz = CoordToBin(z - radius, originZ_);
  const int maxBz = CoordToBin(z + radius, originZ_);

  for (int bz = minBz; bz <= maxBz; ++bz)
  {
    for (int bx = minBx; bx <= maxBx; ++bx)
    {
      for (int idx = heads_[CellIndex(bx, bz)]; idx != -1; idx = entries_[idx].next)
      {
        const Entry& e = entries_[idx];
        const double dx = x - e.x;
        const double dz = z - e.z;
        const double d2 = dx * dx + dz * dz;
        if (d2 <= rSq)
        {
          if (!onHit(e.userData, d2))
            return;
        }
      }
    }
  }
}
} // namespace Derivia::Math::Spatial
