#include "Persistence.hpp"
#include "Registry.hpp"
#include "DeriviaCore/Geoscience/Hydrogeology.hpp"
#include "DeriviaCore/Math/Noise.hpp"
#include <nlohmann/json.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <fstream>
#include <map>
#include <numbers>
#include <stdexcept>
#include <tuple>
#include <unordered_set>

namespace Derivia::Runtime
{
namespace
{
constexpr std::array<char, 8> kChunkMagic{ 'D', 'R', 'V', 'C', 'H', '0', '1', '\0' };
constexpr std::array<char, 8> kDeltaMagic{ 'D', 'R', 'V', 'D', 'L', '0', '1', '\0' };

class ByteWriter
{
public:
  std::vector<std::uint8_t> buf;
  template <typename T>
  void Write(const T& v)
  {
    const auto* p = reinterpret_cast<const std::uint8_t*>(&v);
    buf.insert(buf.end(), p, p + sizeof(T));
  }
  void WriteVec(const Derivia::Math::Vec& v)
  {
    Write(v.x());
    Write(v.y());
    Write(v.z());
  }
  void WriteString(const std::string& s)
  {
    const auto len = static_cast<std::uint32_t>(s.size());
    Write(len);
    buf.insert(buf.end(), s.begin(), s.end());
  }
  void WriteLayer(const Geo::Layer& layer)
  {
    Write(layer.depositedMyr);
    WriteVec(layer.kg);
    Write(layer.origin);
    const auto nEl = static_cast<std::uint32_t>(layer.elements.size());
    Write(nEl);
    for (Eigen::Index k = 0; k < layer.elements.size(); ++k)
      Write(layer.elements[k]);
  }
};

class ByteReader
{
public:
  explicit ByteReader(const std::uint8_t* ptr, size_t size)
    : data_(ptr)
    , size_(size)
  {
  }
  template <typename T>
  T Read()
  {
    if (pos_ + sizeof(T) > size_)
      throw std::runtime_error("Corrupt binary archive: unexpected EOF");
    T out{};
    std::memcpy(&out, data_ + pos_, sizeof(T));
    pos_ += sizeof(T);
    return out;
  }
  Derivia::Math::Vec ReadVec()
  {
    const double x = Read<double>();
    const double y = Read<double>();
    const double z = Read<double>();
    return Derivia::Math::Vec(x, y, z);
  }
  std::string ReadString()
  {
    const auto len = Read<std::uint32_t>();
    if (pos_ + len > size_)
      throw std::runtime_error("Corrupt binary archive: string overflow");
    std::string out(reinterpret_cast<const char*>(data_ + pos_), len);
    pos_ += len;
    return out;
  }
  Geo::Layer ReadLayer()
  {
    Geo::Layer layer{};
    layer.depositedMyr = Read<double>();
    layer.kg = ReadVec();
    layer.origin = Read<std::uint64_t>();
    const auto nEl = Read<std::uint32_t>();
    if (nEl > 0)
    {
      layer.elements.resize(nEl);
      for (std::uint32_t k = 0; k < nEl; ++k)
        layer.elements[k] = Read<double>();
    }
    return layer;
  }
  size_t Remaining() const { return size_ - pos_; }

private:
  const std::uint8_t* data_;
  size_t size_;
  size_t pos_ = 0;
};
} // namespace

std::uint64_t ComputeFNV1a64(const void* data, size_t bytes) noexcept
{
  const auto* p = static_cast<const std::uint8_t*>(data);
  std::uint64_t h = 14695981039346656037ULL;
  for (size_t i = 0; i < bytes; ++i)
  {
    h ^= p[i];
    h *= 1099511628211ULL;
  }
  return h;
}

std::filesystem::path ChunkStore::ChunkPath(const ChunkKey& key, const std::filesystem::path& directory)
{
  return directory / ("chunk_" + std::to_string(key.epochId) + "_" + std::to_string(key.cellId) + "_r" + std::to_string(key.resolution) + ".dvc");
}

bool ChunkStore::HasChunk(const ChunkKey& key, const std::filesystem::path& directory)
{
  return std::filesystem::exists(ChunkPath(key, directory));
}

void ChunkStore::SaveChunk(const Geo::LocalChunk& chunk, std::uint64_t epochId, const std::filesystem::path& directory)
{
  std::filesystem::create_directories(directory);
  ByteWriter w;
  for (char ch : kChunkMagic)
    w.Write(ch);
  w.Write(epochId);
  w.Write(chunk.cell);
  w.Write(chunk.resolution);
  w.WriteVec(chunk.frame.east);
  w.WriteVec(chunk.frame.north);
  w.WriteVec(chunk.frame.up);
  w.Write(chunk.areaM2);
  w.Write(chunk.timeMyr);
  w.Write(chunk.minSurfaceMeters);
  w.Write(chunk.maxSurfaceMeters);

  const auto nSub = static_cast<std::uint32_t>(chunk.subcells.size());
  w.Write(nSub);
  for (const auto& sub : chunk.subcells)
  {
    w.Write(sub.eastIndex);
    w.Write(sub.northIndex);
    w.Write(sub.dominantParcel);
    w.Write(sub.dominantPlate);
    const std::uint8_t bnd = sub.plateBoundary ? 1 : 0;
    w.Write(bnd);
    w.WriteVec(sub.center);
    w.Write(sub.eastMeters);
    w.Write(sub.northMeters);
    w.Write(sub.areaM2);
    w.Write(sub.thicknessMeters);
    w.Write(sub.surfaceMeters);

    const auto nSt = static_cast<std::uint32_t>(sub.strata.size());
    w.Write(nSt);
    for (const auto& st : sub.strata)
    {
      w.Write(st.parcel);
      w.Write(st.plate);
      w.Write(st.thicknessMeters);
      w.Write(st.topDepthMeters);
      w.Write(st.bottomDepthMeters);
      w.WriteLayer(st.layer);
    }

    const auto nDep = static_cast<std::uint32_t>(sub.deposits.size());
    w.Write(nDep);
    for (const auto& dep : sub.deposits)
    {
      w.Write(dep.parcel);
      w.Write(dep.plate);
      w.Write(dep.reservoir);
      const std::uint8_t oc = dep.outcrop ? 1 : 0;
      w.Write(oc);
      w.Write(dep.topDepthMeters);
      w.Write(dep.bottomDepthMeters);
      w.WriteLayer(dep.layer);
    }
  }

  const std::uint64_t crc = ComputeFNV1a64(w.buf.data(), w.buf.size());
  w.Write(crc);

  const auto path = ChunkPath({ epochId, chunk.cell, chunk.resolution }, directory);
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!out)
    throw std::runtime_error("Cannot open chunk cache file for writing");
  out.write(reinterpret_cast<const char*>(w.buf.data()), static_cast<std::streamsize>(w.buf.size()));
}

