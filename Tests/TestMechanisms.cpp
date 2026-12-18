#include "DeriviaCore/Geoscience/Biosphere.hpp"
#include "DeriviaCore/Geoscience/Civilization.hpp"
#include "DeriviaCore/Geoscience/Equilibrium.hpp"
#include "DeriviaCore/Geoscience/Mechanism.hpp"
#include "DeriviaCore/Geoscience/Terrain.hpp"
#include "DeriviaCore/Runtime/Persistence.hpp"
#include "DeriviaCore/Runtime/Registry.hpp"
#include "DeriviaCore/Runtime/Session.hpp"
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace Derivia;

namespace
{
std::string LoadDataFile(const std::string& name)
{
  std::ifstream in("Data/" + name);
  if (!in)
    throw std::runtime_error("Missing Data/" + name);
  return { std::istreambuf_iterator<char>(in), {} };
}
} // namespace

TEST_CASE("ConditionSpec evaluates nested metric and tag predicates accurately")
{
  Geo::MapConditionContext ctx;
  ctx.metrics["temp_c"] = 18.0;
  ctx.metrics["precip_m_yr"] = 1.1;
  ctx.metrics["elevation_m"] = 650.0;
  ctx.tags.insert("coastal");
  ctx.tags.insert("volcanic_soil");
  const auto view = ctx.View();

  Geo::ConditionSpec empty;
  CHECK(Geo::EvaluateCondition(empty, view));

  Geo::ConditionSpec andSpec;
  andSpec.matchAll = true;
  andSpec.metrics.push_back({ "temp_c", Geo::CompareOp::InRange, 10.0, 25.0 });
  andSpec.metrics.push_back({ "precip_m_yr", Geo::CompareOp::GreaterEqual, 0.9 });
  andSpec.tags.push_back({ "coastal", true });
  andSpec.tags.push_back({ "glaciated", false });
  CHECK(Geo::EvaluateCondition(andSpec, view));

  andSpec.metrics.push_back({ "elevation_m", Geo::CompareOp::Less, 500.0 });
  CHECK_FALSE(Geo::EvaluateCondition(andSpec, view));

  Geo::ConditionSpec orSpec;
  orSpec.matchAll = false;
  orSpec.tags.push_back({ "nonexistent", true });
  Geo::ConditionSpec nested;
  nested.matchAll = true;
  nested.tags.push_back({ "volcanic_soil", true });
  nested.metrics.push_back({ "elevation_m", Geo::CompareOp::Greater, 400.0 });
  orSpec.children.push_back(nested);
  orSpec.Validate();
  CHECK(Geo::EvaluateCondition(orSpec, view));

  Geo::ConditionSpec invalidRange;
  invalidRange.metrics.push_back({ "temp_c", Geo::CompareOp::InRange, 30.0, 10.0 });
  CHECK_THROWS(invalidRange.Validate());
}

TEST_CASE("StateMachineSpec respects priority, wildcards, probabilities and validation")
{
  Geo::StateMachineSpec sm;
  sm.id = "ecosystem_regime";
  sm.initialState = "Stable";
  sm.states = { "Stable", "Stressed", "Collapse" };
  sm.transitions = {
    { "recover", "Stressed", "Stable", 10, 1.0, { { { "temp_c", Geo::CompareOp::InRange, 5.0, 25.0 } }, {}, {}, true }, "Recovery" },
    { "crisis", "*", "Collapse", 50, 0.5, { {}, { { "plague", true } }, {}, true }, "Crisis" },
    { "heat_stress", "Stable", "Stressed", 20, 1.0, { { { "temp_c", Geo::CompareOp::Greater, 30.0 } }, {}, {}, true }, "Heatwave" },
  };
  sm.Validate();

  Geo::MapConditionContext ctx;
  ctx.metrics["temp_c"] = 34.0;
  ctx.tags.insert("plague");

  // With roll = 0.25 (< 0.5 probability), higher-priority "crisis" fires ahead of "heat_stress".
  const auto rCrisis = Geo::StepStateMachine(sm, "Stable", ctx.View(), 0.25);
  CHECK(rCrisis.transitioned);
  CHECK(rCrisis.nextState == "Collapse");
  CHECK(rCrisis.ruleId == "crisis");

  // With roll = 0.75 (>= 0.5 probability), "crisis" skips and "heat_stress" fires cleanly.
  const auto rStress = Geo::StepStateMachine(sm, "Stable", ctx.View(), 0.75);
  CHECK(rStress.transitioned);
  CHECK(rStress.nextState == "Stressed");
  CHECK(rStress.ruleId == "heat_stress");

  sm.transitions.push_back({ "bad_target", "Stable", "Undeclared", 1, 1.0, {}, "" });
  CHECK_THROWS(sm.Validate());
}

