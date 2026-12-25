#include "DeriviaCore/WorldGen/StructureSystem.hpp"

#include "DeriviaCore/Geoscience/Surface.hpp"
#include "DeriviaCore/WorldGen/ChunkSampler.hpp"
#include "DeriviaCore/WorldGen/PlanetPostProcess.hpp"
#include "DeriviaCore/WorldGen/WorldCatalog.hpp"
#include "DeriviaCore/WorldGen/WorldProjection.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <fstream>
#include <numbers>
#include <set>
#include <sstream>
#include <unordered_map>

namespace Derivia::WorldGen
{
namespace
{
using Json = nlohmann::json;

constexpr double kMinRadiusMeters = 100000.0;
constexpr double kTwoPi = 2.0 * std::numbers::pi;
constexpr std::uint64_t kRegionHashPrime = 2654435761ULL;

std::string ToLowerCopy(std::string s)
{
  std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return s;
}

bool ContainsAny(const std::string& hay, std::initializer_list<const char*> needles)
{
  for (const char* n : needles)
  {
    if (hay.find(n) != std::string::npos)
      return true;
  }
  return false;
}

double Smoothstep01(double t)
{
  const double c = std::clamp(t, 0.0, 1.0);
  return c * c * (3.0 - 2.0 * c);
}

void AppendUniqueTag(std::vector<std::string>& tags, const std::string& raw)
{
  if (raw.empty())
    return;
  std::string t = ToLowerCopy(raw);
  if (t.front() != '#')
    t.insert(t.begin(), '#');
  if (std::find(tags.begin(), tags.end(), t) == tags.end())
    tags.push_back(std::move(t));
}

StructureKind ParseStructureKind(const std::string& s)
{
  const std::string low = ToLowerCopy(s);
  if (low == "spline")
    return StructureKind::Spline;
  if (low == "settlement")
    return StructureKind::Settlement;
  if (low == "ruin")
    return StructureKind::Ruin;
  return StructureKind::Template;
}

BeardifierMode ParseBeardifierMode(const std::string& s)
{
  const std::string low = ToLowerCopy(s);
  if (low == "none")
    return BeardifierMode::None;
  if (low == "bury")
    return BeardifierMode::Bury;
  if (low == "beard_box" || low == "beardbox")
    return BeardifierMode::BeardBox;
  if (low == "spline_abutment" || low == "splineabutment")
    return BeardifierMode::SplineAbutment;
  return BeardifierMode::BeardThin;
}

SimTier ParseSimTier(const std::string& s)
{
  const std::string low = ToLowerCopy(s);
  if (low == "sim_town_fine" || low == "town_fine" || low == "fine")
    return SimTier::TownFine;
  return SimTier::WildernessCoarse;
}

std::string ResolveCellBiomeId(const Math::SurfaceGrid& /*grid*/, const Geo::PlanetarySurface& surface, const PlanetDerivedData& derived, const WorldGenCatalogs* wg, int cid)
{
  if (wg && cid >= 0 && cid < static_cast<int>(derived.cellBiomePrimary.size()))
  {
    const int bIdx = derived.cellBiomePrimary[cid];
    if (bIdx >= 0 && bIdx < static_cast<int>(wg->biomeCompetition.rules.size()))
      return wg->biomeCompetition.rules[bIdx].landformId;
  }
  if (wg && cid >= 0 && cid < static_cast<int>(surface.cells.size()))
  {
    if (const auto* bm = MatchWorldgenBiome(*wg, surface.cells[cid]))
      return bm->id;
  }
  return "temperate_forest";
}

std::string ResolveCellLandformId(const PlanetDerivedData& derived, const WorldGenCatalogs* wg, int cid)
{
  if (wg && cid >= 0 && cid < static_cast<int>(derived.cellLandformPrimary.size()))
  {
    const int lIdx = derived.cellLandformPrimary[cid];
    if (lIdx >= 0 && lIdx < static_cast<int>(wg->competition.rules.size()))
      return wg->competition.rules[lIdx].landformId;
  }
  return "";
}

bool CellIsCoastal(const Math::SurfaceGrid& grid, const Geo::PlanetarySurface& surface, const PlanetDerivedData& derived, int cid)
{
  const int nCells = grid.Size();
  if (cid < 0 || cid >= nCells)
    return false;
  if (cid < static_cast<int>(derived.topology.coastalDistNorm.size()) && derived.topology.coastalDistNorm[cid] < 0.14)
    return true;
  for (int nb : grid.Neighbors(cid))
  {
    if (nb >= 0 && nb < static_cast<int>(surface.cells.size()) && surface.cells[nb].waterDepthMeters > 0.0)
      return true;
  }
  return false;
}

double CellRelief1Ring(const PlanetDerivedData& derived, int cid)
{
  if (cid >= 0 && cid < static_cast<int>(derived.topology.relief1Ring.size()))
    return derived.topology.relief1Ring[cid];
  return 0.0;
}

bool CellHasRiver(const PlanetDerivedData& derived, int cid)
{
  return cid >= 0 && cid < static_cast<int>(derived.hydro.cellRivers.size()) && !derived.hydro.cellRivers[cid].empty();
}

bool ListContainsStr(const std::vector<std::string>& vec, const std::string& val)
{
  if (val.empty())
    return false;
  for (const auto& s : vec)
  {
    if (s == val || val.find(s) != std::string::npos)
      return true;
  }
  return false;
}

double DistanceToSegment2D(double px, double pz, double ax, double az, double bx, double bz, double& outT)
{
  const double dx = bx - ax;
  const double dz = bz - az;
  const double len2 = dx * dx + dz * dz;
  if (len2 < 1.0e-6)
  {
    outT = 0.0;
    return std::hypot(px - ax, pz - az);
  }
  outT = std::clamp(((px - ax) * dx + (pz - az) * dz) / len2, 0.0, 1.0);
  const double qx = ax + dx * outT;
  const double qz = az + dz * outT;
  return std::hypot(px - qx, pz - qz);
}

bool MatchesLocateQuery(const std::string& qLow,
                        const std::string& instanceId,
                        const std::string& ruleId,
                        const std::string& name,
                        const std::string& nameZh,
                        const std::string& templateId,
                        const std::string& regionPreset,
                        const std::vector<std::string>& tags)
{
  if (qLow.empty() || qLow == "#all" || qLow == "all" || qLow == "*")
    return true;
  const std::string qNoHash = (!qLow.empty() && qLow.front() == '#') ? qLow.substr(1) : qLow;
  if (ToLowerCopy(instanceId).find(qNoHash) != std::string::npos)
    return true;
  if (ToLowerCopy(ruleId).find(qNoHash) != std::string::npos)
    return true;
  if (ToLowerCopy(name).find(qNoHash) != std::string::npos)
    return true;
  if (ToLowerCopy(nameZh).find(qNoHash) != std::string::npos)
    return true;
  if (ToLowerCopy(templateId).find(qNoHash) != std::string::npos)
    return true;
  if (ToLowerCopy(regionPreset).find(qNoHash) != std::string::npos)
    return true;
  for (const auto& t : tags)
  {
    const std::string tl = ToLowerCopy(t);
    const std::string tNoHash = (!tl.empty() && tl.front() == '#') ? tl.substr(1) : tl;
    if (tl == qLow || tNoHash == qNoHash || tNoHash.find(qNoHash) != std::string::npos)
      return true;
  }
  return false;
}

Math::Vec AdvanceOnSphere(const Math::Vec& dirU, const Math::Vec& tangU, double distPlayM, double playableR)
{
  const double theta = distPlayM / std::max(1.0, playableR);
  return (dirU * std::cos(theta) + tangU * std::sin(theta)).normalized();
}

Math::Vec LocalToUnitSphere(const TangentFrame& frame, double wx, double wz)
{
  return LocalToSphereDir(frame, wx, wz);
}

struct RiverChannelHit
{
  double centerX = 0.0;
  double centerZ = 0.0;
  double flowX = 1.0;
  double flowZ = 0.0;
  double halfWaterW = 12.0;
  double waterSurfaceY = 0.0;
  double maxDepthM = 0.0;
};

template <typename SampleFn>
bool FindActiveRiverChannel(const SampleFn& sampleFast,
                            const TangentFrame& tf,
                            std::uint64_t regionSeed,
                            double fx,
                            double fz,
                            double vx,
                            double vz,
                            bool requireLiquid,
                            RiverChannelHit& outHit)
{
  const double chordLen = std::hypot(vx, vz);
  if (chordLen < 10.0)
    return false;
  const double cDirX = vx / chordLen;
  const double cDirZ = vz / chordLen;
  const double cPerpX = -cDirZ;
  const double cPerpZ = cDirX;

  static const std::array<double, 3> kStations = { 0.50, 0.35, 0.65 };
  bool found = false;
  double bestMask = -1.0;
  double bestAbsDist = 1.0e9;
  double bestX = 0.0;
  double bestZ = 0.0;
  SampleDetail bestSd{};

  auto considerSample = [&](double px, double pz, const SampleDetail& sd)
  {
    const float minMask = requireLiquid ? 0.45f : 0.22f;
    const bool ok =
      !sd.isOcean && sd.macroElevM > 5.0 && sd.wonderBlend < 0.25f && sd.settlementPadBlend < 0.35f && sd.riverMask >= minMask && (!requireLiquid || sd.localTempC >= 1.5f);
    if (!ok)
      return;
    const double m = static_cast<double>(sd.riverMask);
    const double absD = std::abs(static_cast<double>(sd.riverSignedDistM));
    if (!found || m > bestMask + 1.0e-4 || (std::abs(m - bestMask) <= 1.0e-4 && absD < bestAbsDist))
    {
      found = true;
      bestMask = m;
      bestAbsDist = absD;
      bestX = px;
      bestZ = pz;
      bestSd = sd;
    }
  };

  for (double tSt : kStations)
  {
    const double baseX = fx + vx * tSt;
    const double baseZ = fz + vz * tSt;
    // Fast chord probe: riverSignedDistM jumps straight onto the meandering centerline in 1 sample (~0.03 ms).
    const SampleDetail sd0 = sampleFast(tf, baseX, baseZ, regionSeed);
    considerSample(baseX, baseZ, sd0);
    if (std::abs(sd0.riverSignedDistM) < 500.0f)
    {
      double fxR = static_cast<double>(sd0.riverFlowX);
      double fzR = static_cast<double>(sd0.riverFlowZ);
      const double fLen = std::hypot(fxR, fzR);
      if (fLen >= 0.1)
      {
        fxR /= fLen;
        fzR /= fLen;
        const double jump = std::clamp(static_cast<double>(sd0.riverSignedDistM), -320.0, 320.0);
        const double jx = baseX - (-fzR) * jump;
        const double jz = baseZ - fxR * jump;
        considerSample(jx, jz, sampleFast(tf, jx, jz, regionSeed));
      }
    }
    if (!found)
    {
      static const std::array<double, 8> kOffsets = { -200.0, -140.0, -80.0, -32.0, 32.0, 80.0, 140.0, 200.0 };
      for (double s : kOffsets)
      {
        const double px = baseX + cPerpX * s;
        const double pz = baseZ + cPerpZ * s;
        const SampleDetail sd = sampleFast(tf, px, pz, regionSeed);
        considerSample(px, pz, sd);
        if (found && std::abs(sd.riverSignedDistM) < 200.0f)
          break;
      }
    }
    if (found && bestMask >= 0.72)
      break;
  }

  if (!found)
    return false;

  // Refine onto meandering centerline using riverSignedDistM along (-flowZ, flowX).
  double cx = bestX;
  double cz = bestZ;
  SampleDetail curSd = bestSd;
  for (int it = 0; it < 2; ++it)
  {
    double fxR = static_cast<double>(curSd.riverFlowX);
    double fzR = static_cast<double>(curSd.riverFlowZ);
    const double fLen = std::hypot(fxR, fzR);
    if (fLen < 0.1 || std::abs(curSd.riverSignedDistM) > 1.0e4f)
      break;
    fxR /= fLen;
    fzR /= fLen;
    const double step = std::clamp(static_cast<double>(curSd.riverSignedDistM), -28.0, 28.0);
    const double nx = cx - (-fzR) * step;
    const double nz = cz - fxR * step;
    const SampleDetail refSd = sampleFast(tf, nx, nz, regionSeed);
    if (static_cast<double>(refSd.riverMask) >= bestMask - 0.05)
    {
      cx = nx;
      cz = nz;
      curSd = refSd;
      bestMask = std::max(bestMask, static_cast<double>(refSd.riverMask));
    }
    else
    {
      break;
    }
  }

  double flowX = static_cast<double>(curSd.riverFlowX);
  double flowZ = static_cast<double>(curSd.riverFlowZ);
  const double fl = std::hypot(flowX, flowZ);
  if (fl >= 0.1)
  {
    flowX /= fl;
    flowZ /= fl;
  }
  else
  {
    flowX = cDirX;
    flowZ = cDirZ;
  }
  const double pX = -flowZ;
  const double pZ = flowX;

  auto measureBankDist = [&](double sign) -> double
  {
    double w = 0.0;
    for (double d = 4.0; d <= 64.0; d += 4.0)
    {
      const SampleDetail sd = sampleFast(tf, cx + pX * sign * d, cz + pZ * sign * d, regionSeed);
      if (sd.riverMask < 0.22f)
        return d;
      w = d;
    }
    return w;
  };
  const double leftW = measureBankDist(-1.0);
  const double rightW = measureBankDist(1.0);

  outHit.centerX = cx;
  outHit.centerZ = cz;
  outHit.flowX = flowX;
  outHit.flowZ = flowZ;
  outHit.halfWaterW = std::clamp(0.5 * (leftW + rightW), 6.0, 46.0);
  outHit.waterSurfaceY = curSd.riverWaterY;
  outHit.maxDepthM = std::max(0.0, static_cast<double>(curSd.riverMask));
  return true;
}
} // namespace

std::vector<StructureRuleDef> BuildDefaultStructureCatalog()
{
  std::vector<StructureRuleDef> out;
  out.reserve(11);

  {
    StructureRuleDef r{};
    r.id = "hydro_mechanical_mill";
    r.name = "1890s Hydro-Mechanical Mill";
    r.nameZh = r.name;
    r.kind = StructureKind::Template;
    r.templateId = "hydro_mechanical_mill";
    r.simTier = SimTier::TownFine;
    r.beardifier = BeardifierMode::BeardThin;
    r.footprintHalfW = 7.0;
    r.footprintHalfD = 6.0;
    r.blendSkirtM = 10.0;
    r.minElevM = 5.0;
    r.maxElevM = 2000.0;
    r.requireRiver = true;
    r.preferredLandforms = { "alluvial_river_plain", "river_delta", "floodplain", "piedmont", "v_valley" };
    r.excludeBiomes = { "ice_sheet", "polar_desert", "alpine_ice_cap", "tundra" };
    r.tags = { "#1890s", "#template", "#functional", "#mill", "#river", "#small" };
    r.maxInstances = 10;
    r.minSpacingPlayM = 3600.0;
    r.salt = 0x18900011ULL;
    r.weight = 1.25;
    out.push_back(std::move(r));
  }
  {
    StructureRuleDef r{};
    r.id = "belle_epoque_hotel_tavern";
    r.name = "Belle Epoque Corner Hotel & Cafe";
    r.nameZh = r.name;
    r.kind = StructureKind::Template;
    r.templateId = "belle_epoque_hotel_tavern";
    r.simTier = SimTier::TownFine;
    r.beardifier = BeardifierMode::BeardBox;
    r.footprintHalfW = 7.5;
    r.footprintHalfD = 7.5;
    r.blendSkirtM = 11.0;
    r.minElevM = 6.0;
    r.maxElevM = 1600.0;
    r.preferredBiomes = { "temperate_forest", "mediterranean", "coastal", "temperate_steppe", "bamboo_highland" };
    r.excludeBiomes = { "ice_sheet", "alpine_ice_cap" };
    r.tags = { "#1890s", "#template", "#functional", "#inn", "#cafe", "#belle_epoque" };
    r.maxInstances = 10;
    r.minSpacingPlayM = 4200.0;
    r.salt = 0x18900022ULL;
    r.weight = 1.15;
    out.push_back(std::move(r));
  }
  {
    StructureRuleDef r{};
    r.id = "foundry_assay_workshop";
    r.name = "Foundry & Geological Assay Workshop";
    r.nameZh = r.name;
    r.kind = StructureKind::Template;
    r.templateId = "foundry_assay_workshop";
    r.simTier = SimTier::TownFine;
    r.beardifier = BeardifierMode::BeardBox;
    r.footprintHalfW = 7.5;
    r.footprintHalfD = 6.5;
    r.blendSkirtM = 11.0;
    r.minElevM = 120.0;
    r.maxElevM = 3200.0;
    r.preferredLandforms = { "folded", "granite", "piedmont", "cuesta", "horst", "badlands", "basalt" };
    r.tags = { "#1890s", "#template", "#functional", "#workshop", "#foundry", "#industrial" };
    r.maxInstances = 10;
    r.minSpacingPlayM = 4000.0;
    r.salt = 0x18900033ULL;
    r.weight = 1.10;
    out.push_back(std::move(r));
  }
  {
    StructureRuleDef r{};
    r.id = "alpine_geodetic_observatory";
    r.name = "Alpine Geodetic Observatory";
    r.nameZh = r.name;
    r.kind = StructureKind::Template;
    r.templateId = "alpine_geodetic_observatory";
    r.simTier = SimTier::WildernessCoarse;
    r.beardifier = BeardifierMode::BeardThin;
    r.footprintHalfW = 5.5;
    r.footprintHalfD = 5.5;
    r.blendSkirtM = 9.0;
    r.minElevM = 700.0;
    r.maxElevM = 5800.0;
    r.preferredBiomes = { "alpine", "boreal", "tundra", "montane", "cold_steppe" };
    r.preferredLandforms = { "alpine", "glaci", "folded", "stratovolcano", "mesa", "granite", "horst" };
    r.tags = { "#1890s", "#template", "#functional", "#observatory", "#alpine", "#survey" };
    r.maxInstances = 10;
    r.minSpacingPlayM = 4200.0;
    r.salt = 0x18900044ULL;
    r.weight = 1.20;
    out.push_back(std::move(r));
  }
  {
    StructureRuleDef r{};
    r.id = "expedition_lodge_arch";
    r.name = "Regional Expedition Lodge & Arch";
    r.nameZh = r.name;
    r.kind = StructureKind::Template;
    r.templateId = "expedition_lodge_arch";
    r.simTier = SimTier::TownFine;
    r.beardifier = BeardifierMode::BeardBox;
    r.footprintHalfW = 8.5;
    r.footprintHalfD = 5.5;
    r.blendSkirtM = 10.0;
    r.minElevM = 5.0;
    r.maxElevM = 3400.0;
    r.tags = { "#1890s", "#template", "#functional", "#lodge", "#expedition" };
    r.maxInstances = 12;
    r.minSpacingPlayM = 3600.0;
    r.salt = 0x18900055ULL;
    r.weight = 1.30;
    out.push_back(std::move(r));
  }
  {
    StructureRuleDef r{};
    r.id = "terraced_stone_promenade";
    r.name = "Terraced Stone Hillside Promenade";
    r.nameZh = r.name;
    r.kind = StructureKind::Spline;
    r.templateId = "terraced_stone_promenade";
    r.simTier = SimTier::WildernessCoarse;
    r.beardifier = BeardifierMode::SplineAbutment;
    r.footprintHalfW = 3.2;
    r.footprintHalfD = 3.2;
    r.blendSkirtM = 8.0;
    r.minElevM = 8.0;
    r.maxElevM = 2800.0;
    r.minRelief1RingM = 120.0;
    r.maxRelief1RingM = 4000.0;
    r.splineControlCount = 5;
    r.splineSpanM = 56.0;
    r.tags = { "#1890s", "#spline", "#promenade", "#coastal", "#engineering" };
    r.maxInstances = 8;
    r.minSpacingPlayM = 4800.0;
    r.salt = 0x18900066ULL;
    r.weight = 1.15;
    out.push_back(std::move(r));
  }
  {
    StructureRuleDef r{};
    r.id = "multi_arch_brick_viaduct";
    r.name = "Curved Multi-Arch Brick Viaduct";
    r.nameZh = r.name;
    r.kind = StructureKind::Spline;
    r.templateId = "multi_arch_brick_viaduct";
    r.simTier = SimTier::WildernessCoarse;
    r.beardifier = BeardifierMode::SplineAbutment;
    r.footprintHalfW = 3.6;
    r.footprintHalfD = 3.6;
    r.blendSkirtM = 9.0;
    r.minElevM = 6.0;
    r.maxElevM = 2000.0;
    r.requireRiver = true;
    r.excludeBiomes = { "ice_sheet", "polar_desert", "alpine_ice_cap", "tundra" };
    r.splineControlCount = 5;
    r.splineSpanM = 72.0;
    r.deckClearanceM = 6.2;
    r.tags = { "#1890s", "#spline", "#viaduct", "#bridge", "#river", "#engineering" };
    r.maxInstances = 10;
    r.minSpacingPlayM = 4400.0;
    r.salt = 0x18900077ULL;
    r.weight = 1.35;
    out.push_back(std::move(r));
  }
  {
    StructureRuleDef r{};
    r.id = "cliffside_truss_walkway";
    r.name = "Cliffside Iron-Truss Walkway";
    r.nameZh = r.name;
    r.kind = StructureKind::Spline;
    r.templateId = "cliffside_truss_walkway";
    r.simTier = SimTier::WildernessCoarse;
    r.beardifier = BeardifierMode::SplineAbutment;
    r.footprintHalfW = 2.4;
    r.footprintHalfD = 2.4;
    r.blendSkirtM = 6.0;
    r.minElevM = 260.0;
    r.maxElevM = 4200.0;
    r.requireSlope = true;
    r.minRelief1RingM = 320.0;
    r.preferredLandforms = { "canyon", "rift", "escarp", "fjord", "alpine", "karst", "danxia", "mesa" };
    r.splineControlCount = 5;
    r.splineSpanM = 52.0;
    r.tags = { "#1890s", "#spline", "#walkway", "#cliff", "#alpine", "#engineering" };
    r.maxInstances = 8;
    r.minSpacingPlayM = 4800.0;
    r.salt = 0x18900088ULL;
    r.weight = 1.15;
    out.push_back(std::move(r));
  }
  {
    StructureRuleDef r{};
    r.id = "coastal_expedition_lighthouse";
    r.name = "Seaport Expedition Lighthouse";
    r.nameZh = r.name;
    r.kind = StructureKind::Ruin;
    r.templateId = "coastal_lighthouse";
    r.simTier = SimTier::WildernessCoarse;
    r.beardifier = BeardifierMode::BeardThin;
    r.footprintHalfW = 7.0;
    r.footprintHalfD = 7.0;
    r.blendSkirtM = 10.0;
    r.minElevM = 3.0;
    r.maxElevM = 450.0;
    r.requireCoast = true;
    r.tags = { "#1890s", "#coastal", "#lighthouse", "#expedition" };
    r.maxInstances = 8;
    r.minSpacingPlayM = 5200.0;
    r.salt = 0x18900099ULL;
    r.weight = 1.15;
    out.push_back(std::move(r));
  }
  {
    StructureRuleDef r{};
    r.id = "surveyor_field_camp";
    r.name = "Surveyor Field Camp";
    r.nameZh = r.name;
    r.kind = StructureKind::Ruin;
    r.templateId = "surveyor_camp";
    r.simTier = SimTier::WildernessCoarse;
    r.beardifier = BeardifierMode::BeardThin;
    r.footprintHalfW = 5.5;
    r.footprintHalfD = 5.0;
    r.blendSkirtM = 6.0;
    r.minElevM = 15.0;
    r.maxElevM = 4000.0;
    r.tags = { "#1890s", "#camp", "#survey", "#expedition", "#micro" };
    r.maxInstances = 10;
    r.minSpacingPlayM = 3800.0;
    r.salt = 0x189000AAULL;
    r.weight = 1.00;
    out.push_back(std::move(r));
  }
  {
    StructureRuleDef r{};
    r.id = "ancient_stone_aqueduct_ruin";
    r.name = "Ancient Stone Aqueduct Ruin";
    r.nameZh = r.name;
    r.kind = StructureKind::Ruin;
    r.templateId = "ancient_stone_arch";
    r.simTier = SimTier::WildernessCoarse;
    r.beardifier = BeardifierMode::BeardThin;
    r.footprintHalfW = 9.0;
    r.footprintHalfD = 4.5;
    r.blendSkirtM = 8.0;
    r.minElevM = 20.0;
    r.maxElevM = 2800.0;
    r.tags = { "#ancient_ruin", "#ruin", "#aqueduct", "#historic" };
    r.maxInstances = 6;
    r.minSpacingPlayM = 5600.0;
    r.salt = 0x189000BBULL;
    r.weight = 0.90;
    out.push_back(std::move(r));
  }

  return out;
}

std::vector<StructureRuleDef> LoadStructureRulesJson(const std::string& jsonText)
{
  try
  {
    if (jsonText.empty())
      return {};
    Json doc = Json::parse(jsonText);
    const auto& arr = doc.contains("rules") ? doc["rules"] : (doc.contains("structures") ? doc["structures"] : Json::array());
    if (!arr.is_array() || arr.empty())
      return {};

    std::vector<StructureRuleDef> rules;
    rules.reserve(arr.size());
    std::uint64_t idx = 1;
    for (const auto& j : arr)
    {
      if (!j.is_object())
        continue;
      StructureRuleDef r{};
      r.id = j.value("id", "");
      if (r.id.empty())
        continue;
      r.name = j.value("name", r.id);
      r.nameZh = j.value("name_zh", r.name);
      r.kind = ParseStructureKind(j.value("kind", "template"));
      r.templateId = j.value("template_id", r.id);
      r.simTier = ParseSimTier(j.value("sim_tier", "SIM_WILDERNESS_COARSE"));
      r.beardifier = ParseBeardifierMode(j.value("beardifier", r.kind == StructureKind::Spline ? "spline_abutment" : "beard_thin"));
      r.footprintHalfW = std::max(1.0, j.value("footprint_half_w", 7.0));
      r.footprintHalfD = std::max(1.0, j.value("footprint_half_d", 6.0));
      r.blendSkirtM = std::max(1.0, j.value("blend_skirt_m", 10.0));
      r.minElevM = j.value("min_elev_m", -100.0);
      r.maxElevM = j.value("max_elev_m", 6000.0);
      r.minRelief1RingM = j.value("min_relief_1ring_m", 0.0);
      r.maxRelief1RingM = j.value("max_relief_1ring_m", 9000.0);
      r.requireRiver = j.value("require_river", false);
      r.requireCoast = j.value("require_coast", false);
      r.requireSlope = j.value("require_slope", false);
      r.allowOcean = j.value("allow_ocean", false);
      for (const auto& v : j.value("preferred_biomes", Json::array()))
        if (v.is_string())
          r.preferredBiomes.push_back(v.get<std::string>());
      for (const auto& v : j.value("preferred_landforms", Json::array()))
        if (v.is_string())
          r.preferredLandforms.push_back(v.get<std::string>());
      for (const auto& v : j.value("exclude_biomes", Json::array()))
        if (v.is_string())
          r.excludeBiomes.push_back(v.get<std::string>());
      for (const auto& v : j.value("tags", Json::array()))
        if (v.is_string())
          AppendUniqueTag(r.tags, v.get<std::string>());
      r.maxInstances = std::clamp(j.value("max_instances", 8), 1, 64);
      r.minSpacingPlayM = std::max(200.0, j.value("min_spacing_play_m", 3800.0));
      r.salt = j.value("salt", 0x18900000ULL + idx * 0x11ULL);
      r.weight = std::max(0.05, j.value("weight", 1.0));
      r.splineControlCount = std::clamp(j.value("spline_control_count", 5), 3, 9);
      r.splineSpanM = std::clamp(j.value("spline_span_m", 60.0), 20.0, 180.0);
      r.deckClearanceM = std::clamp(j.value("deck_clearance_m", 9.5), 3.0, 28.0);
      rules.push_back(std::move(r));
      ++idx;
    }
    return rules;
  }
  catch (...)
  {
    return {};
  }
}

std::vector<StructureRuleDef> LoadStructureRulesFile(const std::string& jsonPath)
{
  try
  {
    std::ifstream in(jsonPath);
    if (!in)
      return BuildDefaultStructureCatalog();
    std::ostringstream ss;
    ss << in.rdbuf();
    auto rules = LoadStructureRulesJson(ss.str());
    return rules.empty() ? BuildDefaultStructureCatalog() : rules;
  }
  catch (...)
  {
    return BuildDefaultStructureCatalog();
  }
}

std::string Resolve1890sRegionPreset(const std::string& biomeId, const std::string& /*lithologyId*/, double tempC, double precipM, double elevM)
{
  const std::string b = ToLowerCopy(biomeId);
  if (ContainsAny(b, { "bamboo", "monsoon", "rainforest", "jungle", "lotus", "mangrove", "tropical_seasonal" }) || (tempC >= 16.0 && precipM >= 1.55))
    return "bamboo_highland";
  if (ContainsAny(b, { "desert", "arid", "oasis", "badland", "savanna", "steppe" }) || (precipM < 0.42 && tempC > 8.0))
    return "sandstone_oasis";
  if (ContainsAny(b, { "alpine", "boreal", "taiga", "tundra", "glacial", "ice", "polar" }) || tempC < 6.5 || elevM > 1450.0)
    return "alpine_boreal";
  return "coastal_limestone";
}

void PopulatePlanetStructures(const Math::SurfaceGrid& grid,
                              const Geo::PlanetarySurface& surface,
                              double radiusMeters,
                              double horizontalScale,
                              double verticalScale,
                              std::uint64_t seed,
                              const WorldGenCatalogs* wg,
                              PlanetDerivedData& derived)
{
  derived.placedStructures.clear();
  const int nCells = grid.Size();
  if (nCells <= 0 || static_cast<int>(surface.cells.size()) < nCells)
  {
    RebuildPlanetSpatialIndices(derived);
    return;
  }

  const double hScale = std::max(1.0, horizontalScale);
  const double vScale = std::max(1.0, verticalScale);
  const double safeR = std::max(kMinRadiusMeters, radiusMeters);
  const double playableR = std::max(10000.0, safeR / hScale);

  static const std::vector<StructureRuleDef> kDefaultCatalog = BuildDefaultStructureCatalog();
  const std::vector<StructureRuleDef>& rules = (wg && !wg->structureRules.empty()) ? wg->structureRules : kDefaultCatalog;

  // Read-only context with enableStructures=false to guarantee zero recursion during pre-Beardifier sampling!
  WorldTerrainContext preCtx{};
  preCtx.grid = &grid;
  preCtx.surface = &surface;
  preCtx.radiusMeters = safeR;
  preCtx.horizontalScale = hScale;
  preCtx.verticalScale = vScale;
  preCtx.worldgen = wg;
  preCtx.derived = &derived;
  preCtx.enableWonders = true;
  preCtx.enableSettlements = true;
  preCtx.enableRoads = true;
  preCtx.enableFloraProps = false;
  preCtx.enableStructures = false;

  // Pre-cache per-cell basic attributes so candidate scoring is fast even on L6/L7 grids.
  std::vector<std::string> cellBiome(static_cast<size_t>(nCells));
  std::vector<std::string> cellLandform(static_cast<size_t>(nCells));
  std::vector<std::string> cellPreset(static_cast<size_t>(nCells));
  std::vector<uint8_t> cellBlocked(static_cast<size_t>(nCells), 0);

  for (int cid = 0; cid < nCells; ++cid)
  {
    const auto& cs = surface.cells[cid];
    if (cs.waterDepthMeters > 0.0)
    {
      cellBlocked[static_cast<size_t>(cid)] = 1;
      continue;
    }
    const Math::Vec cDir = grid.Center(cid).normalized();
    bool blocked = false;
    for (const auto& ps : derived.placedSettlements)
    {
      const double minAng = (ps.padRadiusM + ps.blendSkirtM + 45.0) / playableR;
      const double ang = std::acos(std::clamp(cDir.dot(ps.sphereDir), -1.0, 1.0));
      if (ang < minAng)
      {
        blocked = true;
        break;
      }
    }
    if (!blocked)
    {
      for (const auto& pw : derived.placedWonders)
      {
        const double minAng = (pw.radiusM * 1.15) / playableR;
        const double ang = std::acos(std::clamp(cDir.dot(pw.sphereDir), -1.0, 1.0));
        if (ang < minAng)
        {
          blocked = true;
          break;
        }
      }
    }
    if (blocked)
    {
      cellBlocked[static_cast<size_t>(cid)] = 1;
      continue;
    }
    cellBiome[static_cast<size_t>(cid)] = ResolveCellBiomeId(grid, surface, derived, wg, cid);
    cellLandform[static_cast<size_t>(cid)] = ResolveCellLandformId(derived, wg, cid);
    const std::string lith = (cid < static_cast<int>(derived.cellSourceLith.size())) ? derived.cellSourceLith[cid] : "Granitic";
    cellPreset[static_cast<size_t>(cid)] = Resolve1890sRegionPreset(cellBiome[static_cast<size_t>(cid)], lith, cs.temperatureC, cs.precipitationMetersYr, cs.elevationMeters);
  }

  auto tooCloseAny = [&](const Math::Vec& dirU, const std::string& ruleId, double sameRuleMinAng) -> bool
  {
    const double anyMinAng = 180.0 / playableR;
    for (const auto& ex : derived.placedStructures)
    {
      const double ang = std::acos(std::clamp(dirU.dot(ex.sphereDir), -1.0, 1.0));
      if (ang < anyMinAng)
        return true;
      if (ex.ruleId == ruleId && ang < sameRuleMinAng)
        return true;
    }
    return false;
  };

  auto sampleFast = [&](const TangentFrame& tf, double wx, double wz, std::uint64_t rSeed) -> SampleDetail { return SampleWorldSurface(preCtx, tf, wx, wz, 1.15, rSeed); };
  auto samplePre = [&](const TangentFrame& tf, double wx, double wz, std::uint64_t rSeed) -> SampleDetail { return SampleAuthoritativeSurface(preCtx, tf, wx, wz, 1.15, rSeed); };

  for (const auto& rule : rules)
  {
    struct Cand
    {
      int cellId = 0;
      double score = 0.0;
    };
    std::vector<Cand> cands;
    cands.reserve(static_cast<size_t>(nCells / 4));

    auto gatherCandidates = [&](bool strict)
    {
      cands.clear();
      for (int cid = 0; cid < nCells; ++cid)
      {
        if (cellBlocked[static_cast<size_t>(cid)])
          continue;
        const auto& cs = surface.cells[cid];
        const std::string& bid = cellBiome[static_cast<size_t>(cid)];
        const std::string& lid = cellLandform[static_cast<size_t>(cid)];
        const double rel1 = CellRelief1Ring(derived, cid);
        const bool hasRiv = CellHasRiver(derived, cid);
        const bool isCoast = CellIsCoastal(grid, surface, derived, cid);

        if (strict)
        {
          if (cs.elevationMeters < rule.minElevM || cs.elevationMeters > rule.maxElevM)
            continue;
          if (rel1 < rule.minRelief1RingM || rel1 > rule.maxRelief1RingM)
            continue;
          if (rule.requireRiver && !hasRiv)
            continue;
          if (rule.requireCoast && !isCoast)
            continue;
          if (rule.requireSlope && rel1 < 320.0)
            continue;
          if (!rule.excludeBiomes.empty() && ListContainsStr(rule.excludeBiomes, bid))
            continue;
        }
        else
        {
          if (cs.elevationMeters < -20.0 || cs.elevationMeters > 5500.0)
            continue;
        }

        double score = rule.weight + Hash01(seed ^ rule.salt, cid, 31) * 1.65;
        if (!rule.preferredBiomes.empty() && ListContainsStr(rule.preferredBiomes, bid))
          score += 1.45;
        if (!rule.preferredLandforms.empty() && ListContainsStr(rule.preferredLandforms, lid))
          score += 1.25;
        if (rule.requireRiver && hasRiv)
          score += 1.15;
        if (rule.id == "multi_arch_brick_viaduct" || rule.id == "hydro_mechanical_mill")
        {
          if (cs.temperatureC >= 4.0)
            score += 1.60;
          else if (cs.temperatureC >= 0.0)
            score += 0.60;
          else if (cs.temperatureC < -2.0)
            score -= 2.50;
          if (hasRiv)
          {
            int bestOrder = 0;
            double bestQ = 0.0;
            for (int ri : derived.hydro.cellRivers[cid])
            {
              if (ri < 0 || ri >= static_cast<int>(derived.hydro.terrainRivers.size()))
                continue;
              const auto& rv = derived.hydro.terrainRivers[ri];
              if (rv.fromCell != cid && rv.toCell != cid)
                continue;
              bestOrder = std::max(bestOrder, rv.strahlerOrder);
              bestQ = std::max(bestQ, rv.discharge);
            }
            if (bestOrder > 0)
            {
              score += 0.45 * std::clamp(bestOrder, 1, 5);
              score += 0.35 * std::clamp(std::log10(std::max(10.0, bestQ)) - 1.5, 0.0, 3.0);
            }
          }
        }
        if (rule.requireCoast && isCoast)
          score += 1.15;
        if (rule.requireSlope)
          score += std::clamp(rel1 / 1200.0, 0.0, 1.5);
        if (rule.id == "foundry_assay_workshop" && cid < static_cast<int>(derived.cellCuPpm.size()))
          score += std::clamp(derived.cellCuPpm[cid] / 120.0, 0.0, 1.0);
        if (rule.id == "alpine_geodetic_observatory")
          score += std::clamp(cs.elevationMeters / 2500.0, 0.0, 1.2);
        cands.push_back({ cid, score });
      }
    };

    gatherCandidates(true);
    if (cands.empty())
      gatherCandidates(false);
    if (cands.empty())
      continue;

    std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.score > b.score; });

