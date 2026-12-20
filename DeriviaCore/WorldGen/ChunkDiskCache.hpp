#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <mutex>
#include <vector>

namespace Derivia::WorldGen
{
/// Summary telemetry for the L2 bucketed disk chunk cache.
struct ChunkDiskCacheStats
{
  std::uint64_t hits = 0;
  std::uint64_t misses = 0;
  std::uint64_t writes = 0;
  std::uint64_t bytesOnDisk = 0;
  bool enabled = false;
};

/// Thread-safe 8x8 spatial-region bucketed binary disk cache for prebuilt streaming chunks (LOD0..LOD4).
class ChunkDiskCache
{
public:
  ChunkDiskCache() = default;

  /// Enable caching inside dir with an approximate disk budget in bytes.
  void Configure(const std::filesystem::path& dir, std::uint64_t maxBytes = 256ULL * 1024 * 1024);

  /// Disable disk cache reads and writes without deleting existing files.
  void Disable();

  /// Return true when a valid cache directory is configured.
  bool IsEnabled() const;

  /// Read and checksum-verify a cached chunk blob if both keyHash and contentHash match.
  bool TryRead(int lod, int cx, int cz, std::uint64_t keyHash, std::uint64_t contentHash, std::vector<std::uint8_t>& outBlob);

  /// Persist a chunk blob into its 8x8 region bucket file, enforcing maxBytes via oldest-region cleanup.
  bool Write(int lod, int cx, int cz, std::uint64_t keyHash, std::uint64_t contentHash, const void* data, size_t size);

  /// Remove all region bucket files inside the configured cache directory and reset counters.
  void Clear();

  /// Snapshot current hit/miss/write/size statistics.
  ChunkDiskCacheStats GetStats() const;

private:
  std::filesystem::path RegionPath(const std::filesystem::path& base, int lod, int rx, int rz) const;
  static int FloorDiv8(int v) noexcept;
  static int SlotIndex(int cx, int cz) noexcept;
  static size_t StripeIndex(int lod, int rx, int rz) noexcept;
  void PruneIfOverBudget(const std::filesystem::path& base, std::uint64_t maxBytes);

  mutable std::mutex cfgMutex_;
  std::filesystem::path dir_;
  std::uint64_t maxBytes_ = 256ULL * 1024 * 1024;
  std::atomic<bool> enabled_{ false };
  std::atomic<std::uint64_t> hits_{ 0 };
  std::atomic<std::uint64_t> misses_{ 0 };
  std::atomic<std::uint64_t> writes_{ 0 };
  std::atomic<std::uint64_t> bytesOnDisk_{ 0 };
  std::array<std::mutex, 32> stripes_{};
};
} // namespace Derivia::WorldGen