TEST_CASE("MechanismGraph schedules topological DAG execution, mutations and rejects cycles")
{
  struct ToyState
  {
    int threshold = 5;
    std::vector<std::string> log;
  };

  Geo::MechanismGraph<ToyState> g;
  g.Register({ "stage_c", { "stage_a", "stage_b" }, { "x" }, { "out" }, true, {}, [](ToyState& s, double) { s.log.push_back("C"); } });
  g.Register({ "stage_a", {}, {}, { "x" }, true, {}, [](ToyState& s, double) { s.log.push_back("A"); } });
  g.Register({ "stage_b", { "stage_a" }, { "x" }, { "y" }, true, [](const ToyState& s, double) { return s.threshold >= 5; }, [](ToyState& s, double) { s.log.push_back("B"); } });

  CHECK(g.ExecutionOrder() == std::vector<std::string>{ "stage_a", "stage_b", "stage_c" });

  ToyState st{};
  g.Execute(st, 1.0);
  CHECK(st.log == std::vector<std::string>{ "A", "B", "C" });

  // Guard skips stage_b when threshold drops below 5.
  st.log.clear();
  st.threshold = 2;
  g.Execute(st, 1.0);
  CHECK(st.log == std::vector<std::string>{ "A", "C" });

  // Replace and disable work cleanly without mutating downstream order.
  g.Replace({ "stage_b", { "stage_a" }, {}, {}, true, {}, [](ToyState& s, double) { s.log.push_back("B2"); } });
  st.log.clear();
  g.Execute(st, 1.0);
  CHECK(st.log == std::vector<std::string>{ "A", "B2", "C" });

  g.SetEnabled("stage_b", false);
  st.log.clear();
  g.Execute(st, 1.0);
  CHECK(st.log == std::vector<std::string>{ "A", "C" });

  // Missing dependency and cycles are caught deterministically.
  Geo::MechanismGraph<ToyState> cyclic;
  cyclic.Register({ "x", { "y" }, {}, {}, true, {}, [](ToyState&, double) {} });
  cyclic.Register({ "y", { "x" }, {}, {}, true, {}, [](ToyState&, double) {} });
  CHECK_THROWS(cyclic.Validate());

  g.Remove("stage_a");
  CHECK_THROWS(g.Validate());
}