    // For expedition_lodge_arch, track represented regional presets so all 4 palettes get covered across the planet!
    std::set<std::string> coveredPresets;
    const bool diversifyPresets = (rule.id == "expedition_lodge_arch");
    if (diversifyPresets)
    {
      for (size_t pass = 0; pass < 4 && cands.size() > 1; ++pass)
      {
        std::string targetPreset;
        if (pass == 0)
          targetPreset = "coastal_limestone";
        else if (pass == 1)
          targetPreset = "alpine_boreal";
        else if (pass == 2)
          targetPreset = "sandstone_oasis";
        else
          targetPreset = "bamboo_highland";
        auto it = std::find_if(cands.begin(), cands.end(), [&](const Cand& c) { return cellPreset[static_cast<size_t>(c.cellId)] == targetPreset; });
        if (it != cands.end() && it != cands.begin() + std::min<size_t>(pass, cands.size() - 1))
          std::swap(*(cands.begin() + std::min<size_t>(pass, cands.size() - 1)), *it);
      }
    }

    const double sameRuleMinAng = rule.minSpacingPlayM / playableR;
    int placed = 0;
    int attempts = 0;
    const bool isRiverRule = (rule.id == "multi_arch_brick_viaduct" || rule.id == "hydro_mechanical_mill");
    const int maxAttempts = isRiverRule ? std::max(32, rule.maxInstances * 4) : std::max(48, rule.maxInstances * 12);

