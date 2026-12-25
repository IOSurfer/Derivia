#include "DeriviaCore/Geoscience/Surface.hpp"
#include "DeriviaCore/Runtime/Session.hpp"
#include "DeriviaCore/WorldGen/ChunkSampler.hpp"
#include "DeriviaCore/WorldGen/PlanetPostProcess.hpp"
#include "DeriviaCore/WorldGen/PlanetSnapshotIO.hpp"
#include "DeriviaCore/WorldGen/StructureSystem.hpp"
#include "DeriviaCore/WorldGen/WorldCatalog.hpp"
#include "DeriviaCore/WorldGen/WorldProjection.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <limits>
#include <set>
#include <string>

using namespace Derivia;
using namespace Derivia::WorldGen;

namespace
{
Geo::PlanetarySurface MakeSyntheticContinentSurface(const Math::SurfaceGrid& grid)
{
  const int n = grid.Size();
  Geo::PlanetarySurface surf{};
  surf.cells.resize(n);
  for (int i = 0; i < n; ++i)
  {
    const Math::Vec c = grid.Center(i).normalized();
    auto& cs = surf.cells[i];
    if (c.z() > -0.25)
    {
      const double hill = 350.0 * std::sin(c.x() * 4.1) * std::cos(c.y() * 3.7);
      const double elev = 120.0 + 1900.0 * std::max(0.0, c.z() + 0.25) + std::max(-60.0, hill);
      cs.elevationMeters = std::max(25.0, elev);
      cs.waterDepthMeters = 0.0;
      cs.oceanFraction = 0.0;
    }
    else
    {
      cs.elevationMeters = -1400.0;
      cs.waterDepthMeters = 1400.0;
      cs.oceanFraction = 1.0;
    }
    cs.temperatureC = 24.0 - 28.0 * std::abs(c.z());
    cs.precipitationMetersYr = 0.25 + 2.0 * (0.5 + 0.5 * std::cos(c.x() * 3.0 + c.y() * 2.0));
    cs.crustalAgeMyr = 280.0;
  }
  return surf;
}

WorldGenCatalogs MakeMinimalStructureCatalog()
{
  WorldGenCatalogs wg{};
  BiomeDef bCoast{};
  bCoast.id = "temperate_forest";
  bCoast.name = "Temperate Forest";
  bCoast.minTempC = 6.0;
  bCoast.maxTempC = 22.0;
  bCoast.hasMinTemp = true;
  bCoast.hasMaxTemp = true;
  wg.biomes.push_back(bCoast);

  BiomeDef bAlpine{};
  bAlpine.id = "alpine_tundra";
  bAlpine.name = "Alpine Tundra";
  bAlpine.minTempC = -25.0;
  bAlpine.maxTempC = 6.0;
  bAlpine.hasMinTemp = true;
  bAlpine.hasMaxTemp = true;
  wg.biomes.push_back(bAlpine);

  BiomeDef bDesert{};
  bDesert.id = "hot_desert";
  bDesert.name = "Hot Desert";
  bDesert.minTempC = 14.0;
  bDesert.maxTempC = 45.0;
  bDesert.hasMinTemp = true;
  bDesert.hasMaxTemp = true;
  bDesert.maxPrecipM = 0.45;
  bDesert.hasMaxPrecip = true;
  wg.biomes.push_back(bDesert);

  BiomeDef bBamboo{};
  bBamboo.id = "bamboo_highland";
  bBamboo.name = "Bamboo Highland";
  bBamboo.minTempC = 16.0;
  bBamboo.maxTempC = 32.0;
  bBamboo.hasMinTemp = true;
  bBamboo.hasMaxTemp = true;
  bBamboo.minPrecipM = 1.4;
  bBamboo.hasMinPrecip = true;
  wg.biomes.push_back(bBamboo);

  wg.structureRules = BuildDefaultStructureCatalog();
  return wg;
}
} // namespace

