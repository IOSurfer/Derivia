#include "DeriviaCore/Runtime/Session.hpp"
#include "DeriviaCore/WorldGen/CellSimulation.hpp"
#include "DeriviaCore/WorldGen/ChunkDiskCache.hpp"
#include "DeriviaCore/WorldGen/ChunkSampler.hpp"
#include "DeriviaCore/WorldGen/GeomorphOperators.hpp"
#include "DeriviaCore/WorldGen/LandformCompetition.hpp"
#include "DeriviaCore/WorldGen/PlanetAtlas.hpp"
#include "DeriviaCore/WorldGen/PlanetPostProcess.hpp"
#include "DeriviaCore/WorldGen/PlanetSnapshotIO.hpp"
#include "DeriviaCore/WorldGen/RuleGraph.hpp"
#include "DeriviaCore/WorldGen/WorldCatalog.hpp"
#include "DeriviaCore/WorldGen/WorldGenTuning.hpp"
#include "DeriviaCore/WorldGen/WorldProjection.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <numbers>

using namespace Derivia;
using namespace Derivia::WorldGen;

TEST_CASE("RuleGraphEngine exposes built-in nodes including CustomExpr and spherical operators")
{
  const auto defs = RuleGraphEngine::GetNodeDefs();
  REQUIRE(defs.size() >= 34);
  bool hasExpr = false;
  bool hasNb = false;
  bool hasDist = false;
  bool hasSNoise = false;
  bool hasOutSuit = false;
  for (const auto& d : defs)
  {
    if (d.type == "CustomExpr")
      hasExpr = d.inputs.size() == 4;
    else if (d.type == "SphereNeighborhood")
      hasNb = true;
    else if (d.type == "SphereDistanceField")
      hasDist = true;
    else if (d.type == "SphereNoise3D")
      hasSNoise = true;
    else if (d.type == "OutputSuitability")
      hasOutSuit = true;
  }
  CHECK(hasExpr);
  CHECK(hasNb);
  CHECK(hasDist);
  CHECK(hasSNoise);
  CHECK(hasOutSuit);
}

TEST_CASE("RuleGraphEngine validates CustomExpr syntax and evaluates modulation pins accurately")
{
  const std::string badExpr = R"json({"nodes":[{"id":"e","type":"CustomExpr","params":{"expr":"a + * ???"}}],"edges":[]})json";
  const auto vrBad = RuleGraphEngine::ValidateGraph(badExpr);
  CHECK_FALSE(vrBad.ok);
  CHECK_FALSE(vrBad.errors.empty());

  const std::string goodExpr = R"json({
    "nodes": [
      {"id":"c1","type":"CustomExpr","params":{"expr":"20.0"}},
      {"id":"e1","type":"CustomExpr","params":{"expr":"clamp(a * 0.5 + sin(p1) * 10.0, -50.0, 200.0)","p1":1.57079632679}},
      {"id":"out","type":"OutputTerrain"}
    ],
    "edges": [
      {"from_node":"c1","from_pin":"out","to_node":"e1","to_pin":"a"},
      {"from_node":"e1","from_pin":"out","to_node":"out","to_pin":"height"}
    ]
  })json";
  const auto evExpr = RuleGraphEngine::EvaluateGraph(goodExpr, 0, 0.0, 0.0, 128.0, 16, 42, "e1", nullptr, 5.0);
  REQUIRE(evExpr.ok);
  CHECK(evExpr.meanHeightM == Catch::Approx(20.0).margin(0.05));

  const std::string gUnmod = R"json({
    "nodes": [
      {"id":"fbm","type":"NoiseFbm2D","params":{"freq":0.012,"octaves":3,"amp":40.0}},
      {"id":"out","type":"OutputTerrain"}
    ],
    "edges": [{"from_node":"fbm","from_pin":"value","to_node":"out","to_pin":"height"}]
  })json";
  const std::string gMod = R"json({
    "nodes": [
      {"id":"half","type":"CustomExpr","params":{"expr":"0.5"}},
      {"id":"fbm","type":"NoiseFbm2D","params":{"freq":0.012,"octaves":3,"amp":40.0}},
      {"id":"out","type":"OutputTerrain"}
    ],
    "edges": [
      {"from_node":"half","from_pin":"out","to_node":"fbm","to_pin":"amp_mod"},
      {"from_node":"fbm","from_pin":"value","to_node":"out","to_pin":"height"}
    ]
  })json";
  const auto evU = RuleGraphEngine::EvaluateGraph(gUnmod, 0, 0.0, 0.0, 256.0, 32, 20261219, "fbm", nullptr, 5.0);
  const auto evM = RuleGraphEngine::EvaluateGraph(gMod, 0, 0.0, 0.0, 256.0, 32, 20261219, "fbm", nullptr, 5.0);
  REQUIRE(evU.ok);
  REQUIRE(evM.ok);
  REQUIRE(evU.reliefM > 1.0);
  CHECK((evM.reliefM / evU.reliefM) == Catch::Approx(0.5).margin(0.02));
}

TEST_CASE("RuleGraphEngine hot-reloads macros, expands them recursively, and evaluates height grids")
{
  const std::string macroJson = R"json({
    "macro_id": "test_double_macro",
    "name": "Double Field",
    "inputs": [{"name":"x_in","type":"scalar","targets":[{"node":"e","pin":"a"}]}],
    "outputs": [{"name":"y_out","type":"scalar","source_node":"e","source_pin":"out"}],
    "params": [{"name":"gain","type":"float","default":2.0,"min":0.0,"max":10.0,"target_node":"e","target_param":"p1"}],
    "nodes": [{"id":"e","type":"CustomExpr","params":{"expr":"a * p1","p1":2.0}}],
    "edges": []
  })json";
  std::string err;
  REQUIRE(RuleGraphEngine::ReloadMacroJson(macroJson, &err));

  const std::string g = R"json({
    "nodes": [
      {"id":"src","type":"CustomExpr","params":{"expr":"15.0"}},
      {"id":"m","type":"Macro:test_double_macro","params":{"gain":3.0}},
      {"id":"out","type":"OutputTerrain"}
    ],
    "edges": [
      {"from_node":"src","from_pin":"out","to_node":"m","to_pin":"x_in"},
      {"from_node":"m","from_pin":"y_out","to_node":"out","to_pin":"height"}
    ]
  })json";
  const auto ev = RuleGraphEngine::EvaluateGraph(g, 0, 0.0, 0.0, 128.0, 16, 7, "m", nullptr, 5.0);
  REQUIRE(ev.ok);
  CHECK(ev.meanHeightM == Catch::Approx(45.0).margin(0.05));

  std::vector<double> gridH;
  REQUIRE(RuleGraphEngine::EvaluateHeightGrid(g, -64.0, -64.0, 128.0, 8, 7ULL, nullptr, 5.0, gridH, 2));
  REQUIRE(gridH.size() == 81);
  CHECK(gridH[40] == Catch::Approx(45.0).margin(0.05));

  const std::string exBadMacro = R"json({"nodes":[{"id":"x","type":"Macro:does_not_exist"}],"edges":[]})json";
  CHECK_FALSE(RuleGraphEngine::ValidateGraph(exBadMacro).ok);
}

TEST_CASE("ComputePlanetTopology and MRF Softmax landform competition operate cleanly on SurfaceGrid")
{
  Math::Icosphere grid(2);
  const int n = grid.Size();
  Geo::PlanetarySurface surf{};
  surf.cells.resize(n);
  for (int i = 0; i < n; ++i)
  {
    const Math::Vec d = grid.Center(i).normalized();
    const double elev = (d.z() > 0.15) ? (200.0 + 1800.0 * std::max(0.0, d.x())) : -1200.0;
    surf.cells[i].elevationMeters = elev;
    surf.cells[i].waterDepthMeters = elev <= 0.0 ? -elev : 0.0;
    surf.cells[i].temperatureC = 28.0 - 40.0 * std::abs(d.z());
    surf.cells[i].precipitationMetersYr = 1.0 + 0.4 * d.y();
    surf.cells[i].crustalAgeMyr = 250.0;
  }

  std::vector<RiverCellLink> rivers;
  rivers.push_back({ 0, 1, 2, 180.0 });
  const auto topo = ComputePlanetTopology(grid, surf, rivers);
  REQUIRE(static_cast<int>(topo.coastalDistNorm.size()) == n);
  REQUIRE(static_cast<int>(topo.tpi1Ring.size()) == n);
  REQUIRE(static_cast<int>(topo.relief1Ring.size()) == n);
  REQUIRE(static_cast<int>(topo.basinEnclosure.size()) == n);
  CHECK(topo.riverOrder[0] == Catch::Approx(2.0));

  PlanetCellInputs pi;
  pi.nCells = n;
  pi.neighbors.resize(n);
  pi.dirX.resize(n);
  pi.dirY.resize(n);
  pi.dirZ.resize(n);
  pi.isLand.resize(n);
  pi.elevM.resize(n);
  pi.tempC.resize(n);
  pi.precipM.resize(n);
  pi.weathering01.assign(n, 0.5);
  pi.tectonicStrain.assign(n, 0.5);
  pi.crustAgeNorm.assign(n, 0.4);
  pi.coastalDistNorm = topo.coastalDistNorm;
  pi.lithology.assign(n, "Sedimentary");
  pi.tpi1Ring = topo.tpi1Ring;
  pi.tpi3Ring = topo.tpi3Ring;
  pi.relief1Ring = topo.relief1Ring;
  pi.basinEnclosure = topo.basinEnclosure;
  pi.riverOrder = topo.riverOrder;
  pi.riverDischarge = topo.riverDischarge;
  pi.latitudeAbs = topo.latitudeAbs;
  pi.rainShadow = topo.rainShadow;

  int sampleLand = -1;
  for (int i = 0; i < n; ++i)
  {
    const auto nbs = grid.Neighbors(i);
    pi.neighbors[i].assign(nbs.begin(), nbs.end());
    const Math::Vec d = grid.Center(i).normalized();
    pi.dirX[i] = d.x();
    pi.dirY[i] = d.y();
    pi.dirZ[i] = d.z();
    pi.isLand[i] = surf.cells[i].elevationMeters > 0.0 ? 1 : 0;
    if (pi.isLand[i] && sampleLand < 0)
      sampleLand = i;
    pi.elevM[i] = surf.cells[i].elevationMeters;
    pi.tempC[i] = surf.cells[i].temperatureC;
    pi.precipM[i] = surf.cells[i].precipitationMetersYr;
  }
  REQUIRE(sampleLand >= 0);

  LandformCompetitionConfig cfg;
  cfg.mrfIterations = 2;
  cfg.mrfCoherence = 1.25;
  cfg.mrfAdjacencyStrength = 0.6;
  LandformRuleSpec rFan;
  rFan.landformId = "piedmont_fan";
  rFan.weight = 1.5;
  rFan.distGraphJson = R"json({
    "nodes": [
      {"id":"cell","type":"InputPlanetCell"},
      {"id":"nb","type":"SphereNeighborhood","params":{"op":"diff_from_max","radius_hops":1}},
      {"id":"rc","type":"ResponseCurve","params":{"mode":"ramp_up","min_val":0.0,"opt_low":200.0,"opt_high":1000.0,"max_val":900.0}},
      {"id":"out","type":"OutputSuitability","params":{"weight":1.5,"coherence":1.1}}
    ],
    "edges": [
      {"from_node":"cell","from_pin":"elev_m","to_node":"nb","to_pin":"field"},
      {"from_node":"nb","from_pin":"out","to_node":"rc","to_pin":"field"},
      {"from_node":"rc","from_pin":"fitness","to_node":"out","to_pin":"suitability"}
    ]
  })json";
  LandformRuleSpec rHigh;
  rHigh.landformId = "granite_highlands";
  rHigh.weight = 0.85;
  cfg.rules = { rFan, rHigh };
  cfg.adjacencies.push_back({ "piedmont_fan", "granite_highlands", 0.8 });

  const auto field0 = ComputePlanetLandformField(cfg, pi, 12345ULL, 0, nullptr, nullptr, -1.0, 0);
  const auto field2 = ComputePlanetLandformField(cfg, pi, 12345ULL, 0, nullptr, nullptr, -1.0, 2);
  REQUIRE(field2.targetGraphEval.ok);
  CHECK(field0.nCells == n);
  CHECK(field2.nRules == 2);

  double pSum = 0.0;
  for (int k = 0; k < field2.nRules; ++k)
    pSum += field2.probs[static_cast<size_t>(k) * n + sampleLand];
  CHECK(pSum == Catch::Approx(1.0).margin(1e-6));

  const auto rep = ExplainPlanetCell(cfg, field2, pi, sampleLand);
  CHECK(rep.ok);
  CHECK(rep.rankings.size() == 2);
  CHECK(rep.summary.find("Softmax ranking") != std::string::npos);
}

TEST_CASE("WorldProjection tangent frame and Mercator round-trip")
{
  Math::Icosphere grid(1);
  const int originCell = 0;
  const TangentFrame frame = BuildTangentFrame(grid, originCell, 6371200.0, 50.0);
  CHECK(frame.playableRadiusM == Catch::Approx(127424.0).margin(1e-3));

  double lx = 999.0;
  double lz = 999.0;
  ProjectSphereToLocal(frame, frame.originDir, lx, lz);
  CHECK(lx == Catch::Approx(0.0).margin(1e-6));
  CHECK(lz == Catch::Approx(0.0).margin(1e-6));

  const Math::Vec d = LocalToSphereDir(frame, 1250.0, -750.0);
  double rx = 0.0;
  double rz = 0.0;
  ProjectSphereToLocal(frame, d, rx, rz);
  CHECK(rx == Catch::Approx(1250.0).margin(1e-2));
  CHECK(rz == Catch::Approx(-750.0).margin(1e-2));

  const auto [u, v] = SphereDirToMercatorUv(Math::Vec(0.5, -0.4, 0.25).normalized());
  const Math::Vec dBack = MercatorUvToSphereDir(u, v);
  CHECK(dBack.dot(Math::Vec(0.5, -0.4, 0.25).normalized()) == Catch::Approx(1.0).margin(1e-6));

  CHECK(HashString64("danxia_stepped_mesa") == HashString64("danxia_stepped_mesa"));
  CHECK(HashString64("danxia_stepped_mesa") != HashString64("piedmont_fan"));
  CHECK(Hash01(42ULL, 7, 13) >= 0.0);
  CHECK(Hash01(42ULL, 7, 13) < 1.0);
}

TEST_CASE("WorldCatalog loads JSON catalogs and evaluates env predicates")
{
  const auto tmpDir = std::filesystem::temp_directory_path() / "derivia_worldgen_catalog_test";
  std::filesystem::remove_all(tmpDir);
  std::filesystem::create_directories(tmpDir / "catalogs");
  std::filesystem::create_directories(tmpDir / "bindings");

  {
    std::ofstream(tmpDir / "catalogs" / "lithologies.json") << R"json({
      "lithologies": [
        {"id":"test_granite","name":"Test Granite","source_lithology":"Granitic","shader_pattern":3,"tags":["rock","felsic"]}
      ]
    })json";
    std::ofstream(tmpDir / "catalogs" / "landforms.json") << R"json({
      "landforms": [
        {"id":"test_mesa","name":"Test Mesa","geometry":{"relief_amp_m":120.0,"terrace_strength":0.6}}
      ]
    })json";
    std::ofstream(tmpDir / "catalogs" / "biomes.json") << R"json({
      "biomes": [
        {"id":"test_forest","name":"Test Forest","priority":10,"min_temp_c":5.0,"max_temp_c":25.0,"min_precip_m":0.5}
      ]
    })json";
    std::ofstream(tmpDir / "catalogs" / "wonders.json") << R"json({
      "wonders": [
        {"id":"test_arch","name":"Test Arch","sdf_stamp":"monolith_arch_plateau","radius_m":600.0,"relief_m":140.0,"max_instances_per_planet":1}
      ]
    })json";
    std::ofstream(tmpDir / "bindings" / "landform_selection.json") << R"json({
      "competition_temp": 0.30,
      "mrf_iterations": 1,
      "rules": [
        {"id":"r_mesa","landform_id":"test_mesa","weight":1.2,"env_predicate":{"min_elev_m":100.0}}
      ]
    })json";
  }

  const WorldGenCatalogs wg = LoadWorldGenDir(tmpDir.string());
  CHECK(wg.lithologies.size() == 1);
  CHECK(wg.landforms.size() == 1);
  CHECK(wg.biomes.size() == 1);
  CHECK(wg.wonders.size() == 1);
  CHECK(wg.competition.rules.size() == 1);
  CHECK(wg.competition.competitionTemp == Catch::Approx(0.30).margin(1e-6));
  CHECK(HasTag(wg.lithologies[0].tags, "felsic"));
  CHECK(MatchesEnv(wg.competition.rules[0].pred, 15.0, 1.0, 500.0, 10.0, 0.5, "Granitic"));
  CHECK_FALSE(MatchesEnv(wg.competition.rules[0].pred, 15.0, 1.0, 20.0, 10.0, 0.5, "Granitic"));

  std::filesystem::remove_all(tmpDir);
}

TEST_CASE("PlanetPostProcess builds Strahler hydrology and derives wonders and settlements")
{
  Math::Icosphere grid(2);
  const int n = grid.Size();
  Geo::PlanetarySurface surf{};
  surf.cells.resize(n);
  for (int i = 0; i < n; ++i)
  {
    const Math::Vec c = grid.Center(i).normalized();
    auto& cs = surf.cells[i];
    if (c.z() > -0.15)
    {
      cs.elevationMeters = 100.0 + 1800.0 * std::max(0.0, c.z() + 0.15);
      cs.waterDepthMeters = 0.0;
      cs.oceanFraction = 0.0;
    }
    else
    {
      cs.elevationMeters = -1200.0;
      cs.waterDepthMeters = 1200.0;
      cs.oceanFraction = 1.0;
    }
    cs.temperatureC = 14.0;
    cs.precipitationMetersYr = 1.4;
    cs.crustalAgeMyr = 250.0;
  }

  WorldGenCatalogs wg{};
  WonderDef wd{};
  wd.id = "grand_test_peak";
  wd.name = "Grand Test Peak";
  wd.sdfStamp = "monolith_arch_plateau";
  wd.maxInstances = 1;
  wg.wonders.push_back(wd);
  BiomeDef bm{};
  bm.id = "temperate_forest";
  bm.name = "Temperate Forest";
  wg.biomes.push_back(bm);

  PlanetDerivedData derived{};
  derived.hydro = BuildHydrologyNetwork(grid, surf);
  CHECK(!derived.hydro.terrainRivers.empty());
  CHECK(derived.hydro.cellRivers.size() == static_cast<size_t>(n));
  CHECK(derived.hydro.maxStrahler >= 1);

  PopulatePlanetDerivedData(grid, surf, nullptr, false, 0, 6371200.0, 5.0, 777ULL, &wg, derived);
  CHECK(derived.topology.coastalDistNorm.size() == static_cast<size_t>(n));
  CHECK(derived.cellWeathering.size() == static_cast<size_t>(n));
  CHECK(derived.placedWonders.size() == 1);
  CHECK(!derived.placedSettlements.empty());
}

