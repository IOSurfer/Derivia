#include "ChunkDiskCache.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <fstream>
#include <string>

namespace Derivia::WorldGen
{
namespace
{
constexpr char kRegionMagic[8] = { 'D', 'R', 'V', 'C', 'H', 'K', 'C', '1' };
constexpr std::uint32_t kRegionVersion = 1;
constexpr size_t kSlotsPerRegion = 64;

struct RegionSlot
{
  std::uint64_t keyHash = 0;
  std::uint64_t contentHash = 0;
  std::uint32_t offset = 0;
  std::uint32_t byteSize = 0;
  std::uint64_t checksum64 = 0;
  std::uint64_t lastTouchSec = 0;
};

struct RegionHeader
{
  char magic[8];
  std::uint32_t version = kRegionVersion;
  std::uint32_t reserved = 0;
  std::array<RegionSlot, kSlotsPerRegion> slots{};
};

static_assert(sizeof(RegionSlot) == 40);
static_assert(sizeof(RegionHeader) == 16 + kSlotsPerRegion * sizeof(RegionSlot));

std::uint64_t HashFnv1a64(const void* data, size_t bytes) noexcept
{
  const auto* p = static_cast<const std::uint8_t*>(data);
  std::uint64_t h = 14695981039346656037ULL;
  for (size_t i = 0; i < bytes; ++i)
  {
    h ^= static_cast<std::uint64_t>(p[i]);
    h *= 1099511628211ULL;
  }
  return h;
}

std::uint64_t NowUnixSec() noexcept
{
  return static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count());
}
} // namespace

int ChunkDiskCache::FloorDiv8(int v) noexcept
{
  return (v >= 0) ? (v / 8) : ((v - 7) / 8);
}

int ChunkDiskCache::SlotIndex(int cx, int cz) noexcept
{
  const int lx = ((cx % 8) + 8) % 8;
  const int lz = ((cz % 8) + 8) % 8;
  return lz * 8 + lx;
}

size_t ChunkDiskCache::StripeIndex(int lod, int rx, int rz) noexcept
{
  std::uint64_t h = static_cast<std::uint64_t>(lod) * 0x9e3779b97f4a7c15ULL;
  h ^= static_cast<std::uint64_t>(static_cast<std::uint32_t>(rx)) * 0xbf58476d1ce4e5b9ULL;
  h ^= static_cast<std::uint64_t>(static_cast<std::uint32_t>(rz)) * 0x94d049bb133111ebULL;
  return static_cast<size_t>(h & 31ULL);
}

std::filesystem::path ChunkDiskCache::RegionPath(const std::filesystem::path& base, int lod, int rx, int rz) const
{
  return base / ("lod" + std::to_string(lod) + "_r" + std::to_string(rx) + "_" + std::to_string(rz) + ".drc");
}

void ChunkDiskCache::Configure(const std::filesystem::path& dir, std::uint64_t maxBytes)
{
  std::lock_guard<std::mutex> lk(cfgMutex_);
  dir_ = dir;
  maxBytes_ = std::max<std::uint64_t>(maxBytes, 4ULL * 1024 * 1024);
  if (dir_.empty())
  {
    enabled_.store(false);
    bytesOnDisk_.store(0);
    return;
  }
  std::error_code ec;
  std::filesystem::create_directories(dir_, ec);
  if (ec)
  {
    enabled_.store(false);
    return;
  }
  std::uint64_t total = 0;
  for (const auto& ent : std::filesystem::directory_iterator(dir_, ec))
  {
    if (ent.is_regular_file() && ent.path().extension() == ".drc")
      total += static_cast<std::uint64_t>(ent.file_size(ec));
  }
  bytesOnDisk_.store(total);
  hits_.store(0);
  misses_.store(0);
  writes_.store(0);
  enabled_.store(true);
}

void ChunkDiskCache::Disable()
{
  std::lock_guard<std::mutex> lk(cfgMutex_);
  enabled_.store(false);
}

bool ChunkDiskCache::IsEnabled() const
{
  return enabled_.load();
}

