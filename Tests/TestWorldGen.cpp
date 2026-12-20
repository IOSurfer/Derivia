#include "DeriviaCore/WorldGen/ChunkSampler.hpp"
#include "DeriviaCore/WorldGen/LandformCompetition.hpp"
#include "DeriviaCore/WorldGen/PlanetPostProcess.hpp"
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