TEST_CASE("ChunkSampler builds deterministic seamless chunks and spawns")
{
  Math::Icosphere grid(2);
  const int n = grid.Size();
  Geo::PlanetarySurface surf{};
  surf.cells.resize(n);
  int landCell = 0;
  for (int i = 0; i < n; ++i)
  {
    const Math::Vec c = grid.Center(i).normalized();
    auto& cs = surf.cells[i];
    cs.elevationMeters = (c.z() > -0.1) ? (320.0 + 900.0 * std::max(0.0, c.z())) : -900.0;
    cs.waterDepthMeters = cs.elevationMeters > 0.0 ? 0.0 : 900.0;
    cs.oceanFraction = cs.elevationMeters > 0.0 ? 0.0 : 1.0;
    cs.temperatureC = 14.0;
    cs.precipitationMetersYr = 1.2;
    if (cs.elevationMeters > 400.0 && landCell == 0)
      landCell = i;
  }

  PlanetDerivedData derived{};
  derived.hydro = BuildHydrologyNetwork(grid, surf);
  PopulatePlanetDerivedData(grid, surf, nullptr, false, landCell, 6371200.0, 5.0, 2026ULL, nullptr, derived);

  std::vector<TerrainRule> rules;
  rules.push_back(TerrainRule{});
  WorldTerrainContext ctx{};
  ctx.grid = &grid;
  ctx.surface = &surf;
  ctx.rules = &rules;
  ctx.derived = &derived;
  ctx.horizontalScale = 50.0;
  ctx.verticalScale = 5.0;

  const TangentFrame frame = BuildTangentFrame(grid, landCell, 6371200.0, 50.0);
  const ChunkData c0a = BuildChunkData(ctx, frame, 0, 0, 128.0, 16, 1.0, 2026ULL, true);
  const ChunkData c0b = BuildChunkData(ctx, frame, 0, 0, 128.0, 16, 1.0, 2026ULL, true);
  const ChunkData c1 = BuildChunkData(ctx, frame, 1, 0, 128.0, 16, 1.0, 2026ULL, false);

  REQUIRE(c0a.heights.size() == static_cast<size_t>(17 * 17));
  REQUIRE(c0a.spawns.size() == c0b.spawns.size());
  REQUIRE(!c0a.spawns.empty());
  CHECK(c0a.spawns[0].kind == "expedition_beacon");
  CHECK(c0a.spawns[0].y == Catch::Approx(c0b.spawns[0].y).margin(1e-9));

  // Verify exact shared border heights between chunk (0,0) east edge and chunk (1,0) west edge.
  for (int iz = 0; iz <= 16; ++iz)
  {
    const double hEast = c0a.heights[iz * 17 + 16];
    const double hWest = c1.heights[iz * 17 + 0];
    CHECK(hEast == Catch::Approx(hWest).margin(1e-9));
  }
}

TEST_CASE("WorldGenTuning loads Data/worldgen_tuning.json and propagates overrides")
{
  const WorldGenTuning canonical = LoadWorldGenTuningFile("Data/worldgen_tuning.json");
  CHECK(canonical.hydrology.maxStrahlerOrder == 6);
  CHECK(canonical.hydrology.maxTerrainRivers == 2400);
  CHECK(canonical.geochemistry.hydroCuThresholdPpm == Catch::Approx(105.0).margin(1e-6));
  CHECK(canonical.terrainSynthesis.troposphericLapseRateCPerM == Catch::Approx(0.0065).margin(1e-7));
  CHECK(canonical.chunkSpawns.maxFloraPerChunk == 240);
  CHECK(canonical.chunkSpawns.maxOutcropsPerChunk == 6);
  CHECK(canonical.chunkSpawns.selfThinningGridRes == 16);
  CHECK_FALSE(canonical.chunkSpawns.clutteredPropSubstrings.empty());

  const auto tmpPath = std::filesystem::temp_directory_path() / "derivia_tuning_override_test.json";
  std::ofstream(tmpPath) << R"json({
    "hydrology": { "max_terrain_rivers": 128 },
    "chunk_spawns": { "max_outcrops_per_chunk": 3 }
  })json";
  const WorldGenTuning overridden = LoadWorldGenTuningFile(tmpPath.string());
  CHECK(overridden.hydrology.maxTerrainRivers == 128);
  CHECK(overridden.chunkSpawns.maxOutcropsPerChunk == 3);
  CHECK(overridden.chunkSpawns.maxFloraPerChunk == 240);
  std::filesystem::remove(tmpPath);

  // Serialization round-trip
  const std::string serialized = SerializeWorldGenTuningJson(overridden);
  const WorldGenTuning roundTripped = ParseWorldGenTuningJson(serialized);
  CHECK(roundTripped.hydrology.maxTerrainRivers == 128);
  CHECK(roundTripped.chunkSpawns.maxOutcropsPerChunk == 3);
  CHECK(roundTripped.geochemistry.hydroCuThresholdPpm == Catch::Approx(overridden.geochemistry.hydroCuThresholdPpm).margin(1e-6));
  CHECK(roundTripped.terrainSynthesis.roadMaxMeanderM == Catch::Approx(overridden.terrainSynthesis.roadMaxMeanderM).margin(1e-6));
  CHECK(roundTripped.settlementPads.portPadRadiusM == Catch::Approx(overridden.settlementPads.portPadRadiusM).margin(1e-6));
}

TEST_CASE("KdTree3 wonder and settlement indices match linear sampling exactly")
{
  Math::Icosphere grid(2);
  const int n = grid.Size();
  Geo::PlanetarySurface surf{};
  surf.cells.resize(n);
  int landCell = 0;
  for (int i = 0; i < n; ++i)
  {
    const Math::Vec c = grid.Center(i).normalized();
    auto& cs = surf.cells[i];
    cs.elevationMeters = (c.z() > -0.1) ? (350.0 + 900.0 * std::max(0.0, c.z())) : -900.0;
    cs.waterDepthMeters = cs.elevationMeters > 0.0 ? 0.0 : 900.0;
    cs.oceanFraction = cs.elevationMeters > 0.0 ? 0.0 : 1.0;
    cs.temperatureC = 14.0;
    cs.precipitationMetersYr = 1.2;
    if (cs.elevationMeters > 400.0 && landCell == 0)
      landCell = i;
  }

  WorldGenCatalogs wg{};
  WonderDef wd{};
  wd.id = "kdtree_test_mesa";
  wd.name = "KDTree Mesa";
  wd.sdfStamp = "monolith_arch_plateau";
  wd.radiusM = 640.0;
  wd.reliefM = 120.0;
  wd.maxInstances = 2;
  wg.wonders.push_back(wd);

  PlanetDerivedData indexed{};
  indexed.hydro = BuildHydrologyNetwork(grid, surf);
  PopulatePlanetDerivedData(grid, surf, nullptr, false, landCell, 6371200.0, 5.0, 1234ULL, &wg, indexed);
  REQUIRE(!indexed.placedWonders.empty());
  REQUIRE(!indexed.wonderIndex.Empty());
  REQUIRE(!indexed.settlementIndex.Empty());

  // Copy without spatial indices to compare directly against linear scan fallback.
  PlanetDerivedData linearOnly = indexed;
  linearOnly.wonderIndex.Clear();
  linearOnly.settlementIndex.Clear();

  const auto& pw = indexed.placedWonders.front();
  const TangentFrame frameW = BuildTangentFrame(grid, pw.cellId, 6371200.0, 50.0);
  std::vector<TerrainRule> rules{ TerrainRule{} };

  WorldTerrainContext ctxIdx{};
  ctxIdx.grid = &grid;
  ctxIdx.surface = &surf;
  ctxIdx.rules = &rules;
  ctxIdx.derived = &indexed;
  ctxIdx.horizontalScale = 50.0;
  ctxIdx.verticalScale = 5.0;

  WorldTerrainContext ctxLin = ctxIdx;
  ctxLin.derived = &linearOnly;

  for (double ox : { -400.0, -120.0, 0.0, 180.0, 520.0 })
  {
    for (double oz : { -320.0, 0.0, 240.0 })
    {
      const SampleDetail a = SampleWorldSurface(ctxIdx, frameW, ox, oz, 1.0, 1234ULL);
      const SampleDetail b = SampleWorldSurface(ctxLin, frameW, ox, oz, 1.0, 1234ULL);
      CHECK(a.height == Catch::Approx(b.height).margin(1e-9));
      CHECK(a.wonderId == b.wonderId);
      CHECK(a.settlementId == b.settlementId);
    }
  }

  const auto& ps = indexed.placedSettlements.front();
  const TangentFrame frameS = BuildTangentFrame(grid, ps.cellId, 6371200.0, 50.0);
  for (double ox : { -140.0, -40.0, 0.0, 80.0 })
  {
    const SampleDetail a = SampleWorldSurface(ctxIdx, frameS, ox, 20.0, 1.0, 1234ULL);
    const SampleDetail b = SampleWorldSurface(ctxLin, frameS, ox, 20.0, 1.0, 1234ULL);
    CHECK(a.height == Catch::Approx(b.height).margin(1e-9));
    CHECK(a.settlementId == b.settlementId);
  }
}

TEST_CASE("RuleGraphEngine PoissonPrune enforces exact min_radius clearance via DynamicHashGrid2")
{
  const std::string g = R"json({
    "nodes": [
      {"id":"h","type":"NoiseFbm2D","params":{"freq":0.01,"octaves":2,"amp":12.0}},
      {"id":"d","type":"CustomExpr","params":{"expr":"1.0"}},
      {"id":"s","type":"SurfaceSampler","params":{"spacing_m":6.0,"jitter":0.8,"min_density":0.0,"species_id":"pine"}},
      {"id":"p","type":"PoissonPrune","params":{"rule_name":"clearance","min_radius_m":14.0,"scale_min":0.8,"scale_max":1.2}},
      {"id":"out","type":"OutputScatter"}
    ],
    "edges": [
      {"from_node":"h","from_pin":"value","to_node":"s","to_pin":"height"},
      {"from_node":"d","from_pin":"out","to_node":"s","to_pin":"density"},
      {"from_node":"s","from_pin":"points","to_node":"p","to_pin":"points"},
      {"from_node":"p","from_pin":"points","to_node":"out","to_pin":"a"}
    ]
  })json";
  const auto ev = RuleGraphEngine::EvaluateGraph(g, 0, 0.0, 0.0, 192.0, 24, 999, "p", nullptr, 5.0);
  REQUIRE(ev.ok);
  REQUIRE(ev.finalPoints.size() >= 20);
  const double minR = 14.0 - 1e-6;
  for (size_t i = 0; i < ev.finalPoints.size(); ++i)
  {
    for (size_t j = i + 1; j < ev.finalPoints.size(); ++j)
    {
      const double dx = ev.finalPoints[i].wx - ev.finalPoints[j].wx;
      const double dz = ev.finalPoints[i].wz - ev.finalPoints[j].wz;
      CHECK(std::hypot(dx, dz) >= minR);
    }
  }
}

TEST_CASE("ComputeWorldGenContentHash is deterministic and reacts to tuning and graph changes")
{
  WorldGenCatalogs wg{};
  wg.tuning = LoadWorldGenTuningFile("Data/worldgen_tuning.json");
  LandformDef lf{};
  lf.id = "test_mesa";
  lf.terrainGraphJson = "{}";
  wg.landforms.push_back(lf);

  const std::string h1 = ComputeWorldGenContentHash(wg);
  const std::string h2 = ComputeWorldGenContentHash(wg);
  REQUIRE(h1.size() == 16);
  CHECK(h1 == h2);

  wg.tuning.chunkSpawns.maxFloraPerChunk += 1;
  const std::string h3 = ComputeWorldGenContentHash(wg);
  CHECK(h3 != h1);

  wg.tuning.chunkSpawns.maxFloraPerChunk -= 1;
  CHECK(ComputeWorldGenContentHash(wg) == h1);

  wg.landforms[0].terrainGraphJson = R"json({"nodes":[]})json";
  CHECK(ComputeWorldGenContentHash(wg) != h1);
}

TEST_CASE("PlanetSnapshotIO round-trips full L3 planet state and rejects corrupted files")
{
  auto readAll = [](const std::string& p)
  {
    std::ifstream f(p);
    REQUIRE(f.good());
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  };
  const std::string cfg = Runtime::Configure(readAll("Data/example.json"), R"({"seed":777,"mesh_level":3,"steps":3,"step_myr":5.0})");
  auto scenario = Runtime::Parse(cfg, readAll("Data/compositions.json"), readAll("Data/igrf14-2025.json"));
  const double radiusM = scenario.parameters.radiusKm * 1000.0;
  Runtime::Session sess(scenario);
  for (int i = 0; i < 3; ++i)
    sess.Tick();

  Geo::ChunkIndex chunks(sess.Grid(), sess.Read(), radiusM);
  auto surf = Geo::ComputeSurface(sess.Grid(), chunks, Geo::SurfaceParameters::GeologicalCoarse());
  auto bio = Geo::RunBiosphereEra(sess.Grid(), surf, radiusM, {}, 4, 5.0, 777ULL);
  auto civ = Geo::RunCivilizationEra(sess.Grid(), chunks, surf, bio, 6, 777ULL);

  PlanetDerivedData derived{};
  derived.hydro = BuildHydrologyNetwork(sess.Grid(), surf);
  derived.cellRoads = BuildRoadCellIndex(sess.Grid(), civ.roads);
  PopulatePlanetDerivedData(sess.Grid(), surf, &civ, true, 0, radiusM, 5.0, 777ULL, nullptr, derived);

  PlanetSnapshotArchive src{};
  src.subdivision = 3;
  src.seed = 777ULL;
  src.radiusMeters = radiusM;
  src.generationMs = 42.5;
  src.hasEras = true;
  src.capitalCell = civ.settlements.empty() ? 0 : civ.settlements.front().cell;
  src.capitalName = civ.settlements.empty() ? "Capital" : civ.settlements.front().name;
  src.worldgenContentHash = "0123456789abcdef";
  src.geoState = sess.Read();
  src.surface = surf;
  src.biosphere = bio;
  src.civilization = civ;
  src.derived = derived;

  const std::filesystem::path snapPath = "Workspace/test_planet_snap.bin";
  std::string err;
  REQUIRE(SavePlanetSnapshotFile(snapPath, src, &err));
  INFO(err);

  PlanetSnapshotArchive dst{};
  REQUIRE(LoadPlanetSnapshotFile(snapPath, dst, &err));
  INFO(err);
  CHECK(dst.subdivision == 3);
  CHECK(dst.seed == 777ULL);
  CHECK(dst.hasEras == true);
  CHECK(dst.worldgenContentHash == "0123456789abcdef");
  CHECK(dst.surface.cells.size() == src.surface.cells.size());
  CHECK(dst.surface.cells[10].elevationMeters == Catch::Approx(src.surface.cells[10].elevationMeters));
  CHECK(dst.surface.cells[10].temperatureC == Catch::Approx(src.surface.cells[10].temperatureC));
  CHECK(dst.surface.cells[10].precipitationMetersYr == Catch::Approx(src.surface.cells[10].precipitationMetersYr));
  CHECK(dst.biosphere.cells.size() == src.biosphere.cells.size());
  CHECK(dst.civilization.settlements.size() == src.civilization.settlements.size());
  CHECK(dst.civilization.roads.size() == src.civilization.roads.size());
  CHECK(dst.derived.hydro.rivers.size() == src.derived.hydro.rivers.size());
  CHECK(dst.derived.placedSettlements.size() == src.derived.placedSettlements.size());
  CHECK(dst.derived.placedWonders.size() == src.derived.placedWonders.size());
  CHECK(dst.derived.settlementIndex.PointCount() == static_cast<int>(dst.derived.placedSettlements.size()));
  CHECK(dst.geoState.parcels.size() == src.geoState.parcels.size());
  CHECK(dst.geoState.Inventory().isApprox(src.geoState.Inventory(), 1e-12));

  // Verify Session::RestoreSnapshot accepts the deserialized state without running ticks.
  const std::string cfg0 = Runtime::Configure(readAll("Data/example.json"), R"({"seed":777,"mesh_level":3,"steps":0,"step_myr":5.0})");
  Runtime::Session restored(Runtime::Parse(cfg0, readAll("Data/compositions.json"), readAll("Data/igrf14-2025.json")));
  restored.RestoreSnapshot(dst.geoState);
  CHECK(restored.Read().timeMyr == Catch::Approx(src.geoState.timeMyr));
  CHECK(restored.Read().Inventory().isApprox(src.geoState.Inventory(), 1e-12));

  // Flip one byte and verify checksum rejection.
  {
    std::fstream corrupt(snapPath, std::ios::in | std::ios::out | std::ios::binary);
    REQUIRE(corrupt.good());
    corrupt.seekp(24, std::ios::beg);
    char b = 0;
    corrupt.read(&b, 1);
    corrupt.seekp(24, std::ios::beg);
    b ^= 0x55;
    corrupt.write(&b, 1);
  }
  PlanetSnapshotArchive bad{};
  CHECK(!LoadPlanetSnapshotFile(snapPath, bad, &err));
  std::error_code ec;
  std::filesystem::remove(snapPath, ec);
}

TEST_CASE("ChunkDiskCache stores blobs per region bucket, rejects stale content hash, and clears cleanly")
{
  const std::filesystem::path dir = "Workspace/test_chunk_disk_cache";
  std::error_code ec;
  std::filesystem::remove_all(dir, ec);

  ChunkDiskCache cache;
  cache.Configure(dir, 16ULL * 1024 * 1024);
  REQUIRE(cache.IsEnabled());

  const std::vector<std::uint8_t> blob0 = { 1, 2, 3, 4, 5, 6, 7, 8 };
  const std::vector<std::uint8_t> blob2 = { 9, 8, 7, 6, 5, 4, 3, 2, 1, 0, 42 };
  REQUIRE(cache.Write(0, -1, 3, 1001ULL, 999ULL, blob0.data(), blob0.size()));
  REQUIRE(cache.Write(2, 12, -9, 2002ULL, 999ULL, blob2.data(), blob2.size()));

  std::vector<std::uint8_t> out;
  CHECK(cache.TryRead(0, -1, 3, 1001ULL, 999ULL, out));
  CHECK(out == blob0);
  CHECK(cache.TryRead(2, 12, -9, 2002ULL, 999ULL, out));
  CHECK(out == blob2);
  // Stale content hash must miss.
  CHECK(!cache.TryRead(0, -1, 3, 1001ULL, 1111ULL, out));

  const auto st = cache.GetStats();
  CHECK(st.hits == 2);
  CHECK(st.misses == 1);
  CHECK(st.writes == 2);
  CHECK(st.bytesOnDisk > 0);

  cache.Clear();
  CHECK(!cache.TryRead(0, -1, 3, 1001ULL, 999ULL, out));
  std::filesystem::remove_all(dir, ec);
}

TEST_CASE("BuildChunkData emits grounded macro canopy impostors on forested land and none in ocean")
{
  Math::Icosphere grid(2);
  Geo::PlanetarySurface surf{};
  surf.cells.resize(grid.Size());
  for (int i = 0; i < grid.Size(); ++i)
  {
    auto& c = surf.cells[i];
    c.elevationMeters = (i == 0) ? 450.0 : -2500.0;
    c.temperatureC = 16.0;
    c.precipitationMetersYr = 1.6;
    c.waterDepthMeters = (i == 0) ? 0.0 : 2500.0;
  }
  WorldGenCatalogs wg{};
  FloraDef pine{};
  pine.id = "alpine_larch";
  pine.name = "Alpine Larch";
  pine.heightM = 12.0;
  pine.minMaturity = 0.7;
  pine.maxMaturity = 1.3;
  pine.tags = { "conifer", "tree" };
  wg.flora.push_back(pine);
  wg.tuning = LoadWorldGenTuningFile("Data/worldgen_tuning.json");

  WorldTerrainContext ctx{};
  ctx.grid = &grid;
  ctx.surface = &surf;
  ctx.worldgen = &wg;
  ctx.horizontalScale = 50.0;
  ctx.verticalScale = 5.0;

  const TangentFrame landFrame = BuildTangentFrame(grid, 0, 6371200.0, 50.0);
  const ChunkData landChunk = BuildChunkData(ctx, landFrame, 0, 0, 256.0, 16, 1.0, 4242ULL, false, true);
  REQUIRE(!landChunk.impostors.empty());
  for (const auto& imp : landChunk.impostors)
  {
    CHECK(imp.speciesId == "alpine_larch");
    CHECK(imp.heightM > 2.0f);
    CHECK(imp.radiusM > 0.5f);
  }

  const TangentFrame oceanFrame = BuildTangentFrame(grid, 5, 6371200.0, 50.0);
  const ChunkData oceanChunk = BuildChunkData(ctx, oceanFrame, 0, 0, 256.0, 16, 1.0, 4242ULL, false, true);
  CHECK(oceanChunk.impostors.empty());
}