TEST_CASE("StructureSystem default catalog and 1890s regional palette resolution")
{
  const auto catalog = BuildDefaultStructureCatalog();
  REQUIRE(catalog.size() == 11);

  int templates = 0;
  int splines = 0;
  int ruins = 0;
  for (const auto& r : catalog)
  {
    CHECK(!r.id.empty());
    CHECK(!r.templateId.empty());
    CHECK(!r.tags.empty());
    if (r.kind == StructureKind::Template)
    {
      ++templates;
      // Active 1890s templates must never carry medieval castle tags.
      for (const auto& t : r.tags)
      {
        CHECK(t != "#medieval");
        CHECK(t != "#castle");
      }
    }
    else if (r.kind == StructureKind::Spline)
    {
      ++splines;
      CHECK(r.beardifier == BeardifierMode::SplineAbutment);
    }
    else if (r.kind == StructureKind::Ruin)
    {
      ++ruins;
    }
  }
  CHECK(templates == 5);
  CHECK(splines == 3);
  CHECK(ruins == 3);

  CHECK(Resolve1890sRegionPreset("bamboo_highland", "Granitic", 20.0, 2.0, 400.0) == "bamboo_highland");
  CHECK(Resolve1890sRegionPreset("hot_desert", "Sandstone", 30.0, 0.15, 250.0) == "sandstone_oasis");
  CHECK(Resolve1890sRegionPreset("alpine_tundra", "Gneiss", -4.0, 0.9, 2400.0) == "alpine_boreal");
  CHECK(Resolve1890sRegionPreset("temperate_forest", "Limestone", 14.0, 1.0, 120.0) == "coastal_limestone");
}

TEST_CASE("StructureSystem places deterministic templates and splines without settlement overlap")
{
  Math::Icosphere grid(3);
  const auto surf = MakeSyntheticContinentSurface(grid);
  const auto wg = MakeMinimalStructureCatalog();
  constexpr double kRadiusM = 6371200.0;
  constexpr double kHScale = 50.0;
  constexpr double kVScale = 5.0;
  constexpr std::uint64_t kSeed = 20261225ULL;
  const double playableR = kRadiusM / kHScale;

  PlanetDerivedData d1{};
  d1.hydro = BuildHydrologyNetwork(grid, surf);
  PopulatePlanetDerivedData(grid, surf, nullptr, false, 0, kRadiusM, kVScale, kSeed, &wg, d1, kHScale);

  PlanetDerivedData d2{};
  d2.hydro = BuildHydrologyNetwork(grid, surf);
  PopulatePlanetDerivedData(grid, surf, nullptr, false, 0, kRadiusM, kVScale, kSeed, &wg, d2, kHScale);

  REQUIRE(!d1.placedStructures.empty());
  REQUIRE(d1.placedStructures.size() == d2.placedStructures.size());
  REQUIRE(!d1.structureIndex.Empty());

  int nTemplates = 0;
  int nSplines = 0;
  int nRuins = 0;
  for (size_t i = 0; i < d1.placedStructures.size(); ++i)
  {
    const auto& a = d1.placedStructures[i];
    const auto& b = d2.placedStructures[i];
    CHECK(a.instanceId == b.instanceId);
    CHECK(a.cellId == b.cellId);
    CHECK(a.anchorPlayY == Catch::Approx(b.anchorPlayY).margin(1e-9));
    CHECK(a.sphereDir.dot(b.sphereDir) == Catch::Approx(1.0).margin(1e-12));
    CHECK(a.anchorPlayY >= 1.5);

    if (a.kind == StructureKind::Template)
      ++nTemplates;
    else if (a.kind == StructureKind::Spline)
    {
      ++nSplines;
      CHECK(a.splineControlDirs.size() >= 3);
      CHECK(a.splineControlPlayY.size() == a.splineControlDirs.size());
    }
    else if (a.kind == StructureKind::Ruin)
      ++nRuins;

    // Must not overlap any settlement inner pad.
    for (const auto& s : d1.placedSettlements)
    {
      const double distM = std::acos(std::clamp(a.sphereDir.dot(s.sphereDir), -1.0, 1.0)) * playableR;
      CHECK(distM >= s.padRadiusM);
    }
  }
  CHECK(nTemplates >= 4);
  CHECK(nSplines >= 2);
  CHECK(nRuins >= 2);
}

