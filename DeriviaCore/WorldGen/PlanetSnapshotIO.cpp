#include "PlanetSnapshotIO.hpp"

#include <cstring>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <vector>

namespace Derivia::WorldGen
{
namespace
{
constexpr char kPlanetMagic[8] = { 'D', 'R', 'V', 'P', 'L', 'N', 'T', '1' };
constexpr std::uint32_t kPlanetSchemaVersion = 4;
constexpr std::uint32_t kMaxVecLen = 16u * 1024u * 1024u;
constexpr std::uint32_t kMaxStrLen = 8u * 1024u * 1024u;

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

class BinWriter
{
public:
  BinWriter() { buf_.reserve(256 * 1024); }

  void Bytes(const void* data, size_t n)
  {
    const auto* p = static_cast<const std::uint8_t*>(data);
    buf_.insert(buf_.end(), p, p + n);
  }
  template <typename T>
  void Pod(const T& v)
  {
    Bytes(&v, sizeof(T));
  }
  void Bool(bool v)
  {
    const std::uint8_t b = v ? 1u : 0u;
    Pod(b);
  }
  void U32(std::uint32_t v) { Pod(v); }
  void I32(std::int32_t v) { Pod(v); }
  void U64(std::uint64_t v) { Pod(v); }
  void F32(float v) { Pod(v); }
  void F64(double v) { Pod(v); }
  void Vec3(const Math::Vec& v)
  {
    F64(v.x());
    F64(v.y());
    F64(v.z());
  }
  void Str(const std::string& s)
  {
    if (s.size() > kMaxStrLen)
      throw std::runtime_error("String too large for planet snapshot");
    U32(static_cast<std::uint32_t>(s.size()));
    if (!s.empty())
      Bytes(s.data(), s.size());
  }
  void F64Vec(const std::vector<double>& v)
  {
    U32(static_cast<std::uint32_t>(v.size()));
    if (!v.empty())
      Bytes(v.data(), v.size() * sizeof(double));
  }
  void F32Vec(const std::vector<float>& v)
  {
    U32(static_cast<std::uint32_t>(v.size()));
    if (!v.empty())
      Bytes(v.data(), v.size() * sizeof(float));
  }
  void I32Vec(const std::vector<int>& v)
  {
    U32(static_cast<std::uint32_t>(v.size()));
    if (!v.empty())
      Bytes(v.data(), v.size() * sizeof(int));
  }
  void U8Vec(const std::vector<std::uint8_t>& v)
  {
    U32(static_cast<std::uint32_t>(v.size()));
    if (!v.empty())
      Bytes(v.data(), v.size());
  }
  void StrVec(const std::vector<std::string>& v)
  {
    U32(static_cast<std::uint32_t>(v.size()));
    for (const auto& s : v)
      Str(s);
  }
  const std::vector<std::uint8_t>& Data() const { return buf_; }

private:
  std::vector<std::uint8_t> buf_;
};

class BinReader
{
public:
  BinReader(const std::uint8_t* data, size_t size)
    : data_(data)
    , size_(size)
  {
  }