    auto tryPlaceFromCandidate = [&](const Cand& cand, bool requireLiquidRiver) -> bool
    {
      const int cid = cand.cellId;
      if (isRiverRule && requireLiquidRiver && surface.cells[cid].temperatureC < -2.0)
        return false;
      const Math::Vec baseDir = grid.Center(cid).normalized();
      if (tooCloseAny(baseDir, rule.id, sameRuleMinAng))
        return false;
      ++attempts;

      const std::uint64_t regionSeed = seed ^ (static_cast<std::uint64_t>(cid) * kRegionHashPrime);
      const TangentFrame tf = BuildTangentFrame(grid, cid, safeR, hScale);
      const std::uint64_t instSeed = HashU64(seed ^ rule.salt ^ (static_cast<std::uint64_t>(cid) * 0x9E3779B97F4A7C15ULL));

      double ax = (Hash01(instSeed, cid, 11) - 0.5) * 180.0;
      double az = (Hash01(instSeed, cid, 17) - 0.5) * 180.0;
      double dirX = 1.0, dirZ = 0.0;
      bool hasRiverLink = false;
      bool hasActiveChannel = false;
      RiverChannelHit riverHit{};

      if (CellHasRiver(derived, cid))
      {
        std::vector<int> links;
        for (int ri : derived.hydro.cellRivers[cid])
        {
          if (ri < 0 || ri >= static_cast<int>(derived.hydro.terrainRivers.size()))
            continue;
          const auto& rv = derived.hydro.terrainRivers[ri];
          if (rv.fromCell != cid && rv.toCell != cid)
            continue;
          links.push_back(ri);
        }
        std::sort(links.begin(),
                  links.end(),
                  [&](int a, int b)
                  {
                    const auto& ra = derived.hydro.terrainRivers[a];
                    const auto& rb = derived.hydro.terrainRivers[b];
                    if (ra.strahlerOrder != rb.strahlerOrder)
                      return ra.strahlerOrder > rb.strahlerOrder;
                    return ra.discharge > rb.discharge;
                  });

        const bool isRiverStruct = (rule.id == "multi_arch_brick_viaduct" || rule.id == "hydro_mechanical_mill");
        const size_t maxLinks = isRiverStruct ? std::min<size_t>(links.size(), 2) : links.size();
        for (size_t li = 0; li < maxLinks; ++li)
        {
          const int ri = links[li];
          const auto& rv = derived.hydro.terrainRivers[ri];
          double fx = 0.0, fz = 0.0, tx = 0.0, tz = 0.0;
          ProjectSphereToLocal(tf, grid.Center(rv.fromCell).normalized(), fx, fz);
          ProjectSphereToLocal(tf, grid.Center(rv.toCell).normalized(), tx, tz);
          const double vx = tx - fx;
          const double vz = tz - fz;
          const double vl = std::hypot(vx, vz);
          if (vl <= 10.0)
            continue;

          if (!hasRiverLink)
          {
            dirX = vx / vl;
            dirZ = vz / vl;
            const double tPos = 0.35 + 0.30 * Hash01(instSeed, cid, 23);
            ax = fx + vx * tPos;
            az = fz + vz * tPos;
            hasRiverLink = true;
          }

          if (isRiverStruct)
          {
            if (FindActiveRiverChannel(sampleFast, tf, regionSeed, fx, fz, vx, vz, requireLiquidRiver, riverHit))
            {
              ax = riverHit.centerX;
              az = riverHit.centerZ;
              dirX = riverHit.flowX;
              dirZ = riverHit.flowZ;
              hasActiveChannel = true;
              break;
            }
          }
          else
          {
            break;
          }
        }
      }

      const double perpX = -dirZ;
      const double perpZ = dirX;
      PlacedStructure ps{};
      ps.ruleId = rule.id;
      ps.name = rule.name;
      ps.nameZh = rule.nameZh;
      ps.kind = rule.kind;
      ps.templateId = rule.templateId;
      ps.simTier = rule.simTier;
      ps.beardifier = rule.beardifier;
      ps.cellId = cid;
      ps.seed = instSeed;
      ps.footprintHalfW = rule.footprintHalfW;
      ps.footprintHalfD = rule.footprintHalfD;
      ps.blendSkirtM = rule.blendSkirtM;
      ps.biomeId = cellBiome[static_cast<size_t>(cid)];
      ps.landformId = cellLandform[static_cast<size_t>(cid)];
      ps.lithologyId = (cid < static_cast<int>(derived.cellSourceLith.size())) ? derived.cellSourceLith[cid] : "Granitic";
      ps.regionPreset = cellPreset[static_cast<size_t>(cid)];
      ps.tags = rule.tags;
      AppendUniqueTag(ps.tags, ps.regionPreset);
      AppendUniqueTag(ps.tags, rule.id);

      bool placedOk = false;

      if (rule.kind == StructureKind::Spline && rule.id == "multi_arch_brick_viaduct")
      {
        if (requireLiquidRiver && !hasActiveChannel)
          return false;

        // Single authoritative mid-span check before expanding & sampling the 5 control points.
        const SampleDetail midAuth = samplePre(tf, ax, az, regionSeed);
        if (requireLiquidRiver && !(midAuth.waterType == 2 && midAuth.waterDepthM >= 0.10f && midAuth.iceMask < 0.35f))
          return false;

        const int nCtrl = std::max(3, rule.splineControlCount);
        const double spanM = hasActiveChannel ? std::clamp(riverHit.halfWaterW * 2.0 + 42.0, 60.0, 128.0) : rule.splineSpanM;
        double halfSpan = spanM * 0.5;
        const double bowAmp = (Hash01(instSeed, cid, 41) > 0.5 ? 1.0 : -1.0) * (5.0 + 4.5 * Hash01(instSeed, cid, 43));

        // Expand halfSpan using fast SampleWorldSurface until both endpoints leave the river corridor.
        std::vector<double> xs(nCtrl), zs(nCtrl), gys(nCtrl), wys(nCtrl);
        for (int extPass = 0; extPass < 3; ++extPass)
        {
          for (int k = 0; k < nCtrl; ++k)
          {
            const double u = (nCtrl > 1) ? (static_cast<double>(k) / static_cast<double>(nCtrl - 1) * 2.0 - 1.0) : 0.0;
            const double bow = (1.0 - u * u) * bowAmp;
            xs[k] = ax + perpX * (u * halfSpan) + dirX * bow;
            zs[k] = az + perpZ * (u * halfSpan) + dirZ * bow;
          }
          if (!hasActiveChannel)
            break;
          const SampleDetail e0Fast = sampleFast(tf, xs.front(), zs.front(), regionSeed);
          const SampleDetail e1Fast = sampleFast(tf, xs.back(), zs.back(), regionSeed);
          if (e0Fast.riverMask < 0.18f && e1Fast.riverMask < 0.18f)
            break;
          halfSpan += 16.0;
        }

        // Single final authoritative pass on the nCtrl=5 control points.
        double maxWaterY = -1.0e9;
        if (midAuth.waterDepthM > 0.05f && midAuth.waterSurfaceY > -1.0e8)
          maxWaterY = std::max(maxWaterY, midAuth.waterSurfaceY);
        SampleDetail end0Sd{};
        SampleDetail end1Sd{};
        for (int k = 0; k < nCtrl; ++k)
        {
          const SampleDetail sd = samplePre(tf, xs[k], zs[k], regionSeed);
          if (k == 0)
            end0Sd = sd;
          if (k == nCtrl - 1)
            end1Sd = sd;
          gys[k] = sd.height;
          if (sd.waterDepthM > 0.05 && sd.waterSurfaceY > -1.0e8)
          {
            wys[k] = sd.waterSurfaceY;
            maxWaterY = std::max(maxWaterY, sd.waterSurfaceY);
          }
          else
          {
            wys[k] = sd.height;
          }
        }
        const bool endsDry = (end0Sd.waterDepthM < 0.08f && end1Sd.waterDepthM < 0.08f);
        if (hasActiveChannel && requireLiquidRiver && !endsDry)
          return false;

        if (hasActiveChannel && riverHit.waterSurfaceY > -1.0e8 && maxWaterY < -1.0e8)
          maxWaterY = std::max(maxWaterY, riverHit.waterSurfaceY);

        const double bank0 = gys.front();
        const double bank1 = gys.back();
        const double bankMax = std::max(bank0, bank1);
        const double minBankDeck = bankMax + 0.9;
        const double waterDeck = (maxWaterY > -1.0e8) ? (maxWaterY + rule.deckClearanceM) : (gys[nCtrl / 2] + rule.deckClearanceM);
        double deckY = std::max(minBankDeck, std::min(waterDeck, bankMax + 5.2));
        if (maxWaterY > -1.0e8)
          deckY = std::max(deckY, maxWaterY + 3.6);
        const double end0 = std::max(std::max(1.8, bank0 + 0.25), deckY - 2.4);
        const double end1 = std::max(std::max(1.8, bank1 + 0.25), deckY - 2.4);
        const double midX = xs[nCtrl / 2];
        const double midZ = zs[nCtrl / 2];

        ps.sphereDir = LocalToUnitSphere(tf, midX, midZ);
        ps.yawRad = std::atan2(perpX, perpZ);
        ps.anchorPlayY = deckY;
        ps.splineControlDirs.resize(nCtrl);
        ps.splineControlPlayY.resize(nCtrl);
        double maxDist = 0.0;
        for (int k = 0; k < nCtrl; ++k)
        {
          const double s = (nCtrl > 1) ? (static_cast<double>(k) / static_cast<double>(nCtrl - 1)) : 0.5;
          const double u = s * 2.0 - 1.0;
          const double u2 = u * u;
          const double archLift = 1.0 - (u2 * u2); // Quartic flat-top crown for gentle <=7% grades.
          const double endLerp = end0 * (1.0 - s) + end1 * s;
          ps.splineControlDirs[k] = LocalToUnitSphere(tf, xs[k], zs[k]);
          ps.splineControlPlayY[k] = endLerp + (deckY - endLerp) * archLift;
          maxDist = std::max(maxDist, std::hypot(xs[k] - midX, zs[k] - midZ));
        }
        ps.boundingRadiusM = maxDist + ps.footprintHalfW + ps.blendSkirtM + 8.0;
        placedOk = true;
      }
      else if (rule.kind == StructureKind::Spline)
      {
        const SampleDetail sd0 = samplePre(tf, ax, az, regionSeed);
        const SampleDetail sdX = samplePre(tf, ax + 20.0, az, regionSeed);
        const SampleDetail sdZ = samplePre(tf, ax, az + 20.0, regionSeed);
        const double dHx = sdX.height - sd0.height;
        const double dHz = sdZ.height - sd0.height;
        double tangX = -dHz;
        double tangZ = dHx;
        const double tLen = std::hypot(tangX, tangZ);
        if (tLen > 0.25)
        {
          tangX /= tLen;
          tangZ /= tLen;
        }
        else
        {
          const double ang = Hash01(instSeed, cid, 53) * kTwoPi;
          tangX = std::cos(ang);
          tangZ = std::sin(ang);
        }
        const double nrmX = -tangZ;
        const double nrmZ = tangX;
        const int nCtrl = std::max(3, rule.splineControlCount);
        const double halfSpan = rule.splineSpanM * 0.5;
        const double arcAmp = (Hash01(instSeed, cid, 59) > 0.5 ? 1.0 : -1.0) * (6.0 + 6.0 * Hash01(instSeed, cid, 61));
        const double maxStep = (rule.id == "terraced_stone_promenade") ? 3.8 : 5.0;

        std::vector<double> xs(nCtrl), zs(nCtrl), ys(nCtrl);
        bool anySubmerged = false;
        for (int k = 0; k < nCtrl; ++k)
        {
          const double u = (nCtrl > 1) ? (static_cast<double>(k) / static_cast<double>(nCtrl - 1) * 2.0 - 1.0) : 0.0;
          const double arc = (1.0 - u * u) * arcAmp;
          xs[k] = ax + tangX * (u * halfSpan) + nrmX * arc;
          zs[k] = az + tangZ * (u * halfSpan) + nrmZ * arc;
          const SampleDetail sk = samplePre(tf, xs[k], zs[k], regionSeed);
          if (sk.height < 1.2 || sk.waterDepthM > 0.25)
          {
            anySubmerged = true;
            break;
          }
          ys[k] = sk.height;
        }
        if (!anySubmerged)
        {
          for (int k = 1; k < nCtrl; ++k)
            ys[k] = std::clamp(ys[k], ys[k - 1] - maxStep, ys[k - 1] + maxStep);
          const double midX = xs[nCtrl / 2];
          const double midZ = zs[nCtrl / 2];
          ps.sphereDir = LocalToUnitSphere(tf, midX, midZ);
          ps.yawRad = std::atan2(tangX, tangZ);
          ps.anchorPlayY = ys[nCtrl / 2];
          ps.splineControlDirs.resize(nCtrl);
          ps.splineControlPlayY.resize(nCtrl);
          double maxDist = 0.0;
          for (int k = 0; k < nCtrl; ++k)
          {
            ps.splineControlDirs[k] = LocalToUnitSphere(tf, xs[k], zs[k]);
            ps.splineControlPlayY[k] = ys[k];
            maxDist = std::max(maxDist, std::hypot(xs[k] - midX, zs[k] - midZ));
          }
          ps.boundingRadiusM = maxDist + ps.footprintHalfW + ps.blendSkirtM + 8.0;
          placedOk = true;
        }
      }
      else
      {
        // Template or Ruin: offset mills right onto the dry riverbank beside the active channel.
        if (rule.id == "hydro_mechanical_mill" && hasActiveChannel)
        {
          const double side0 = (Hash01(instSeed, cid, 29) > 0.5) ? 1.0 : -1.0;
          const double bankOff = riverHit.halfWaterW + 10.5;
          double candX = riverHit.centerX + perpX * bankOff * side0;
          double candZ = riverHit.centerZ + perpZ * bankOff * side0;
          const SampleDetail sdS0 = sampleFast(tf, candX, candZ, regionSeed);
          if (sdS0.riverMask > 0.18f || sdS0.isOcean)
          {
            candX = riverHit.centerX - perpX * bankOff * side0;
            candZ = riverHit.centerZ - perpZ * bankOff * side0;
          }
          ax = candX;
          az = candZ;
          ps.yawRad = std::atan2(riverHit.flowX, riverHit.flowZ);
        }
        else if (rule.id == "hydro_mechanical_mill" && hasRiverLink)
        {
          const double side = (Hash01(instSeed, cid, 29) > 0.5) ? 1.0 : -1.0;
          const double bankOff = 30.0 + 15.0 * Hash01(instSeed, cid, 37);
          ax += perpX * bankOff * side;
          az += perpZ * bankOff * side;
          ps.yawRad = std::atan2(dirX, dirZ);
        }
        else
        {
          const SampleDetail sdX = samplePre(tf, ax + 14.0, az, regionSeed);
          const SampleDetail sdZ = samplePre(tf, ax, az + 14.0, regionSeed);
          const SampleDetail sdC = samplePre(tf, ax, az, regionSeed);
          const double gx = sdX.height - sdC.height;
          const double gz = sdZ.height - sdC.height;
          if (std::hypot(gx, gz) > 0.25)
            ps.yawRad = std::atan2(-gx, -gz);
          else
            ps.yawRad = Hash01(instSeed, cid, 47) * kTwoPi;
        }

        const double cy = std::cos(ps.yawRad);
        const double sy = std::sin(ps.yawRad);
        const std::array<std::pair<double, double>, 5> probes = {
          std::make_pair(0.0, 0.0),
          std::make_pair(-ps.footprintHalfW, -ps.footprintHalfD),
          std::make_pair(ps.footprintHalfW, -ps.footprintHalfD),
          std::make_pair(-ps.footprintHalfW, ps.footprintHalfD),
          std::make_pair(ps.footprintHalfW, ps.footprintHalfD),
        };
        std::array<double, 5> pHeights{};
        bool wet = false;
        double minY = 1.0e9;
        double maxY = -1.0e9;
        for (size_t pi = 0; pi < probes.size(); ++pi)
        {
          const double lx = probes[pi].first;
          const double lz = probes[pi].second;
          const double wx = ax + lx * cy + lz * sy;
          const double wz = az - lx * sy + lz * cy;
          const SampleDetail sd = samplePre(tf, wx, wz, regionSeed);
          if (sd.waterDepthM > 0.05 || sd.height < 1.6)
          {
            wet = true;
            break;
          }
          pHeights[pi] = sd.height;
          minY = std::min(minY, sd.height);
          maxY = std::max(maxY, sd.height);
        }
        const double maxRelief = (rule.kind == StructureKind::Ruin || rule.id == "alpine_geodetic_observatory") ? 18.0 : 14.0;
        if (!wet && (maxY - minY) <= maxRelief)
        {
          std::sort(pHeights.begin(), pHeights.end());
          const double medY = pHeights[2];
          ps.anchorPlayY = std::max(2.0, medY);
          ps.sphereDir = LocalToUnitSphere(tf, ax, az);
          ps.boundingRadiusM = std::hypot(ps.footprintHalfW, ps.footprintHalfD) + ps.blendSkirtM + 4.0;
          placedOk = true;
        }
      }

      if (!placedOk)
        return false;
      if (tooCloseAny(ps.sphereDir, rule.id, sameRuleMinAng))
        return false;

      ps.instanceId = rule.id + "_" + std::to_string(cid) + "_" + std::to_string(placed);
      derived.placedStructures.push_back(std::move(ps));
      coveredPresets.insert(cellPreset[static_cast<size_t>(cid)]);
      ++placed;
      return true;
    };