TEST_CASE("PopulateChunkSpawns produces identical spawns from an already-sampled ChunkData")
{
  Math::Icosphere grid(2);
  Geo::PlanetarySurface surf{};
  surf.cells.resize(grid.Size());
  for (int i = 0; i < grid.Size(); ++i)
  {
    surf.cells[i].elevationMeters = 450.0;
    surf.cells[i].temperatureC = 16.0;
    surf.cells[i].precipitationMetersYr = 1.6;
  }
  WorldGenCatalogs wg{};
  FloraDef pine{};
  pine.id = "alpine_larch";
  pine.heightM = 12.0;
  pine.tags = { "conifer", "tree" };
  wg.flora.push_back(pine);
  wg.tuning = LoadWorldGenTuningFile("Data/worldgen_tuning.json");
  std::vector<TerrainRule> rules{ TerrainRule{} };

  WorldTerrainContext ctx{};
  ctx.grid = &grid;
  ctx.surface = &surf;
  ctx.rules = &rules;
  ctx.worldgen = &wg;
  ctx.horizontalScale = 50.0;
  ctx.verticalScale = 5.0;

  const TangentFrame frame = BuildTangentFrame(grid, 0, 6371200.0, 50.0);
  const ChunkData full = BuildChunkData(ctx, frame, 0, 0, 128.0, 16, 1.15, 777ULL, true, false);
  ChunkData split = BuildChunkData(ctx, frame, 0, 0, 128.0, 16, 1.15, 777ULL, false, false);
  REQUIRE(split.spawns.empty());
  PopulateChunkSpawns(ctx, frame, split, 1.15, 777ULL);

  REQUIRE(split.spawns.size() == full.spawns.size());
  for (size_t i = 0; i < full.spawns.size(); ++i)
  {
    CHECK(split.spawns[i].kind == full.spawns[i].kind);
    CHECK(split.spawns[i].lx == Catch::Approx(full.spawns[i].lx));
    CHECK(split.spawns[i].y == Catch::Approx(full.spawns[i].y));
    CHECK(split.spawns[i].lz == Catch::Approx(full.spawns[i].lz));
  }

  // Pure-landform isolation flags disable flora/props/impostors cleanly without altering terrain heightfield.
  WorldTerrainContext pureCtx = ctx;
  pureCtx.enableWonders = false;
  pureCtx.enableSettlements = false;
  pureCtx.enableRoads = false;
  pureCtx.enableFloraProps = false;
  const ChunkData pureCd = BuildChunkData(pureCtx, frame, 0, 0, 128.0, 16, 1.15, 777ULL, true, true);
  CHECK(pureCd.spawns.empty());
  CHECK(pureCd.impostors.empty());
  REQUIRE(pureCd.heights.size() == full.heights.size());
}

TEST_CASE("RuleGraphEngine MeanderBelt2D, AlluvialSmooth2D, Terrace and ValleyCarve fluvial extensions")
{
  const auto defs = RuleGraphEngine::GetNodeDefs();
  bool hasMeander = false;
  bool hasSmooth = false;
  for (const auto& d : defs)
  {
    if (d.type == "MeanderBelt2D")
      hasMeander = (d.outputs.size() == 5);
    else if (d.type == "AlluvialSmooth2D")
      hasSmooth = (d.outputs.size() == 2);
  }
  CHECK(hasMeander);
  CHECK(hasSmooth);

  // 1. MeanderBelt2D produces bounded [0,1] masks including point_bar_mask + water_mask and reacts to width_mod & macro river axis.
  const std::string gMeander = R"json({
    "nodes": [
      {"id":"wm","type":"CustomExpr","params":{"expr":"1.0"}},
      {"id":"mb","type":"MeanderBelt2D","params":{"belt_freq":0.0028,"warp_amp":60.0,"channel_width_m":24.0,"levee_width_m":38.0,"floodplain_width_m":180.0,"oxbow_strength":0.8,"asymmetry":0.7,"align_to_river":true,"seed_offset":89}},
      {"id":"out","type":"OutputTerrain"}
    ],
    "edges": [
      {"from_node":"wm","from_pin":"out","to_node":"mb","to_pin":"width_mod"},
      {"from_node":"mb","from_pin":"point_bar_mask","to_node":"out","to_pin":"flow_mask"},
      {"from_node":"mb","from_pin":"levee_mask","to_node":"out","to_pin":"talus_mask"},
      {"from_node":"mb","from_pin":"floodplain_mask","to_node":"out","to_pin":"moisture"},
      {"from_node":"mb","from_pin":"channel_mask","to_node":"out","to_pin":"water_mask"}
    ]
  })json";
  const std::string gMeanderWide = R"json({
    "nodes": [
      {"id":"wm","type":"CustomExpr","params":{"expr":"1.8"}},
      {"id":"mb","type":"MeanderBelt2D","params":{"belt_freq":0.0028,"warp_amp":60.0,"channel_width_m":24.0,"levee_width_m":38.0,"floodplain_width_m":180.0,"oxbow_strength":0.8,"asymmetry":0.7,"align_to_river":true,"seed_offset":89}},
      {"id":"out","type":"OutputTerrain"}
    ],
    "edges": [
      {"from_node":"wm","from_pin":"out","to_node":"mb","to_pin":"width_mod"},
      {"from_node":"mb","from_pin":"point_bar_mask","to_node":"out","to_pin":"flow_mask"},
      {"from_node":"mb","from_pin":"levee_mask","to_node":"out","to_pin":"talus_mask"},
      {"from_node":"mb","from_pin":"floodplain_mask","to_node":"out","to_pin":"moisture"},
      {"from_node":"mb","from_pin":"channel_mask","to_node":"out","to_pin":"water_mask"}
    ]
  })json";
  auto macroRivSampler = [](double wx, double /*wz*/) -> MacroCellSample
  {
    MacroCellSample ms{};
    ms.riverFlowX = 0.0;
    ms.riverFlowZ = 1.0;
    ms.riverSignedDistM = wx;
    ms.riverDischargeM3S = 1800.0;
    return ms;
  };
  const auto evM1 = RuleGraphEngine::EvaluateGraph(gMeander, 0, 0.0, 0.0, 1024.0, 48, 20261219, "mb", macroRivSampler, 5.0);
  const auto evM2 = RuleGraphEngine::EvaluateGraph(gMeanderWide, 0, 0.0, 0.0, 1024.0, 48, 20261219, "mb", macroRivSampler, 5.0);
  REQUIRE(evM1.ok);
  REQUIRE(evM2.ok);
  CHECK(evM1.hasFlowMask);
  CHECK(evM1.hasTalusMask);
  CHECK(evM1.hasWaterMask);
  CHECK(evM1.flowMean > 0.002);
  CHECK(evM1.talusMean > 0.01);
  CHECK(evM1.waterMean > 0.01);
  CHECK(evM2.waterMean > evM1.waterMean);
  for (double v : evM1.flowMask)
    CHECK((v >= -1e-6 && v <= 1.0 + 1e-6));
  for (double v : evM1.waterMask)
    CHECK((v >= -1e-6 && v <= 1.0 + 1e-6));

  // 2. AlluvialSmooth2D flattens gentle micro-bumps while preserving steep 35-deg terrace scarps.
  const std::string gRawBump = R"json({
    "nodes": [
      {"id":"h","type":"CustomExpr","params":{"expr":"20.0 * step(0.0, x) + 1.2 * sin(x * 0.25) * cos(z * 0.25)"}},
      {"id":"out","type":"OutputTerrain"}
    ],
    "edges": [
      {"from_node":"h","from_pin":"out","to_node":"out","to_pin":"height"}
    ]
  })json";
  const std::string gSmoothed = R"json({
    "nodes": [
      {"id":"h","type":"CustomExpr","params":{"expr":"20.0 * step(0.0, x) + 1.2 * sin(x * 0.25) * cos(z * 0.25)"}},
      {"id":"sm","type":"AlluvialSmooth2D","params":{"iterations":3,"max_slope_deg":12.0,"strength":0.65,"fill_bias":0.65}},
      {"id":"out","type":"OutputTerrain"}
    ],
    "edges": [
      {"from_node":"h","from_pin":"out","to_node":"sm","to_pin":"height"},
      {"from_node":"sm","from_pin":"height","to_node":"out","to_pin":"height"},
      {"from_node":"sm","from_pin":"deposition_mask","to_node":"out","to_pin":"talus_mask"}
    ]
  })json";
  const auto evRaw = RuleGraphEngine::EvaluateGraph(gRawBump, 0, 0.0, 0.0, 256.0, 32, 77, "h", nullptr, 5.0);
  const auto evSm = RuleGraphEngine::EvaluateGraph(gSmoothed, 0, 0.0, 0.0, 256.0, 32, 77, "sm", nullptr, 5.0);
  REQUIRE(evRaw.ok);
  REQUIRE(evSm.ok);
  double rawVar = 0.0;
  double smVar = 0.0;
  int flatCnt = 0;
  for (int iz = 4; iz < 28; ++iz)
  {
    for (int ix = 20; ix < 28; ++ix)
    {
      const int idx = iz * evRaw.stride + ix;
      rawVar += std::abs(evRaw.heights[idx] - 20.0);
      smVar += std::abs(evSm.heights[idx] - 20.0);
      ++flatCnt;
    }
  }
  REQUIRE(flatCnt > 0);
  CHECK(smVar < rawVar);
  CHECK(evSm.reliefM >= 18.0);
  CHECK(evSm.talusMean > 0.01);

  // 3. Enhanced Terrace (sharpness/jitter_m) and ValleyCarve (levee_height_m/floodplain_flatness) + 2-chunk seam invariance.
  const std::string gFluvial = R"json({
    "nodes": [
      {"id":"fbm","type":"NoiseFbm2D","params":{"freq":0.0022,"octaves":3,"amp":14.0,"seed_offset":11}},
      {"id":"ter","type":"Terrace","params":{"step_m":9.0,"strength":0.8,"sharpness":0.82,"jitter_m":3.0}},
      {"id":"mb","type":"MeanderBelt2D","params":{"belt_freq":0.002,"warp_amp":68.0,"channel_width_m":22.0,"levee_width_m":40.0,"floodplain_width_m":175.0,"oxbow_strength":0.7,"seed_offset":89}},
      {"id":"sh","type":"CustomExpr","params":{"expr":"a + b * 2.2 - c * 3.8 - d * 1.6"}},
      {"id":"sm","type":"AlluvialSmooth2D","params":{"iterations":2,"max_slope_deg":9.5,"strength":0.6,"fill_bias":0.7}},
      {"id":"vc","type":"ValleyCarve","params":{"depth_m":6.0,"flat_bed_strength":0.88,"levee_height_m":2.4,"floodplain_flatness":0.75}},
      {"id":"out","type":"OutputTerrain"}
    ],
    "edges": [
      {"from_node":"fbm","from_pin":"value","to_node":"ter","to_pin":"field"},
      {"from_node":"ter","from_pin":"field","to_node":"sh","to_pin":"a"},
      {"from_node":"mb","from_pin":"levee_mask","to_node":"sh","to_pin":"b"},
      {"from_node":"mb","from_pin":"channel_mask","to_node":"sh","to_pin":"c"},
      {"from_node":"mb","from_pin":"oxbow_mask","to_node":"sh","to_pin":"d"},
      {"from_node":"sh","from_pin":"out","to_node":"sm","to_pin":"height"},
      {"from_node":"sm","from_pin":"height","to_node":"vc","to_pin":"height"},
      {"from_node":"vc","from_pin":"height","to_node":"out","to_pin":"height"}
    ]
  })json";
  REQUIRE(RuleGraphEngine::ValidateGraph(gFluvial).ok);
  std::vector<double> hL, hR;
  REQUIRE(RuleGraphEngine::EvaluateHeightGrid(gFluvial, 0.0, 0.0, 128.0, 24, 20261219ULL, nullptr, 5.0, hL, 2));
  REQUIRE(RuleGraphEngine::EvaluateHeightGrid(gFluvial, 128.0, 0.0, 128.0, 24, 20261219ULL, nullptr, 5.0, hR, 2));
  double maxEdgeDiff = 0.0;
  for (int iz = 0; iz <= 24; ++iz)
  {
    const double leftEdge = hL[iz * 25 + 24];
    const double rightEdge = hR[iz * 25 + 0];
    maxEdgeDiff = std::max(maxEdgeDiff, std::abs(leftEdge - rightEdge));
  }
  CHECK(maxEdgeDiff < 0.05);
}

TEST_CASE("Orthogonal geomorphic operators (AeolianDune2D, KarstTower2D, GlacialTrough2D, CoastalProfile2D, TiltedStrata2D) are bounded and seam-exact")
{
  // 1. Seam-hazard static linter warning triggers when StreamErosion2D.height feeds OutputTerrain.height.
  const std::string gSeamHazard = R"json({
    "nodes": [
      {"id":"m","type":"InputMacroElev"},
      {"id":"e","type":"StreamErosion2D"},
      {"id":"out","type":"OutputTerrain"}
    ],
    "edges": [
      {"from_node":"m","from_pin":"elev","to_node":"e","to_pin":"height"},
      {"from_node":"e","from_pin":"height","to_node":"out","to_pin":"height"}
    ]
  })json";
  const auto vrHaz = RuleGraphEngine::ValidateGraph(gSeamHazard);
  REQUIRE(vrHaz.ok);
  REQUIRE(!vrHaz.warnings.empty());

  // 2. Evaluate all 5 orthogonal operators and verify zero chunk-border seam across (0,0) and (128,0).
  const std::vector<std::string> graphs = {
    R"json({"nodes":[{"id":"d","type":"AeolianDune2D"},{"id":"o","type":"OutputTerrain"}],"edges":[{"from_node":"d","from_pin":"dune_height","to_node":"o","to_pin":"height"},{"from_node":"d","from_pin":"slipface_mask","to_node":"o","to_pin":"talus_mask"}]})json",
    R"json({"nodes":[{"id":"k","type":"KarstTower2D"},{"id":"o","type":"OutputTerrain"}],"edges":[{"from_node":"k","from_pin":"tower_height","to_node":"o","to_pin":"height"},{"from_node":"k","from_pin":"joint_mask","to_node":"o","to_pin":"flow_mask"}]})json",
    R"json({"nodes":[{"id":"m","type":"InputMacroElev"},{"id":"g","type":"GlacialTrough2D"},{"id":"o","type":"OutputTerrain"}],"edges":[{"from_node":"m","from_pin":"elev","to_node":"g","to_pin":"height"},{"from_node":"g","from_pin":"height","to_node":"o","to_pin":"height"},{"from_node":"g","from_pin":"tarn_mask","to_node":"o","to_pin":"water_mask"}]})json",
    R"json({"nodes":[{"id":"m","type":"InputMacroElev"},{"id":"c","type":"CoastalProfile2D"},{"id":"o","type":"OutputTerrain"}],"edges":[{"from_node":"m","from_pin":"signed_elev","to_node":"c","to_pin":"signed_elev"},{"from_node":"c","from_pin":"height","to_node":"o","to_pin":"height"},{"from_node":"c","from_pin":"cliff_mask","to_node":"o","to_pin":"talus_mask"}]})json",
    R"json({"nodes":[{"id":"m","type":"InputMacroElev"},{"id":"t","type":"TiltedStrata2D"},{"id":"o","type":"OutputTerrain"}],"edges":[{"from_node":"m","from_pin":"elev","to_node":"t","to_pin":"base_height"},{"from_node":"t","from_pin":"height","to_node":"o","to_pin":"height"},{"from_node":"t","from_pin":"scarp_mask","to_node":"o","to_pin":"talus_mask"}]})json",
  };
  for (const auto& g : graphs)
  {
    const auto vr = RuleGraphEngine::ValidateGraph(g);
    REQUIRE(vr.ok);
    CHECK(vr.warnings.empty());
    const auto ev = RuleGraphEngine::EvaluateGraph(g, 0, 0.0, 0.0, 512.0, 32, 20261219, "", nullptr, 5.0);
    REQUIRE(ev.ok);
    CHECK(ev.reliefM > 5.0);
    std::vector<double> h0, h1;
    REQUIRE(RuleGraphEngine::EvaluateHeightGrid(g, 0.0, 0.0, 128.0, 24, 20261219ULL, nullptr, 5.0, h0, 3));
    REQUIRE(RuleGraphEngine::EvaluateHeightGrid(g, 128.0, 0.0, 128.0, 24, 20261219ULL, nullptr, 5.0, h1, 3));
    double maxDiff = 0.0;
    for (int iz = 0; iz <= 24; ++iz)
      maxDiff = std::max(maxDiff, std::abs(h0[iz * 25 + 24] - h1[iz * 25 + 0]));
    CHECK(maxDiff < 1.0e-9);
  }
}

TEST_CASE("Analytic landform operators (fold, braid, fan, volcano, gully, fault, ice, stamp, dune patterns) are bounded and seam-exact")
{
  auto node = [](const std::string& type, const std::string& params) { return std::string(R"({"id":"x","type":")") + type + R"(","params":)" + params + "}"; };
  auto graph = [](const std::string& opNode, const std::string& outPin, bool needsBase, const std::string& basePin)
  {
    std::string g = R"json({"nodes":[{"id":"m","type":"CustomExpr","params":{"expr":"100.0 + a * 0.0"}},)json" + opNode
                    + R"json(,{"id":"s","type":"CustomExpr","params":{"expr":"a + b"}},{"id":"o","type":"OutputTerrain"}],"edges":[)json";
    if (needsBase)
      g += R"({"from_node":"m","from_pin":"out","to_node":"x","to_pin":")" + basePin + R"("},{"from_node":"x","from_pin":")" + outPin + R"(","to_node":"o","to_pin":"height"}]})";
    else
      g += R"({"from_node":"m","from_pin":"out","to_node":"s","to_pin":"a"},{"from_node":"x","from_pin":")" + outPin
           + R"(","to_node":"s","to_pin":"b"},{"from_node":"s","from_pin":"out","to_node":"o","to_pin":"height"}]})";
    return g;
  };
  struct Case
  {
    std::string g;
    double minRelief;
    double maxRelief;
  };
  const std::vector<Case> cases = {
    { graph(node("FoldRidges2D", R"({"wavelength_m":260,"relief_m":90})"), "height", true, "base_height"), 20.0, 220.0 },
    { graph(node("BraidedChannels2D", R"({"lane_width_m":40,"depth_m":3})"), "depth", false, ""), 1.0, 8.0 },
    { graph(node("DistributaryFan2D", R"({"spacing_m":500,"radius_m":420,"apex_height_m":30})"), "height", false, ""), 5.0, 80.0 },
    { graph(node("VolcanoCone2D", R"({"cell_size_m":520,"presence":1.0,"height_m":120})"), "height", false, ""), 30.0, 260.0 },
    { graph(node("GullyNetwork2D", R"({"spacing_m":160,"depth_m":24})"), "incision", false, ""), 5.0, 60.0 },
    { graph(node("FaultBlocks2D", R"({"block_width_m":180,"throw_m":40})"), "height", false, ""), 10.0, 120.0 },
    { graph(node("FaultBlocks2D", R"({"mode":"rift","rift_spacing_m":1000,"rift_width_m":300,"rift_depth_m":60})"), "height", false, ""), 20.0, 160.0 },
    { graph(node("IceSheet2D", R"({"crevasse_field_fraction":1.0,"crevasse_depth_m":4,"undulation_m":8})"), "height", true, "bed_height"), 2.0, 160.0 },
    { graph(node("FeatureStamp2D", R"({"shape":"cone","cell_size_m":120,"density":0.8,"height_m":20})"), "height", true, "base_height"), 5.0, 60.0 },
    { graph(node("FeatureStamp2D", R"({"shape":"bowl","cell_size_m":90,"density":0.8,"height_m":-8,"water_fill":true})"), "height", true, "base_height"), 2.0, 30.0 },
    { graph(node("AeolianDune2D", R"({"pattern":"linear","wavelength_m":90,"height_m":20})"), "dune_height", false, ""), 3.0, 40.0 },
    { graph(node("AeolianDune2D", R"({"pattern":"star","wavelength_m":90,"height_m":30})"), "dune_height", false, ""), 3.0, 60.0 },
  };
  for (const auto& c : cases)
  {
    INFO(c.g);
    const auto vr = RuleGraphEngine::ValidateGraph(c.g);
    REQUIRE(vr.ok);
    const auto ev = RuleGraphEngine::EvaluateGraph(c.g, 0, 0.0, 0.0, 512.0, 48, 20261219, "", nullptr, 5.0);
    REQUIRE(ev.ok);
    CHECK(ev.reliefM > c.minRelief);
    CHECK(ev.reliefM < c.maxRelief);
    std::vector<double> h0, h1, h2;
    REQUIRE(RuleGraphEngine::EvaluateHeightGrid(c.g, 0.0, 0.0, 128.0, 24, 20261219ULL, nullptr, 5.0, h0, 3));
    REQUIRE(RuleGraphEngine::EvaluateHeightGrid(c.g, 128.0, 0.0, 128.0, 24, 20261219ULL, nullptr, 5.0, h1, 3));
    REQUIRE(RuleGraphEngine::EvaluateHeightGrid(c.g, 0.0, 128.0, 128.0, 24, 20261219ULL, nullptr, 5.0, h2, 3));
    double maxDiff = 0.0;
    for (int i = 0; i <= 24; ++i)
    {
      maxDiff = std::max(maxDiff, std::abs(h0[i * 25 + 24] - h1[i * 25 + 0]));
      maxDiff = std::max(maxDiff, std::abs(h0[24 * 25 + i] - h2[i]));
    }
    CHECK(maxDiff < 1.0e-9);
    for (double h : h0)
      CHECK(std::isfinite(h));
  }
}