TEST_CASE("DataRegistry loads era catalogs and drives extensible Biosphere, Civilization, Equilibrium and Terrain pipelines")
{
  Runtime::DataRegistry reg;
  reg.Load(LoadDataFile("example.json"),
           LoadDataFile("compositions.json"),
           LoadDataFile("igrf14-2025.json"),
           LoadDataFile("petrology.json"),
           LoadDataFile("biomes.json"),
           LoadDataFile("items.json"));
  reg.LoadEraCatalogs(LoadDataFile("ecology.json"), LoadDataFile("civilization.json"));

  CHECK(reg.biomeCatalog.biomes.size() == 12);
  CHECK(reg.ecology.regimeMachine.states.size() == 3);
  CHECK(reg.civilization.archetypes.size() == 5);
  CHECK(reg.civilization.techTree.size() >= 8);
  CHECK(reg.civilization.archetypes.front().traits.scientificCuriosity > 0.0);
  CHECK(reg.civilization.techProgression.states.size() == 6);
  CHECK(reg.civilization.diplomacyMachine.states.size() == 5);

  // Add a custom biome rule and custom civilization archetype through the DataRegistry extension API.
  reg.RegisterBiomeRule({ "volcanic_fern",
                          "Volcanic Basalt Fernland",
                          Geo::BiomeClass::TemperateRainforest,
                          200,
                          10.0,
                          28.0,
                          0.8,
                          10.0,
                          0.0,
                          3000.0,
                          1.5,
                          { { { "precip_m_yr", Geo::CompareOp::GreaterEqual, 0.8 } }, {}, {}, true },
                          1.9,
                          0.6,
                          0.7,
                          0.4,
                          1.3,
                          { 40, 150, 90 } });
  CHECK(reg.biomeCatalog.biomes.size() == 13);

  reg.RegisterArchetypeRule({ "volcanic_foundry",
                              "Basalt Foundry Guild",
                              Geo::CivArchetype::BorealIndustrial,
                              200,
                              { { { "mineral_richness", Geo::CompareOp::GreaterEqual, 0.1 } }, {}, {}, true },
                              1.1,
                              1.0,
                              1.4 });
  CHECK(reg.civilization.archetypes.size() == 6);
  const auto civInitPipe = Geo::DefaultCivilizationPipeline();
  REQUIRE_FALSE(civInitPipe.Nodes().empty());

  // Build world + coarse surface.
  reg.baseScenario.parameters.level = 2;
  Runtime::Session s(reg.baseScenario);
  for (int k = 0; k < 4; ++k)
    s.Tick();
  const double radius = reg.baseScenario.parameters.radiusKm * 1000.0;
  const Geo::ChunkIndex index(s.Grid(), s.Read(), radius);
  const auto surface = Geo::ComputeSurface(s.Grid(), index, Geo::SurfaceParameters::GeologicalCoarse());

  // Customize the Biosphere DAG with an extra decoupled metric node.
  auto bioPipe = Geo::DefaultBiospherePipeline(reg.ecology);
  bioPipe.Register({ "custom_carbon_sink",
                     { "biome_succession" },
                     { "biomass" },
                     { "custom_metrics" },
                     true,
                     {},
                     [](Geo::BiosphereState& st, double) { st.customMetrics["carbon_steps"] += 1.0; } });
  const auto bio = Geo::RunBiosphereEra(s.Grid(), surface, radius, Geo::OrbitalState{}, 8, 5.0, 42, bioPipe, &reg.biomeCatalog, &reg.ecology);
  CHECK(bio.cells.size() == static_cast<size_t>(s.Grid().Size()));
  bool sawVolcanicFern = false;
  for (const auto& cell : bio.cells)
    if (cell.biomeId == "volcanic_fern")
      sawVolcanicFern = true;
  CHECK(sawVolcanicFern);

  // Customize the Civilization DAG and verify the custom highest-priority archetype wins.
  auto civPipe = Geo::DefaultCivilizationPipeline();
  civPipe.Register({ "custom_heritage_index",
                     { "artifact_precompute" },
                     { "artifacts" },
                     { "custom_metrics" },
                     true,
                     {},
                     [](Geo::CivState& st, double dt) { st.customMetrics["heritage_acc"] += dt; } });
  const auto civ = Geo::RunCivilizationEra(s.Grid(), index, surface, bio, 12, 42, civPipe, &reg.civilization);
  REQUIRE_FALSE(civ.factions.empty());
  CHECK(civ.factions.front().archetypeId == "volcanic_foundry");

  // Customize the Equilibrium DAG and verify stability still holds cleanly.
  auto eqPipe = Geo::DefaultEquilibriumPipeline();
  eqPipe.Register({ "custom_audit_probe",
                    { "economic_balance" },
                    { "monthly" },
                    { "custom_metrics" },
                    true,
                    {},
                    [](Geo::EquilibriumState& st, double) { st.customMetrics["months_probed"] += 1.0; } });
  const auto eq = Geo::RunEquilibriumWindow(s.Grid(), surface, bio, civ, bio.finalOrbit, radius, 120, eqPipe);
  CHECK(eq.monthsSimulated == 120);
  CHECK(eq.isBoundedStable);

  // Verify regional terrain generation consumes custom BiomeCatalog cleanly.
  int landCell = 0;
  for (int i = 0; i < s.Grid().Size(); ++i)
  {
    if (surface.cells[i].waterDepthMeters == 0.0)
    {
      landCell = i;
      break;
    }
  }
  const auto chunk = index.Subdivide(landCell, 3);
  auto lpParams = Geo::MakeLowPolyParameters(s.Grid(), surface, landCell, radius, 42);
  lpParams.resolution = 10;
  lpParams.temperatureC = 20.0;
  lpParams.precipitationMetersYr = 1.8;
  lpParams.coarseElevationMeters = 120.0;
  lpParams.waterLevelMeters = 0.0;
  const auto terrain = Geo::BuildLowPolyTerrain(chunk, lpParams, &reg.baseScenario.elements, s.Events(), &reg.biomeCatalog);
  bool sawTerrainCustomBiome = false;
  for (const auto& tri : terrain.triangles)
    if (!tri.isWater && tri.biomeId == "volcanic_fern")
      sawTerrainCustomBiome = true;
  CHECK(sawTerrainCustomBiome);
}