  void Bytes(void* dst, size_t n)
  {
    if (pos_ + n > size_)
      throw std::runtime_error("Unexpected EOF in planet snapshot");
    if (n > 0)
      std::memcpy(dst, data_ + pos_, n);
    pos_ += n;
  }
  template <typename T>
  T Pod()
  {
    T v{};
    Bytes(&v, sizeof(T));
    return v;
  }
  bool Bool() { return Pod<std::uint8_t>() != 0u; }
  std::uint32_t U32() { return Pod<std::uint32_t>(); }
  std::int32_t I32() { return Pod<std::int32_t>(); }
  std::uint64_t U64() { return Pod<std::uint64_t>(); }
  float F32() { return Pod<float>(); }
  double F64() { return Pod<double>(); }
  Math::Vec Vec3()
  {
    const double x = F64();
    const double y = F64();
    const double z = F64();
    return Math::Vec{ x, y, z };
  }
  std::string Str()
  {
    const std::uint32_t len = U32();
    if (len > kMaxStrLen)
      throw std::runtime_error("Invalid string length in planet snapshot");
    std::string s(len, '\0');
    if (len > 0)
      Bytes(s.data(), len);
    return s;
  }
  std::vector<double> F64Vec()
  {
    const std::uint32_t n = U32();
    if (n > kMaxVecLen)
      throw std::runtime_error("Invalid vector length in planet snapshot");
    std::vector<double> v(n);
    if (n > 0)
      Bytes(v.data(), static_cast<size_t>(n) * sizeof(double));
    return v;
  }
  std::vector<float> F32Vec()
  {
    const std::uint32_t n = U32();
    if (n > kMaxVecLen)
      throw std::runtime_error("Invalid vector length in planet snapshot");
    std::vector<float> v(n);
    if (n > 0)
      Bytes(v.data(), static_cast<size_t>(n) * sizeof(float));
    return v;
  }
  std::vector<int> I32Vec()
  {
    const std::uint32_t n = U32();
    if (n > kMaxVecLen)
      throw std::runtime_error("Invalid vector length in planet snapshot");
    std::vector<int> v(n);
    if (n > 0)
      Bytes(v.data(), static_cast<size_t>(n) * sizeof(int));
    return v;
  }
  std::vector<std::uint8_t> U8Vec()
  {
    const std::uint32_t n = U32();
    if (n > kMaxVecLen)
      throw std::runtime_error("Invalid vector length in planet snapshot");
    std::vector<std::uint8_t> v(n);
    if (n > 0)
      Bytes(v.data(), static_cast<size_t>(n));
    return v;
  }
  std::vector<std::string> StrVec()
  {
    const std::uint32_t n = U32();
    if (n > kMaxVecLen)
      throw std::runtime_error("Invalid vector length in planet snapshot");
    std::vector<std::string> v;
    v.reserve(n);
    for (std::uint32_t i = 0; i < n; ++i)
      v.push_back(Str());
    return v;
  }
  size_t Remaining() const { return size_ - pos_; }

private:
  const std::uint8_t* data_ = nullptr;
  size_t size_ = 0;
  size_t pos_ = 0;
};

void WriteLayers(BinWriter& w, const std::vector<Geo::Layer>& layers)
{
  w.U32(static_cast<std::uint32_t>(layers.size()));
  for (const auto& l : layers)
  {
    w.F64(l.depositedMyr);
    w.Vec3(l.kg);
    w.U64(l.origin);
    const std::uint32_t en = static_cast<std::uint32_t>(l.elements.size());
    w.U32(en);
    if (en > 0)
      w.Bytes(l.elements.data(), static_cast<size_t>(en) * sizeof(double));
  }
}

void ReadLayers(BinReader& r, std::vector<Geo::Layer>& layers)
{
  const std::uint32_t n = r.U32();
  if (n > kMaxVecLen)
    throw std::runtime_error("Invalid layer count in planet snapshot");
  layers.resize(n);
  for (std::uint32_t i = 0; i < n; ++i)
  {
    auto& l = layers[i];
    l.depositedMyr = r.F64();
    l.kg = r.Vec3();
    l.origin = r.U64();
    const std::uint32_t en = r.U32();
    if (en > 4096u)
      throw std::runtime_error("Invalid element vector length in planet snapshot");
    if (en > 0)
    {
      l.elements.resize(en);
      r.Bytes(l.elements.data(), static_cast<size_t>(en) * sizeof(double));
    }
    else
    {
      l.elements.resize(0);
    }
  }
}

void WriteOrbit(BinWriter& w, const Geo::OrbitalState& o)
{
  w.F64(o.timeYears);
  w.Vec3(o.positionAU);
  w.Vec3(o.velocityAUYr);
  w.F64(o.muAU3Yr2);
  w.F64(o.meanObliquityDeg);
  w.F64(o.obliquityAmpDeg);
  w.F64(o.obliquityPeriodYr);
  w.F64(o.precessionPeriodYr);
  w.F64(o.moonPhaseRad);
  w.F64(o.moonPeriodDays);
  w.F64(o.solarConstantWM2);
}

void ReadOrbit(BinReader& r, Geo::OrbitalState& o)
{
  o.timeYears = r.F64();
  o.positionAU = r.Vec3();
  o.velocityAUYr = r.Vec3();
  o.muAU3Yr2 = r.F64();
  o.meanObliquityDeg = r.F64();
  o.obliquityAmpDeg = r.F64();
  o.obliquityPeriodYr = r.F64();
  o.precessionPeriodYr = r.F64();
  o.moonPhaseRad = r.F64();
  o.moonPeriodDays = r.F64();
  o.solarConstantWM2 = r.F64();
}

void WriteRiverVec(BinWriter& w, const std::vector<RiverLink>& vec)
{
  w.U32(static_cast<std::uint32_t>(vec.size()));
  for (const auto& rv : vec)
  {
    w.I32(rv.fromCell);
    w.I32(rv.toCell);
    w.F64(rv.discharge);
    w.I32(rv.strahlerOrder);
    w.I32(rv.prevCell);
    w.I32(rv.nextCell);
    w.Bool(rv.isDeltaMouth);
    w.Bool(rv.isHeadwater);
    w.F64(rv.elevFromM);
    w.F64(rv.elevToM);
  }
}

void ReadRiverVec(BinReader& r, std::vector<RiverLink>& vec)
{
  const std::uint32_t n = r.U32();
  if (n > kMaxVecLen)
    throw std::runtime_error("Invalid river count in planet snapshot");
  vec.resize(n);
  for (std::uint32_t i = 0; i < n; ++i)
  {
    auto& rv = vec[i];
    rv.fromCell = r.I32();
    rv.toCell = r.I32();
    rv.discharge = r.F64();
    rv.strahlerOrder = r.I32();
    rv.prevCell = r.I32();
    rv.nextCell = r.I32();
    rv.isDeltaMouth = r.Bool();
    rv.isHeadwater = r.Bool();
    rv.elevFromM = r.F64();
    rv.elevToM = r.F64();
  }
}

void WriteIndexVec(BinWriter& w, const std::vector<std::vector<int>>& idx)
{
  w.U32(static_cast<std::uint32_t>(idx.size()));
  for (const auto& row : idx)
    w.I32Vec(row);
}

void ReadIndexVec(BinReader& r, std::vector<std::vector<int>>& idx)
{
  const std::uint32_t n = r.U32();
  if (n > kMaxVecLen)
    throw std::runtime_error("Invalid index table count in planet snapshot");
  idx.resize(n);
  for (std::uint32_t i = 0; i < n; ++i)
    idx[i] = r.I32Vec();
}
} // namespace

bool SavePlanetSnapshotFile(const std::filesystem::path& path, const PlanetSnapshotArchive& a, std::string* errorOut)
{
  try
  {
    BinWriter w;
    w.Bytes(kPlanetMagic, sizeof(kPlanetMagic));
    w.U32(kPlanetSchemaVersion);

    // Header metadata
    w.I32(a.subdivision);
    w.U64(a.seed);
    w.F64(a.radiusMeters);
    w.F64(a.generationMs);
    w.Bool(a.hasEras);
    w.I32(a.capitalCell);
    w.Str(a.capitalName);
    w.Str(a.overrideJson);
    w.F64(a.tempOffsetC);
    w.F64(a.precipScale);
    w.Str(a.worldgenContentHash);
    w.F64(a.horizontalScale);
    w.F64(a.verticalScale);

    // Geo::State
    w.F64(a.geoState.timeMyr);
    w.U64(a.geoState.nextId);
    w.U32(static_cast<std::uint32_t>(a.geoState.omega.size()));
    for (const auto& om : a.geoState.omega)
      w.Vec3(om);
    w.U32(static_cast<std::uint32_t>(a.geoState.parcels.size()));
    for (const auto& p : a.geoState.parcels)
    {
      w.I32(p.plate);
      w.Vec3(p.normal);
      WriteLayers(w, p.layers);
      WriteLayers(w, p.mantle);
      WriteLayers(w, p.melt);
      WriteLayers(w, p.fluid);
    }

    // Geo::PlanetarySurface
    const auto& s = a.surface;
    w.F64(s.timeMyr);
    w.F64(s.seaLevelMeters);
    w.F64(s.oceanVolumeM3);
    w.F64(s.iceVolumeM3);
    w.F64(s.landFraction);
    w.F64(s.meanLandElevationMeters);
    w.F64(s.meanOceanDepthMeters);
    w.F64(s.meanPrecipitationMetersYr);
    w.F64(s.hypsometry.landFraction);
    w.F64(s.hypsometry.shelfFraction);
    w.F64(s.hypsometry.abyssalFraction);
    w.F64(s.hypsometry.continentalModeMeters);
    w.F64(s.hypsometry.oceanicModeMeters);
    w.F64(s.hypsometry.bimodalSeparationMeters);
    w.F64(s.hypsometry.minElevationMeters);
    w.F64(s.hypsometry.maxElevationMeters);
    w.U32(static_cast<std::uint32_t>(s.cells.size()));
    for (const auto& c : s.cells)
    {
      w.F64(c.airLoadedElevationMeters);
      w.F64(c.elevationMeters);
      w.F64(c.waterDepthMeters);
      w.F64(c.thermalSubsidenceMeters);
      w.F64(c.crustalAgeMyr);
      w.F64(c.oceanFraction);
      w.F64(c.radiativeTempC);
      w.F64(c.temperatureC);
      w.F64(c.temperatureAnomalyC);
      w.Vec3(c.surfaceWindMS);
      w.Vec3(c.upperWindMS);
      w.F64(c.verticalWindMS);
      w.F64(c.oceanStreamfunction);
      w.Vec3(c.oceanCurrentMS);
      w.F64(c.precipitationMetersYr);
      w.F64(c.iceThicknessMeters);
      w.F64(c.filledElevationMeters);
      w.F64(c.lakeDepthMeters);
      w.I32(c.downstreamCell);
      w.F64(c.drainageAreaM2);
      w.F64(c.dischargeM3S);
      w.F64(c.surfacePressureHPa);
      w.I32(c.plateId);
      w.F64(c.convergentStrength);
      w.F64(c.divergentStrength);
      w.F64(c.transformStrength);
      w.F64(c.trenchStrength);
      w.F64(c.passiveMarginScore);
      w.Vec3(c.tectonicStrikeDir);
      w.Vec3(c.tectonicMotionDir);
    }

    // Biosphere + Civilization when hasEras
    if (a.hasEras)
    {
      const auto& b = a.biosphere;
      w.F64(b.elapsedKyr);
      WriteOrbit(w, b.finalOrbit);
      w.Str(b.finalRegimeState);
      w.U32(static_cast<std::uint32_t>(b.cells.size()));
      for (const auto& bc : b.cells)
      {
        w.I32(static_cast<std::int32_t>(bc.biome));
        w.F64(bc.meanTempC);
        w.F64(bc.seasonalTempAmpC);
        w.F64(bc.meanPrecipMYr);
        w.F64(bc.biomassKgCM2);
        w.F64(bc.nppKgCM2Yr);
        w.F64(bc.soilDepthMeters);
        w.F64(bc.vegetationCover);
        w.Str(bc.biomeId);
      }
      w.U32(static_cast<std::uint32_t>(b.events.size()));
      for (const auto& ev : b.events)
      {
        w.F64(ev.timeKyr);
        w.I32(ev.cell);
        w.I32(static_cast<std::int32_t>(ev.type));
        w.Str(ev.summary);
      }

      const auto& cv = a.civilization;
      w.F64(cv.elapsedYears);
      w.F64(cv.radiusMeters);
      w.U64(cv.seed);
      w.I32(cv.stepIndex);
      w.I32(cv.totalSteps);
      w.F64(cv.landFraction);
      w.F64(cv.settledLandFraction);
      w.F64Vec(cv.habitability);
      w.F64Vec(cv.mineralRichness);
      w.I32Vec(cv.ownerFaction);
      w.U32(static_cast<std::uint32_t>(cv.settlements.size()));
      for (const auto& st : cv.settlements)
      {
        w.I32(st.id);
        w.I32(st.cell);
        w.I32(st.factionId);
        w.I32(st.tier);
        w.Str(st.name);
        w.I32(static_cast<std::int32_t>(st.archetype));
        w.F64(st.population);
        w.F64(st.wealth);
        w.Bool(st.coastal);
        w.Str(st.archetypeId);
      }
      w.U32(static_cast<std::uint32_t>(cv.roads.size()));
      for (const auto& rd : cv.roads)
      {
        w.I32(rd.fromCell);
        w.I32(rd.toCell);
        w.I32(rd.factionId);
        w.Bool(rd.maritime);
        w.F64(rd.traffic);
      }
      w.U32(static_cast<std::uint32_t>(cv.factions.size()));
      for (const auto& fc : cv.factions)
      {
        w.I32(fc.id);
        w.Str(fc.name);
        w.I32(static_cast<std::int32_t>(fc.archetype));
        w.I32(static_cast<std::int32_t>(fc.era));
        w.I32(fc.capitalCell);
        w.F64(fc.treasury);
        w.F64(fc.totalPopulation);
        w.F64(fc.cultureScore);
        w.Str(fc.archetypeId);
        w.Str(fc.eraId);
        w.I32(static_cast<std::int32_t>(fc.scale));
        w.Str(fc.scaleId);
        w.F64(fc.traits.expansionism);
        w.F64(fc.traits.mercantilism);
        w.F64(fc.traits.militarism);
        w.F64(fc.traits.scientificCuriosity);
        w.F64(fc.traits.maritimeAffinity);
        w.F64(fc.traits.agrarianFocus);
        w.F64(fc.controlRadiusRad);
        w.F64(fc.maritimeRangeRad);
        w.I32(fc.exploredCount);
        w.I32(fc.detailedCount);
        w.I32(fc.surveyedCount);
        w.I32(fc.rumoredCount);
        w.StrVec(fc.discoveredTechs);
      }
      w.U32(static_cast<std::uint32_t>(cv.diplomacy.size()));
      for (const auto& row : cv.diplomacy)
      {
        w.U32(static_cast<std::uint32_t>(row.size()));
        for (const auto rel : row)
          w.I32(static_cast<std::int32_t>(rel));
      }
      w.U32(static_cast<std::uint32_t>(cv.artifactField.size()));
      for (const auto& af : cv.artifactField)
      {
        w.I32(af.cell);
        w.F64(af.density);
        w.F64(af.culturalDepthYears);
        w.F64(af.preservationScore);
        w.I32(af.dominantEra);
      }
      w.U32(static_cast<std::uint32_t>(cv.events.size()));
      for (const auto& ev : cv.events)
      {
        w.F64(ev.year);
        w.I32(ev.factionId);
        w.I32(ev.cell);
        w.I32(static_cast<std::int32_t>(ev.type));
        w.Str(ev.summary);
      }
      w.U8Vec(cv.maxExplorationTier);
      w.I32Vec(cv.coastalCells);
      w.F64Vec(cv.wildnessIndex);
      w.F64Vec(cv.civilizationIndex);
    }

    // PlanetDerivedData
    const auto& d = a.derived;
    WriteRiverVec(w, d.hydro.rivers);
    WriteRiverVec(w, d.hydro.terrainRivers);
    WriteIndexVec(w, d.hydro.cellRivers);
    w.I32(d.hydro.maxStrahler);
    w.I32(d.hydro.continentalTrunks);
    w.I32(d.hydro.maxChainCells);
    w.I32(d.hydro.deltaMouths);
    w.I32(d.hydro.deltaSampleCell);
    w.I32(d.hydro.trunkSampleCell);
    w.U32(static_cast<std::uint32_t>(d.hydro.orderCounts.size()));
    for (const auto& [k, v] : d.hydro.orderCounts)
    {
      w.I32(k);
      w.I32(v);
    }
    w.U32(static_cast<std::uint32_t>(d.hydro.lakes.size()));
    for (const auto& lk : d.hydro.lakes)
    {
      w.I32(lk.id);
      w.I32(lk.anchorCell);
      w.F64(lk.waterElevM);
      w.F64(lk.maxDepthM);
      w.F64(lk.areaKm2);
      w.Bool(lk.isEndorheic);
      w.I32Vec(lk.cells);
    }
    w.F64Vec(d.hydro.cellLakeSurfaceM);
    WriteIndexVec(w, d.cellRoads);

    w.F64Vec(d.topology.coastalDistNorm);
    w.F64Vec(d.topology.tpi1Ring);
    w.F64Vec(d.topology.tpi3Ring);
    w.F64Vec(d.topology.relief1Ring);
    w.F64Vec(d.topology.basinEnclosure);
    w.F64Vec(d.topology.riverOrder);
    w.F64Vec(d.topology.riverDischarge);
    w.F64Vec(d.topology.latitudeAbs);
    w.F64Vec(d.topology.rainShadow);

    w.F64Vec(d.cellWeathering);
    w.F64Vec(d.cellFePpm);
    w.F64Vec(d.cellCuPpm);
    w.F64Vec(d.cellSPpm);
    w.F64Vec(d.cellMnPpm);
    w.F64Vec(d.cellAuPpm);
    w.I32Vec(d.cellAltId);
    w.F32Vec(d.cellAltStrength);
    w.I32Vec(d.cellVeinId);
    w.F32Vec(d.cellVeinStrength);
    w.StrVec(d.cellSourceLith);
    w.I32Vec(d.cellLandformPrimary);
    w.I32Vec(d.cellLandformSecondary);
    w.F64Vec(d.cellLandformPrimaryWeight);

    w.U32(static_cast<std::uint32_t>(d.placedWonders.size()));
    for (const auto& pw : d.placedWonders)
    {
      w.Str(pw.wonderId);
      w.Str(pw.name);
      w.Str(pw.sdfStamp);
      w.Str(pw.scaleTier);
      w.I32(pw.cellId);
      w.F64(pw.elevM);
      w.F64(pw.radiusM);
      w.F64(pw.reliefM);
      w.Str(pw.biomeOverride);
      w.Bool(pw.hasSurfaceRgb);
      w.F32(pw.surfaceR);
      w.F32(pw.surfaceG);
      w.F32(pw.surfaceB);
      w.Bool(pw.hasCliffRgb);
      w.F32(pw.cliffR);
      w.F32(pw.cliffG);
      w.F32(pw.cliffB);
      w.Str(pw.poiLabel);
      w.Str(pw.reason);
      w.Vec3(pw.sphereDir);
      w.F64(pw.microTempOffsetC);
      w.F64(pw.microPrecipMult);
      w.I32(pw.wonderShaderId);
      w.Str(pw.strataSummary);
      w.F64(pw.oreDensity);
      w.StrVec(pw.orePropKinds);
      w.StrVec(pw.structureKinds);
      w.StrVec(pw.floraBoostTags);
      w.F64(pw.floraDensityMult);
      w.F64(pw.innerClearRadiusNorm);
      w.StrVec(pw.propKinds);
    }

    w.U32(static_cast<std::uint32_t>(d.placedSettlements.size()));
    for (const auto& ps : d.placedSettlements)
    {
      w.Str(ps.settlementId);
      w.Str(ps.name);
      w.Str(ps.settlementType);
      w.I32(ps.cellId);
      w.I32(ps.tier);
      w.Bool(ps.isCapital);
      w.Bool(ps.isCoastal);
      w.Vec3(ps.sphereDir);
      w.F64(ps.padRadiusM);
      w.F64(ps.blendSkirtM);
      w.F64(ps.targetPlayY);
      w.Str(ps.biomeId);
      w.Str(ps.lithologyId);
    }

    w.U32(static_cast<std::uint32_t>(d.wonderCandidateCounts.size()));
    for (const auto& [k, v] : d.wonderCandidateCounts)
    {
      w.Str(k);
      w.I32(v);
    }

    w.U32(static_cast<std::uint32_t>(d.placedEdifices.size()));
    for (const auto& ed : d.placedEdifices)
    {
      w.U32(static_cast<std::uint32_t>(ed.kind));
      w.I32(ed.cellId);
      w.U64(ed.seed);
      w.Vec3(ed.sphereDir);
      w.Vec3(ed.axisDir);
      w.F64(ed.radiusM);
      w.F64(ed.heightM);
      w.F64(ed.elongation);
      w.F64(ed.craterRatio);
      w.F64(ed.craterDepthM);
      w.F64(ed.breachAngleRad);
      w.F64(ed.breachStrength);
      w.F64(ed.ageProgress01);
      w.F64(ed.ridgeLinkWidthM);
      w.Vec3(ed.linkNextDir);
      w.Bool(ed.hasLinkNext);
      w.Bool(ed.hasCalderaLake);
      w.Bool(ed.hasCentralIsland);
    }

    w.U32(static_cast<std::uint32_t>(d.placedStructures.size()));
    for (const auto& ps : d.placedStructures)
    {
      w.Str(ps.instanceId);
      w.Str(ps.ruleId);
      w.Str(ps.name);
      w.Str(ps.nameZh);
      w.U32(static_cast<std::uint32_t>(ps.kind));
      w.Str(ps.templateId);
      w.Str(ps.regionPreset);
      w.U32(static_cast<std::uint32_t>(ps.simTier));
      w.U32(static_cast<std::uint32_t>(ps.beardifier));
      w.I32(ps.cellId);
      w.U64(ps.seed);
      w.Vec3(ps.sphereDir);
      w.F64(ps.yawRad);
      w.F64(ps.anchorPlayY);
      w.F64(ps.footprintHalfW);
      w.F64(ps.footprintHalfD);
      w.F64(ps.blendSkirtM);
      w.F64(ps.boundingRadiusM);
      w.Str(ps.biomeId);
      w.Str(ps.landformId);
      w.Str(ps.lithologyId);
      w.StrVec(ps.tags);
      w.U32(static_cast<std::uint32_t>(ps.splineControlDirs.size()));
      for (const auto& cd : ps.splineControlDirs)
        w.Vec3(cd);
      w.F64Vec(ps.splineControlPlayY);
    }

    const std::uint64_t checksum = HashFnv1a64(w.Data().data(), w.Data().size());
    if (path.has_parent_path())
      std::filesystem::create_directories(path.parent_path());
    std::filesystem::path tmp = path;
    tmp += ".tmp";
    {
      std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
      if (!out)
        throw std::runtime_error("Failed to open snapshot temp file for writing");
      out.write(reinterpret_cast<const char*>(w.Data().data()), static_cast<std::streamsize>(w.Data().size()));
      out.write(reinterpret_cast<const char*>(&checksum), sizeof(checksum));
      out.flush();
      if (!out)
        throw std::runtime_error("Failed to write snapshot temp file");
    }
    std::error_code ec;
    std::filesystem::rename(tmp, path, ec);
    if (ec)
    {
      std::filesystem::remove(path, ec);
      ec.clear();
      std::filesystem::rename(tmp, path, ec);
      if (ec)
        throw std::runtime_error("Failed to rename snapshot temp file: " + ec.message());
    }
    return true;
  }
  catch (const std::exception& e)
  {
    if (errorOut)
      *errorOut = e.what();
    return false;
  }
}

bool LoadPlanetSnapshotFile(const std::filesystem::path& path, PlanetSnapshotArchive& a, std::string* errorOut)
{
  try
  {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in)
      throw std::runtime_error("Failed to open planet snapshot file");
    const auto fileSize = static_cast<size_t>(in.tellg());
    if (fileSize < sizeof(kPlanetMagic) + sizeof(std::uint32_t) + sizeof(std::uint64_t))
      throw std::runtime_error("Planet snapshot file is truncated");
    std::vector<std::uint8_t> raw(fileSize);
    in.seekg(0, std::ios::beg);
    in.read(reinterpret_cast<char*>(raw.data()), static_cast<std::streamsize>(fileSize));
    if (!in)
      throw std::runtime_error("Failed to read planet snapshot file");

    const size_t payloadSize = fileSize - sizeof(std::uint64_t);
    std::uint64_t storedHash = 0;
    std::memcpy(&storedHash, raw.data() + payloadSize, sizeof(storedHash));
    const std::uint64_t computedHash = HashFnv1a64(raw.data(), payloadSize);
    if (storedHash != computedHash)
      throw std::runtime_error("Planet snapshot checksum mismatch (corrupted file)");

    BinReader r(raw.data(), payloadSize);
    char magic[8]{};
    r.Bytes(magic, sizeof(magic));
    if (std::memcmp(magic, kPlanetMagic, sizeof(kPlanetMagic)) != 0)
      throw std::runtime_error("Invalid planet snapshot magic header");
    const std::uint32_t ver = r.U32();
    if (ver < 1u || ver > kPlanetSchemaVersion)
      throw std::runtime_error("Unsupported planet snapshot schema version");

    a = PlanetSnapshotArchive{};
    a.subdivision = r.I32();
    a.seed = r.U64();
    a.radiusMeters = r.F64();
    a.generationMs = r.F64();
    a.hasEras = r.Bool();
    a.capitalCell = r.I32();
    a.capitalName = r.Str();
    a.overrideJson = r.Str();
    a.tempOffsetC = r.F64();
    a.precipScale = r.F64();
    a.worldgenContentHash = r.Str();
    a.horizontalScale = r.F64();
    a.verticalScale = r.F64();

    // Geo::State
    a.geoState.timeMyr = r.F64();
    a.geoState.nextId = r.U64();
    const std::uint32_t omegaN = r.U32();
    if (omegaN > kMaxVecLen)
      throw std::runtime_error("Invalid omega count");
    a.geoState.omega.resize(omegaN);
    for (std::uint32_t i = 0; i < omegaN; ++i)
      a.geoState.omega[i] = r.Vec3();
    const std::uint32_t parcelN = r.U32();
    if (parcelN > kMaxVecLen)
      throw std::runtime_error("Invalid parcel count");
    a.geoState.parcels.resize(parcelN);
    for (std::uint32_t i = 0; i < parcelN; ++i)
    {
      auto& p = a.geoState.parcels[i];
      p.plate = r.I32();
      p.normal = r.Vec3();
      ReadLayers(r, p.layers);
      ReadLayers(r, p.mantle);
      ReadLayers(r, p.melt);
      ReadLayers(r, p.fluid);
    }

    // Geo::PlanetarySurface
    auto& s = a.surface;
    s.timeMyr = r.F64();
    s.seaLevelMeters = r.F64();
    s.oceanVolumeM3 = r.F64();
    s.iceVolumeM3 = r.F64();
    s.landFraction = r.F64();
    s.meanLandElevationMeters = r.F64();
    s.meanOceanDepthMeters = r.F64();
    s.meanPrecipitationMetersYr = r.F64();
    s.hypsometry.landFraction = r.F64();
    s.hypsometry.shelfFraction = r.F64();
    s.hypsometry.abyssalFraction = r.F64();
    s.hypsometry.continentalModeMeters = r.F64();
    s.hypsometry.oceanicModeMeters = r.F64();
    s.hypsometry.bimodalSeparationMeters = r.F64();
    s.hypsometry.minElevationMeters = r.F64();
    s.hypsometry.maxElevationMeters = r.F64();
    const std::uint32_t cellN = r.U32();
    if (cellN > kMaxVecLen)
      throw std::runtime_error("Invalid surface cell count");
    s.cells.resize(cellN);
    for (std::uint32_t i = 0; i < cellN; ++i)
    {
      auto& c = s.cells[i];
      c.airLoadedElevationMeters = r.F64();
      c.elevationMeters = r.F64();
      c.waterDepthMeters = r.F64();
      c.thermalSubsidenceMeters = r.F64();
      c.crustalAgeMyr = r.F64();
      c.oceanFraction = r.F64();
      c.radiativeTempC = r.F64();
      c.temperatureC = r.F64();
      c.temperatureAnomalyC = r.F64();
      c.surfaceWindMS = r.Vec3();
      c.upperWindMS = r.Vec3();
      c.verticalWindMS = r.F64();
      c.oceanStreamfunction = r.F64();
      c.oceanCurrentMS = r.Vec3();
      c.precipitationMetersYr = r.F64();
      c.iceThicknessMeters = r.F64();
      c.filledElevationMeters = r.F64();
      c.lakeDepthMeters = r.F64();
      c.downstreamCell = r.I32();
      c.drainageAreaM2 = r.F64();
      c.dischargeM3S = r.F64();
      c.surfacePressureHPa = r.F64();
      if (ver >= 2u)
      {
        c.plateId = r.I32();
        c.convergentStrength = r.F64();
        c.divergentStrength = r.F64();
        c.transformStrength = r.F64();
        c.trenchStrength = r.F64();
        c.passiveMarginScore = r.F64();
        c.tectonicStrikeDir = r.Vec3();
        c.tectonicMotionDir = r.Vec3();
      }
    }

    if (a.hasEras)
    {
      auto& b = a.biosphere;
      b.elapsedKyr = r.F64();
      ReadOrbit(r, b.finalOrbit);
      b.finalRegimeState = r.Str();
      const std::uint32_t bcN = r.U32();
      if (bcN > kMaxVecLen)
        throw std::runtime_error("Invalid biosphere cell count");
      b.cells.resize(bcN);
      for (std::uint32_t i = 0; i < bcN; ++i)
      {
        auto& bc = b.cells[i];
        bc.biome = static_cast<Geo::BiomeClass>(r.I32());
        bc.meanTempC = r.F64();
        bc.seasonalTempAmpC = r.F64();
        bc.meanPrecipMYr = r.F64();
        bc.biomassKgCM2 = r.F64();
        bc.nppKgCM2Yr = r.F64();
        bc.soilDepthMeters = r.F64();
        bc.vegetationCover = r.F64();
        bc.biomeId = r.Str();
      }
      const std::uint32_t beN = r.U32();
      if (beN > kMaxVecLen)
        throw std::runtime_error("Invalid biosphere event count");
      b.events.resize(beN);
      for (std::uint32_t i = 0; i < beN; ++i)
      {
        auto& ev = b.events[i];
        ev.timeKyr = r.F64();
        ev.cell = r.I32();
        ev.type = static_cast<Geo::EraEventType>(r.I32());
        ev.summary = r.Str();
      }

      auto& cv = a.civilization;
      cv.elapsedYears = r.F64();
      cv.radiusMeters = r.F64();
      cv.seed = r.U64();
      cv.stepIndex = r.I32();
      cv.totalSteps = r.I32();
      cv.landFraction = r.F64();
      cv.settledLandFraction = r.F64();
      cv.habitability = r.F64Vec();
      cv.mineralRichness = r.F64Vec();
      cv.ownerFaction = r.I32Vec();
      const std::uint32_t stN = r.U32();
      if (stN > kMaxVecLen)
        throw std::runtime_error("Invalid settlement count");
      cv.settlements.resize(stN);
      for (std::uint32_t i = 0; i < stN; ++i)
      {
        auto& st = cv.settlements[i];
        st.id = r.I32();
        st.cell = r.I32();
        st.factionId = r.I32();
        st.tier = r.I32();
        st.name = r.Str();
        st.archetype = static_cast<Geo::CivArchetype>(r.I32());
        st.population = r.F64();
        st.wealth = r.F64();
        st.coastal = r.Bool();
        st.archetypeId = r.Str();
      }
      const std::uint32_t rdN = r.U32();
      if (rdN > kMaxVecLen)
        throw std::runtime_error("Invalid road count");
      cv.roads.resize(rdN);
      for (std::uint32_t i = 0; i < rdN; ++i)
      {
        auto& rd = cv.roads[i];
        rd.fromCell = r.I32();
        rd.toCell = r.I32();
        rd.factionId = r.I32();
        rd.maritime = r.Bool();
        rd.traffic = r.F64();
      }
      const std::uint32_t fcN = r.U32();
      if (fcN > kMaxVecLen)
        throw std::runtime_error("Invalid faction count");
      cv.factions.resize(fcN);
      for (std::uint32_t i = 0; i < fcN; ++i)
      {
        auto& fc = cv.factions[i];
        fc.id = r.I32();
        fc.name = r.Str();
        fc.archetype = static_cast<Geo::CivArchetype>(r.I32());
        fc.era = static_cast<Geo::TechEra>(r.I32());
        fc.capitalCell = r.I32();
        fc.treasury = r.F64();
        fc.totalPopulation = r.F64();
        fc.cultureScore = r.F64();
        fc.archetypeId = r.Str();
        fc.eraId = r.Str();
        fc.scale = static_cast<Geo::PolityScale>(r.I32());
        fc.scaleId = r.Str();
        fc.traits.expansionism = r.F64();
        fc.traits.mercantilism = r.F64();
        fc.traits.militarism = r.F64();
        fc.traits.scientificCuriosity = r.F64();
        fc.traits.maritimeAffinity = r.F64();
        fc.traits.agrarianFocus = r.F64();
        fc.controlRadiusRad = r.F64();
        fc.maritimeRangeRad = r.F64();
        fc.exploredCount = r.I32();
        fc.detailedCount = r.I32();
        fc.surveyedCount = r.I32();
        fc.rumoredCount = r.I32();
        fc.discoveredTechs = r.StrVec();
      }
      const std::uint32_t dipN = r.U32();
      if (dipN > 4096u)
        throw std::runtime_error("Invalid diplomacy matrix size");
      cv.diplomacy.resize(dipN);
      for (std::uint32_t i = 0; i < dipN; ++i)
      {
        const std::uint32_t colN = r.U32();
        if (colN > 4096u)
          throw std::runtime_error("Invalid diplomacy row size");
        cv.diplomacy[i].resize(colN);
        for (std::uint32_t j = 0; j < colN; ++j)
          cv.diplomacy[i][j] = static_cast<Geo::DiplomacyRelation>(r.I32());
      }
      const std::uint32_t afN = r.U32();
      if (afN > kMaxVecLen)
        throw std::runtime_error("Invalid artifact field count");
      cv.artifactField.resize(afN);
      for (std::uint32_t i = 0; i < afN; ++i)
      {
        auto& af = cv.artifactField[i];
        af.cell = r.I32();
        af.density = r.F64();
        af.culturalDepthYears = r.F64();
        af.preservationScore = r.F64();
        af.dominantEra = r.I32();
      }
      const std::uint32_t ceN = r.U32();
      if (ceN > kMaxVecLen)
        throw std::runtime_error("Invalid civ event count");
      cv.events.resize(ceN);
      for (std::uint32_t i = 0; i < ceN; ++i)
      {
        auto& ev = cv.events[i];
        ev.year = r.F64();
        ev.factionId = r.I32();
        ev.cell = r.I32();
        ev.type = static_cast<Geo::CivEventType>(r.I32());
        ev.summary = r.Str();
      }
      cv.maxExplorationTier = r.U8Vec();
      cv.coastalCells = r.I32Vec();
      cv.wildnessIndex = r.F64Vec();
      cv.civilizationIndex = r.F64Vec();
    }

    auto& d = a.derived;
    ReadRiverVec(r, d.hydro.rivers);
    ReadRiverVec(r, d.hydro.terrainRivers);
    ReadIndexVec(r, d.hydro.cellRivers);
    d.hydro.maxStrahler = r.I32();
    d.hydro.continentalTrunks = r.I32();
    d.hydro.maxChainCells = r.I32();
    d.hydro.deltaMouths = r.I32();
    d.hydro.deltaSampleCell = r.I32();
    d.hydro.trunkSampleCell = r.I32();
    const std::uint32_t ocN = r.U32();
    if (ocN > 1024u)
      throw std::runtime_error("Invalid river order histogram size");
    for (std::uint32_t i = 0; i < ocN; ++i)
    {
      const int k = r.I32();
      const int v = r.I32();
      d.hydro.orderCounts[k] = v;
    }
    if (ver >= 2u)
    {
      const std::uint32_t lkN = r.U32();
      if (lkN > kMaxVecLen)
        throw std::runtime_error("Invalid lake count");
      d.hydro.lakes.resize(lkN);
      for (std::uint32_t i = 0; i < lkN; ++i)
      {
        auto& lk = d.hydro.lakes[i];
        lk.id = r.I32();
        lk.anchorCell = r.I32();
        lk.waterElevM = r.F64();
        lk.maxDepthM = r.F64();
        lk.areaKm2 = r.F64();
        lk.isEndorheic = r.Bool();
        lk.cells = r.I32Vec();
      }
      d.hydro.cellLakeSurfaceM = r.F64Vec();
    }
    ReadIndexVec(r, d.cellRoads);

    d.topology.coastalDistNorm = r.F64Vec();
    d.topology.tpi1Ring = r.F64Vec();
    d.topology.tpi3Ring = r.F64Vec();
    d.topology.relief1Ring = r.F64Vec();
    d.topology.basinEnclosure = r.F64Vec();
    d.topology.riverOrder = r.F64Vec();
    d.topology.riverDischarge = r.F64Vec();
    d.topology.latitudeAbs = r.F64Vec();
    d.topology.rainShadow = r.F64Vec();

    d.cellWeathering = r.F64Vec();
    d.cellFePpm = r.F64Vec();
    d.cellCuPpm = r.F64Vec();
    d.cellSPpm = r.F64Vec();
    d.cellMnPpm = r.F64Vec();
    d.cellAuPpm = r.F64Vec();
    d.cellAltId = r.I32Vec();
    d.cellAltStrength = r.F32Vec();
    d.cellVeinId = r.I32Vec();
    d.cellVeinStrength = r.F32Vec();
    d.cellSourceLith = r.StrVec();
    d.cellLandformPrimary = r.I32Vec();
    d.cellLandformSecondary = r.I32Vec();
    d.cellLandformPrimaryWeight = r.F64Vec();

    const std::uint32_t pwN = r.U32();
    if (pwN > kMaxVecLen)
      throw std::runtime_error("Invalid placed wonder count");
    d.placedWonders.resize(pwN);
    for (std::uint32_t i = 0; i < pwN; ++i)
    {
      auto& pw = d.placedWonders[i];
      pw.wonderId = r.Str();
      pw.name = r.Str();
      pw.sdfStamp = r.Str();
      pw.scaleTier = r.Str();
      pw.cellId = r.I32();
      pw.elevM = r.F64();
      pw.radiusM = r.F64();
      pw.reliefM = r.F64();
      pw.biomeOverride = r.Str();
      pw.hasSurfaceRgb = r.Bool();
      pw.surfaceR = r.F32();
      pw.surfaceG = r.F32();
      pw.surfaceB = r.F32();
      pw.hasCliffRgb = r.Bool();
      pw.cliffR = r.F32();
      pw.cliffG = r.F32();
      pw.cliffB = r.F32();
      pw.poiLabel = r.Str();
      pw.reason = r.Str();
      pw.sphereDir = r.Vec3();
      pw.microTempOffsetC = r.F64();
      pw.microPrecipMult = r.F64();
      pw.wonderShaderId = r.I32();
      pw.strataSummary = r.Str();
      pw.oreDensity = r.F64();
      pw.orePropKinds = r.StrVec();
      pw.structureKinds = r.StrVec();
      pw.floraBoostTags = r.StrVec();
      pw.floraDensityMult = r.F64();
      pw.innerClearRadiusNorm = r.F64();
      pw.propKinds = r.StrVec();
    }

    const std::uint32_t psN = r.U32();
    if (psN > kMaxVecLen)
      throw std::runtime_error("Invalid placed settlement count");
    d.placedSettlements.resize(psN);
    for (std::uint32_t i = 0; i < psN; ++i)
    {
      auto& ps = d.placedSettlements[i];
      ps.settlementId = r.Str();
      ps.name = r.Str();
      ps.settlementType = r.Str();
      ps.cellId = r.I32();
      ps.tier = r.I32();
      ps.isCapital = r.Bool();
      ps.isCoastal = r.Bool();
      ps.sphereDir = r.Vec3();
      ps.padRadiusM = r.F64();
      ps.blendSkirtM = r.F64();
      ps.targetPlayY = r.F64();
      ps.biomeId = r.Str();
      ps.lithologyId = r.Str();
    }

    const std::uint32_t wcN = r.U32();
    if (wcN > 4096u)
      throw std::runtime_error("Invalid wonder candidate map size");
    for (std::uint32_t i = 0; i < wcN; ++i)
    {
      auto k = r.Str();
      const int v = r.I32();
      d.wonderCandidateCounts[std::move(k)] = v;
    }

    if (ver >= 3u)
    {
      const std::uint32_t edN = r.U32();
      if (edN > kMaxVecLen)
        throw std::runtime_error("Invalid placed edifice count");
      d.placedEdifices.resize(edN);
      for (std::uint32_t i = 0; i < edN; ++i)
      {
        auto& ed = d.placedEdifices[i];
        ed.kind = static_cast<GeoEdificeKind>(r.U32());
        ed.cellId = r.I32();
        ed.seed = r.U64();
        ed.sphereDir = r.Vec3();
        ed.axisDir = r.Vec3();
        ed.radiusM = r.F64();
        ed.heightM = r.F64();
        ed.elongation = r.F64();
        ed.craterRatio = r.F64();
        ed.craterDepthM = r.F64();
        ed.breachAngleRad = r.F64();
        ed.breachStrength = r.F64();
        ed.ageProgress01 = r.F64();
        ed.ridgeLinkWidthM = r.F64();
        ed.linkNextDir = r.Vec3();
        ed.hasLinkNext = r.Bool();
        ed.hasCalderaLake = r.Bool();
        ed.hasCentralIsland = r.Bool();
      }
    }

    if (ver >= 4u)
    {
      const std::uint32_t stN = r.U32();
      if (stN > kMaxVecLen)
        throw std::runtime_error("Invalid placed structure count");
      d.placedStructures.resize(stN);
      for (std::uint32_t i = 0; i < stN; ++i)
      {
        auto& ps = d.placedStructures[i];
        ps.instanceId = r.Str();
        ps.ruleId = r.Str();
        ps.name = r.Str();
        ps.nameZh = r.Str();
        ps.kind = static_cast<StructureKind>(r.U32());
        ps.templateId = r.Str();
        ps.regionPreset = r.Str();
        ps.simTier = static_cast<SimTier>(r.U32());
        ps.beardifier = static_cast<BeardifierMode>(r.U32());
        ps.cellId = r.I32();
        ps.seed = r.U64();
        ps.sphereDir = r.Vec3();
        ps.yawRad = r.F64();
        ps.anchorPlayY = r.F64();
        ps.footprintHalfW = r.F64();
        ps.footprintHalfD = r.F64();
        ps.blendSkirtM = r.F64();
        ps.boundingRadiusM = r.F64();
        ps.biomeId = r.Str();
        ps.landformId = r.Str();
        ps.lithologyId = r.Str();
        ps.tags = r.StrVec();
        const std::uint32_t scN = r.U32();
        if (scN > 256u)
          throw std::runtime_error("Invalid spline control point count");
        ps.splineControlDirs.resize(scN);
        for (std::uint32_t k = 0; k < scN; ++k)
          ps.splineControlDirs[k] = r.Vec3();
        ps.splineControlPlayY = r.F64Vec();
      }
    }

    if (r.Remaining() != 0)
      throw std::runtime_error("Unexpected trailing bytes in planet snapshot");

    RebuildPlanetSpatialIndices(a.derived);
    return true;
  }
  catch (const std::exception& e)
  {
    if (errorOut)
      *errorOut = e.what();
    return false;
  }
}
} // namespace Derivia::WorldGen