TEST_CASE("Multi-landform Voronoi transitions and cross-chunk boundaries are C1-smooth and seam-exact")
{
  auto readAll = [](const std::string& p)
  {
    std::ifstream f(p);
    REQUIRE(f.good());
    return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  };
  const std::string cfg = Runtime::Configure(readAll("Data/example.json"), R"({"seed":4242,"mesh_level":3,"steps":2,"step_myr":5.0})");
  auto scenario = Runtime::Parse(cfg, readAll("Data/compositions.json"), readAll("Data/igrf14-2025.json"));
  const double radiusM = scenario.parameters.radiusKm * 1000.0;
  Runtime::Session sess(scenario);
  sess.Tick();

  const auto& grid = sess.Grid();
  Geo::PlanetarySurface surf{};
  surf.cells.resize(grid.Size());
  for (int i = 0; i < grid.Size(); ++i)
  {
    surf.cells[i].elevationMeters = 420.0;
    surf.cells[i].waterDepthMeters = 0.0;
    surf.cells[i].temperatureC = 16.0;
    surf.cells[i].precipitationMetersYr = 0.95;
  }

  WorldGenCatalogs wg{};
  wg.tuning = LoadWorldGenTuningFile("Data/worldgen_tuning.json");

  // Landform A: low flat graph-driven plain (~84 m playable height).
  LandformDef lfPlain{};
  lfPlain.id = "test_plain";
  lfPlain.reliefAmpM = 12.0;
  lfPlain.flatness = 0.92;
  lfPlain.terrainGraphJson = R"json({
    "nodes":[
      {"id":"m","type":"InputMacroElev"},
      {"id":"e","type":"CustomExpr","params":{"expr":"a"}},
      {"id":"o","type":"OutputTerrain"}
    ],
    "edges":[{"from_node":"m","from_pin":"elev","to_node":"e","to_pin":"a"},{"from_node":"e","from_pin":"out","to_node":"o","to_pin":"height"}]
  })json";

  // Landform B: high graph-driven plateau (+65 m above macro -> ~149 m playable height).
  LandformDef lfPlateau{};
  lfPlateau.id = "test_plateau";
  lfPlateau.reliefAmpM = 95.0;
  lfPlateau.flatness = 0.40;
  lfPlateau.terrainGraphJson = R"json({
    "nodes":[
      {"id":"m","type":"InputMacroElev"},
      {"id":"e","type":"CustomExpr","params":{"expr":"a + 65.0"}},
      {"id":"o","type":"OutputTerrain"}
    ],
    "edges":[{"from_node":"m","from_pin":"elev","to_node":"e","to_pin":"a"},{"from_node":"e","from_pin":"out","to_node":"o","to_pin":"height"}]
  })json";

  // Landform C: ungraphed high-relief hill strategy (exercises graph <-> non-graph transition).
  LandformDef lfHills{};
  lfHills.id = "test_hills";
  lfHills.ridgeWeight = 0.85;
  lfHills.reliefAmpM = 120.0;

  wg.landforms = { lfPlain, lfPlateau, lfHills };
  LandformRuleSpec r0{};
  r0.id = "r0";
  r0.landformId = "test_plain";
  LandformRuleSpec r1{};
  r1.id = "r1";
  r1.landformId = "test_plateau";
  LandformRuleSpec r2{};
  r2.id = "r2";
  r2.landformId = "test_hills";
  wg.competition.rules = { r0, r1, r2 };

  PlanetDerivedData drv{};
  PopulatePlanetDerivedData(grid, surf, nullptr, false, 0, radiusM, 5.0, 4242ULL, &wg, drv);

  // Assign cell 0 -> test_plain, its first neighbor -> test_plateau, remaining neighbors -> test_hills.
  const int cellA = 0;
  REQUIRE(!grid.Neighbors(cellA).empty());
  const int cellB = grid.Neighbors(cellA).front();
  drv.cellLandformPrimary.assign(grid.Size(), 2);
  drv.cellLandformSecondary.assign(grid.Size(), 2);
  drv.cellLandformPrimaryWeight.assign(grid.Size(), 1.0);
  drv.cellLandformPrimary[cellA] = 0;
  drv.cellLandformPrimary[cellB] = 1;

  WorldTerrainContext ctx{};
  ctx.grid = &grid;
  ctx.surface = &surf;
  ctx.radiusMeters = radiusM;
  ctx.horizontalScale = 50.0;
  ctx.verticalScale = 5.0;
  ctx.worldgen = &wg;
  ctx.derived = &drv;
  ctx.enableWonders = false;
  ctx.enableSettlements = false;
  ctx.enableRoads = false;
  ctx.enableFloraProps = false;

  const TangentFrame frame = BuildTangentFrame(grid, cellA, radiusM, 50.0);
  double bx = 0.0, bz = 0.0;
  ProjectSphereToLocal(frame, grid.Center(cellB).normalized(), bx, bz);
  // Midpoint (0.5 * bx, 0.5 * bz) lies directly on the Voronoi bisector between cellA (84m plain) and cellB (149m plateau)!
  const int midCx = static_cast<int>(std::floor((0.5 * bx) / 128.0));
  const int midCz = static_cast<int>(std::floor((0.5 * bz) / 128.0));

  double maxSeamH = 0.0;
  double maxNormalErr = 0.0;
  double maxStepDeltaH = 0.0;
  for (int dz = -1; dz <= 1; ++dz)
  {
    ChunkData prevChunk{};
    bool hasPrev = false;
    for (int dx = -3; dx <= 3; ++dx)
    {
      const ChunkData cur = BuildChunkData(ctx, frame, midCx + dx, midCz + dz, 128.0, 16, 1.0, 4242ULL, false, false);
      // Verify no sliced-cake vertical cliff inside any chunk (65 m jump spread smoothly over ~700 m -> < 3.5 m per 8 m step).
      for (int iz = 0; iz <= 16; ++iz)
      {
        for (int ix = 0; ix < 16; ++ix)
        {
          const double dH = std::abs(cur.heights[iz * 17 + ix + 1] - cur.heights[iz * 17 + ix]);
          maxStepDeltaH = std::max(maxStepDeltaH, dH);
        }
      }
      if (hasPrev)
      {
        for (int iz = 0; iz <= 16; ++iz)
        {
          const int iL = iz * 17 + 16;
          const int iR = iz * 17 + 0;
          maxSeamH = std::max(maxSeamH, std::abs(prevChunk.heights[iL] - cur.heights[iR]));
          maxNormalErr = std::max(maxNormalErr, static_cast<double>((prevChunk.smoothNormals[iL] - cur.smoothNormals[iR]).norm()));
        }
      }
      prevChunk = cur;
      hasPrev = true;
    }
  }
  // Exact 0.000000 m height seam & exact 0.000000 normal match across multi-landform chunk borders!
  CHECK(maxSeamH < 1.0e-9);
  CHECK(maxNormalErr < 1.0e-5);
  // 65 m plateau-to-plain step transitions smoothly (< 4.5 m per 8 m vertex step instead of a 65 m vertical cliff!).
  CHECK(maxStepDeltaH < 4.5);

  // SampleAuthoritativeSurface matches BuildChunkData right inside the multi-landform transition belt.
  const ChunkData cMid = BuildChunkData(ctx, frame, midCx, midCz, 128.0, 16, 1.0, 4242ULL, false, false);
  const SampleDetail authMid = SampleAuthoritativeSurface(ctx, frame, cMid.x0 + 64.0, cMid.z0 + 64.0, 1.0, 4242ULL);
  CHECK(authMid.height == Catch::Approx(cMid.heights[8 * 17 + 8]).margin(0.15));
}

TEST_CASE("Flow-aligned geomorphology is origin-invariant at far coordinates and volcano calderas have no interior spokes")
{
  // 1. Rotating planetary slope/strike/wind field centered far away, tested at chunk (-95, -676) = (-12160 m, -86528 m).
  MacroSampleFn rotatingMacro = [](double wx, double wz) -> MacroCellSample
  {
    MacroCellSample ms{};
    ms.macroElevM = 600.0;
    ms.signedPlayableY = 120.0;
    ms.playableY = 120.0;
    const double ang = std::atan2(wz + 80000.0, wx + 15000.0);
    ms.slopeDirX = std::cos(ang);
    ms.slopeDirZ = std::sin(ang);
    ms.strikeX = -ms.slopeDirZ;
    ms.strikeZ = ms.slopeDirX;
    ms.windX = std::cos(ang + 0.6);
    ms.windZ = std::sin(ang + 0.6);
    ms.windSpeedMS = 8.0;
    return ms;
  };

  const std::vector<std::string> alignedGraphs = {
    R"json({"nodes":[{"id":"m","type":"InputMacroElev"},{"id":"g","type":"GlacialTrough2D","params":{"trough_spacing_m":960,"trough_half_width_m":260,"trough_depth_m":88,"align_to_slope":true}},{"id":"o","type":"OutputTerrain"}],"edges":[{"from_node":"m","from_pin":"elev","to_node":"g","to_pin":"height"},{"from_node":"g","from_pin":"height","to_node":"o","to_pin":"height"}]})json",
    R"json({"nodes":[{"id":"m","type":"InputMacroElev"},{"id":"f","type":"FoldRidges2D","params":{"wavelength_m":1120,"relief_m":150,"align_to_strike":true}},{"id":"o","type":"OutputTerrain"}],"edges":[{"from_node":"m","from_pin":"elev","to_node":"f","to_pin":"base_height"},{"from_node":"f","from_pin":"height","to_node":"o","to_pin":"height"}]})json",
    R"json({"nodes":[{"id":"m","type":"InputMacroElev"},{"id":"t","type":"TiltedStrata2D","params":{"bed_wavelength_m":720,"relief_m":72,"align_to_strike":true}},{"id":"o","type":"OutputTerrain"}],"edges":[{"from_node":"m","from_pin":"elev","to_node":"t","to_pin":"base_height"},{"from_node":"t","from_pin":"height","to_node":"o","to_pin":"height"}]})json",
    R"json({"nodes":[{"id":"d","type":"AeolianDune2D","params":{"wavelength_m":88,"height_m":22,"align_to_wind":true}},{"id":"o","type":"OutputTerrain"}],"edges":[{"from_node":"d","from_pin":"dune_height","to_node":"o","to_pin":"height"}]})json",
    R"json({"nodes":[{"id":"f","type":"FaultBlocks2D","params":{"block_width_m":1850,"throw_m":150,"align_to_strike":true}},{"id":"o","type":"OutputTerrain"}],"edges":[{"from_node":"f","from_pin":"height","to_node":"o","to_pin":"height"}]})json",
  };
  const double farX = -12160.0;
  const double farZ = -86528.0;
  for (const auto& g : alignedGraphs)
  {
    INFO(g);
    std::vector<double> hL, hR;
    REQUIRE(RuleGraphEngine::EvaluateHeightGrid(g, farX, farZ, 128.0, 32, 20261219ULL, rotatingMacro, 5.0, hL, 2));
    REQUIRE(RuleGraphEngine::EvaluateHeightGrid(g, farX + 128.0, farZ, 128.0, 32, 20261219ULL, rotatingMacro, 5.0, hR, 2));
    double maxSeam = 0.0;
    for (int iz = 0; iz <= 32; ++iz)
      maxSeam = std::max(maxSeam, std::abs(hL[iz * 33 + 32] - hR[iz * 33 + 0]));
    CHECK(maxSeam < 1.0e-9);
    // Verify no far-field origin-lever-arm spaghetti blowup: mean step-to-step height change stays bounded (< 6.5 m per 4 m step).
    double sumAbsDiff = 0.0;
    int cnt = 0;
    for (int iz = 0; iz <= 32; ++iz)
    {
      for (int ix = 0; ix < 32; ++ix)
      {
        sumAbsDiff += std::abs(hL[iz * 33 + ix + 1] - hL[iz * 33 + ix]);
        ++cnt;
      }
    }
    CHECK((sumAbsDiff / std::max(1, cnt)) < 6.5);
  }

  // 2. Large volcanic caldera (crater_radius_ratio = 0.36, gully_count = 14) must have a smooth flat crater floor with zero interior radial spokes.
  Geomorph::VolcanoParams vp{};
  vp.cellSizeM = 3600.0;
  vp.presence = 1.0;
  vp.radiusRatio = 0.48;
  vp.heightM = 240.0;
  vp.craterRadiusRatio = 0.36;
  vp.craterDepthM = 115.0;
  vp.gullyCount = 14;
  vp.gullyDepthM = 14.0;
  vp.jitter = 0.0;
  vp.seed = 20261219ULL;
  // With jitter = 0, cell (0,0) center is exactly (1800, 1800). Sample a ring at r = 200 m (well inside crater floor).
  double minFloorH = 1e9, maxFloorH = -1e9;
  for (int k = 0; k < 72; ++k)
  {
    const double ang = (2.0 * std::numbers::pi * k) / 72.0;
    Geomorph::LocalFrame lf{};
    lf.wx = 1800.0 + std::cos(ang) * 200.0;
    lf.wz = 1800.0 + std::sin(ang) * 200.0;
    const auto s = Geomorph::SampleVolcanoCone(vp, lf, 1.0);
    CHECK(s.crater > 0.95);
    minFloorH = std::min(minFloorH, s.height);
    maxFloorH = std::max(maxFloorH, s.height);
  }
  // Crater floor ring variation must be negligible (no 14 m radial spoke trenches/ridges inside crater lake!).
  CHECK((maxFloorH - minFloorH) < 2.5);
}

TEST_CASE("Extended procedural noises, 4 PDE solvers, and 3 graph-theory solvers evaluate cleanly in RuleGraphEngine")
{
  const std::vector<std::pair<std::string, double>> noiseGraphs = {
    { R"json({"nodes":[{"id":"n","type":"NoiseBillow2D","params":{"freq":0.008,"amp":40,"basis":"perlin"}},{"id":"o","type":"OutputTerrain"}],"edges":[{"from_node":"n","from_pin":"value","to_node":"o","to_pin":"height"}]})json",
      3.0 },
    { R"json({"nodes":[{"id":"n","type":"NoiseWorley2D","params":{"freq":0.006,"amp":45,"metric":"manhattan","output_mode":"f2_minus_f1"}},{"id":"o","type":"OutputTerrain"}],"edges":[{"from_node":"n","from_pin":"value","to_node":"o","to_pin":"height"}]})json",
      3.0 },
    { R"json({"nodes":[{"id":"n","type":"NoiseCurl2D","params":{"freq":0.005,"amp":30}},{"id":"o","type":"OutputTerrain"}],"edges":[{"from_node":"n","from_pin":"magnitude","to_node":"o","to_pin":"height"}]})json",
      2.0 },
    { R"json({"nodes":[{"id":"n","type":"NoiseGabor2D","params":{"freq":0.006,"bandwidth":0.5,"amp":40,"align_mode":"none"}},{"id":"o","type":"OutputTerrain"}],"edges":[{"from_node":"n","from_pin":"value","to_node":"o","to_pin":"height"}]})json",
      4.0 },
    { R"json({"nodes":[{"id":"n","type":"NoiseSwiss2D","params":{"freq":0.006,"amp":60,"warp_strength":0.2,"slope_damp":1.2}},{"id":"o","type":"OutputTerrain"}],"edges":[{"from_node":"n","from_pin":"value","to_node":"o","to_pin":"height"}]})json",
      5.0 },
    { R"json({"nodes":[{"id":"n","type":"NoiseMultifractal2D","params":{"mode":"ridged_hybrid","freq":0.005,"amp":75}},{"id":"o","type":"OutputTerrain"}],"edges":[{"from_node":"n","from_pin":"value","to_node":"o","to_pin":"height"}]})json",
      5.0 },
  };
  for (const auto& [g, minRel] : noiseGraphs)
  {
    INFO(g);
    REQUIRE(RuleGraphEngine::ValidateGraph(g).ok);
    const auto ev = RuleGraphEngine::EvaluateGraph(g, 0, 0.0, 0.0, 1024.0, 32, 20261219, "", nullptr, 5.0);
    REQUIRE(ev.ok);
    CHECK(ev.reliefM > minRel);
    for (double h : ev.heights)
      CHECK(std::isfinite(h));
  }

  // PDE & Graph-Theory pipeline: Swiss base -> RidgeSkeleton -> StreamPowerPDE -> NonlinearDiffusionPDE -> DrainageGraph -> GeodesicPathGraph -> ShallowWaterPDE +
  // ReactionDiffusion
  const std::string gPdeGraph = R"json({
    "nodes": [
      {"id":"sw","type":"NoiseSwiss2D","params":{"freq":0.0018,"amp":120,"octaves":5}},
      {"id":"sk","type":"RidgeSkeletonGraph2D","params":{"node_spacing_m":650,"trunk_height_m":140,"ridge_width_m":280,"loop_ratio":0.15}},
      {"id":"add1","type":"MathCombine","params":{"op":"add","weight":1.0}},
      {"id":"rd","type":"ReactionDiffusionPDE2D","params":{"iterations":30,"amp_m":12,"seed_freq":0.005}},
      {"id":"add2","type":"MathCombine","params":{"op":"add","weight":1.0}},
      {"id":"sp","type":"StreamPowerPDE2D","params":{"iterations":18,"dt":0.35,"uplift_rate":0.4,"erodibility_k":0.05,"diffusion_d":0.08}},
      {"id":"nd","type":"NonlinearDiffusionPDE2D","params":{"mode":"perona_malik","iterations":10,"diffusivity":0.8,"critical_slope_deg":28}},
      {"id":"dg","type":"DrainageGraph2D","params":{"carve_depth_m":16,"min_order":2,"valley_spread_m":180}},
      {"id":"gp","type":"GeodesicPathGraph2D","params":{"path_count":3,"carve_depth_m":12,"channel_width_m":90}},
      {"id":"swe","type":"ShallowWaterPDE2D","params":{"iterations":16,"rain_rate":0.03,"sediment_capacity":1.6}},
      {"id":"o","type":"OutputTerrain"}
    ],
    "edges": [
      {"from_node":"sw","from_pin":"value","to_node":"add1","to_pin":"a"},
      {"from_node":"sk","from_pin":"height","to_node":"add1","to_pin":"b"},
      {"from_node":"add1","from_pin":"out","to_node":"add2","to_pin":"a"},
      {"from_node":"rd","from_pin":"height_delta","to_node":"add2","to_pin":"b"},
      {"from_node":"add2","from_pin":"out","to_node":"sp","to_pin":"height"},
      {"from_node":"sp","from_pin":"height","to_node":"nd","to_pin":"height"},
      {"from_node":"nd","from_pin":"height","to_node":"dg","to_pin":"height"},
      {"from_node":"dg","from_pin":"height","to_node":"gp","to_pin":"height"},
      {"from_node":"gp","from_pin":"height","to_node":"swe","to_pin":"height"},
      {"from_node":"swe","from_pin":"height","to_node":"o","to_pin":"height"},
      {"from_node":"dg","from_pin":"river_mask","to_node":"o","to_pin":"water_mask"},
      {"from_node":"sp","from_pin":"erosion_mask","to_node":"o","to_pin":"flow_mask"}
    ]
  })json";
  REQUIRE(RuleGraphEngine::ValidateGraph(gPdeGraph).ok);
  const auto evPde = RuleGraphEngine::EvaluateGraph(gPdeGraph, 0, 0.0, 0.0, 4096.0, 48, 20261219, "", nullptr, 5.0);
  REQUIRE(evPde.ok);
  CHECK(evPde.reliefM > 40.0);
  CHECK(evPde.reliefM < 600.0);
  CHECK(evPde.hasWaterMask);
  CHECK(evPde.waterMean > 0.01);
  for (double h : evPde.heights)
    CHECK(std::isfinite(h));
}