TEST_CASE("Data-driven PlanetProfile, custom EventCatalog rules and WorldDatabase spatial queries work end-to-end")
{
  Runtime::DataRegistry reg;
  reg.Load(LoadDataFile("example.json"),
           LoadDataFile("compositions.json"),
           LoadDataFile("igrf14-2025.json"),
           LoadDataFile("petrology.json"),
           LoadDataFile("biomes.json"),
           LoadDataFile("items.json"));
  reg.LoadEraCatalogs(LoadDataFile("ecology.json"), LoadDataFile("civilization.json"), LoadDataFile("planet.json"), LoadDataFile("events.json"));

  CHECK(reg.planet.orbit.solarConstantWM2 == 1361.0);
  CHECK(reg.planet.equilibriumMonths == 120);
  CHECK(reg.events.rules.size() >= 5);

  // Register a deterministic custom event across all three eras and verify firing, cooldown and effects.
  reg.RegisterEventRule({ "custom_global_pulse",
                          "biosphere",
                          "Custom",
                          100,
                          2,
                          1.0,
                          { { { "elapsed_kyr", Geo::CompareOp::GreaterEqual, 5.0 } }, {}, {}, true },
                          "Custom biosphere pulse",
                          { -0.5, 1.0, 0.0, 0.0, "custom_bio_hits", 1.0 } });
  reg.RegisterEventRule({ "custom_civ_charter",
                          "civilization",
                          "Custom",
                          100,
                          3,
                          1.0,
                          { { { "progress", Geo::CompareOp::GreaterEqual, 0.5 } }, {}, {}, true },
                          "Custom guild charter",
                          { 0.0, 1.0, 75.0, 12.0, "custom_civ_hits", 1.0 } });
  reg.RegisterEventRule({ "custom_eq_probe",
                          "equilibrium",
                          "Custom",
                          100,
                          20,
                          1.0,
                          { { { "month", Geo::CompareOp::GreaterEqual, 0.0 } }, {}, {}, true },
                          "Custom seasonal audit",
                          { 0.0, 1.0, 0.0, 0.0, "custom_eq_hits", 1.0 } });

  reg.baseScenario.parameters.level = 2;
  Runtime::Session s(reg.baseScenario);
  for (int k = 0; k < 4; ++k)
    s.Tick();
  const double radius = reg.baseScenario.parameters.radiusKm * 1000.0;
  const Geo::ChunkIndex chunks(s.Grid(), s.Read(), radius);
  const auto surface = Geo::ComputeSurface(s.Grid(), chunks, Geo::SurfaceParameters::GeologicalCoarse());

  const auto bioPipe = Geo::DefaultBiospherePipeline(reg.ecology);
  const auto bio = Geo::RunBiosphereEra(s.Grid(), surface, radius, reg.planet.orbit, 6, reg.planet.biosphereDtKyr, 42, bioPipe, &reg.biomeCatalog, &reg.ecology, &reg.events);
  bool sawBioCustom = false;
  for (const auto& fe : bio.customEvents)
    if (fe.ruleId == "custom_global_pulse")
      sawBioCustom = true;
  CHECK(sawBioCustom);

  const auto civPipe = Geo::DefaultCivilizationPipeline();
  const auto civ = Geo::RunCivilizationEra(s.Grid(), chunks, surface, bio, 10, 42, civPipe, &reg.civilization, &reg.events);
  bool sawCivCustom = false;
  for (const auto& fe : civ.customEvents)
    if (fe.ruleId == "custom_civ_charter")
      sawCivCustom = true;
  CHECK(sawCivCustom);

  const auto eqPipe = Geo::DefaultEquilibriumPipeline();
  const auto eq = Geo::RunEquilibriumWindow(s.Grid(), surface, bio, civ, bio.finalOrbit, radius, 60, eqPipe, &reg.events);
  int eqHits = 0;
  for (const auto& fe : eq.customEvents)
    if (fe.ruleId == "custom_eq_probe")
      ++eqHits;
  CHECK(eqHits == 3); // Months 0, 20, 40 due to cooldown_steps = 20

  // Verify WorldDatabase indexed binary persistence and spatial queries.
  const auto dbDir = std::filesystem::temp_directory_path() / "derivia_world_db_test";
  std::filesystem::remove_all(dbDir);
  {
    Runtime::WorldDatabase db(dbDir);
    for (int cell = 0; cell < 4; ++cell)
    {
      const auto chunk = chunks.Subdivide(cell, 2);
      const std::string biomeId = cell < 2 ? "temperate_forest" : "deep_ocean";
      const int owner = cell == 0 ? 1 : -1;
      db.PutChunk(chunk, 10, surface.cells[cell].elevationMeters, biomeId, owner);
    }
    db.Deltas().AppendDelta({ 0, 1, 10.0, 20.0, 5.0, Runtime::DeltaType::DrillHole, "borehole_alpha" });
    db.Save();
  }
  {
    Runtime::WorldDatabase reloaded(dbDir);
    reloaded.Load();
    const auto sum = reloaded.Summary();
    CHECK(sum.chunkCount == 4);
    CHECK(sum.totalChunkBytes > 0);
    CHECK(sum.deltaCount == 1);
    CHECK(reloaded.QueryByCell(2).size() == 1);
    CHECK(reloaded.QueryByBiome("temperate_forest").size() == 2);
    CHECK(reloaded.QueryByFaction(1).size() == 1);
    const auto got = reloaded.GetChunk({ 10, 0, 2 });
    CHECK(got.cell == 0);
    CHECK(got.subcells.size() == 4);
  }
  std::filesystem::remove_all(dbDir);
}