    for (const auto& cand : cands)
    {
      if (placed >= rule.maxInstances || attempts >= maxAttempts)
        break;
      tryPlaceFromCandidate(cand, true);
    }

    // Fallback for tiny synthetic planets where fewer than 2 warm liquid rivers exist.
    if ((rule.id == "multi_arch_brick_viaduct" || rule.id == "hydro_mechanical_mill") && placed < 2)
    {
      int fbAttempts = 0;
      for (const auto& cand : cands)
      {
        if (placed >= 2 || fbAttempts >= 36)
          break;
        ++fbAttempts;
        tryPlaceFromCandidate(cand, false);
      }
    }
  }

  RebuildPlanetSpatialIndices(derived);
}

void ApplySingleStructureBeardifier(const PlacedStructure& ps,
                                    const TangentFrame& frame,
                                    double wx,
                                    double wz,
                                    double& ioHeight,
                                    float& ioPadBlend,
                                    std::string& ioStructureId,
                                    SampleDetail* ioDetail)
{
  if (ps.beardifier == BeardifierMode::None)
    return;
  const Math::Vec ptDir = LocalToSphereDir(frame, wx, wz);
  if (ps.sphereDir.dot(ptDir) <= 0.5)
    return;

  double sx = 0.0, sz = 0.0;
  ProjectSphereToLocal(frame, ps.sphereDir, sx, sz);
  const double relX = wx - sx;
  const double relZ = wz - sz;
  const double reach = ps.boundingRadiusM + 4.0;
  if (relX * relX + relZ * relZ > reach * reach)
    return;

  if (ps.beardifier == BeardifierMode::SplineAbutment && ps.splineControlDirs.size() >= 2 && ps.splineControlPlayY.size() == ps.splineControlDirs.size())
  {
    const size_t n = ps.splineControlDirs.size();
    std::array<double, 12> pxs{};
    std::array<double, 12> pzs{};
    const size_t m = std::min(n, pxs.size());
    for (size_t i = 0; i < m; ++i)
      ProjectSphereToLocal(frame, ps.splineControlDirs[i], pxs[i], pzs[i]);

    // 1) Flatten small abutment pads ONLY at the two spline endpoints (NEVER fills rivers under middle viaduct arches!).
    const double rAbut = ps.footprintHalfW + 2.2;
    const double skirt = std::max(1.0, ps.blendSkirtM);
    const std::array<size_t, 2> ends = { 0, m - 1 };
    for (size_t ei : ends)
    {
      const double d = std::hypot(wx - pxs[ei], wz - pzs[ei]);
      if (d < rAbut + skirt)
      {
        const double t = (d <= rAbut) ? 1.0 : (1.0 - (d - rAbut) / skirt);
        const double blend = Smoothstep01(t);
        ioHeight = ioHeight * (1.0 - blend) + ps.splineControlPlayY[ei] * blend;
        if (static_cast<float>(blend) > ioPadBlend)
        {
          ioPadBlend = static_cast<float>(blend);
          if (blend > 0.35)
            ioStructureId = ps.instanceId;
        }
      }
    }

    // 2) Corridor flora clearance along all segments without altering middle-span terrain or water.
    const double clearHalfW = ps.footprintHalfW + 2.2;
    for (size_t i = 0; i + 1 < m; ++i)
    {
      double tSeg = 0.0;
      const double dSeg = DistanceToSegment2D(wx, wz, pxs[i], pzs[i], pxs[i + 1], pzs[i + 1], tSeg);
      if (dSeg < clearHalfW + 2.0)
      {
        const double clearBlend = (dSeg <= clearHalfW) ? 0.85 : 0.85 * Smoothstep01(1.0 - (dSeg - clearHalfW) / 2.0);
        if (static_cast<float>(clearBlend) > ioPadBlend)
        {
          ioPadBlend = static_cast<float>(clearBlend);
          if (clearBlend > 0.35 && ioStructureId.empty())
            ioStructureId = ps.instanceId;
        }
      }
    }
    return;
  }

  // Template / Ruin rounded-box Beardifier pad (BeardThin / BeardBox / Bury).
  const double c = std::cos(-ps.yawRad);
  const double s = std::sin(-ps.yawRad);
  const double lx = relX * c + relZ * s;
  const double lz = -relX * s + relZ * c;
  const double dx = std::max(0.0, std::abs(lx) - ps.footprintHalfW);
  const double dz = std::max(0.0, std::abs(lz) - ps.footprintHalfD);
  const double d = std::hypot(dx, dz);
  const double skirt = std::max(1.0, ps.blendSkirtM);
  if (d >= skirt)
    return;

  const double blend = Smoothstep01(1.0 - d / skirt);
  ioHeight = ioHeight * (1.0 - blend) + ps.anchorPlayY * blend;
  if (static_cast<float>(blend) > ioPadBlend)
    ioPadBlend = static_cast<float>(blend);
  if (blend > 0.35)
    ioStructureId = ps.instanceId;

  if (ioDetail != nullptr)
  {
    if (blend > 0.55)
    {
      // Keep dry foundation interior free of accidental shallow micro-puddles.
      ioDetail->waterDepthM = 0.0f;
      ioDetail->waterType = 0;
      ioDetail->waterSurfaceY = -1.0e9;
      ioDetail->riverMask = 0.0f;
    }
    if (d <= 2.5)
    {
      const float gradeMix = static_cast<float>(std::clamp(1.0 - d / 2.5, 0.0, 1.0) * 0.45);
      ioDetail->strategy.surfaceR = ioDetail->strategy.surfaceR * (1.0f - gradeMix) + 0.62f * gradeMix;
      ioDetail->strategy.surfaceG = ioDetail->strategy.surfaceG * (1.0f - gradeMix) + 0.58f * gradeMix;
      ioDetail->strategy.surfaceB = ioDetail->strategy.surfaceB * (1.0f - gradeMix) + 0.50f * gradeMix;
    }
  }
}