Geo::LocalChunk ChunkStore::LoadChunk(const ChunkKey& key, const std::filesystem::path& directory)
{
  const auto path = ChunkPath(key, directory);
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  if (!in)
    throw std::runtime_error("Missing chunk cache file");
  const auto sz = static_cast<size_t>(in.tellg());
  if (sz < kChunkMagic.size() + sizeof(std::uint64_t))
    throw std::runtime_error("Corrupt chunk cache file");
  std::vector<std::uint8_t> bytes(sz);
  in.seekg(0);
  in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(sz));

  const size_t payloadSize = sz - sizeof(std::uint64_t);
  std::uint64_t expectedCrc = 0;
  std::memcpy(&expectedCrc, bytes.data() + payloadSize, sizeof(std::uint64_t));
  if (ComputeFNV1a64(bytes.data(), payloadSize) != expectedCrc)
    throw std::runtime_error("Chunk cache checksum mismatch");

  ByteReader r(bytes.data(), payloadSize);
  for (char expected : kChunkMagic)
    if (r.Read<char>() != expected)
      throw std::runtime_error("Invalid chunk magic header");

  const auto epoch = r.Read<std::uint64_t>();
  if (epoch != key.epochId)
    throw std::runtime_error("Chunk epoch mismatch");

  Geo::LocalChunk chunk{};
  chunk.cell = r.Read<int>();
  chunk.resolution = r.Read<int>();
  chunk.frame.east = r.ReadVec();
  chunk.frame.north = r.ReadVec();
  chunk.frame.up = r.ReadVec();
  chunk.areaM2 = r.Read<double>();
  chunk.timeMyr = r.Read<double>();
  chunk.minSurfaceMeters = r.Read<double>();
  chunk.maxSurfaceMeters = r.Read<double>();

  const auto nSub = r.Read<std::uint32_t>();
  chunk.subcells.resize(nSub);
  for (std::uint32_t q = 0; q < nSub; ++q)
  {
    auto& sub = chunk.subcells[q];
    sub.eastIndex = r.Read<int>();
    sub.northIndex = r.Read<int>();
    sub.dominantParcel = r.Read<int>();
    sub.dominantPlate = r.Read<int>();
    sub.plateBoundary = r.Read<std::uint8_t>() != 0;
    sub.center = r.ReadVec();
    sub.eastMeters = r.Read<double>();
    sub.northMeters = r.Read<double>();
    sub.areaM2 = r.Read<double>();
    sub.thicknessMeters = r.Read<double>();
    sub.surfaceMeters = r.Read<double>();

    const auto nSt = r.Read<std::uint32_t>();
    sub.strata.resize(nSt);
    for (std::uint32_t k = 0; k < nSt; ++k)
    {
      sub.strata[k].parcel = r.Read<int>();
      sub.strata[k].plate = r.Read<int>();
      sub.strata[k].thicknessMeters = r.Read<double>();
      sub.strata[k].topDepthMeters = r.Read<double>();
      sub.strata[k].bottomDepthMeters = r.Read<double>();
      sub.strata[k].layer = r.ReadLayer();
    }

    const auto nDep = r.Read<std::uint32_t>();
    sub.deposits.resize(nDep);
    for (std::uint32_t k = 0; k < nDep; ++k)
    {
      sub.deposits[k].parcel = r.Read<int>();
      sub.deposits[k].plate = r.Read<int>();
      sub.deposits[k].reservoir = r.Read<Geo::Reservoir>();
      sub.deposits[k].outcrop = r.Read<std::uint8_t>() != 0;
      sub.deposits[k].topDepthMeters = r.Read<double>();
      sub.deposits[k].bottomDepthMeters = r.Read<double>();
      sub.deposits[k].layer = r.ReadLayer();
    }
  }
  return chunk;
}