TEST_CASE("PlanetAtlas and CellSimulation run engine-agnostically in DeriviaWorldGen")
{
  Math::Icosphere grid(2);
  Geo::PlanetarySurface surf{};
  surf.cells.resize(grid.Size());
  for (int i = 0; i < grid.Size(); ++i)
  {
    auto& c = surf.cells[i];
    const auto d = grid.Center(i);
    c.elevationMeters = (d.z() > 0.1) ? (600.0 + 1800.0 * d.z()) : -3200.0;
    c.waterDepthMeters = (c.elevationMeters < 0.0) ? -c.elevationMeters : 0.0;
    c.temperatureC = 26.0 - 40.0 * d.z() * d.z();
    c.precipitationMetersYr = (std::abs(d.z()) > 0.35 && std::abs(d.z()) < 0.65) ? 0.14 : 1.6;
    c.convergentStrength = (d.z() > 0.35 && d.z() < 0.55) ? 0.85 : 0.0;
    c.trenchStrength = (d.z() < -0.5) ? 0.75 : 0.0;
    c.tectonicStrikeDir = Math::Vec(1.0, 0.0, 0.0);
  }
  CHECK(std::string(ClassifyMarineZone(surf.cells[0])) != "");
  Geo::CellSurface trenchCell{};
  trenchCell.trenchStrength = 0.7;
  trenchCell.elevationMeters = -6800.0;
  CHECK(std::string(ClassifyMarineZone(trenchCell)) == "subduction_trench");
  Geo::CellSurface shelfCell{};
  shelfCell.elevationMeters = -120.0;
  CHECK(std::string(ClassifyMarineZone(shelfCell)) == "continental_shelf");

  const auto hydro = BuildHydrologyNetwork(grid, surf);
  const auto bioCat = Geo::DefaultBiomeCatalog();
  const auto sg = BuildSphericalSplineGrid(grid, surf, nullptr, false, bioCat, 999ULL);
  REQUIRE(sg != nullptr);
  CHECK(sg->w == 480);
  CHECK(sg->h == 240);

  const auto atlas = BakePlanetaryGlobeAtlas(grid, *sg, hydro.rivers, 6371200.0, 12345ULL, "terrain", 256, 128);
  CHECK(atlas.albedoRgb.size() == 256u * 128u * 3u);
  CHECK(atlas.normalRgb.size() == 256u * 128u * 3u);
  CHECK(atlas.roughnessL8.size() == 256u * 128u);

  const auto merc = RenderPlanetaryMercatorRgba(grid, *sg, hydro.rivers, 6371200.0, 12345ULL, "terrain", 256, 192, true);
  CHECK(merc.size() == 256u * 192u * 4u);

  PlanetDerivedData derived{};
  derived.hydro = hydro;
  WorldTerrainContext tctx{};
  tctx.grid = &grid;
  tctx.surface = &surf;
  tctx.derived = &derived;
  tctx.radiusMeters = 6371200.0;
  tctx.horizontalScale = 50.0;
  tctx.verticalScale = 5.0;

  CellSimulationParams simP{};
  simP.simMode = "river_sim";
  simP.originCellId = 0;
  simP.resolution = 32;
  simP.pdeSteps = 6;
  const auto sim = RunCellSimulation(grid, surf, derived, tctx, nullptr, 6371200.0, 50.0, 5.0, 12345ULL, simP);
  REQUIRE(sim.ok);
  CHECK(sim.heights.size() == 33u * 33u);
  CHECK(!sim.cellPolygons.empty());
  CHECK(sim.drainage.maxStrahlerOrder >= 1);
}

TEST_CASE("Cryosphere freezing turns polar sea and sub-zero water into solid ice heightfield and rivers carve continuously")
{
  Math::Icosphere grid(2);
  Geo::PlanetarySurface surf{};
  surf.cells.resize(grid.Size());
  for (int i = 0; i < grid.Size(); ++i)
  {
    auto& c = surf.cells[i];
    const auto d = grid.Center(i);
    c.elevationMeters = (d.z() > 0.25) ? -1200.0 : (d.z() > -0.2 ? 900.0 : 400.0);
    c.waterDepthMeters = (c.elevationMeters < 0.0) ? -c.elevationMeters : 0.0;
    c.temperatureC = (d.z() > 0.25) ? -16.0 : 14.0;
    c.iceThicknessMeters = (d.z() > 0.25) ? 65.0 : 0.0;
    c.precipitationMetersYr = 1.4;
    c.tectonicStrikeDir = Math::Vec(-d.y(), d.x(), 0.0).normalized();
    c.surfaceWindMS = Math::Vec(d.z() > 0.0 ? 8.0 : -8.0, 2.0, 0.0);
  }
  PlanetDerivedData drv{};
  drv.hydro = BuildHydrologyNetwork(grid, surf);
  WorldTerrainContext tctx{};
  tctx.grid = &grid;
  tctx.surface = &surf;
  tctx.derived = &drv;
  tctx.radiusMeters = 6371200.0;
  tctx.horizontalScale = 50.0;
  tctx.verticalScale = 5.0;

  // Polar frozen sea cell must lift above y=0 into solid walkable sea ice with high iceMask
  int polarOceanCell = -1;
  for (int i = 0; i < grid.Size(); ++i)
  {
    if (surf.cells[i].waterDepthMeters > 0.0 && surf.cells[i].temperatureC < -10.0)
    {
      polarOceanCell = i;
      break;
    }
  }
  REQUIRE(polarOceanCell >= 0);
  const auto frameIce = BuildTangentFrame(grid, polarOceanCell, tctx.radiusMeters, tctx.horizontalScale);
  const auto cdIce = BuildChunkData(tctx, frameIce, 0, 0, 256.0, 16, 1.0, 42ULL, false, false);
  REQUIRE(cdIce.iceMasks.size() == cdIce.heights.size());
  int frozenCount = 0;
  for (size_t i = 0; i < cdIce.heights.size(); ++i)
  {
    if (cdIce.iceMasks[i] > 0.5f && cdIce.heights[i] > 0.0)
      ++frozenCount;
  }
  CHECK(frozenCount > static_cast<int>(cdIce.heights.size()) / 2);

  // SampleAuthoritativeSurface must match BuildChunkData bit-for-bit on frozen polar sea ice,
  // and neither impostors nor flora spawns may be emitted on frozen sea ice!
  const auto authIce = SampleAuthoritativeSurface(tctx, frameIce, cdIce.x0 + 128.0, cdIce.z0 + 128.0, 1.0, 42ULL);
  const int midIceIdx = 8 * 17 + 8;
  CHECK(authIce.iceMask == Catch::Approx(cdIce.iceMasks[midIceIdx]).margin(1e-4));
  CHECK(authIce.height == Catch::Approx(cdIce.heights[midIceIdx]).margin(1e-4));
  CHECK(authIce.localTempC < 0.0f);

  WorldGenCatalogs wgIce{};
  wgIce.tuning = LoadWorldGenTuningFile("Data/worldgen_tuning.json");
  FloraDef tundraTree{};
  tundraTree.id = "alpine_larch";
  tundraTree.heightM = 10.0;
  tundraTree.tags = { "conifer", "tree" };
  wgIce.flora.push_back(tundraTree);
  WorldTerrainContext iceFloraCtx = tctx;
  iceFloraCtx.worldgen = &wgIce;
  const auto cdIceSpawns = BuildChunkData(iceFloraCtx, frameIce, 1, 1, 128.0, 16, 1.0, 42ULL, true, true);
  CHECK(cdIceSpawns.impostors.empty());
  CHECK(cdIceSpawns.spawns.empty());

  // Tectonic strike and deflected wind vary smoothly across distant points on the globe
  const auto frameA = BuildTangentFrame(grid, 0, tctx.radiusMeters, tctx.horizontalScale);
  const auto det1 = SampleWorldSurface(tctx, frameA, 0.0, 0.0, 1.0, 42ULL);
  const auto det2 = SampleWorldSurface(tctx, frameA, 18000.0, 14000.0, 1.0, 42ULL);
  const double dotStrike = std::abs(det1.strikeX * det2.strikeX + det1.strikeZ * det2.strikeZ);
  CHECK(dotStrike < 0.9999);
}

TEST_CASE("Polyline rivers stay unbroken across meander bends, carve coastal estuaries below sea level, and braided channels are tile-seam-free")
{
  // 1. Biome water tints differentiate glacial, rainforest, swamp, arid, and temperate biomes
  const auto wtGlacial = ComputeBiomeWaterTint("alpine_glacier", "glacial_fjord", -2.0, 0.8);
  const auto wtTropical = ComputeBiomeWaterTint("tropical_rainforest", "karst_tower", 27.0, 2.8);
  const auto wtSwamp = ComputeBiomeWaterTint("temperate_wetland", "alluvial_delta", 16.0, 1.5);
  const auto wtArid = ComputeBiomeWaterTint("arid_desert", "braided_river_plain", 28.0, 0.15);
  const auto wtTemp = ComputeBiomeWaterTint("temperate_forest", "granite_highlands", 14.0, 1.0);
  CHECK(wtGlacial[1] > wtTemp[1]);   // brighter aquamarine-turquoise
  CHECK(wtTropical[2] < wtTemp[2]);  // more emerald-jade than cerulean
  CHECK(wtSwamp[2] < wtTropical[2]); // deeper olive-teal tannin tint
  CHECK(wtArid[0] > wtTemp[0]);      // warmer silt-jade mineral tint

  // 2. River-belt braided channels produce seam-free continuous threads inside river corridor & zero outside
  Geomorph::BraidParams bp{};
  bp.riverBelt = true;
  bp.channelCount = 5;
  bp.laneWidthM = 44.0;
  bp.channelWidthM = 18.0;
  bp.depthM = 1.65;
  bp.wanderM = 95.0;
  bp.wanderWavelengthM = 520.0;
  bp.seed = 20261222ULL;

  Geomorph::LocalFrame fOut{};
  fOut.wx = 500.0;
  fOut.wz = 500.0;
  fOut.riverSignedDistM = 400.0;
  const auto sOut = Geomorph::SampleBraidedChannels(bp, fOut, 0.0, 1.0);
  CHECK(sOut.belt == Catch::Approx(0.0));
  CHECK(sOut.channel == Catch::Approx(0.0));

  double maxJump = 0.0;
  double maxChannel = 0.0;
  double maxBar = 0.0;
  double prevCh = 0.0;
  for (int i = 0; i <= 800; ++i)
  {
    Geomorph::LocalFrame fIn{};
    fIn.wx = static_cast<double>(i) * 2.0;
    fIn.wz = 320.0;
    fIn.riverFlowX = 1.0;
    fIn.riverFlowZ = 0.0;
    fIn.riverSignedDistM = 12.0 * std::sin(static_cast<double>(i) * 0.01);
    const auto s = Geomorph::SampleBraidedChannels(bp, fIn, 0.75, 1.0);
    maxChannel = std::max(maxChannel, s.channel);
    maxBar = std::max(maxBar, s.bar);
    if (i > 0)
      maxJump = std::max(maxJump, std::abs(s.channel - prevCh));
    prevCh = s.channel;
  }
  CHECK(maxChannel > 0.75);
  CHECK(maxBar > 0.10);
  CHECK(maxJump < 0.30);

  // 3. Curved polyline river stays continuously wet across a coastal link and carves below sea level at the mouth
  Math::Icosphere grid(3);
  Geo::PlanetarySurface surf{};
  surf.cells.resize(grid.Size());
  for (int i = 0; i < grid.Size(); ++i)
  {
    auto& c = surf.cells[i];
    const auto d = grid.Center(i);
    c.elevationMeters = (d.x() > 0.0) ? (40.0 + 1800.0 * d.x()) : (-1400.0 * (-d.x()) - 40.0);
    c.waterDepthMeters = (c.elevationMeters < 0.0) ? -c.elevationMeters : 0.0;
    c.temperatureC = 16.0;
    c.precipitationMetersYr = 1.5;
  }
  PlanetDerivedData drv{};
  drv.hydro = BuildHydrologyNetwork(grid, surf);
  // Find a coastal mouth river link (fromCell on land -> toCell in ocean)
  int mouthIdx = -1;
  for (int i = 0; i < static_cast<int>(drv.hydro.terrainRivers.size()); ++i)
  {
    const auto& rv = drv.hydro.terrainRivers[i];
    if (rv.elevFromM > 20.0 && rv.elevToM <= 1.0 && rv.discharge > 200.0)
    {
      mouthIdx = i;
      break;
    }
  }
  REQUIRE(mouthIdx >= 0);
  const auto& rvMouth = drv.hydro.terrainRivers[mouthIdx];

  WorldTerrainContext tctx{};
  tctx.grid = &grid;
  tctx.surface = &surf;
  tctx.derived = &drv;
  tctx.radiusMeters = 6371200.0;
  tctx.horizontalScale = 50.0;
  tctx.verticalScale = 5.0;

  const auto frame = BuildTangentFrame(grid, rvMouth.fromCell, tctx.radiusMeters, tctx.horizontalScale);
  double ax = 0.0, az = 0.0, bx = 0.0, bz = 0.0;
  ProjectSphereToLocal(frame, grid.Center(rvMouth.fromCell).normalized(), ax, az);
  ProjectSphereToLocal(frame, grid.Center(rvMouth.toCell).normalized(), bx, bz);

  // Sample cross-sections along the river link; every station on land must detect a strong unbroken wet channel (peak riverMask > 0.7)
  // and near the shoreline (macroElevM ~ 0) the authoritative carved riverbed must drop strictly below sea level (y < 0)!
  const double dx = bx - ax;
  const double dz = bz - az;
  const double len = std::hypot(dx, dz);
  const double nx = -dz / std::max(1.0, len);
  const double nz = dx / std::max(1.0, len);

  int coastCarvedBelowSea = 0;
  for (int step = 1; step <= 7; ++step)
  {
    const double u = static_cast<double>(step) / 8.0;
    const double baseX = ax + dx * u;
    const double baseZ = az + dz * u;
    float peakMask = 0.0f;
    double bestX = baseX, bestZ = baseZ;
    for (int off = -20; off <= 20; ++off)
    {
      const double qx = baseX + nx * (off * 80.0);
      const double qz = baseZ + nz * (off * 80.0);
      const auto det = SampleWorldSurface(tctx, frame, qx, qz, 1.0, 20261222ULL);
      if (det.riverMask > peakMask)
      {
        peakMask = det.riverMask;
        bestX = qx;
        bestZ = qz;
      }
    }
    const auto auth = SampleAuthoritativeSurface(tctx, frame, bestX, bestZ, 1.0, 20261222ULL);
    if (auth.macroElevM > 5.0)
      CHECK(peakMask > 0.60f);
    if (auth.macroElevM >= -25.0 && auth.macroElevM <= 30.0 && auth.riverMask > 0.35f && auth.height < 0.0)
      ++coastCarvedBelowSea;
  }
  CHECK(coastCarvedBelowSea >= 1);

  // 4. Shallow ocean shelf cell (macroElevM = -40 m) must NEVER be lifted above sea level by an inland landform graph
  WorldGenCatalogs wgShelf{};
  wgShelf.tuning = LoadWorldGenTuningFile("Data/worldgen_tuning.json");
  LandformDef lfInland{};
  lfInland.id = "inland_cuesta";
  lfInland.terrainGraphJson = R"json({
    "nodes":[
      {"id":"m","type":"InputMacroElev"},
      {"id":"c","type":"InputClimate"},
      {"id":"e","type":"CustomExpr","params":{"expr":"max(a + 75.0, 2.5)"}},
      {"id":"o","type":"OutputTerrain"}
    ],
    "edges":[
      {"from_node":"m","from_pin":"elev","to_node":"e","to_pin":"a"},
      {"from_node":"c","from_pin":"valley_mask","to_node":"o","to_pin":"flow_mask"},
      {"from_node":"e","from_pin":"out","to_node":"o","to_pin":"height"}
    ]
  })json";
  wgShelf.landforms = { lfInland };
  LandformRuleSpec rInl{};
  rInl.id = "r_inl";
  rInl.landformId = "inland_cuesta";
  wgShelf.competition.rules = { rInl };

  Geo::PlanetarySurface shelfSurf{};
  shelfSurf.cells.resize(grid.Size());
  for (int i = 0; i < grid.Size(); ++i)
  {
    shelfSurf.cells[i].elevationMeters = -40.0;
    shelfSurf.cells[i].waterDepthMeters = 40.0;
    shelfSurf.cells[i].temperatureC = 18.0;
    shelfSurf.cells[i].precipitationMetersYr = 1.0;
  }
  PlanetDerivedData shelfDrv{};
  shelfDrv.cellLandformPrimary.assign(grid.Size(), 0);
  WorldTerrainContext shelfCtx{};
  shelfCtx.grid = &grid;
  shelfCtx.surface = &shelfSurf;
  shelfCtx.worldgen = &wgShelf;
  shelfCtx.derived = &shelfDrv;
  shelfCtx.radiusMeters = 6371200.0;
  shelfCtx.horizontalScale = 50.0;
  shelfCtx.verticalScale = 5.0;
  const auto shelfFrame = BuildTangentFrame(grid, 0, shelfCtx.radiusMeters, shelfCtx.horizontalScale);
  const auto shelfChunk = BuildChunkData(shelfCtx, shelfFrame, 0, 0, 128.0, 16, 1.0, 77ULL, false, false);
  for (double h : shelfChunk.heights)
    CHECK(h < 0.0);
}