void ApplyStructureBeardifierToPoint(const WorldTerrainContext& ctx,
                                     const TangentFrame& frame,
                                     double wx,
                                     double wz,
                                     double& ioHeight,
                                     float& ioPadBlend,
                                     std::string& ioStructureId,
                                     SampleDetail* ioDetail)
{
  const PlanetDerivedData* drv = ctx.derived;
  if (!ctx.enableStructures || !drv || drv->placedStructures.empty())
    return;

  const Math::Vec dirUnit = LocalToSphereDir(frame, wx, wz);
  if (!drv->structureIndex.Empty() && drv->structureIndex.PointCount() == static_cast<int>(drv->placedStructures.size()))
  {
    const double searchChordR = (drv->maxStructureRadiusM + 4.0) / std::max(1.0, frame.playableRadiusM) + 2.0e-4;
    std::array<int, 16> stackHits{};
    int stackCount = 0;
    std::vector<int> overflowHits;
    drv->structureIndex.RadiusSearch(dirUnit,
                                     searchChordR,
                                     [&](int idx, double)
                                     {
                                       if (stackCount < static_cast<int>(stackHits.size()))
                                         stackHits[stackCount++] = idx;
                                       else
                                         overflowHits.push_back(idx);
                                       return true;
                                     });
    if (overflowHits.empty())
    {
      if (stackCount > 1)
        std::sort(stackHits.begin(), stackHits.begin() + stackCount);
      for (int i = 0; i < stackCount; ++i)
        ApplySingleStructureBeardifier(drv->placedStructures[stackHits[i]], frame, wx, wz, ioHeight, ioPadBlend, ioStructureId, ioDetail);
    }
    else
    {
      overflowHits.insert(overflowHits.begin(), stackHits.begin(), stackHits.begin() + stackCount);
      std::sort(overflowHits.begin(), overflowHits.end());
      for (int idx : overflowHits)
        ApplySingleStructureBeardifier(drv->placedStructures[idx], frame, wx, wz, ioHeight, ioPadBlend, ioStructureId, ioDetail);
    }
  }
  else
  {
    for (const auto& ps : drv->placedStructures)
      ApplySingleStructureBeardifier(ps, frame, wx, wz, ioHeight, ioPadBlend, ioStructureId, ioDetail);
  }
}