bool ChunkDiskCache::TryRead(int lod, int cx, int cz, std::uint64_t keyHash, std::uint64_t contentHash, std::vector<std::uint8_t>& outBlob)
{
  if (!enabled_.load())
    return false;
  std::filesystem::path base;
  {
    std::lock_guard<std::mutex> lk(cfgMutex_);
    if (!enabled_.load() || dir_.empty())
      return false;
    base = dir_;
  }

  const int rx = FloorDiv8(cx);
  const int rz = FloorDiv8(cz);
  const int slotIdx = SlotIndex(cx, cz);
  const auto path = RegionPath(base, lod, rx, rz);

  std::lock_guard<std::mutex> slk(stripes_[StripeIndex(lod, rx, rz)]);
  std::ifstream in(path, std::ios::binary);
  if (!in)
  {
    misses_.fetch_add(1);
    return false;
  }
  RegionHeader hdr{};
  in.read(reinterpret_cast<char*>(&hdr), sizeof(hdr));
  if (!in || std::memcmp(hdr.magic, kRegionMagic, sizeof(kRegionMagic)) != 0 || hdr.version != kRegionVersion)
  {
    misses_.fetch_add(1);
    return false;
  }
  const auto& slot = hdr.slots[static_cast<size_t>(slotIdx)];
  if (slot.byteSize == 0 || slot.offset < sizeof(RegionHeader) || slot.keyHash != keyHash || slot.contentHash != contentHash)
  {
    misses_.fetch_add(1);
    return false;
  }
  outBlob.resize(slot.byteSize);
  in.seekg(static_cast<std::streamoff>(slot.offset), std::ios::beg);
  in.read(reinterpret_cast<char*>(outBlob.data()), static_cast<std::streamsize>(slot.byteSize));
  if (!in || HashFnv1a64(outBlob.data(), outBlob.size()) != slot.checksum64)
  {
    outBlob.clear();
    misses_.fetch_add(1);
    return false;
  }
  hits_.fetch_add(1);
  return true;
}

bool ChunkDiskCache::Write(int lod, int cx, int cz, std::uint64_t keyHash, std::uint64_t contentHash, const void* data, size_t size)
{
  if (!enabled_.load() || !data || size == 0 || size > 16ULL * 1024 * 1024)
    return false;
  std::filesystem::path base;
  std::uint64_t maxBytes = 0;
  {
    std::lock_guard<std::mutex> lk(cfgMutex_);
    if (!enabled_.load() || dir_.empty())
      return false;
    base = dir_;
    maxBytes = maxBytes_;
  }

  const int rx = FloorDiv8(cx);
  const int rz = FloorDiv8(cz);
  const int slotIdx = SlotIndex(cx, cz);
  const auto path = RegionPath(base, lod, rx, rz);
  const std::uint64_t checksum = HashFnv1a64(data, size);
  const std::uint64_t touch = NowUnixSec();

  std::lock_guard<std::mutex> slk(stripes_[StripeIndex(lod, rx, rz)]);
  std::uint64_t oldFileSize = 0;
  RegionHeader hdr{};
  std::memcpy(hdr.magic, kRegionMagic, sizeof(kRegionMagic));
  hdr.version = kRegionVersion;

  std::error_code ec;
  bool exists = std::filesystem::exists(path, ec);
  if (exists)
    oldFileSize = static_cast<std::uint64_t>(std::filesystem::file_size(path, ec));

  std::fstream fs;
  if (exists && oldFileSize >= sizeof(RegionHeader))
  {
    fs.open(path, std::ios::in | std::ios::out | std::ios::binary);
    if (fs)
    {
      RegionHeader diskHdr{};
      fs.read(reinterpret_cast<char*>(&diskHdr), sizeof(diskHdr));
      if (fs && std::memcmp(diskHdr.magic, kRegionMagic, sizeof(kRegionMagic)) == 0 && diskHdr.version == kRegionVersion)
      {
        hdr = diskHdr;
      }
      else
      {
        fs.close();
        exists = false;
      }
    }
    else
    {
      exists = false;
    }
  }
  else
  {
    exists = false;
  }

  if (!exists)
  {
    oldFileSize = 0;
    fs.open(path, std::ios::out | std::ios::binary | std::ios::trunc);
    if (!fs)
      return false;
    fs.write(reinterpret_cast<const char*>(&hdr), sizeof(hdr));
    fs.flush();
    fs.close();
    fs.open(path, std::ios::in | std::ios::out | std::ios::binary);
    if (!fs)
      return false;
  }

  auto& slot = hdr.slots[static_cast<size_t>(slotIdx)];
  std::uint32_t writeOff = 0;
  if (slot.offset >= sizeof(RegionHeader) && size <= slot.byteSize)
  {
    writeOff = slot.offset;
  }
  else
  {
    fs.seekp(0, std::ios::end);
    const auto endPos = fs.tellp();
    if (endPos < static_cast<std::streamoff>(sizeof(RegionHeader)))
      writeOff = static_cast<std::uint32_t>(sizeof(RegionHeader));
    else
      writeOff = static_cast<std::uint32_t>(endPos);
  }

  fs.seekp(static_cast<std::streamoff>(writeOff), std::ios::beg);
  fs.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));

  slot.keyHash = keyHash;
  slot.contentHash = contentHash;
  slot.offset = writeOff;
  slot.byteSize = static_cast<std::uint32_t>(size);
  slot.checksum64 = checksum;
  slot.lastTouchSec = touch;

  fs.seekp(0, std::ios::beg);
  fs.write(reinterpret_cast<const char*>(&hdr), sizeof(hdr));
  fs.flush();
  fs.close();

  const std::uint64_t newFileSize = static_cast<std::uint64_t>(std::filesystem::file_size(path, ec));
  if (newFileSize > oldFileSize)
    bytesOnDisk_.fetch_add(newFileSize - oldFileSize);
  writes_.fetch_add(1);

  if (bytesOnDisk_.load() > maxBytes)
    PruneIfOverBudget(base, maxBytes);
  return true;
}

