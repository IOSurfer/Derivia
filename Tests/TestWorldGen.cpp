#include "DeriviaCore/WorldGen/LandformCompetition.hpp"
#include "DeriviaCore/WorldGen/RuleGraph.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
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