std::vector<int> QueryStructuresInRadius(const PlanetDerivedData& derived, const Math::Vec& centerDir, double radiusPlayM, double playableRadiusM)
{
  std::vector<int> hits;
  if (derived.placedStructures.empty())
    return hits;
  const Math::Vec cDir = centerDir.normalized();
  const double safeR = std::max(1.0, playableRadiusM);
  const double maxReach = std::max(0.0, radiusPlayM) + derived.maxStructureRadiusM;
  if (!derived.structureIndex.Empty() && derived.structureIndex.PointCount() == static_cast<int>(derived.placedStructures.size()))
  {
    const double chordR = maxReach / safeR + 2.0e-4;
    derived.structureIndex.RadiusSearch(cDir,
                                        chordR,
                                        [&](int idx, double)
                                        {
                                          hits.push_back(idx);
                                          return true;
                                        });
    std::sort(hits.begin(), hits.end());
    hits.erase(std::unique(hits.begin(), hits.end()), hits.end());
  }
  else
  {
    const double angMax = maxReach / safeR;
    for (size_t i = 0; i < derived.placedStructures.size(); ++i)
    {
      const double ang = std::acos(std::clamp(cDir.dot(derived.placedStructures[i].sphereDir), -1.0, 1.0));
      if (ang <= angMax)
        hits.push_back(static_cast<int>(i));
    }
  }
  return hits;
}