std::uint64_t ChunkStore::AppendDelta(DeltaRecord record)
{
  if (record.cellId < 0)
    throw std::invalid_argument("delta_cell_id");
  if (!std::isfinite(record.eastMeters) || !std::isfinite(record.northMeters) || !std::isfinite(record.depthMeters))
    throw std::invalid_argument("delta_coordinates");
  if (record.sequence == 0)
    record.sequence = nextSeq_++;
  else
    nextSeq_ = std::max(nextSeq_, record.sequence + 1);
  deltas_.push_back(record);
  byCell_[record.cellId].push_back(record);
  return record.sequence;
}

const std::vector<DeltaRecord>& ChunkStore::DeltasForCell(int cellId) const
{
  static const std::vector<DeltaRecord> kEmpty;
  const auto it = byCell_.find(cellId);
  return it != byCell_.end() ? it->second : kEmpty;
}

void ChunkStore::ClearDeltas()
{
  nextSeq_ = 1;
  deltas_.clear();
  byCell_.clear();
}

void ChunkStore::SaveDeltaLog(const std::filesystem::path& logPath) const
{
  if (logPath.has_parent_path())
    std::filesystem::create_directories(logPath.parent_path());
  ByteWriter w;
  for (char ch : kDeltaMagic)
    w.Write(ch);
  w.Write(static_cast<std::uint32_t>(deltas_.size()));
  for (const auto& d : deltas_)
  {
    w.Write(d.sequence);
    w.Write(d.cellId);
    w.Write(d.eastMeters);
    w.Write(d.northMeters);
    w.Write(d.depthMeters);
    w.Write(static_cast<std::uint8_t>(d.type));
    w.WriteString(d.payload);
  }
  const std::uint64_t crc = ComputeFNV1a64(w.buf.data(), w.buf.size());
  w.Write(crc);

  std::ofstream out(logPath, std::ios::binary | std::ios::trunc);
  if (!out)
    throw std::runtime_error("Cannot open delta log for writing");
  out.write(reinterpret_cast<const char*>(w.buf.data()), static_cast<std::streamsize>(w.buf.size()));
}