TEST_CASE("BiomeCompetition handles terrestrial and marine domains and SurfaceGraph drives local cover")
{
  Math::Icosphere grid(2);
  const int nCells = grid.Size();
  Geo::PlanetarySurface surf{};
  surf.cells.resize(nCells);
  for (int i = 0; i < nCells; ++i)
  {
    const auto d = grid.Center(i).normalized();
    const double latDeg = std::asin(std::clamp(d.z(), -1.0, 1.0)) * 180.0 / std::numbers::pi;
    const bool isLand = (d.x() > 0.0);
    surf.cells[i].elevationMeters = isLand ? 420.0 : ((std::abs(d.x()) < 0.25) ? -45.0 : -2400.0);
    surf.cells[i].waterDepthMeters = isLand ? 0.0 : -surf.cells[i].elevationMeters;
    surf.cells[i].temperatureC = 28.0 - 0.55 * std::abs(latDeg);
    surf.cells[i].precipitationMetersYr = (std::abs(latDeg) < 20.0) ? 2.4 : 0.25;
  }

  PlanetDerivedData drv{};
  drv.topology = ComputePlanetTopology(grid, surf, {});
  drv.cellWeathering.assign(nCells, 0.55);
  drv.cellSourceLith.assign(nCells, "Sedimentary");

  WorldGenCatalogs wg{};
  wg.tuning = LoadWorldGenTuningFile("Data/worldgen_tuning.json");
  LandformDef lf0{};
  lf0.id = "alluvial_river_plain";
  lf0.tags = { "fluvial", "wetland" };
  wg.landforms = { lf0 };
  LandformRuleSpec lfR{};
  lfR.id = "r_lf0";
  lfR.landformId = "alluvial_river_plain";
  wg.competition.rules = { lfR };
  drv.cellLandformPrimary.assign(nCells, 0);

  BiomeDef bRain{};
  bRain.id = "tropical_rainforest";
  bRain.domain = "land";
  bRain.groundFabricId = 2;
  bRain.hasWaterTint = true;
  bRain.waterTintR = 0.24f;
  bRain.waterTintG = 0.42f;
  bRain.waterTintB = 0.30f;
  bRain.surfaceGraphJson = R"json({
    "nodes":[
      {"id":"ctx","type":"InputSurfaceContext"},
      {"id":"veg","type":"ResponseCurve","params":{"mode":"ramp_up","min_val":2.0,"max_val":16.0}},
      {"id":"wet","type":"CustomExpr","params":{"expr":"clamp(a + b * 0.6, 0.0, 1.0)"}},
      {"id":"out","type":"OutputSurface","params":{"veg_r":0.14,"veg_g":0.52,"veg_b":0.24,"dry_r":0.56,"dry_g":0.50,"dry_b":0.42,"wet_r":0.16,"wet_g":0.30,"wet_b":0.18,"water_r":0.22,"water_g":0.44,"water_b":0.32,"ground_fabric_id":2,"soil_base_m":2.0}}
    ],
    "edges":[
      {"from_node":"ctx","from_pin":"local_temp_c","to_node":"veg","to_pin":"field"},
      {"from_node":"ctx","from_pin":"river_mask","to_node":"wet","to_pin":"a"},
      {"from_node":"ctx","from_pin":"valley_mask","to_node":"wet","to_pin":"b"},
      {"from_node":"veg","from_pin":"fitness","to_node":"out","to_pin":"veg_cover"},
      {"from_node":"wet","from_pin":"out","to_node":"out","to_pin":"wetness"}
    ]
  })json";

  BiomeDef bDes{};
  bDes.id = "hot_desert";
  bDes.domain = "land";
  bDes.groundFabricId = 4;

  BiomeDef bCoral{};
  bCoral.id = "tropical_coral_shelf";
  bCoral.domain = "ocean";
  bCoral.groundFabricId = 4;

  BiomeDef bDeep{};
  bDeep.id = "pelagic_deep_ocean";
  bDeep.domain = "ocean";
  bDeep.groundFabricId = 0;

  wg.biomes = { bRain, bDes, bCoral, bDeep };

  LandformRuleSpec brRain{};
  brRain.id = "b_rain";
  brRain.landformId = "tropical_rainforest";
  brRain.domain = "land";
  brRain.distGraphJson = R"json({
    "nodes":[
      {"id":"c","type":"InputPlanetCell"},
      {"id":"lm","type":"InputLandformMask","params":{"tag":"wetland","fallback_floor":0.7}},
      {"id":"tr","type":"ResponseCurve","params":{"mode":"ramp_up","min_val":16.0,"max_val":24.0}},
      {"id":"ar","type":"ResponseCurve","params":{"mode":"ramp_up","min_val":0.6,"max_val":1.5}},
      {"id":"comb","type":"CustomExpr","params":{"expr":"clamp(a * b * c, 0.0, 1.0)"}},
      {"id":"o","type":"OutputSuitability","params":{"weight":1.6,"coherence":1.2,"domain":"land"}}
    ],
    "edges":[
      {"from_node":"c","from_pin":"temp_c","to_node":"tr","to_pin":"field"},
      {"from_node":"c","from_pin":"aridity_index","to_node":"ar","to_pin":"field"},
      {"from_node":"tr","from_pin":"fitness","to_node":"comb","to_pin":"a"},
      {"from_node":"ar","from_pin":"fitness","to_node":"comb","to_pin":"b"},
      {"from_node":"lm","from_pin":"match","to_node":"comb","to_pin":"c"},
      {"from_node":"comb","from_pin":"out","to_node":"o","to_pin":"suitability"}
    ]
  })json";

  LandformRuleSpec brDes{};
  brDes.id = "b_des";
  brDes.landformId = "hot_desert";
  brDes.domain = "land";
  brDes.pred.hasMaxPrecip = true;
  brDes.pred.maxPrecipM = 0.6;

  LandformRuleSpec brCoral{};
  brCoral.id = "b_coral";
  brCoral.landformId = "tropical_coral_shelf";
  brCoral.domain = "ocean";
  brCoral.distGraphJson = R"json({
    "nodes":[
      {"id":"c","type":"InputPlanetCell"},
      {"id":"tr","type":"ResponseCurve","params":{"mode":"ramp_up","min_val":18.0,"max_val":24.0}},
      {"id":"dr","type":"ResponseCurve","params":{"mode":"ramp_down","min_val":40.0,"max_val":350.0}},
      {"id":"comb","type":"CustomExpr","params":{"expr":"clamp(a * b, 0.0, 1.0)"}},
      {"id":"o","type":"OutputSuitability","params":{"weight":1.8,"coherence":1.2,"domain":"ocean"}}
    ],
    "edges":[
      {"from_node":"c","from_pin":"temp_c","to_node":"tr","to_pin":"field"},
      {"from_node":"c","from_pin":"ocean_depth_m","to_node":"dr","to_pin":"field"},
      {"from_node":"tr","from_pin":"fitness","to_node":"comb","to_pin":"a"},
      {"from_node":"dr","from_pin":"fitness","to_node":"comb","to_pin":"b"},
      {"from_node":"comb","from_pin":"out","to_node":"o","to_pin":"suitability"}
    ]
  })json";

  LandformRuleSpec brDeep{};
  brDeep.id = "b_deep";
  brDeep.landformId = "pelagic_deep_ocean";
  brDeep.domain = "ocean";

  wg.biomeCompetition.rules = { brRain, brDes, brCoral, brDeep };

  RecomputePlanetBiomes(grid, surf, 20261222ULL, wg, drv);
  CHECK(static_cast<int>(drv.cellBiomePrimary.size()) == nCells);

  int rainWins = 0, desWins = 0, coralWins = 0, deepWins = 0;
  int rainCell = -1;
  for (int i = 0; i < nCells; ++i)
  {
    const int r = drv.cellBiomePrimary[i];
    CHECK(r >= 0);
    if (surf.cells[i].elevationMeters > 0.0)
    {
      CHECK((r == 0 || r == 1));
      if (r == 0)
      {
        ++rainWins;
        if (rainCell < 0)
          rainCell = i;
      }
      else
        ++desWins;
    }
    else
    {
      CHECK((r == 2 || r == 3));
      if (r == 2)
        ++coralWins;
      else
        ++deepWins;
    }
  }
  CHECK(rainWins > 0);
  CHECK(desWins > 0);
  CHECK(coralWins > 0);
  CHECK(deepWins > 0);

  // Verify EvaluateSurfaceGrid vertical temperature response & BuildChunkData integration
  std::vector<SurfaceContextSample> samples(2);
  samples[0].localTempC = 24.0;
  samples[0].valleyMask = 0.8;
  samples[1].localTempC = 0.0;
  samples[1].valleyMask = 0.0;
  const auto sg = RuleGraphEngine::EvaluateSurfaceGrid(bRain.surfaceGraphJson, 2, samples, 42ULL, true);
  CHECK(sg.ok);
  CHECK(sg.groundFabricId[0] == 2);
  CHECK(sg.vegCover[0] > 0.9f);
  CHECK(sg.vegCover[1] < 0.05f);
  CHECK(sg.surfG[0] > sg.surfR[0]);
  CHECK(sg.surfR[1] > sg.surfB[1]);

  WorldTerrainContext tctx{};
  tctx.grid = &grid;
  tctx.surface = &surf;
  tctx.worldgen = &wg;
  tctx.derived = &drv;
  tctx.radiusMeters = 6371200.0;
  tctx.horizontalScale = 50.0;
  tctx.verticalScale = 5.0;
  const auto frame = BuildTangentFrame(grid, rainCell, tctx.radiusMeters, tctx.horizontalScale);
  const auto cd = BuildChunkData(tctx, frame, 0, 0, 128.0, 12, 1.0, 42ULL, false, false);
  const int cIdx = (cd.resolution / 2) * cd.stride + (cd.resolution / 2);
  CHECK(cd.groundFabricIds[cIdx] == 2);
  const auto auth = SampleAuthoritativeSurface(tctx, frame, 64.0, 64.0, 1.0, 42ULL);
  CHECK(auth.groundFabricId == 2);
  CHECK(std::abs(auth.soilDepthM - cd.soilDepthsM[cIdx]) < 0.25f);
}

TEST_CASE("Marine landform competition and bathymetry terrain evaluation")
{
  using namespace Derivia::WorldGen;
  Math::Icosphere grid(2);
  const int nCells = grid.Size();
  Derivia::Geo::PlanetarySurface surf{};
  surf.cells.resize(static_cast<size_t>(nCells));
  for (int i = 0; i < nCells; ++i)
  {
    auto& c = surf.cells[i];
    const auto d = grid.Center(i).normalized();
    const double latDeg = std::asin(std::clamp(d.z(), -1.0, 1.0)) * 180.0 / 3.14159265358979;
    const bool land = (d.x() > 0.25);
    if (land)
    {
      c.elevationMeters = 420.0;
      c.waterDepthMeters = 0.0;
    }
    else if (d.x() < -0.55)
    {
      c.elevationMeters = -5800.0;
      c.waterDepthMeters = 5800.0;
      c.trenchStrength = 0.85;
      c.convergentStrength = 0.80;
    }
    else if (d.y() < -0.25 && std::abs(d.z()) < 0.55)
    {
      c.elevationMeters = -2600.0;
      c.waterDepthMeters = 2600.0;
      c.divergentStrength = 0.82;
    }
    else if (std::abs(latDeg) < 22.0 && d.x() > -0.10)
    {
      c.elevationMeters = -180.0;
      c.waterDepthMeters = 180.0;
      c.passiveMarginScore = 0.72;
    }
    else
    {
      c.elevationMeters = -4200.0;
      c.waterDepthMeters = 4200.0;
    }
    c.temperatureC = 28.0 - 0.55 * std::abs(latDeg);
    c.precipitationMetersYr = 1.2;
    c.crustalAgeMyr = (c.divergentStrength > 0.5) ? 15.0 : 120.0;
  }

  PlanetDerivedData drv{};
  drv.topology = ComputePlanetTopology(grid, surf, {});
  drv.cellWeathering.assign(nCells, 0.55);
  drv.cellSourceLith.assign(nCells, "Basaltic");

  WorldGenCatalogs wg{};
  LandformDef lfPlain{};
  lfPlain.id = "shield_peneplain";
  lfPlain.domain = "land";
  lfPlain.tags = { "plain" };

  LandformDef lfRidge{};
  lfRidge.id = "mid_ocean_ridge";
  lfRidge.domain = "ocean";
  lfRidge.tags = { "marine", "tectonic" };
  lfRidge.terrainGraphJson = R"json({
    "nodes":[
      {"id":"m","type":"InputMacroElev"},
      {"id":"base","type":"CustomExpr","params":{"expr":"clamp(a / 6.0, -110.0, 2.0) - 14.0"}},
      {"id":"o","type":"OutputTerrain"}
    ],
    "edges":[
      {"from_node":"m","from_pin":"signed_elev","to_node":"base","to_pin":"a"},
      {"from_node":"base","from_pin":"out","to_node":"o","to_pin":"height"}
    ]
  })json";

  LandformDef lfTrench{};
  lfTrench.id = "subduction_trench";
  lfTrench.domain = "ocean";
  lfTrench.tags = { "marine", "trench" };

  LandformDef lfAtoll{};
  lfAtoll.id = "coral_atoll_reef";
  lfAtoll.domain = "ocean";
  lfAtoll.tags = { "marine", "reef" };
  lfAtoll.terrainGraphJson = R"json({
    "nodes":[
      {"id":"m","type":"InputMacroElev"},
      {"id":"emergent","type":"CustomExpr","params":{"expr":"max(clamp(a / 6.0, -110.0, 2.0), 4.5)"}},
      {"id":"o","type":"OutputTerrain"}
    ],
    "edges":[
      {"from_node":"m","from_pin":"signed_elev","to_node":"emergent","to_pin":"a"},
      {"from_node":"emergent","from_pin":"out","to_node":"o","to_pin":"height"}
    ]
  })json";

  wg.landforms = { lfPlain, lfRidge, lfTrench, lfAtoll };

  LandformRuleSpec rPlain{};
  rPlain.id = "r_plain";
  rPlain.landformId = "shield_peneplain";
  rPlain.domain = "land";

  LandformRuleSpec rRidge{};
  rRidge.id = "r_ridge";
  rRidge.landformId = "mid_ocean_ridge";
  rRidge.domain = "ocean";
  rRidge.distGraphJson = R"json({
    "nodes":[
      {"id":"c","type":"InputPlanetCell"},
      {"id":"rc","type":"ResponseCurve","params":{"mode":"ramp_up","min_val":0.20,"max_val":0.65}},
      {"id":"o","type":"OutputSuitability","params":{"weight":2.0,"coherence":1.1,"domain":"ocean"}}
    ],
    "edges":[
      {"from_node":"c","from_pin":"divergent_strength","to_node":"rc","to_pin":"field"},
      {"from_node":"rc","from_pin":"fitness","to_node":"o","to_pin":"suitability"}
    ]
  })json";

  LandformRuleSpec rTrench{};
  rTrench.id = "r_trench";
  rTrench.landformId = "subduction_trench";
  rTrench.domain = "ocean";
  rTrench.distGraphJson = R"json({
    "nodes":[
      {"id":"c","type":"InputPlanetCell"},
      {"id":"rc","type":"ResponseCurve","params":{"mode":"ramp_up","min_val":0.25,"max_val":0.70}},
      {"id":"o","type":"OutputSuitability","params":{"weight":2.2,"coherence":1.1,"domain":"ocean"}}
    ],
    "edges":[
      {"from_node":"c","from_pin":"trench_strength","to_node":"rc","to_pin":"field"},
      {"from_node":"rc","from_pin":"fitness","to_node":"o","to_pin":"suitability"}
    ]
  })json";

  LandformRuleSpec rAtoll{};
  rAtoll.id = "r_atoll";
  rAtoll.landformId = "coral_atoll_reef";
  rAtoll.domain = "ocean";
  rAtoll.distGraphJson = R"json({
    "nodes":[
      {"id":"c","type":"InputPlanetCell"},
      {"id":"rt","type":"ResponseCurve","params":{"mode":"ramp_up","min_val":20.0,"max_val":25.0}},
      {"id":"rp","type":"ResponseCurve","params":{"mode":"ramp_up","min_val":0.25,"max_val":0.60}},
      {"id":"mul","type":"CustomExpr","params":{"expr":"a * b"}},
      {"id":"o","type":"OutputSuitability","params":{"weight":2.2,"coherence":1.1,"domain":"ocean"}}
    ],
    "edges":[
      {"from_node":"c","from_pin":"temp_c","to_node":"rt","to_pin":"field"},
      {"from_node":"c","from_pin":"passive_margin","to_node":"rp","to_pin":"field"},
      {"from_node":"rt","from_pin":"fitness","to_node":"mul","to_pin":"a"},
      {"from_node":"rp","from_pin":"fitness","to_node":"mul","to_pin":"b"},
      {"from_node":"mul","from_pin":"out","to_node":"o","to_pin":"suitability"}
    ]
  })json";

  wg.competition.rules = { rPlain, rRidge, rTrench, rAtoll };
  RecomputePlanetLandforms(grid, surf, 20261223ULL, wg, drv);

  int landWins = 0, ridgeWins = 0, trenchWins = 0, atollWins = 0;
  int ridgeCell = -1, atollCell = -1;
  for (int i = 0; i < nCells; ++i)
  {
    const int r = drv.cellLandformPrimary[i];
    if (surf.cells[i].elevationMeters > 0.0)
    {
      CHECK(r == 0);
      ++landWins;
    }
    else
    {
      CHECK((r == 1 || r == 2 || r == 3));
      if (r == 1)
      {
        ++ridgeWins;
        if (ridgeCell < 0 && surf.cells[i].divergentStrength > 0.5 && surf.cells[i].temperatureC > 8.0)
          ridgeCell = i;
      }
      else if (r == 2)
        ++trenchWins;
      else if (r == 3)
      {
        ++atollWins;
        if (atollCell < 0 && surf.cells[i].passiveMarginScore > 0.5)
          atollCell = i;
      }
    }
  }
  CHECK(landWins > 0);
  CHECK(ridgeWins > 0);
  CHECK(trenchWins > 0);
  CHECK(atollWins > 0);
  CHECK(ridgeCell >= 0);
  CHECK(atollCell >= 0);

  // Verify marine .terrain.json evaluation in BOTH BuildChunkData and SampleAuthoritativeSurface
  WorldTerrainContext tctx{};
  tctx.grid = &grid;
  tctx.surface = &surf;
  tctx.worldgen = &wg;
  tctx.derived = &drv;
  tctx.radiusMeters = 6371200.0;
  tctx.horizontalScale = 50.0;
  tctx.verticalScale = 5.0;

  const auto atollFrame = BuildTangentFrame(grid, atollCell, tctx.radiusMeters, tctx.horizontalScale);
  const auto atollCd = BuildChunkData(tctx, atollFrame, 0, 0, 128.0, 8, 1.0, 42ULL, false, false);
  const int cIdx = (atollCd.resolution / 2) * atollCd.stride + (atollCd.resolution / 2);
  const auto atollAuth = SampleAuthoritativeSurface(tctx, atollFrame, 64.0, 64.0, 1.0, 42ULL);
  CHECK(atollCd.heights[cIdx] > 1.0f);
  CHECK(atollAuth.height > 1.0);
  CHECK(std::abs(static_cast<double>(atollCd.heights[cIdx]) - atollAuth.height) < 0.25);

  const auto ridgeFrame = BuildTangentFrame(grid, ridgeCell, tctx.radiusMeters, tctx.horizontalScale);
  const auto ridgeCd = BuildChunkData(tctx, ridgeFrame, 0, 0, 128.0, 8, 1.0, 42ULL, false, false);
  const auto ridgeAuth = SampleAuthoritativeSurface(tctx, ridgeFrame, 64.0, 64.0, 1.0, 42ULL);
  CHECK(ridgeCd.heights[cIdx] < -50.0f);
  CHECK(ridgeAuth.height < -50.0);
}