TEST_CASE("StructureSystem Beardifier levels template pads and preserves viaduct river clearance")
{
  Math::Icosphere grid(3);
  const auto surf = MakeSyntheticContinentSurface(grid);
  const auto wg = MakeMinimalStructureCatalog();
  constexpr double kRadiusM = 6371200.0;
  constexpr double kHScale = 50.0;
  constexpr double kVScale = 5.0;
  constexpr std::uint64_t kSeed = 9091ULL;

  PlanetDerivedData drv{};
  drv.hydro = BuildHydrologyNetwork(grid, surf);
  PopulatePlanetDerivedData(grid, surf, nullptr, false, 0, kRadiusM, kVScale, kSeed, &wg, drv, kHScale);

  const PlacedStructure* tmpl = nullptr;
  const PlacedStructure* viaduct = nullptr;
  for (const auto& ps : drv.placedStructures)
  {
    if (!tmpl && ps.kind == StructureKind::Template)
      tmpl = &ps;
    if (!viaduct && ps.ruleId == "multi_arch_brick_viaduct")
      viaduct = &ps;
  }
  REQUIRE(tmpl != nullptr);

  WorldTerrainContext ctx{};
  ctx.grid = &grid;
  ctx.surface = &surf;
  ctx.radiusMeters = kRadiusM;
  ctx.horizontalScale = kHScale;
  ctx.verticalScale = kVScale;
  ctx.worldgen = &wg;
  ctx.derived = &drv;
  ctx.enableWonders = true;
  ctx.enableSettlements = true;
  ctx.enableRoads = true;
  ctx.enableFloraProps = true;
  ctx.enableStructures = true;

  // 1) Template footprint 5x5 grid must be flat and centered on anchorPlayY.
  {
    const TangentFrame frame = BuildTangentFrame(grid, tmpl->cellId, kRadiusM, kHScale);
    const std::uint64_t rSeed = kSeed ^ (static_cast<std::uint64_t>(tmpl->cellId) * 2654435761ULL);
    double sx = 0.0, sz = 0.0;
    ProjectSphereToLocal(frame, tmpl->sphereDir, sx, sz);
    const double cy = std::cos(tmpl->yawRad);
    const double sy = std::sin(tmpl->yawRad);

    double minY = std::numeric_limits<double>::infinity();
    double maxY = -std::numeric_limits<double>::infinity();
    for (int iz = -2; iz <= 2; ++iz)
    {
      for (int ix = -2; ix <= 2; ++ix)
      {
        const double lx = (static_cast<double>(ix) / 2.0) * (tmpl->footprintHalfW * 0.85);
        const double lz = (static_cast<double>(iz) / 2.0) * (tmpl->footprintHalfD * 0.85);
        const double wx = sx + lx * cy + lz * sy;
        const double wz = sz - lx * sy + lz * cy;
        const SampleDetail det = SampleAuthoritativeSurface(ctx, frame, wx, wz, 1.15, rSeed);
        minY = std::min(minY, det.height);
        maxY = std::max(maxY, det.height);
        CHECK(det.structurePadBlend > 0.95f);
        CHECK(det.waterDepthM <= 0.0f);
      }
    }
    CHECK((maxY - minY) < 0.08);
    CHECK(minY == Catch::Approx(tmpl->anchorPlayY).margin(0.08));
  }

  // 2) Viaduct middle span MUST NOT fill the terrain/river bed up to deckY and must keep smooth longitudinal grade.
  if (viaduct != nullptr)
  {
    const TangentFrame frame = BuildTangentFrame(grid, viaduct->cellId, kRadiusM, kHScale);
    const std::uint64_t rSeed = kSeed ^ (static_cast<std::uint64_t>(viaduct->cellId) * 2654435761ULL);
    double sx = 0.0, sz = 0.0;
    ProjectSphereToLocal(frame, viaduct->sphereDir, sx, sz);
    const SampleDetail midDet = SampleAuthoritativeSurface(ctx, frame, sx, sz, 1.15, rSeed);
    CHECK(midDet.height < viaduct->anchorPlayY - 1.5);
    REQUIRE(viaduct->splineControlDirs.size() >= 3);
    REQUIRE(viaduct->splineControlPlayY.size() == viaduct->splineControlDirs.size());
    for (size_t k = 0; k + 1 < viaduct->splineControlDirs.size(); ++k)
    {
      double ax = 0.0, az = 0.0, bx = 0.0, bz = 0.0;
      ProjectSphereToLocal(frame, viaduct->splineControlDirs[k], ax, az);
      ProjectSphereToLocal(frame, viaduct->splineControlDirs[k + 1], bx, bz);
      const double hDist = std::max(1.0, std::hypot(bx - ax, bz - az));
      const double grade = std::abs(viaduct->splineControlPlayY[k + 1] - viaduct->splineControlPlayY[k]) / hDist;
      CHECK(grade <= 0.18);
    }
  }
}