std::vector<StructureLocateHit> LocateStructures(const PlanetDerivedData& derived,
                                                 const Math::Vec& originDir,
                                                 double playableRadiusM,
                                                 const std::string& queryOrTag,
                                                 int maxResults)
{
  std::vector<StructureLocateHit> hits;
  const Math::Vec oDir = (originDir.squaredNorm() > 1.0e-8) ? originDir.normalized() : Math::Vec(0.0, 0.0, 1.0);
  const double safeR = std::max(1.0, playableRadiusM);
  const std::string qLow = ToLowerCopy(queryOrTag);

  auto calcDistM = [&](const Math::Vec& d) -> double { return std::acos(std::clamp(oDir.dot(d.normalized()), -1.0, 1.0)) * safeR; };

  for (const auto& ps : derived.placedStructures)
  {
    if (!MatchesLocateQuery(qLow, ps.instanceId, ps.ruleId, ps.name, ps.nameZh, ps.templateId, ps.regionPreset, ps.tags))
      continue;
    StructureLocateHit h{};
    h.instanceId = ps.instanceId;
    h.ruleId = ps.ruleId;
    h.name = ps.name;
    h.nameZh = ps.nameZh;
    h.category = "structure";
    h.templateId = ps.templateId;
    h.regionPreset = ps.regionPreset;
    h.cellId = ps.cellId;
    h.sphereDir = ps.sphereDir;
    h.anchorPlayY = ps.anchorPlayY;
    h.distancePlayM = calcDistM(ps.sphereDir);
    h.tags = ps.tags;
    hits.push_back(std::move(h));
  }

  for (const auto& s : derived.placedSettlements)
  {
    std::vector<std::string> sTags = { "#settlement", "#town", "#" + ToLowerCopy(s.settlementType) };
    if (s.isCoastal || s.settlementType == "port_city")
      sTags.push_back("#port");
    if (s.isCapital)
      sTags.push_back("#capital");
    if (s.settlementType == "port_city" || s.settlementType == "town")
      sTags.push_back("#city");
    if (!MatchesLocateQuery(qLow, s.settlementId, s.settlementType, s.name, s.name, s.settlementType, s.biomeId, sTags))
      continue;
    StructureLocateHit h{};
    h.instanceId = s.settlementId;
    h.ruleId = s.settlementType;
    h.name = s.name;
    h.nameZh = s.name;
    h.category = "settlement";
    h.templateId = s.settlementType;
    h.regionPreset = Resolve1890sRegionPreset(s.biomeId, s.lithologyId, 14.0, 1.0, s.targetPlayY * 5.0);
    h.cellId = s.cellId;
    h.sphereDir = s.sphereDir;
    h.anchorPlayY = s.targetPlayY;
    h.distancePlayM = calcDistM(s.sphereDir);
    h.tags = std::move(sTags);
    hits.push_back(std::move(h));
  }

  for (const auto& w : derived.placedWonders)
  {
    std::vector<std::string> wTags = { "#wonder", "#landmark", "#" + ToLowerCopy(w.wonderId) };
    if (!MatchesLocateQuery(qLow, w.wonderId, w.sdfStamp, w.name, w.name, w.sdfStamp, w.scaleTier, wTags))
      continue;
    StructureLocateHit h{};
    h.instanceId = w.wonderId + "_" + std::to_string(w.cellId);
    h.ruleId = w.wonderId;
    h.name = w.name;
    h.nameZh = w.name;
    h.category = "wonder";
    h.templateId = w.sdfStamp;
    h.regionPreset = w.scaleTier;
    h.cellId = w.cellId;
    h.sphereDir = w.sphereDir;
    h.anchorPlayY = w.elevM / 5.0;
    h.distancePlayM = calcDistM(w.sphereDir);
    h.tags = std::move(wTags);
    hits.push_back(std::move(h));
  }

  std::sort(hits.begin(),
            hits.end(),
            [](const StructureLocateHit& a, const StructureLocateHit& b)
            {
              if (std::abs(a.distancePlayM - b.distancePlayM) > 1.0e-3)
                return a.distancePlayM < b.distancePlayM;
              return a.instanceId < b.instanceId;
            });

  const int cap = std::max(1, maxResults);
  if (static_cast<int>(hits.size()) > cap)
    hits.resize(static_cast<size_t>(cap));
  return hits;
}

std::vector<std::string> CollectPlanetStructureTags(const PlanetDerivedData& derived)
{
  std::set<std::string> unique;
  for (const auto& ps : derived.placedStructures)
  {
    for (const auto& t : ps.tags)
      if (!t.empty())
        unique.insert(ToLowerCopy(t));
  }
  if (!derived.placedSettlements.empty())
  {
    unique.insert("#settlement");
    unique.insert("#town");
    for (const auto& s : derived.placedSettlements)
      unique.insert("#" + ToLowerCopy(s.settlementType));
  }
  if (!derived.placedWonders.empty())
  {
    unique.insert("#wonder");
    unique.insert("#landmark");
  }
  return std::vector<std::string>(unique.begin(), unique.end());
}
} // namespace Derivia::WorldGen