void ChunkStore::LoadDeltaLog(const std::filesystem::path& logPath)
{
  std::ifstream in(logPath, std::ios::binary | std::ios::ate);
  if (!in)
    throw std::runtime_error("Missing delta log file");
  const auto sz = static_cast<size_t>(in.tellg());
  if (sz < kDeltaMagic.size() + sizeof(std::uint64_t))
    throw std::runtime_error("Corrupt delta log file");
  std::vector<std::uint8_t> bytes(sz);
  in.seekg(0);
  in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(sz));

  const size_t payloadSize = sz - sizeof(std::uint64_t);
  std::uint64_t expectedCrc = 0;
  std::memcpy(&expectedCrc, bytes.data() + payloadSize, sizeof(std::uint64_t));
  if (ComputeFNV1a64(bytes.data(), payloadSize) != expectedCrc)
    throw std::runtime_error("Delta log checksum mismatch");

  ByteReader r(bytes.data(), payloadSize);
  for (char expected : kDeltaMagic)
    if (r.Read<char>() != expected)
      throw std::runtime_error("Invalid delta log magic");

  ClearDeltas();
  const auto count = r.Read<std::uint32_t>();
  for (std::uint32_t i = 0; i < count; ++i)
  {
    DeltaRecord rec;
    rec.sequence = r.Read<std::uint64_t>();
    rec.cellId = r.Read<int>();
    rec.eastMeters = r.Read<double>();
    rec.northMeters = r.Read<double>();
    rec.depthMeters = r.Read<double>();
    rec.type = static_cast<DeltaType>(r.Read<std::uint8_t>());
    rec.payload = r.ReadString();
    AppendDelta(std::move(rec));
  }
}

size_t ChunkStore::CompactDeltaLog(const std::filesystem::path& logPath)
{
  struct SpatialKey
  {
    int cell;
    long long qe, qn, qd;
    std::uint8_t type;
    bool operator<(const SpatialKey& other) const { return std::tie(cell, qe, qn, qd, type) < std::tie(other.cell, other.qe, other.qn, other.qd, other.type); }
  };
  std::map<SpatialKey, DeltaRecord> latest;
  for (const auto& d : deltas_)
  {
    SpatialKey k{ d.cellId, std::llround(d.eastMeters), std::llround(d.northMeters), std::llround(d.depthMeters), static_cast<std::uint8_t>(d.type) };
    auto it = latest.find(k);
    if (it == latest.end() || d.sequence >= it->second.sequence)
      latest[k] = d;
  }
  const size_t before = deltas_.size();
  std::vector<DeltaRecord> compacted;
  compacted.reserve(latest.size());
  for (const auto& [k, rec] : latest)
    compacted.push_back(rec);
  std::sort(compacted.begin(), compacted.end(), [](const DeltaRecord& a, const DeltaRecord& b) { return a.sequence < b.sequence; });

  ClearDeltas();
  for (auto& rec : compacted)
    AppendDelta(std::move(rec));
  SaveDeltaLog(logPath);
  return before - deltas_.size();
}

WorldDatabase::WorldDatabase(std::filesystem::path directory)
  : directory_(std::move(directory))
{
}

void WorldDatabase::Load()
{
  entries_.clear();
  const auto manifestPath = directory_ / "manifest.json";
  if (std::filesystem::exists(manifestPath))
  {
    std::ifstream in(manifestPath);
    if (!in)
      throw std::runtime_error("Cannot open manifest.json for reading");
    const auto j = nlohmann::json::parse(in);
    if (j.contains("chunks") && j.at("chunks").is_array())
    {
      for (const auto& c : j.at("chunks"))
      {
        ChunkIndexEntry e{};
        e.key.epochId = c.at("epoch").get<std::uint64_t>();
        e.key.cellId = c.at("cell").get<int>();
        e.key.resolution = c.at("resolution").get<int>();
        e.filename = c.at("file").get<std::string>();
        e.checksum = c.value("checksum", std::uint64_t{ 0 });
        e.bytes = c.value("bytes", std::uint64_t{ 0 });
        e.subcellCount = c.value("subcells", 0);
        e.areaM2 = c.value("area_m2", 0.0);
        e.meanElevationM = c.value("mean_elevation_m", 0.0);
        e.dominantBiomeId = c.value("dominant_biome_id", std::string{});
        e.ownerFactionId = c.value("owner_faction_id", -1);
        entries_.push_back(std::move(e));
      }
    }
  }
  const auto deltaPath = directory_ / "world.deltas";
  if (std::filesystem::exists(deltaPath))
    deltas_.LoadDeltaLog(deltaPath);
}