TEST_CASE("StructureSystem maintains watertight chunk seams and excludes flora inside pads")
{
  Math::Icosphere grid(3);
  const auto surf = MakeSyntheticContinentSurface(grid);
  const auto wg = MakeMinimalStructureCatalog();
  constexpr double kRadiusM = 6371200.0;
  constexpr double kHScale = 50.0;
  constexpr double kVScale = 5.0;
  constexpr std::uint64_t kSeed = 5150ULL;

  PlanetDerivedData drv{};
  drv.hydro = BuildHydrologyNetwork(grid, surf);
  PopulatePlanetDerivedData(grid, surf, nullptr, false, 0, kRadiusM, kVScale, kSeed, &wg, drv, kHScale);
  REQUIRE(!drv.placedStructures.empty());

  const PlacedStructure* tmpl = nullptr;
  for (const auto& ps : drv.placedStructures)
  {
    if (ps.kind == StructureKind::Template)
    {
      tmpl = &ps;
      break;
    }
  }
  REQUIRE(tmpl != nullptr);

  const TangentFrame frame = BuildTangentFrame(grid, tmpl->cellId, kRadiusM, kHScale);
  const std::uint64_t rSeed = kSeed ^ (static_cast<std::uint64_t>(tmpl->cellId) * 2654435761ULL);
  double sx = 0.0, sz = 0.0;
  ProjectSphereToLocal(frame, tmpl->sphereDir, sx, sz);

  constexpr double kChunkM = 128.0;
  constexpr int kRes = 24;
  const int cxA = static_cast<int>(std::floor(sx / kChunkM));
  const int czA = static_cast<int>(std::floor(sz / kChunkM));
  const int cxB = cxA + 1;

  WorldTerrainContext ctx{};
  ctx.grid = &grid;
  ctx.surface = &surf;
  ctx.radiusMeters = kRadiusM;
  ctx.horizontalScale = kHScale;
  ctx.verticalScale = kVScale;
  ctx.worldgen = &wg;
  ctx.derived = &drv;
  ctx.enableStructures = true;

  const ChunkData cA = BuildChunkData(ctx, frame, cxA, czA, kChunkM, kRes, 1.15, rSeed, true, false);
  const ChunkData cB = BuildChunkData(ctx, frame, cxB, czA, kChunkM, kRes, 1.15, rSeed, true, false);

  const int stride = kRes + 1;
  for (int iz = 0; iz <= kRes; ++iz)
  {
    const int idxA = iz * stride + kRes;
    const int idxB = iz * stride + 0;
    CHECK(std::abs(cA.heights[idxA] - cB.heights[idxB]) < 1.0e-6);
    CHECK(cA.smoothNormals[idxA].dot(cB.smoothNormals[idxB]) > 0.9999f);
  }

  // Zero flora spawns inside the inner flattened foundation footprint.
  for (const auto& sp : cA.spawns)
  {
    if (sp.category != "flora")
      continue;
    const double wx = cA.x0 + sp.lx;
    const double wz = cA.z0 + sp.lz;
    const double dist = std::hypot(wx - sx, wz - sz);
    CHECK(dist > std::min(tmpl->footprintHalfW, tmpl->footprintHalfD) * 0.75);
  }
}

