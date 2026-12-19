#pragma once
#include "DeriviaCore/Geoscience/Chunks.hpp"
#include "DeriviaCore/Geoscience/Civilization.hpp"
#include "DeriviaCore/Geoscience/Specimen.hpp"
#include "DeriviaCore/Geoscience/SubsurfaceMesh.hpp"
#include "DeriviaCore/Geoscience/Terrain.hpp"
#include <cstdint>
#include <filesystem>
#include <list>
#include <string>
#include <unordered_map>
#include <vector>

namespace Derivia::Runtime
{
class DataRegistry;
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

/// Spatial metadata entry stored inside WorldDatabase's indexed manifest.json.
struct ChunkIndexEntry
{
  ChunkKey key;
  std::string filename;
  std::uint64_t checksum = 0;
  std::uint64_t bytes = 0;
  int subcellCount = 0;
  double areaM2 = 0.0;
  double meanElevationM = 0.0;
  std::string dominantBiomeId;
  int ownerFactionId = -1;
};

/// Compact storage summary suitable for snapshot diagnostics and UI display.
struct WorldDatabaseSummary
{
  std::string directory;
  size_t chunkCount = 0;
  std::uint64_t totalChunkBytes = 0;
  size_t deltaCount = 0;
  int resolution = 0;
};

/// Indexed spatial chunk database combining checksummed binary chunks, delta log and JSON manifest queries.
class WorldDatabase
{
public:
  explicit WorldDatabase(std::filesystem::path directory);

  /// Load manifest.json and world.deltas from disk if present.
  void Load();

  /// Write manifest.json and world.deltas cleanly into the database directory.
  void Save() const;

  /// Persist one subdivided LocalChunk binary blob and index its spatial/biome/faction metadata.
  ChunkIndexEntry PutChunk(const Geo::LocalChunk& chunk, std::uint64_t epochId, double meanElevationM, std::string dominantBiomeId, int ownerFactionId);

  /// Load and verify one cached LocalChunk from the spatial store.
  Geo::LocalChunk GetChunk(const ChunkKey& key) const;

  /// Spatial and thematic queries over the indexed manifest.
  std::vector<ChunkIndexEntry> QueryByCell(int cellId) const;
  std::vector<ChunkIndexEntry> QueryByBiome(std::string_view biomeId) const;
  std::vector<ChunkIndexEntry> QueryByFaction(int factionId) const;
  std::vector<ChunkIndexEntry> QueryByElevation(double minM, double maxM) const;
  const std::vector<ChunkIndexEntry>& Entries() const { return entries_; }

  ChunkStore& Deltas() { return deltas_; }
  const ChunkStore& Deltas() const { return deltas_; }
  const std::filesystem::path& Directory() const { return directory_; }
  WorldDatabaseSummary Summary() const;

private:
  std::filesystem::path directory_;
  std::vector<ChunkIndexEntry> entries_;
  ChunkStore deltas_;
};

/// In-memory streamed regional chunk bundle with seamless terrain, caves and deferred gameplay content.
struct StreamedChunk
{
  Geo::LocalChunk chunk;
  Geo::LowPolyTerrain terrain;
  Geo::SubsurfaceVolume subsurface;
  std::uint64_t revision = 1;
  bool dirty = false;
  std::vector<Geo::Specimen> specimens;
  std::vector<std::string> spawnedArtifacts;
};

/// LRU-bounded streaming cache backed by WorldDatabase with incremental delta rebuild and deferred instantiation.
class StreamingChunkManager
{
public:
  StreamingChunkManager(WorldDatabase& db,
                        const Geo::ChunkIndex& index,
                        const Math::SurfaceGrid& grid,
                        const Geo::PlanetarySurface& surface,
                        std::uint64_t epochId,
                        size_t maxCachedChunks = 32);

  /// Stream all cells inside a spherical cone, evicting LRU entries (flushing dirty chunks) beyond capacity.
  std::vector<int> StreamRegion(Math::Vec centerUnit, double angularRadiusRad, int resolution = 4);

  /// Load one chunk from disk or generate seamlessly on demand and promote it in the LRU cache.
  const StreamedChunk& LoadOrGet(int cellId, int resolution = 4);

  /// Return pointer to a currently cached chunk without promoting or loading, or nullptr if absent.
  StreamedChunk* GetCached(int cellId);

  /// Record a player/runtime delta, incrementally update cached geometry in-place, and bump revision.
  void ApplyDeltaAndRebuild(DeltaRecord record);

  /// Deterministically bind concrete Specimen items and artifact IDs, skipping collected artifact deltas.
  void InstantiateChunkContent(int cellId, const Geo::ArtifactFieldCell& artifactCell, const Geo::Catalog& catalog, const DataRegistry& registry, std::uint64_t seed);

  /// Flush all dirty cached chunks and the delta log back to WorldDatabase.
  void Flush();

  size_t CachedCount() const { return cache_.size(); }
  size_t EvictionCount() const { return evictions_; }

private:
  void ApplyDeltaToChunk(StreamedChunk& sc, const DeltaRecord& rec);
  void EvictIfNeeded();
  void TouchLRU(int cellId);

  WorldDatabase& db_;
  const Geo::ChunkIndex& index_;
  const Math::SurfaceGrid& grid_;
  const Geo::PlanetarySurface& surface_;
  std::uint64_t epochId_ = 0;
  size_t maxCachedChunks_ = 32;
  size_t evictions_ = 0;

  std::list<int> lruOrder_;
  std::unordered_map<int, std::list<int>::iterator> lruPos_;
  std::unordered_map<int, StreamedChunk> cache_;
};
} // namespace Derivia::Runtime