TEST_CASE("Planetary GeoEdifices place sparse volcanoes, 1D island arcs, and broken coral atolls seamlessly")
{
  using namespace Derivia::WorldGen;
  Math::Icosphere grid(2);
  const int nCells = grid.Size();
  Derivia::Geo::PlanetarySurface surf{};
  surf.cells.resize(static_cast<size_t>(nCells));
  for (int i = 0; i < nCells; ++i)
  {
    auto& c = surf.cells[i];
    const auto d = grid.Center(i).normalized();
    const bool land = (d.x() > 0.20);
    c.elevationMeters = land ? 1100.0 : -2600.0;
    c.waterDepthMeters = land ? 0.0 : 2600.0;
    c.temperatureC = 26.0;
    c.precipitationMetersYr = 1.4;
    c.convergentStrength = 0.75;
    c.tectonicStrikeDir = Math::Vec(0.0, 1.0, 0.0);
    c.tectonicMotionDir = Math::Vec(0.0, 0.0, 1.0);
  }

  WorldGenCatalogs wg{};
  for (const char* id : { "stratovolcano", "volcanic_caldera", "volcanic_island_arc", "coral_atoll_reef" })
  {
    LandformDef lf{};
    lf.id = id;
    lf.domain = (std::string(id) == "volcanic_island_arc" || std::string(id) == "coral_atoll_reef") ? "ocean" : "land";
    wg.landforms.push_back(lf);
    LandformRuleSpec r{};
    r.id = std::string("r_") + id;
    r.landformId = id;
    r.domain = lf.domain;
    wg.competition.rules.push_back(r);
  }

  PlanetDerivedData drv{};
  drv.topology = ComputePlanetTopology(grid, surf, {});
  drv.cellWeathering.assign(nCells, 0.5);
  drv.cellSourceLith.assign(nCells, "Basaltic");
  drv.cellLandformPrimary.assign(nCells, 0);
  for (int i = 0; i < nCells; ++i)
  {
    const auto d = grid.Center(i).normalized();
    if (d.x() > 0.20)
      drv.cellLandformPrimary[i] = (d.y() > 0.0) ? 0 : 1; // stratovolcano vs caldera
    else
      drv.cellLandformPrimary[i] = (d.y() > 0.0) ? 2 : 3; // island_arc vs coral_atoll
  }

  RebuildPlanetGeoEdifices(grid, surf, 6371200.0, 20261223ULL, wg, drv);
  CHECK(!drv.placedEdifices.empty());
  CHECK(!drv.edificeIndex.Empty());

  int nStrato = 0, nCald = 0, nArc = 0, nAtoll = 0, nLinked = 0;
  int arcIdx = -1, atollIdx = -1, stratoIdx = -1;
  for (int i = 0; i < static_cast<int>(drv.placedEdifices.size()); ++i)
  {
    const auto& ed = drv.placedEdifices[i];
    if (ed.kind == GeoEdificeKind::Stratovolcano)
    {
      ++nStrato;
      if (stratoIdx < 0)
        stratoIdx = i;
    }
    else if (ed.kind == GeoEdificeKind::Caldera)
      ++nCald;
    else if (ed.kind == GeoEdificeKind::IslandArcVolcano)
    {
      ++nArc;
      if (ed.hasLinkNext)
        ++nLinked;
      if (arcIdx < 0)
        arcIdx = i;
    }
    else if (ed.kind == GeoEdificeKind::CoralAtoll)
    {
      ++nAtoll;
      if (atollIdx < 0)
        atollIdx = i;
    }
  }
  CHECK(nStrato > 0);
  CHECK(nCald > 0);
  CHECK(nArc > 0);
  CHECK(nLinked > 0);
  CHECK(nAtoll > 0);

  // Verify emergent volcanic island arc, emergent broken coral atoll, and exact chunk-seam continuity
  WorldTerrainContext tctx{};
  tctx.grid = &grid;
  tctx.surface = &surf;
  tctx.worldgen = &wg;
  tctx.derived = &drv;
  tctx.radiusMeters = 6371200.0;
  tctx.horizontalScale = 50.0;
  tctx.verticalScale = 5.0;

  const auto& arcEd = drv.placedEdifices[arcIdx];
  const auto arcFrame = BuildTangentFrame(grid, arcEd.cellId, tctx.radiusMeters, tctx.horizontalScale);
  double ax = 0.0, az = 0.0;
  ProjectSphereToLocal(arcFrame, arcEd.sphereDir, ax, az);
  const auto arcPeak = SampleAuthoritativeSurface(tctx, arcFrame, ax, az, 1.0, 42ULL);
  CHECK(arcPeak.height > 2.0);

  // Sample around the coral atoll ring to confirm emergent motus (> +0.5 m) AND deep tidal Hoa passes (< -3 m)
  const auto& atollEd = drv.placedEdifices[atollIdx];
  const auto atFrame = BuildTangentFrame(grid, atollEd.cellId, tctx.radiusMeters, tctx.horizontalScale);
  double cx = 0.0, cz = 0.0;
  ProjectSphereToLocal(atFrame, atollEd.sphereDir, cx, cz);
  double ringMax = -999.0, ringMin = 999.0;
  for (int k = 0; k < 36; ++k)
  {
    const double ang = static_cast<double>(k) * (2.0 * 3.14159265358979 / 36.0);
    for (double rf : { 0.55, 0.70, 0.85 })
    {
      const double px = cx + std::cos(ang) * atollEd.radiusM * rf;
      const double pz = cz + std::sin(ang) * atollEd.radiusM * rf;
      const auto sd = SampleAuthoritativeSurface(tctx, atFrame, px, pz, 1.0, 42ULL);
      ringMax = std::max(ringMax, sd.height);
      ringMin = std::min(ringMin, sd.height);
    }
  }
  CHECK(ringMax > 0.5);
  CHECK(ringMin < -3.0);

  // Chunk border seam check right through a stratovolcano edifice
  const auto& stEd = drv.placedEdifices[stratoIdx];
  const auto stFrame = BuildTangentFrame(grid, stEd.cellId, tctx.radiusMeters, tctx.horizontalScale);
  const auto c0 = BuildChunkData(tctx, stFrame, 0, 0, 256.0, 12, 1.0, 42ULL, false, false);
  const auto c1 = BuildChunkData(tctx, stFrame, 1, 0, 256.0, 12, 1.0, 42ULL, false, false);
  double maxSeam = 0.0;
  for (int iz = 0; iz <= 12; ++iz)
  {
    const float y0 = c0.heights[iz * 13 + 12];
    const float y1 = c1.heights[iz * 13 + 0];
    maxSeam = std::max(maxSeam, static_cast<double>(std::abs(y0 - y1)));
  }
  CHECK(maxSeam < 1.0e-3);
}

TEST_CASE("DSVH volumetric water prevents bank climbing, merges estuaries cleanly, and provides SampleWaterAt")
{
  using namespace Derivia::WorldGen;
  Math::Icosphere grid(2);
  const int nCells = grid.Size();
  Derivia::Geo::PlanetarySurface surf{};
  surf.cells.resize(static_cast<size_t>(nCells));
  int highCell = -1, coastCell = -1, oceanCell = -1;
  for (int i = 0; i < nCells; ++i)
  {
    auto& c = surf.cells[i];
    const auto d = grid.Center(i).normalized();
    if (d.x() > 0.35)
    {
      c.elevationMeters = 520.0;
      c.waterDepthMeters = 0.0;
      if (highCell < 0)
        highCell = i;
    }
    else if (d.x() > 0.05)
    {
      c.elevationMeters = 45.0;
      c.waterDepthMeters = 0.0;
      if (coastCell < 0)
        coastCell = i;
    }
    else
    {
      c.elevationMeters = -1800.0;
      c.waterDepthMeters = 1800.0;
      if (oceanCell < 0)
        oceanCell = i;
    }
    c.temperatureC = 20.0;
    c.precipitationMetersYr = 1.6;
  }
  CHECK(highCell >= 0);
  CHECK(coastCell >= 0);
  CHECK(oceanCell >= 0);

  PlanetDerivedData drv{};
  drv.topology = ComputePlanetTopology(grid, surf, {});
  drv.cellWeathering.assign(nCells, 0.5);
  drv.cellSourceLith.assign(nCells, "Sedimentary");
  drv.hydro.cellRivers.resize(static_cast<size_t>(nCells));
  // Synthetic trunk river running from highCell -> coastCell -> oceanCell
  RiverLink r1{};
  r1.fromCell = highCell;
  r1.toCell = coastCell;
  r1.discharge = 1800.0;
  r1.strahlerOrder = 4;
  r1.elevFromM = 520.0;
  r1.elevToM = 45.0;
  RiverLink r2{};
  r2.fromCell = coastCell;
  r2.toCell = oceanCell;
  r2.discharge = 2400.0;
  r2.strahlerOrder = 4;
  r2.elevFromM = 45.0;
  r2.elevToM = 0.0;
  drv.hydro.terrainRivers = { r1, r2 };
  for (int i = 0; i < nCells; ++i)
    drv.hydro.cellRivers[i] = { 0, 1 };

  WorldTerrainContext tctx{};
  tctx.grid = &grid;
  tctx.surface = &surf;
  tctx.derived = &drv;
  tctx.radiusMeters = 6371200.0;
  tctx.horizontalScale = 50.0;
  tctx.verticalScale = 5.0;

  // Verify volumetric water invariants across a chunk containing the trunk river
  const auto frame = BuildTangentFrame(grid, coastCell, tctx.radiusMeters, tctx.horizontalScale);
  const auto cd = BuildChunkData(tctx, frame, 0, 0, 256.0, 16, 1.0, 42ULL, false, false);
  bool foundRiver = false;
  for (size_t i = 0; i < cd.heights.size(); ++i)
  {
    if (cd.waterDepthsM[i] > 0.02f)
    {
      // Fundamental DSVH invariant: water depth == W - B strictly > 0!
      CHECK(cd.waterSurfaceYs[i] > cd.heights[i]);
      CHECK(std::abs((cd.waterSurfaceYs[i] - cd.heights[i]) - static_cast<double>(cd.waterDepthsM[i])) < 0.05);
      if (cd.waterTypes[i] == static_cast<std::uint8_t>(WaterBodyType::River))
        foundRiver = true;
    }
    else
    {
      // Zero bank climb: dry terrain has 0 riverMask!
      CHECK(cd.riverMasks[i] <= 0.01f);
    }
  }
  CHECK(foundRiver);

  // Verify SampleWaterAt matches ocean depth & salinity cleanly
  const auto ocFrame = BuildTangentFrame(grid, oceanCell, tctx.radiusMeters, tctx.horizontalScale);
  const auto wsOc = SampleWaterAt(tctx, ocFrame, 0.0, 0.0, 1.0, 42ULL);
  CHECK(wsOc.hasWater);
  CHECK(wsOc.type == WaterBodyType::Ocean);
  CHECK(std::abs(wsOc.waterSurfaceY) < 1.0e-3);
  CHECK(wsOc.depthM > 5.0);
  CHECK(wsOc.salinity01 > 0.85f);
}

TEST_CASE("DSVH strict boundary invariants: zero water walls on cliffs, zero dikes in lakes, continuous beach river mouths, zero submerged spawns")
{
  using namespace Derivia::WorldGen;
  Math::Icosphere grid(2);
  const int nCells = grid.Size();
  Derivia::Geo::PlanetarySurface surf{};
  surf.cells.resize(static_cast<size_t>(nCells));
  int highCell = -1, lakeCell = -1, coastCell = -1, oceanCell = -1;
  // Pick a guaranteed 4-cell adjacent chain on Icosphere(2): highCell -> lakeCell -> coastCell -> oceanCell
  for (int i = 0; i < nCells; ++i)
  {
    auto& c = surf.cells[i];
    const auto d = grid.Center(i).normalized();
    c.temperatureC = 20.0;
    c.precipitationMetersYr = 1.6;
    if (d.x() > 0.50)
    {
      c.elevationMeters = 480.0;
      c.waterDepthMeters = 0.0;
    }
    else if (d.x() > 0.20)
    {
      c.elevationMeters = 215.0; // Basin floor below the 242 m Great Lake surface!
      c.waterDepthMeters = 0.0;
    }
    else if (d.x() > -0.10)
    {
      c.elevationMeters = 22.0;
      c.waterDepthMeters = 0.0;
    }
    else
    {
      c.elevationMeters = -45.0; // Shallow shelf extending past macroElevM = -20 m
      c.waterDepthMeters = 45.0;
    }
  }
  // Pick adjacent coastal -> ocean pair and walk 2 hops inland so segments have realistic single-cell lengths!
  for (int i = 0; i < nCells && oceanCell < 0; ++i)
  {
    if (surf.cells[i].elevationMeters > 10.0 && surf.cells[i].elevationMeters < 50.0)
    {
      int nbOc = -1, nbLk = -1, nbHi = -1;
      for (int nb : grid.Neighbors(i))
      {
        if (surf.cells[nb].elevationMeters < 0.0)
          nbOc = nb;
        else if (surf.cells[nb].elevationMeters > 100.0 && surf.cells[nb].elevationMeters < 300.0)
          nbLk = nb;
      }
      if (nbOc >= 0 && nbLk >= 0)
      {
        for (int nb2 : grid.Neighbors(nbLk))
          if (surf.cells[nb2].elevationMeters > 400.0)
            nbHi = nb2;
      }
      if (nbOc >= 0 && nbLk >= 0 && nbHi >= 0)
      {
        coastCell = i;
        oceanCell = nbOc;
        lakeCell = nbLk;
        highCell = nbHi;
      }
    }
  }
  REQUIRE(highCell >= 0);
  REQUIRE(lakeCell >= 0);
  REQUIRE(coastCell >= 0);
  REQUIRE(oceanCell >= 0);

  PlanetDerivedData drv{};
  drv.topology = ComputePlanetTopology(grid, surf, {});
  drv.cellWeathering.assign(nCells, 0.5);
  drv.cellSourceLith.assign(nCells, "Sedimentary");
  drv.hydro.cellLakeSurfaceM.assign(nCells, -1.0e9);
  // Put a Great Lake on lakeCell + same-basin highland neighbors (never flooding the 22 m coastCell!)
  drv.hydro.cellLakeSurfaceM[lakeCell] = 242.0;
  for (int nb : grid.Neighbors(lakeCell))
    if (nb >= 0 && nb < nCells && surf.cells[nb].elevationMeters > 150.0 && surf.cells[nb].elevationMeters < 300.0)
      drv.hydro.cellLakeSurfaceM[nb] = 242.0;

  // Trunk river chain: highCell -> lakeCell -> coastCell -> oceanCell
  RiverLink r0{};
  r0.fromCell = highCell;
  r0.toCell = lakeCell;
  r0.discharge = 2200.0;
  r0.strahlerOrder = 4;
  r0.elevFromM = 480.0;
  r0.elevToM = 240.0;
  r0.nextCell = coastCell;
  RiverLink r1{};
  r1.fromCell = lakeCell;
  r1.toCell = coastCell;
  r1.discharge = 2600.0;
  r1.strahlerOrder = 4;
  r1.prevCell = highCell;
  r1.nextCell = oceanCell;
  r1.elevFromM = 240.0;
  r1.elevToM = 22.0;
  RiverLink r2{};
  r2.fromCell = coastCell;
  r2.toCell = oceanCell;
  r2.discharge = 3100.0;
  r2.strahlerOrder = 4;
  r2.prevCell = lakeCell;
  r2.elevFromM = 22.0;
  r2.elevToM = 0.0;
  r2.isDeltaMouth = true;
  drv.hydro.terrainRivers = { r0, r1, r2 };
  drv.hydro.cellRivers.resize(static_cast<size_t>(nCells));
  for (int i = 0; i < nCells; ++i)
    drv.hydro.cellRivers[i] = { 0, 1, 2 };

  WorldGenCatalogs wg{};
  wg.tuning = LoadWorldGenTuningFile("Data/worldgen_tuning.json");
  // Add a coastal sandy beach dune berm graph (+3.5 m dry sand even at macroElevM = -35 m!)
  LandformDef lfBeach{};
  lfBeach.id = "sandy_beach_dunes";
  lfBeach.tags = { "coastal" };
  lfBeach.terrainGraphJson = R"json({
    "nodes":[
      {"id":"m","type":"InputMacroElev"},
      {"id":"c","type":"InputClimate"},
      {"id":"e","type":"CustomExpr","params":{"expr":"a + 12.0 * smoothstep(-45.0, -5.0, a * 5.0) * (1.0 - smoothstep(-5.0, 20.0, a * 5.0))"}},
      {"id":"o","type":"OutputTerrain"}
    ],
    "edges":[
      {"from_node":"m","from_pin":"signed_elev","to_node":"e","to_pin":"a"},
      {"from_node":"e","from_pin":"out","to_node":"o","to_pin":"height"},
      {"from_node":"c","from_pin":"river_mask","to_node":"o","to_pin":"water_mask"}
    ]
  })json";
  // Add a hostile cliff-canyon graph digging -85 m below macro.elev with steep cliff walls!
  LandformDef lfCanyon{};
  lfCanyon.id = "hostile_canyon";
  lfCanyon.terrainGraphJson = R"json({
    "nodes":[
      {"id":"m","type":"InputMacroElev"},
      {"id":"c","type":"InputClimate"},
      {"id":"e","type":"CustomExpr","params":{"expr":"a - 85.0 * smoothstep(0.05, 0.35, b)"}},
      {"id":"o","type":"OutputTerrain"}
    ],
    "edges":[
      {"from_node":"m","from_pin":"elev","to_node":"e","to_pin":"a"},
      {"from_node":"c","from_pin":"valley_mask","to_node":"e","to_pin":"b"},
      {"from_node":"e","from_pin":"out","to_node":"o","to_pin":"height"},
      {"from_node":"c","from_pin":"valley_mask","to_node":"o","to_pin":"water_mask"}
    ]
  })json";
  // Add a flora species & rule so we also verify ZERO submerged trees!
  FloraDef fl{};
  fl.id = "test_willow";
  fl.tags = { "riparian", "tree" };
  fl.heightM = 8.0;
  fl.minMaturity = 0.8;
  fl.maxMaturity = 1.2;
  wg.flora = { fl };
  decltype(wg.floraRules)::value_type fr{};
  fr.id = "riparian_test";
  fr.distributionMode = "riparian_ribbon";
  fr.targetTagsAll = { "riparian" };
  fr.densityPerChunk = 48.0;
  fr.minSpacingM = 3.0;
  wg.floraRules = { fr };
  wg.landforms = { lfBeach, lfCanyon };
  LandformRuleSpec lr0{};
  lr0.id = "r_beach";
  lr0.landformId = "sandy_beach_dunes";
  LandformRuleSpec lr1{};
  lr1.id = "r_canyon";
  lr1.landformId = "hostile_canyon";
  wg.competition.rules = { lr0, lr1 };
  drv.cellLandformPrimary.assign(nCells, 0);
  drv.cellLandformPrimary[highCell] = 1;

  WorldTerrainContext tctx{};
  tctx.grid = &grid;
  tctx.surface = &surf;
  tctx.worldgen = &wg;
  tctx.derived = &drv;
  tctx.radiusMeters = 6371200.0;
  tctx.horizontalScale = 50.0;
  tctx.verticalScale = 5.0;

  // 1) Boundary Invariant A: Hostile -85 m cliff canyon must have ZERO vertical water walls!
  {
    const auto fHigh = BuildTangentFrame(grid, highCell, tctx.radiusMeters, tctx.horizontalScale);
    const auto cd = BuildChunkData(tctx, fHigh, 0, 0, 128.0, 24, 1.0, 42ULL, false, false);
    double maxAdjWaterJump = 0.0;
    for (int iz = 0; iz <= cd.resolution; ++iz)
    {
      for (int ix = 0; ix <= cd.resolution; ++ix)
      {
        const int idx = iz * cd.stride + ix;
        if (cd.waterDepthsM[idx] <= 0.02f)
          continue;
        if (ix + 1 <= cd.resolution && cd.waterDepthsM[idx + 1] > 0.02f)
          maxAdjWaterJump = std::max(maxAdjWaterJump, std::abs(cd.waterSurfaceYs[idx] - cd.waterSurfaceYs[idx + 1]));
        if (iz + 1 <= cd.resolution && cd.waterDepthsM[idx + cd.stride] > 0.02f)
          maxAdjWaterJump = std::max(maxAdjWaterJump, std::abs(cd.waterSurfaceYs[idx] - cd.waterSurfaceYs[idx + cd.stride]));
      }
    }
    // Across a 5.33 m grid step, adjacent wet water surfaces must NEVER jump like a 60 m cliff curtain!
    CHECK(maxAdjWaterJump < 2.2);
  }

  // 2) Boundary Invariant B: River passing through a Great Lake must have ZERO dry Suez-Canal parallel dikes!
  {
    const auto fLake = BuildTangentFrame(grid, lakeCell, tctx.radiusMeters, tctx.horizontalScale);
    const auto cd = BuildChunkData(tctx, fLake, 0, 0, 256.0, 24, 1.0, 42ULL, false, false);
    int wetVerts = 0;
    int dikeVerts = 0;
    for (size_t i = 0; i < cd.heights.size(); ++i)
    {
      if (cd.waterDepthsM[i] > 0.02f)
        ++wetVerts;
      else if (cd.valleyMasks[i] > 0.20f)
        ++dikeVerts; // Dry ridge inside a flooded Great Lake corridor!
    }
    CAPTURE(wetVerts, dikeVerts, cd.heights[0], cd.waterSurfaceYs[0]);
    CHECK(wetVerts > 100);
    CHECK(dikeVerts == 0);
  }

  // 3) Boundary Invariant C: Coastal river crossing a +3.5 m sandy beach berm at macroElevM = -35 m must NOT cut off at -20 m!
  {
    const auto fCoast = BuildTangentFrame(grid, coastCell, tctx.radiusMeters, tctx.horizontalScale);
    double ax = 0.0, az = 0.0, bx = 0.0, bz = 0.0;
    ProjectSphereToLocal(fCoast, grid.Center(coastCell).normalized(), ax, az);
    ProjectSphereToLocal(fCoast, grid.Center(oceanCell).normalized(), bx, bz);
    const double segLen = std::hypot(bx - ax, bz - az);
    const double nx = -(bz - az) / std::max(1.0, segLen);
    const double nz = (bx - ax) / std::max(1.0, segLen);
    int dryGapCount = 0;
    int wetCount = 0;
    for (int s = 2; s <= 18; ++s)
    {
      const double u = static_cast<double>(s) / 14.0; // traces from u=0.14 inland to u=1.28 seaward past ocean cell center!
      const double cx = ax + (bx - ax) * u;
      const double cz = az + (bz - az) * u;
      // Search laterally across full Catmull-Rom + meander belt (+/-2400 m on L2 36 km segment) to follow the actual curved thalweg!
      bool crossWet = false;
      for (int lat = -30; lat <= 30; ++lat)
      {
        const double off = static_cast<double>(lat) * 80.0;
        const auto ws = SampleWaterAt(tctx, fCoast, cx + nx * off, cz + nz * off, 1.0, 42ULL);
        if (ws.hasWater && ws.depthM > 0.05)
        {
          crossWet = true;
          break;
        }
      }
      if (crossWet)
        ++wetCount;
      else if (u >= 0.35 && u <= 1.15)
        ++dryGapCount;
    }
    CAPTURE(wetCount, dryGapCount, segLen);
    CHECK(wetCount >= 10);
    CHECK(dryGapCount == 0);
  }

  // 4) Boundary Invariant D: ZERO submerged riparian trees or props in water!
  {
    const auto fCoast = BuildTangentFrame(grid, coastCell, tctx.radiusMeters, tctx.horizontalScale);
    const auto cd = BuildChunkData(tctx, fCoast, 0, 0, 128.0, 24, 1.0, 42ULL, true, false);
    int submergedSpawns = 0;
    double worstDepth = 0.0;
    double worstBed = 0.0;
    double worstWY = 0.0;
    int worstType = 0;
    for (const auto& sp : cd.spawns)
    {
      const auto ws = SampleWaterAt(tctx, fCoast, cd.x0 + sp.lx, cd.z0 + sp.lz, 1.0, 42ULL);
      if (ws.hasWater && ws.depthM > 0.02)
      {
        ++submergedSpawns;
        if (ws.depthM > worstDepth)
        {
          worstDepth = ws.depthM;
          worstBed = ws.bedY;
          worstWY = ws.waterSurfaceY;
          worstType = static_cast<int>(ws.type);
        }
      }
    }
    CAPTURE(cd.spawns.size(), submergedSpawns, worstDepth, worstBed, worstWY, worstType);
    CHECK(submergedSpawns == 0);
  }
}