TEST_CASE("StructureSystem /locate returns distance-sorted hits across tags, settlements, and wonders")
{
  Math::Icosphere grid(3);
  const auto surf = MakeSyntheticContinentSurface(grid);
  auto wg = MakeMinimalStructureCatalog();
  WonderDef wd{};
  wd.id = "test_monolith";
  wd.name = "Test Monolith";
  wd.sdfStamp = "monolith_arch_plateau";
  wd.maxInstances = 1;
  wg.wonders.push_back(wd);

  constexpr double kRadiusM = 6371200.0;
  constexpr double kHScale = 50.0;
  constexpr double kVScale = 5.0;
  constexpr std::uint64_t kSeed = 1890ULL;
  const double playableR = kRadiusM / kHScale;

  PlanetDerivedData drv{};
  drv.hydro = BuildHydrologyNetwork(grid, surf);
  PopulatePlanetDerivedData(grid, surf, nullptr, false, 0, kRadiusM, kVScale, kSeed, &wg, drv, kHScale);

  const Math::Vec originDir = grid.Center(0).normalized();
  const auto tags = CollectPlanetStructureTags(drv);
  CHECK(std::find(tags.begin(), tags.end(), "#1890s") != tags.end());
  CHECK(std::find(tags.begin(), tags.end(), "#spline") != tags.end());
  CHECK(std::find(tags.begin(), tags.end(), "#settlement") != tags.end());
  CHECK(std::find(tags.begin(), tags.end(), "#wonder") != tags.end());

  for (const char* q : { "#1890s", "#spline", "#viaduct", "#observatory", "#mill", "#settlement", "#all" })
  {
    const auto hits = LocateStructures(drv, originDir, playableR, q, 16);
    INFO("query=" << q);
    CHECK(!hits.empty());
    for (size_t i = 1; i < hits.size(); ++i)
      CHECK(hits[i].distancePlayM >= hits[i - 1].distancePlayM - 1.0e-3);
  }
}