TEST_CASE("Goldschmidt partitioning preset differentiates elemental distributions across crust parcels")
{
  const auto merged = Runtime::Configure(LoadDataFile("example.json"), LoadDataFile("geochemistry.json"));
  auto scenario = Runtime::Parse(merged, LoadDataFile("compositions.json"), LoadDataFile("igrf14-2025.json"));
  scenario.parameters.level = 2;
  Runtime::Session s(scenario);
  for (int k = 0; k < 6; ++k)
    s.Tick();

  const int n = s.Grid().Size();
  std::vector<double> cuShare(static_cast<size_t>(n), 0.0);
  std::vector<double> laShare(static_cast<size_t>(n), 0.0);
  std::vector<double> niShare(static_cast<size_t>(n), 0.0);
  std::vector<double> uShare(static_cast<size_t>(n), 0.0);
  for (int i = 0; i < n; ++i)
  {
    double tot = 0.0, cuKg = 0.0, laKg = 0.0, niKg = 0.0, uKg = 0.0;
    for (const auto& l : s.Read().parcels[static_cast<size_t>(i)].layers)
    {
      tot += l.kg.sum();
      cuKg += s.Mass(l, "Cu");
      laKg += s.Mass(l, "La");
      niKg += s.Mass(l, "Ni");
      uKg += s.Mass(l, "U");
    }
    if (tot > 0.0)
    {
      cuShare[static_cast<size_t>(i)] = cuKg / tot;
      laShare[static_cast<size_t>(i)] = laKg / tot;
      niShare[static_cast<size_t>(i)] = niKg / tot;
      uShare[static_cast<size_t>(i)] = uKg / tot;
    }
  }
  double maxRatioSpread = 0.0;
  double minRatio = 1.0e9, maxRatio = 0.0;
  double mLa = 0.0, mU = 0.0;
  for (int i = 0; i < n; ++i)
  {
    mLa += laShare[static_cast<size_t>(i)];
    mU += uShare[static_cast<size_t>(i)];
    if (niShare[static_cast<size_t>(i)] > 0.0)
    {
      const double r = laShare[static_cast<size_t>(i)] / niShare[static_cast<size_t>(i)];
      minRatio = std::min(minRatio, r);
      maxRatio = std::max(maxRatio, r);
    }
    maxRatioSpread = std::max(maxRatioSpread, std::abs(cuShare[static_cast<size_t>(i)] - laShare[static_cast<size_t>(i)]));
  }
  mLa /= n;
  mU /= n;
  double num = 0.0, dLa = 0.0, dU = 0.0;
  for (int i = 0; i < n; ++i)
  {
    const double a = laShare[static_cast<size_t>(i)] - mLa;
    const double b = uShare[static_cast<size_t>(i)] - mU;
    num += a * b;
    dLa += a * a;
    dU += b * b;
  }
  const double corrLaU = (dLa > 0.0 && dU > 0.0) ? num / std::sqrt(dLa * dU) : 1.0;
  CHECK(corrLaU < 0.90);
  CHECK(maxRatio > minRatio * 1.05);
  CHECK(maxRatioSpread > 0.0);
}