TEST_CASE("DSVH confluence and fault-scarp invariants: smooth tributary merge, zero delta-border snap, continuous fault crossing")
{
  using namespace Derivia::WorldGen;
  Math::Icosphere grid(2);
  const int nCells = grid.Size();
  Derivia::Geo::PlanetarySurface surf{};
  surf.cells.resize(static_cast<size_t>(nCells));
  for (int i = 0; i < nCells; ++i)
  {
    surf.cells[i].elevationMeters = 420.0;
    surf.cells[i].waterDepthMeters = 0.0;
    surf.cells[i].temperatureC = 20.0;
    surf.cells[i].precipitationMetersYr = 1.6;
  }

  // Pick a confluence hub cell C with 3 distinct neighbors: high tributary A, main stem B, and downstream D
  const int cellC = 0;
  const auto nbs = grid.Neighbors(cellC);
  REQUIRE(nbs.size() >= 3);
  const int cellA = nbs[0];
  const int cellB = nbs[1];
  const int cellD = nbs[2];
  surf.cells[cellA].elevationMeters = 920.0; // Steep high tributary!
  surf.cells[cellB].elevationMeters = 500.0; // Main trunk!
  surf.cells[cellC].elevationMeters = 420.0; // Confluence hub!
  surf.cells[cellD].elevationMeters = 320.0; // Downstream (set as river_delta to also test Voronoi border smoothness!)

  PlanetDerivedData drv{};
  drv.topology = ComputePlanetTopology(grid, surf, {});
  drv.cellWeathering.assign(nCells, 0.5);
  drv.cellSourceLith.assign(nCells, "Sedimentary");

  // 3 river links converging at cellC (A->C, B->C, C->D)
  RiverLink rAC{};
  rAC.fromCell = cellA;
  rAC.toCell = cellC;
  rAC.nextCell = cellD;
  rAC.discharge = 650.0;
  rAC.strahlerOrder = 3;
  rAC.elevFromM = 920.0;
  rAC.elevToM = 420.0;

  RiverLink rBC{};
  rBC.fromCell = cellB;
  rBC.toCell = cellC;
  rBC.nextCell = cellD;
  rBC.discharge = 2800.0;
  rBC.strahlerOrder = 4;
  rBC.elevFromM = 500.0;
  rBC.elevToM = 420.0;

  RiverLink rCD{};
  rCD.fromCell = cellC;
  rCD.toCell = cellD;
  rCD.prevCell = cellB;
  rCD.discharge = 3450.0;
  rCD.strahlerOrder = 4;
  rCD.elevFromM = 420.0;
  rCD.elevToM = 320.0;

  drv.hydro.terrainRivers = { rAC, rBC, rCD };
  drv.hydro.cellRivers.resize(static_cast<size_t>(nCells));
  for (int i = 0; i < nCells; ++i)
    drv.hydro.cellRivers[i] = { 0, 1, 2 };

  // Attach a 40 m vertical tectonic fault scarp graph on cellC + a river_delta landform on cellD!
  WorldGenCatalogs wg{};
  wg.tuning = LoadWorldGenTuningFile("Data/worldgen_tuning.json");
  LandformDef lfFault{};
  lfFault.id = "horst_graben";
  lfFault.terrainGraphJson = R"json({
    "nodes":[
      {"id":"m","type":"InputMacroElev"},
      {"id":"fb","type":"FaultBlocks2D","params":{"mode":"basin_range","block_width_m":180.0,"throw_m":42.0,"tilt_fraction":0.3,"scarp_width_m":14.0,"seed_offset":7}},
      {"id":"add","type":"CustomExpr","params":{"expr":"a + b"}},
      {"id":"o","type":"OutputTerrain"}
    ],
    "edges":[
      {"from_node":"m","from_pin":"elev","to_node":"add","to_pin":"a"},
      {"from_node":"fb","from_pin":"height","to_node":"add","to_pin":"b"},
      {"from_node":"add","from_pin":"out","to_node":"o","to_pin":"height"}
    ]
  })json";
  LandformDef lfDelta{};
  lfDelta.id = "river_delta";
  lfDelta.terrainGraphJson = R"json({
    "nodes":[
      {"id":"m","type":"InputMacroElev"},
      {"id":"o","type":"OutputTerrain"}
    ],
    "edges":[
      {"from_node":"m","from_pin":"elev","to_node":"o","to_pin":"height"}
    ]
  })json";
  wg.landforms = { lfFault, lfDelta };
  LandformRuleSpec lr0{};
  lr0.id = "r_fault";
  lr0.landformId = "horst_graben";
  LandformRuleSpec lr1{};
  lr1.id = "r_delta";
  lr1.landformId = "river_delta";
  wg.competition.rules = { lr0, lr1 };
  drv.cellLandformPrimary.assign(nCells, 0);
  drv.cellLandformPrimary[cellD] = 1;

  WorldTerrainContext tctx{};
  tctx.grid = &grid;
  tctx.surface = &surf;
  tctx.worldgen = &wg;
  tctx.derived = &drv;
  tctx.radiusMeters = 6371200.0;
  tctx.horizontalScale = 50.0;
  tctx.verticalScale = 5.0;

  // 1) Confluence + 42 m vertical fault-scarp chunk right at the Y-junction cellC:
  //    Must have ZERO hard step between Tributary A (920 m) and Trunk B (500 m) AND ZERO break across the 42 m fault scarp!
  const auto fC = BuildTangentFrame(grid, cellC, tctx.radiusMeters, tctx.horizontalScale);
  double maxAdjJump = 0.0;
  int wetVerts = 0;
  for (int cz = -1; cz <= 0; ++cz)
  {
    for (int cx = -1; cx <= 0; ++cx)
    {
      const auto cd = BuildChunkData(tctx, fC, cx, cz, 128.0, 24, 1.0, 42ULL, false, false);
      for (int iz = 0; iz <= cd.resolution; ++iz)
      {
        for (int ix = 0; ix <= cd.resolution; ++ix)
        {
          const int idx = iz * cd.stride + ix;
          if (cd.waterDepthsM[idx] <= 0.02f)
            continue;
          ++wetVerts;
          if (ix + 1 <= cd.resolution && cd.waterDepthsM[idx + 1] > 0.02f)
            maxAdjJump = std::max(maxAdjJump, std::abs(cd.waterSurfaceYs[idx] - cd.waterSurfaceYs[idx + 1]));
          if (iz + 1 <= cd.resolution && cd.waterDepthsM[idx + cd.stride] > 0.02f)
            maxAdjJump = std::max(maxAdjJump, std::abs(cd.waterSurfaceYs[idx] - cd.waterSurfaceYs[idx + cd.stride]));
        }
      }
    }
  }
  CAPTURE(wetVerts, maxAdjJump);
  CHECK(wetVerts > 150);
  // Across a 5.33 m grid step over a 42 m vertical fault scarp (16 m bedrock drop/cell),
  // water must descend smoothly into the graben as a continuous foaming cascade (no 21 m hard break, no floating slab!).
  CHECK(maxAdjJump < 5.5);

  // 2) Voronoi border crossing from horst_graben (cellC @ 420 m) into river_delta (cellD @ 320 m):
  //    Must transition smoothly across the border with ZERO 1-pixel 60 m vertical cliff snap!
  double dxM = 0.0, dzM = 0.0;
  ProjectSphereToLocal(fC, grid.Center(cellD).normalized(), dxM, dzM);
  const double midX = 0.5 * dxM;
  const double midZ = 0.5 * dzM;
  const int bCx = static_cast<int>(std::floor(midX / 128.0));
  const int bCz = static_cast<int>(std::floor(midZ / 128.0));
  const auto cdBorder = BuildChunkData(tctx, fC, bCx, bCz, 128.0, 24, 1.0, 42ULL, false, false);
  double maxBorderJump = 0.0;
  for (int iz = 0; iz <= cdBorder.resolution; ++iz)
  {
    for (int ix = 0; ix <= cdBorder.resolution; ++ix)
    {
      const int idx = iz * cdBorder.stride + ix;
      if (cdBorder.waterDepthsM[idx] <= 0.02f)
        continue;
      if (ix + 1 <= cdBorder.resolution && cdBorder.waterDepthsM[idx + 1] > 0.02f)
        maxBorderJump = std::max(maxBorderJump, std::abs(cdBorder.waterSurfaceYs[idx] - cdBorder.waterSurfaceYs[idx + 1]));
      if (iz + 1 <= cdBorder.resolution && cdBorder.waterDepthsM[idx + cdBorder.stride] > 0.02f)
        maxBorderJump = std::max(maxBorderJump, std::abs(cdBorder.waterSurfaceYs[idx] - cdBorder.waterSurfaceYs[idx + cdBorder.stride]));
    }
  }
  CAPTURE(maxBorderJump);
  CHECK(maxBorderJump < 1.8);
}

TEST_CASE("DSVH rivers never float above lowered plains or build raised aqueduct embankments")
{
  Math::Icosphere grid(4);
  const int nCells = grid.Size();
  Geo::PlanetarySurface surf{};
  surf.cells.resize(nCells);
  for (int i = 0; i < nCells; ++i)
  {
    surf.cells[i].elevationMeters = 420.0;
    surf.cells[i].waterDepthMeters = 0.0;
    surf.cells[i].temperatureC = 18.0;
    surf.cells[i].precipitationMetersYr = 1.4;
  }

  const int cellA = 10;
  const int cellB = grid.Neighbors(cellA)[0];
  int cellC = -1;
  for (int nb : grid.Neighbors(cellB))
  {
    if (nb != cellA)
    {
      cellC = nb;
      break;
    }
  }
  REQUIRE(cellC >= 0);
  surf.cells[cellA].elevationMeters = 440.0;
  surf.cells[cellB].elevationMeters = 410.0;
  surf.cells[cellC].elevationMeters = 380.0;

  PlanetDerivedData drv{};
  drv.topology = ComputePlanetTopology(grid, surf, {});
  drv.cellWeathering.assign(nCells, 0.50);
  drv.cellSourceLith.assign(nCells, "Sedimentary");
  drv.hydro.cellRivers.resize(nCells);

  RiverLink rl0{};
  rl0.fromCell = cellA;
  rl0.toCell = cellB;
  rl0.prevCell = -1;
  rl0.nextCell = cellC;
  rl0.discharge = 380.0;
  rl0.strahlerOrder = 2;
  rl0.elevFromM = 440.0;
  rl0.elevToM = 410.0;

  RiverLink rl1{};
  rl1.fromCell = cellB;
  rl1.toCell = cellC;
  rl1.prevCell = cellA;
  rl1.nextCell = -1;
  rl1.discharge = 460.0;
  rl1.strahlerOrder = 2;
  rl1.elevFromM = 410.0;
  rl1.elevToM = 380.0;

  drv.hydro.terrainRivers = { rl0, rl1 };
  auto addTwoRing = [&](int c, int ri)
  {
    auto pushU = [&](int cid)
    {
      if (cid >= 0 && cid < nCells && std::find(drv.hydro.cellRivers[cid].begin(), drv.hydro.cellRivers[cid].end(), ri) == drv.hydro.cellRivers[cid].end())
        drv.hydro.cellRivers[cid].push_back(ri);
    };
    pushU(c);
    for (int nb : grid.Neighbors(c))
    {
      pushU(nb);
      for (int nb2 : grid.Neighbors(nb))
        pushU(nb2);
    }
  };
  addTwoRing(cellA, 0);
  addTwoRing(cellB, 0);
  addTwoRing(cellB, 1);
  addTwoRing(cellC, 1);

  // Rule graph that lowers the entire plain/canyon floor by -16 m below macroPlayY (simulating terraces / peneplains / incised canyons)
  WorldGenCatalogs wg{};
  wg.tuning = LoadWorldGenTuningFile("Data/worldgen_tuning.json");
  LandformDef lfLow{};
  lfLow.id = "shield_peneplain";
  lfLow.terrainGraphJson = R"json({
    "nodes":[
      {"id":"m","type":"InputMacroElev"},
      {"id":"c","type":"InputClimate"},
      {"id":"drop","type":"CustomExpr","params":{"expr":"max(a - 16.0, 2.5)"}},
      {"id":"o","type":"OutputTerrain"}
    ],
    "edges":[
      {"from_node":"m","from_pin":"elev","to_node":"drop","to_pin":"a"},
      {"from_node":"drop","from_pin":"out","to_node":"o","to_pin":"height"},
      {"from_node":"c","from_pin":"river_mask","to_node":"o","to_pin":"water_mask"}
    ]
  })json";
  wg.landforms = { lfLow };
  LandformRuleSpec lr{};
  lr.id = "r_low";
  lr.landformId = "shield_peneplain";
  wg.competition.rules = { lr };
  drv.cellLandformPrimary.assign(nCells, 0);

  WorldTerrainContext tctx{};
  tctx.grid = &grid;
  tctx.surface = &surf;
  tctx.worldgen = &wg;
  tctx.derived = &drv;
  tctx.radiusMeters = 6371200.0;
  tctx.horizontalScale = 50.0;
  tctx.verticalScale = 5.0;

  const auto fB = BuildTangentFrame(grid, cellB, tctx.radiusMeters, tctx.horizontalScale);
  const auto cd0 = BuildChunkData(tctx, fB, 0, 0, 180.0, 18, 1.0, 99ULL, false, false);
  const auto cd1 = BuildChunkData(tctx, fB, 1, 0, 180.0, 18, 1.0, 99ULL, false, false);

  // 1) Zero floating water AND zero raised aqueduct embankment on the lowered plain
  int wetCount = 0;
  int dryCount = 0;
  double maxFloatAboveDry = -1.0e9;
  double maxDryHeight = -1.0e9;
  double maxMacroDropY = -1.0e9;
  for (int iz = 0; iz <= cd0.resolution; ++iz)
  {
    for (int ix = 0; ix <= cd0.resolution; ++ix)
    {
      const int idx = iz * cd0.stride + ix;
      const double expectedPlainY = std::max(2.5, cd0.macroElevs[idx] / 5.0 - 16.0);
      maxMacroDropY = std::max(maxMacroDropY, expectedPlainY);
      if (cd0.waterDepthsM[idx] > 0.02f)
      {
        ++wetCount;
        // Must NOT float up at macroPlayY (~82 m); must sit incised below the lowered plain (~66 m)!
        CHECK(cd0.waterSurfaceYs[idx] <= expectedPlainY - 0.25);
        for (int oz = -3; oz <= 3; ++oz)
        {
          for (int ox = -3; ox <= 3; ++ox)
          {
            const int nx = ix + ox;
            const int nz = iz + oz;
            if (nx < 0 || nx > cd0.resolution || nz < 0 || nz > cd0.resolution)
              continue;
            const int nIdx = nz * cd0.stride + nx;
            if (cd0.waterDepthsM[nIdx] <= 0.02f)
              maxFloatAboveDry = std::max(maxFloatAboveDry, cd0.waterSurfaceYs[idx] - cd0.heights[nIdx]);
          }
        }
      }
      else
      {
        ++dryCount;
        maxDryHeight = std::max(maxDryHeight, cd0.heights[idx]);
        // Zero raised brown embankment wall above the lowered plain!
        CHECK(cd0.heights[idx] <= expectedPlainY + 0.35);
      }
    }
  }
  CAPTURE(wetCount, dryCount, maxFloatAboveDry, maxDryHeight, maxMacroDropY);
  CHECK(wetCount > 25);
  CHECK(dryCount > 50);
  CHECK(maxFloatAboveDry < 0.20);

  // 2) Bit-exact 0.000000 m chunk seam match across (0,0) <-> (1,0) on BOTH terrain heights AND waterSurfaceYs!
  double maxHeightSeam = 0.0;
  double maxWaterSeam = 0.0;
  for (int iz = 0; iz <= cd0.resolution; ++iz)
  {
    const int i0 = iz * cd0.stride + cd0.resolution;
    const int i1 = iz * cd1.stride + 0;
    maxHeightSeam = std::max(maxHeightSeam, std::abs(cd0.heights[i0] - cd1.heights[i1]));
    if (cd0.waterDepthsM[i0] > 0.02f || cd1.waterDepthsM[i1] > 0.02f)
      maxWaterSeam = std::max(maxWaterSeam, std::abs(cd0.waterSurfaceYs[i0] - cd1.waterSurfaceYs[i1]));
  }
  CAPTURE(maxHeightSeam, maxWaterSeam);
  CHECK(maxHeightSeam < 1.0e-6);
  CHECK(maxWaterSeam < 1.0e-6);
}