void WorldDatabase::Save() const
{
  std::filesystem::create_directories(directory_);
  nlohmann::json chunksJson = nlohmann::json::array();
  for (const auto& e : entries_)
  {
    chunksJson.push_back({ { "epoch", e.key.epochId },
                           { "cell", e.key.cellId },
                           { "resolution", e.key.resolution },
                           { "file", e.filename },
                           { "checksum", e.checksum },
                           { "bytes", e.bytes },
                           { "subcells", e.subcellCount },
                           { "area_m2", e.areaM2 },
                           { "mean_elevation_m", e.meanElevationM },
                           { "dominant_biome_id", e.dominantBiomeId },
                           { "owner_faction_id", e.ownerFactionId } });
  }
  const nlohmann::json manifest{ { "format", "derivia.store.v1" }, { "chunk_count", entries_.size() }, { "delta_count", deltas_.AllDeltas().size() }, { "chunks", chunksJson } };
  std::ofstream out(directory_ / "manifest.json", std::ios::trunc);
  if (!out)
    throw std::runtime_error("Cannot open manifest.json for writing");
  out << manifest.dump(2) << '\n';
  deltas_.SaveDeltaLog(directory_ / "world.deltas");
}

ChunkIndexEntry WorldDatabase::PutChunk(const Geo::LocalChunk& chunk, std::uint64_t epochId, double meanElevationM, std::string dominantBiomeId, int ownerFactionId)
{
  ChunkStore::SaveChunk(chunk, epochId, directory_);
  const ChunkKey key{ epochId, chunk.cell, chunk.resolution };
  const auto path = ChunkStore::ChunkPath(key, directory_);
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  const auto sz = static_cast<size_t>(in.tellg());
  std::vector<std::uint8_t> raw(sz);
  in.seekg(0);
  in.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(sz));

  ChunkIndexEntry entry{ key,
                         path.filename().string(),
                         ComputeFNV1a64(raw.data(), raw.size()),
                         static_cast<std::uint64_t>(sz),
                         static_cast<int>(chunk.subcells.size()),
                         chunk.areaM2,
                         meanElevationM,
                         std::move(dominantBiomeId),
                         ownerFactionId };

  for (auto& existing : entries_)
  {
    if (existing.key.epochId == key.epochId && existing.key.cellId == key.cellId && existing.key.resolution == key.resolution)
    {
      existing = entry;
      return entry;
    }
  }
  entries_.push_back(entry);
  return entry;
}

Geo::LocalChunk WorldDatabase::GetChunk(const ChunkKey& key) const
{
  return ChunkStore::LoadChunk(key, directory_);
}

std::vector<ChunkIndexEntry> WorldDatabase::QueryByCell(int cellId) const
{
  std::vector<ChunkIndexEntry> out;
  for (const auto& e : entries_)
    if (e.key.cellId == cellId)
      out.push_back(e);
  return out;
}

std::vector<ChunkIndexEntry> WorldDatabase::QueryByBiome(std::string_view biomeId) const
{
  std::vector<ChunkIndexEntry> out;
  for (const auto& e : entries_)
    if (e.dominantBiomeId == biomeId)
      out.push_back(e);
  return out;
}

std::vector<ChunkIndexEntry> WorldDatabase::QueryByFaction(int factionId) const
{
  std::vector<ChunkIndexEntry> out;
  for (const auto& e : entries_)
    if (e.ownerFactionId == factionId)
      out.push_back(e);
  return out;
}

std::vector<ChunkIndexEntry> WorldDatabase::QueryByElevation(double minM, double maxM) const
{
  std::vector<ChunkIndexEntry> out;
  for (const auto& e : entries_)
    if (e.meanElevationM >= minM && e.meanElevationM <= maxM)
      out.push_back(e);
  return out;
}

WorldDatabaseSummary WorldDatabase::Summary() const
{
  WorldDatabaseSummary sum{};
  sum.directory = directory_.string();
  sum.chunkCount = entries_.size();
  sum.deltaCount = deltas_.AllDeltas().size();
  for (const auto& e : entries_)
  {
    sum.totalChunkBytes += e.bytes;
    sum.resolution = std::max(sum.resolution, e.key.resolution);
  }
  return sum;
}