TEST_CASE("PlanetSnapshotIO v4 round-trips placedStructures and rebuilds structureIndex")
{
  auto readAll = [](const std::string& p)
  {
    std::ifstream f(p);
    REQUIRE(f.good());
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  };
  const std::string cfg = Runtime::Configure(readAll("Data/example.json"), R"({"seed":1890,"mesh_level":3,"steps":2,"step_myr":5.0})");
  auto scenario = Runtime::Parse(cfg, readAll("Data/compositions.json"), readAll("Data/igrf14-2025.json"));
  const double radiusM = scenario.parameters.radiusKm * 1000.0;
  Runtime::Session sess(scenario);
  sess.Tick();

  Geo::ChunkIndex chunks(sess.Grid(), sess.Read(), radiusM);
  auto surf = Geo::ComputeSurface(sess.Grid(), chunks, Geo::SurfaceParameters::GeologicalCoarse());

  PlanetDerivedData derived{};
  derived.hydro = BuildHydrologyNetwork(sess.Grid(), surf);
  PopulatePlanetDerivedData(sess.Grid(), surf, nullptr, false, 0, radiusM, 5.0, 1890ULL, nullptr, derived, 50.0);
  REQUIRE(!derived.placedStructures.empty());

  PlanetSnapshotArchive src{};
  src.subdivision = 3;
  src.seed = 1890ULL;
  src.radiusMeters = radiusM;
  src.generationMs = 10.0;
  src.hasEras = false;
  src.capitalCell = 0;
  src.geoState = sess.Read();
  src.surface = surf;
  src.derived = derived;

  const std::filesystem::path snapPath = "Workspace/tmp_struct_snap.drvplnt";
  std::string err;
  REQUIRE(SavePlanetSnapshotFile(snapPath, src, &err));
  INFO(err);

  PlanetSnapshotArchive dst{};
  REQUIRE(LoadPlanetSnapshotFile(snapPath, dst, &err));
  INFO(err);

  REQUIRE(dst.derived.placedStructures.size() == src.derived.placedStructures.size());
  CHECK(!dst.derived.structureIndex.Empty());
  for (size_t i = 0; i < src.derived.placedStructures.size(); ++i)
  {
    const auto& a = src.derived.placedStructures[i];
    const auto& b = dst.derived.placedStructures[i];
    CHECK(a.instanceId == b.instanceId);
    CHECK(a.ruleId == b.ruleId);
    CHECK(a.kind == b.kind);
    CHECK(a.templateId == b.templateId);
    CHECK(a.regionPreset == b.regionPreset);
    CHECK(a.beardifier == b.beardifier);
    CHECK(a.anchorPlayY == Catch::Approx(b.anchorPlayY).margin(1e-12));
    CHECK(a.sphereDir.dot(b.sphereDir) == Catch::Approx(1.0).margin(1e-12));
    CHECK(a.tags == b.tags);
    CHECK(a.splineControlDirs.size() == b.splineControlDirs.size());
    CHECK(a.splineControlPlayY == b.splineControlPlayY);
  }

  std::error_code ec;
  std::filesystem::remove(snapPath, ec);
}

TEST_CASE("StructureSystem LoadStructureRulesJson validates and hot-reloads custom rules")
{
  CHECK(LoadStructureRulesJson("").empty());
  CHECK(LoadStructureRulesJson("{not valid json").empty());
  CHECK(LoadStructureRulesJson(R"({"rules": []})").empty());

  const std::string customJson = R"({
    "schema_version": 1,
    "rules": [
      {
        "id": "custom_beacon_tower",
        "name": "Custom Beacon Tower",
        "name_zh": "定制灯塔",
        "kind": "template",
        "template_id": "alpine_geodetic_observatory",
        "sim_tier": "SIM_WILDERNESS_COARSE",
        "beardifier": "beard_thin",
        "min_elev_m": 10.0,
        "max_elev_m": 5000.0,
        "max_instances": 6,
        "min_spacing_play_m": 2200.0,
        "tags": ["beacon", "#custom_test"],
        "weight": 1.8
      }
    ]
  })";
  const auto rules = LoadStructureRulesJson(customJson);
  REQUIRE(rules.size() == 1);
  CHECK(rules[0].id == "custom_beacon_tower");
  CHECK(rules[0].nameZh == "定制灯塔");
  CHECK(rules[0].maxInstances == 6);
  CHECK(rules[0].minSpacingPlayM == Catch::Approx(2200.0).margin(1e-6));
  CHECK(rules[0].weight == Catch::Approx(1.8).margin(1e-6));
  REQUIRE(rules[0].tags.size() == 2);
  CHECK(rules[0].tags[0] == "#beacon");
  CHECK(rules[0].tags[1] == "#custom_test");

  Math::Icosphere grid(3);
  const auto surf = MakeSyntheticContinentSurface(grid);
  WorldGenCatalogs wg = MakeMinimalStructureCatalog();
  wg.structureRules = rules;
  PlanetDerivedData drv{};
  drv.hydro = BuildHydrologyNetwork(grid, surf);
  PopulatePlanetDerivedData(grid, surf, nullptr, false, 0, 6371200.0, 5.0, 1899ULL, &wg, drv, 50.0);
  REQUIRE(!drv.placedStructures.empty());
  for (const auto& ps : drv.placedStructures)
  {
    CHECK(ps.ruleId == "custom_beacon_tower");
  }
}
