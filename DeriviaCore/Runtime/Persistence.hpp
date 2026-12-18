#pragma once
#include "DeriviaCore/Geoscience/Chunks.hpp"
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace Derivia::Runtime
{
/// Content-addressable key identifying one cached local terrain/strata chunk.
struct ChunkKey
{
  std::uint64_t epochId = 0;
  int cellId = 0;
  int resolution = 1;
};

/// Category of persistent regional player/runtime modification over an immutable geology epoch.
enum class DeltaType : std::uint8_t
{
  DrillHole = 0,
  Excavation = 1,
  StructurePlaced = 2,
  ArtifactCollected = 3
};

/// Spatial modification record stored in the append-only delta log.
struct DeltaRecord
{
  std::uint64_t sequence = 0;
  int cellId = 0;
  double eastMeters = 0.0;
  double northMeters = 0.0;
  double depthMeters = 0.0;
  DeltaType type = DeltaType::DrillHole;
  std::string payload;
};

/// Compute deterministic FNV-1a 64-bit checksum for binary persistence verification.
std::uint64_t ComputeFNV1a64(const void* data, size_t bytes) noexcept;

/// Hybrid binary chunk cache and spatially indexed append-only delta store.
class ChunkStore
{
public:
  /// Serialize a LocalChunk into a checksum-protected binary chunk file inside directory.
  static std::filesystem::path ChunkPath(const ChunkKey& key, const std::filesystem::path& directory);
  static bool HasChunk(const ChunkKey& key, const std::filesystem::path& directory);
  static void SaveChunk(const Geo::LocalChunk& chunk, std::uint64_t epochId, const std::filesystem::path& directory);
  static Geo::LocalChunk LoadChunk(const ChunkKey& key, const std::filesystem::path& directory);

  /// Append a delta modification record and update the O(1) cell index.
  std::uint64_t AppendDelta(DeltaRecord record);
  const std::vector<DeltaRecord>& DeltasForCell(int cellId) const;
  const std::vector<DeltaRecord>& AllDeltas() const { return deltas_; }
  void ClearDeltas();

  /// Persist the current delta log with FNV-1a integrity trailer.
  void SaveDeltaLog(const std::filesystem::path& logPath) const;
  /// Reload and verify all records from an on-disk delta log, rebuilding the cell index.
  void LoadDeltaLog(const std::filesystem::path& logPath);
  /// Compact duplicate edits targeting the same quantized spatial coordinate and type, then rewrite log.
  size_t CompactDeltaLog(const std::filesystem::path& logPath);

private:
  std::uint64_t nextSeq_ = 1;
  std::vector<DeltaRecord> deltas_;
  std::unordered_map<int, std::vector<DeltaRecord>> byCell_;
};
} // namespace Derivia::Runtime