StreamingChunkManager::StreamingChunkManager(WorldDatabase& db,
                                             const Geo::ChunkIndex& index,
                                             const Math::SurfaceGrid& grid,
                                             const Geo::PlanetarySurface& surface,
                                             std::uint64_t epochId,
                                             size_t maxCachedChunks)
  : db_(db)
  , index_(index)
  , grid_(grid)
  , surface_(surface)
  , epochId_(epochId)
  , maxCachedChunks_(std::max<size_t>(1, maxCachedChunks))
{
}

void StreamingChunkManager::TouchLRU(int cellId)
{
  auto it = lruPos_.find(cellId);
  if (it != lruPos_.end())
  {
    lruOrder_.erase(it->second);
  }
  lruOrder_.push_front(cellId);
  lruPos_[cellId] = lruOrder_.begin();
}

void StreamingChunkManager::EvictIfNeeded()
{
  while (cache_.size() > maxCachedChunks_ && !lruOrder_.empty())
  {
    const int victim = lruOrder_.back();
    lruOrder_.pop_back();
    lruPos_.erase(victim);
    auto cit = cache_.find(victim);
    if (cit != cache_.end())
    {
      if (cit->second.dirty)
      {
        const auto& sc = cit->second;
        const auto& cs = surface_.cells[static_cast<size_t>(victim)];
        db_.PutChunk(sc.chunk, epochId_, cs.elevationMeters, std::string{}, -1);
      }
      cache_.erase(cit);
      ++evictions_;
    }
  }
}

void StreamingChunkManager::ApplyDeltaToChunk(StreamedChunk& sc, const DeltaRecord& rec)
{
  if (rec.type == DeltaType::Excavation || rec.type == DeltaType::DrillHole)
  {
    const double radiusM = rec.type == DeltaType::Excavation ? std::max(800.0, rec.depthMeters * 8.0) : 250.0;
    const double maxDrop = std::max(1.0, rec.depthMeters);
    double minE = 1.0e18, maxE = -1.0e18;
    for (auto& v : sc.terrain.vertices)
    {
      const double d = std::hypot(v.eastMeters - rec.eastMeters, v.northMeters - rec.northMeters);
      if (d < radiusM)
      {
        const double falloff = 1.0 - d / radiusM;
        v.elevationMeters -= maxDrop * falloff * falloff;
      }
      minE = std::min(minE, v.elevationMeters);
      maxE = std::max(maxE, v.elevationMeters);
    }
    if (!sc.terrain.vertices.empty())
    {
      sc.terrain.minElevationMeters = minE;
      sc.terrain.maxElevationMeters = maxE;
    }
    if (rec.type == DeltaType::Excavation && sc.subsurface.oreBodyCount > 0)
      --sc.subsurface.oreBodyCount;
  }
  else if (rec.type == DeltaType::ArtifactCollected && !rec.payload.empty())
  {
    auto& arts = sc.spawnedArtifacts;
    arts.erase(std::remove(arts.begin(), arts.end(), rec.payload), arts.end());
  }
}

StreamedChunk* StreamingChunkManager::GetCached(int cellId)
{
  auto it = cache_.find(cellId);
  return it != cache_.end() ? &it->second : nullptr;
}

const StreamedChunk& StreamingChunkManager::LoadOrGet(int cellId, int resolution)
{
  if (cellId < 0 || cellId >= grid_.Size())
    throw std::out_of_range("cellId out of range in StreamingChunkManager::LoadOrGet");
  auto existing = cache_.find(cellId);
  if (existing != cache_.end())
  {
    TouchLRU(cellId);
    return existing->second;
  }

  StreamedChunk sc{};
  const ChunkKey key{ epochId_, cellId, resolution };
  if (ChunkStore::HasChunk(key, db_.Directory()))
    sc.chunk = db_.GetChunk(key);
  else
    sc.chunk = index_.Subdivide(cellId, resolution);

  auto lp = Geo::MakeLowPolyParameters(grid_, surface_, cellId, index_.RadiusMeters(), epochId_ ^ static_cast<std::uint64_t>(cellId));
  lp.resolution = 10;
  sc.terrain = Geo::BuildSeamlessLowPolyTerrain(grid_, index_, surface_, cellId, lp);

  Geo::HydrogeologyParameters aqParams{};
  aqParams.steps = 8;
  aqParams.rechargeMetersYr = std::max(0.1, surface_.cells[static_cast<size_t>(cellId)].precipitationMetersYr);
  aqParams.seed = static_cast<std::uint32_t>((epochId_ ^ static_cast<std::uint64_t>(cellId)) & 0xffffffffu);
  const auto aquifer = Geo::EvolveAquifer(sc.chunk, aqParams);
  sc.subsurface = Geo::BuildSeamlessSubsurfaceMesh(grid_, index_, surface_, cellId, aquifer);

  for (const auto& rec : db_.Deltas().DeltasForCell(cellId))
  {
    ApplyDeltaToChunk(sc, rec);
    ++sc.revision;
  }

  TouchLRU(cellId);
  auto [ins, ok] = cache_.emplace(cellId, std::move(sc));
  EvictIfNeeded();
  return ins->second;
}