void ChunkDiskCache::PruneIfOverBudget(const std::filesystem::path& base, std::uint64_t maxBytes)
{
  std::error_code ec;
  struct FileInfo
  {
    std::filesystem::path path;
    std::filesystem::file_time_type mtime;
    std::uint64_t size = 0;
  };
  std::vector<FileInfo> files;
  std::uint64_t total = 0;
  for (const auto& ent : std::filesystem::directory_iterator(base, ec))
  {
    if (!ent.is_regular_file() || ent.path().extension() != ".drc")
      continue;
    const auto sz = static_cast<std::uint64_t>(ent.file_size(ec));
    files.push_back({ ent.path(), ent.last_write_time(ec), sz });
    total += sz;
  }
  if (total <= maxBytes)
  {
    bytesOnDisk_.store(total);
    return;
  }
  std::sort(files.begin(), files.end(), [](const FileInfo& a, const FileInfo& b) { return a.mtime < b.mtime; });
  const std::uint64_t target = (maxBytes * 4) / 5;
  for (const auto& f : files)
  {
    if (total <= target)
      break;
    if (std::filesystem::remove(f.path, ec))
      total = (total > f.size) ? (total - f.size) : 0;
  }
  bytesOnDisk_.store(total);
}

void ChunkDiskCache::Clear()
{
  std::lock_guard<std::mutex> lk(cfgMutex_);
  if (dir_.empty())
    return;
  std::error_code ec;
  for (const auto& ent : std::filesystem::directory_iterator(dir_, ec))
  {
    if (ent.is_regular_file() && ent.path().extension() == ".drc")
      std::filesystem::remove(ent.path(), ec);
  }
  bytesOnDisk_.store(0);
  hits_.store(0);
  misses_.store(0);
  writes_.store(0);
}

ChunkDiskCacheStats ChunkDiskCache::GetStats() const
{
  ChunkDiskCacheStats st{};
  st.hits = hits_.load();
  st.misses = misses_.load();
  st.writes = writes_.load();
  st.bytesOnDisk = bytesOnDisk_.load();
  st.enabled = enabled_.load();
  return st;
}
} // namespace Derivia::WorldGen
