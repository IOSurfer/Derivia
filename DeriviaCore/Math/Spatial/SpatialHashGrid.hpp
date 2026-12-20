#pragma once

#include <Eigen/Core>

#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace Derivia::Math::Spatial
{
/// Large spatial hashing primes from Teschner et al. (2003).
inline constexpr std::uint64_t kSpatialHashPrimeX = 73856093ULL;
inline constexpr std::uint64_t kSpatialHashPrimeY = 19349663ULL;
inline constexpr std::uint64_t kSpatialHashPrimeZ = 83492791ULL;

/// Compact 2-pass CSR spatial hash grid in 2D (Müller 2022 Ten Minute Physics layout).
class CompactHashGrid2
{
public:
  /// Build CSR prefix-sum buckets over points with uniform cell size (length units).
  void Build(std::span<const Eigen::Vector2d> points, double cellSize, int tableSize = 0);
  void Clear();

  int PointCount() const { return static_cast<int>(points_.size()); }
  int TableSize() const { return static_cast<int>(tableMask_ + 1); }

  /// Exact Euclidean radius query deduplicating any bucket hash collisions.
  void QueryRadius(const Eigen::Vector2d& center, double radius, const std::function<bool(int index, double distSq)>& onHit) const;

private:
  std::uint32_t HashCell(std::int64_t cx, std::int64_t cy) const;

  std::vector<Eigen::Vector2d> points_;
  std::vector<int> cellStart_;
  std::vector<int> denseIndices_;
  double invCellSize_ = 1.0;
  std::uint32_t tableMask_ = 0;
};

/// Compact 2-pass CSR spatial hash grid in 3D (Müller 2022 Ten Minute Physics layout).
class CompactHashGrid3
{
public:
  /// Build CSR prefix-sum buckets over points with uniform cell size (length units).
  void Build(std::span<const Eigen::Vector3d> points, double cellSize, int tableSize = 0);
  void Clear();

  int PointCount() const { return static_cast<int>(points_.size()); }
  int TableSize() const { return static_cast<int>(tableMask_ + 1); }

  /// Exact Euclidean radius query deduplicating any bucket hash collisions.
  void QueryRadius(const Eigen::Vector3d& center, double radius, const std::function<bool(int index, double distSq)>& onHit) const;

private:
  std::uint32_t HashCell(std::int64_t cx, std::int64_t cy, std::int64_t cz) const;

  std::vector<Eigen::Vector3d> points_;
  std::vector<int> cellStart_;
  std::vector<int> denseIndices_;
  double invCellSize_ = 1.0;
  std::uint32_t tableMask_ = 0;
};

/// Incremental flat 2D spatial grid optimized for bounded chunk self-thinning and clearance tests.
class DynamicHashGrid2
{
public:
  /// Reset grid covering [originX, originX + spanM] x [originZ, originZ + spanM] with cellSizeM bins.
  void Reset(double originX, double originZ, double spanM, double cellSizeM);

  /// Insert a 2D entry with associated clearance radius (m) and caller userData.
  void Insert(double x, double z, double radius, int userData = 0);

  /// Return true if any inserted entry satisfies dist < pairRadiusBlend * (minRadius + entry.radius).
  bool HasConflict(double x, double z, double minRadius, double pairRadiusBlend = 0.5) const;

  /// Visit all inserted entries within Euclidean distance <= radius (m).
  void QueryRadius(double x, double z, double radius, const std::function<bool(int userData, double distSq)>& onHit) const;

  int EntryCount() const { return static_cast<int>(entries_.size()); }

private:
  struct Entry
  {
    double x = 0.0;
    double z = 0.0;
    double radius = 0.0;
    int userData = 0;
    int next = -1;
  };

  int CellIndex(int bx, int bz) const { return bz * gridRes_ + bx; }
  int CoordToBin(double v, double origin) const;

  double originX_ = 0.0;
  double originZ_ = 0.0;
  double invCellSize_ = 1.0;
  double maxInsertedRadius_ = 0.0;
  int gridRes_ = 16;
  std::vector<int> heads_;
  std::vector<Entry> entries_;
};
} // namespace Derivia::Math::Spatial