std::vector<int> StreamingChunkManager::StreamRegion(Math::Vec centerUnit, double angularRadiusRad, int resolution)
{
  const Math::Vec center = centerUnit.normalized();
  const double minDot = std::cos(std::clamp(angularRadiusRad, 0.0, std::numbers::pi));
  std::vector<int> cells;
  for (int i = 0; i < grid_.Size(); ++i)
  {
    if (grid_.Center(i).dot(center) >= minDot)
      cells.push_back(i);
  }
  for (int c : cells)
    (void)LoadOrGet(c, resolution);
  return cells;
}

void StreamingChunkManager::ApplyDeltaAndRebuild(DeltaRecord record)
{
  db_.Deltas().AppendDelta(record);
  auto it = cache_.find(record.cellId);
  if (it != cache_.end())
  {
    ApplyDeltaToChunk(it->second, record);
    ++it->second.revision;
    it->second.dirty = true;
    TouchLRU(record.cellId);
  }
}

void StreamingChunkManager::InstantiateChunkContent(int cellId,
                                                    const Geo::ArtifactFieldCell& artifactCell,
                                                    const Geo::Catalog& catalog,
                                                    const DataRegistry& registry,
                                                    std::uint64_t seed)
{
  StreamedChunk& sc = const_cast<StreamedChunk&>(LoadOrGet(cellId, 4));
  sc.specimens.clear();
  sc.spawnedArtifacts.clear();

  const Geo::ThermalProfile thermal{};
  std::uint64_t specId = static_cast<std::uint64_t>(cellId) * 1000ull + 1ull;
  for (size_t q = 0; q < sc.chunk.subcells.size() && sc.specimens.size() < 4; ++q)
  {
    const auto& sub = sc.chunk.subcells[q];
    if (sub.strata.empty() || sub.thicknessMeters <= 1.0)
      continue;
    const auto core = Geo::SampleCore(sub, std::min(500.0, 0.5 * sub.thicknessMeters), catalog, {}, thermal, &registry.petrology);
    if (!core.intervals.empty())
    {
      sc.specimens.push_back(Geo::ExtractSpecimen(core.intervals.front(), cellId, sub.eastMeters, sub.northMeters, 2.5, catalog, {}, specId++));
    }
  }

  std::unordered_set<std::string> collected;
  for (const auto& rec : db_.Deltas().DeltasForCell(cellId))
  {
    if (rec.type == DeltaType::ArtifactCollected && !rec.payload.empty())
      collected.insert(rec.payload);
  }

  const double score = artifactCell.density * std::max(0.1, artifactCell.preservationScore);
  const int count = std::clamp(static_cast<int>(std::floor(score * 6.0)), 0, 5);
  for (int k = 0; k < count; ++k)
  {
    const auto h = Math::Hash3D(cellId, k, artifactCell.dominantEra, seed);
    const std::string artId = "artifact_" + std::to_string(cellId) + "_" + std::to_string(k) + "_" + std::to_string(h & 0xffffu);
    if (!collected.contains(artId))
      sc.spawnedArtifacts.push_back(artId);
  }
}

void StreamingChunkManager::Flush()
{
  for (auto& [cellId, sc] : cache_)
  {
    if (sc.dirty)
    {
      const auto& cs = surface_.cells[static_cast<size_t>(cellId)];
      db_.PutChunk(sc.chunk, epochId_, cs.elevationMeters, std::string{}, -1);
      sc.dirty = false;
    }
  }
  db_.Save();
}
} // namespace Derivia::Runtime
