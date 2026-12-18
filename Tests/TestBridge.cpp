#include "DeriviaCore/Geoscience/Petrology.hpp"
#include "DeriviaCore/Geoscience/Specimen.hpp"
#include "DeriviaCore/Geoscience/Surface.hpp"
#include "DeriviaCore/Runtime/Persistence.hpp"
#include "DeriviaCore/Runtime/Registry.hpp"
#include "DeriviaCore/Runtime/WorldECS.hpp"
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <filesystem>
#include <fstream>

using namespace Derivia;
namespace
{
std::string LoadData(const std::string& name)
{
  std::ifstream in("Data/" + name);
  if (!in)
    throw std::runtime_error("Missing Data/" + name);
  return { std::istreambuf_iterator<char>(in), {} };
}
} // namespace

TEST_CASE("ClimateCoupledErosion conserves mass and modulates erosion by rainfall and glaciers")
{
  auto scenario = Runtime::Parse(LoadData("example.json"), LoadData("compositions.json"), LoadData("igrf14-2025.json"));
  scenario.parameters.level = 2;
  Geo::Evolution evo(scenario.parameters, scenario.elements);
  const auto beforeInv = evo.Read().Inventory();
  const auto beforeElems = evo.Read().Elements(scenario.elements);

  double humidEroded = 0.0, aridEroded = 0.0;
  std::vector<Geo::Operator> humidOps{ Geo::ClimateCoupledErosion(50.0, 0.02, 1.5, Geo::SurfaceParameters::GeologicalCoarse()) };
  for (int k = 0; k < 2; ++k)
    for (const auto& ev : evo.Advance(1.0, humidOps))
      if (ev.process == Geo::Process::Erosion)
        humidEroded += ev.kg.sum();

  CHECK(humidEroded > 0.0);
  CHECK(evo.Read().Inventory().isApprox(beforeInv, 1e-10));
  const auto afterElems = evo.Read().Elements(scenario.elements);
  for (Eigen::Index j = 0; j < afterElems.size(); ++j)
    CHECK(std::abs(afterElems[j] - beforeElems[j]) <= 1e-10 * std::max(1.0, beforeElems[j]));

  Geo::Evolution dryEvo(scenario.parameters, scenario.elements);
  auto dryParams = Geo::SurfaceParameters::GeologicalCoarse();
  dryParams.basePrecipitationMYr = 0.05;
  dryParams.meanOceanDepthMeters = 0.0;
  std::vector<Geo::Operator> aridOps{ Geo::ClimateCoupledErosion(50.0, 0.02, 1.5, dryParams) };
  for (int k = 0; k < 2; ++k)
    for (const auto& ev : dryEvo.Advance(1.0, aridOps))
      if (ev.process == Geo::Process::Erosion)
        aridEroded += ev.kg.sum();
  CHECK(aridEroded > 0.0);
}

TEST_CASE("DataRegistry, Specimen/OreItem extraction, ChunkStore persistence and WorldECS work together")
{
  Runtime::DataRegistry registry;
  registry.Load(LoadData("example.json"), LoadData("compositions.json"), LoadData("igrf14-2025.json"), LoadData("petrology.json"), LoadData("biomes.json"), LoadData("items.json"));
  CHECK(registry.biomes.size() == 12);
  CHECK(registry.items.size() == 6);
  CHECK(registry.FindItemForDeposit(Geo::DepositClass::PorphyryCu) != nullptr);

  registry.MergeOverride(R"({"steps":8})", R"({"rocks":[],"deposits":[]})");
  CHECK(registry.baseScenario.steps == 8);

  const auto& cat = registry.baseScenario.elements;
  Eigen::VectorXd elems = Eigen::VectorXd::Zero(static_cast<Eigen::Index>(cat.size()));
  const Geo::Mixture kg(2700.0 * 1000.0 * 1.0e8, 0.0, 0.0);
  Eigen::Index idx = 0, cuIdx = 0;
  for (const auto& [sym, comp] : cat)
  {
    if (sym == "Cu")
      cuIdx = idx;
    elems[idx++] = comp.fraction.dot(kg);
  }
  elems[cuIdx] *= 3.0;

  Geo::Subcell sub{};
  sub.areaM2 = 1.0e8;
  sub.thicknessMeters = 1000.0;
  sub.surfaceMeters = -11000.0;
  sub.strata.push_back({ 0, 0, 1000.0, 0.0, 1000.0, { 1.0, kg, 55, elems } });
  std::vector<Geo::Event> events{
    { .timeMyr = 1.0,
      .from = 0,
      .to = 0,
      .sourceMyr = 0.0,
      .kg = Geo::Mixture::Zero(),
      .process = Geo::Process::Emplacement,
      .source = Geo::Reservoir::Melt,
      .destination = Geo::Reservoir::Crust,
      .id = 55,
      .parent = 0,
      .speedCmYr = 0.0 },
  };
  const auto core = Geo::SampleCore(sub, 1000.0, cat, events, { 20.0, 25.0, 9.81 }, &registry.petrology);
  REQUIRE(core.intervals.size() == 1);

  const std::vector<std::uint64_t> prov{ 55, 1 };
  const auto specimen = Geo::ExtractSpecimen(core.intervals[0], 3, 120.0, -45.0, 2.5, cat, prov, 777);
  CHECK(specimen.id == 777);
  CHECK(specimen.grade == Geo::OreGrade::HighGrade);
  CHECK(specimen.elementPpm.at("Cu") > 0.0);
  const auto oreItem = Geo::RefineOreItem(specimen);
  CHECK(oreItem.itemId == "ore_porphyry_cu");
  CHECK(oreItem.sourceSpecimenId == 777);

  // ChunkStore persistence & delta compaction
  Runtime::Session s(registry.baseScenario);
  s.Tick();
  Geo::ChunkIndex index(s.Grid(), s.Read(), registry.baseScenario.parameters.radiusKm * 1000.0);
  const auto local = index.Subdivide(0, 4);

  const auto tmpDir = std::filesystem::temp_directory_path() / "derivia_bridge_test";
  std::filesystem::remove_all(tmpDir);
  Runtime::ChunkStore::SaveChunk(local, 42, tmpDir);
  REQUIRE(Runtime::ChunkStore::HasChunk({ 42, 0, 4 }, tmpDir));
  const auto loaded = Runtime::ChunkStore::LoadChunk({ 42, 0, 4 }, tmpDir);
  CHECK(loaded.subcells.size() == local.subcells.size());
  CHECK(std::abs(loaded.areaM2 - local.areaM2) < 1e-6);

  // Corrupt one byte and ensure checksum verification rejects the chunk
  const auto chunkPath = Runtime::ChunkStore::ChunkPath({ 42, 0, 4 }, tmpDir);
  {
    std::fstream f(chunkPath, std::ios::binary | std::ios::in | std::ios::out);
    f.seekp(16);
    char b = 0;
    f.read(&b, 1);
    b ^= 0x55;
    f.seekp(16);
    f.write(&b, 1);
  }
  CHECK_THROWS(Runtime::ChunkStore::LoadChunk({ 42, 0, 4 }, tmpDir));

  Runtime::ChunkStore store;
  store.AppendDelta({ 0, 3, 120.2, -45.1, 10.0, Runtime::DeltaType::DrillHole, "core_1" });
  store.AppendDelta({ 0, 3, 120.3, -45.2, 10.1, Runtime::DeltaType::DrillHole, "core_2" });
  store.AppendDelta({ 0, 5, 10.0, 20.0, 0.0, Runtime::DeltaType::StructurePlaced, "rig_a" });
  const auto logPath = tmpDir / "world.deltas";
  store.SaveDeltaLog(logPath);
  Runtime::ChunkStore reloaded;
  reloaded.LoadDeltaLog(logPath);
  CHECK(reloaded.DeltasForCell(3).size() == 2);
  const size_t removed = reloaded.CompactDeltaLog(logPath);
  CHECK(removed == 1);
  CHECK(reloaded.AllDeltas().size() == 2);
  std::filesystem::remove_all(tmpDir);

  // Lightweight runtime ECS
  Runtime::WorldECS ecs;
  const auto e1 = ecs.CreateEntity();
  const auto e2 = ecs.CreateEntity();
  ecs.Emplace<Runtime::TransformComponent>(e1, Runtime::TransformComponent{ 3, 120.0, -45.0, 500.0 });
  ecs.Emplace<Runtime::OreNodeComponent>(e1, Runtime::OreNodeComponent{ specimen.deposit, specimen.grade, oreItem.itemId, 1000.0 });
  ecs.Emplace<Runtime::TransformComponent>(e2, Runtime::TransformComponent{ 4, 0.0, 0.0, 100.0 });
  ecs.AddSystem("mine_tick",
                [](Runtime::WorldECS& w, double dt)
                {
                  w.View<Runtime::TransformComponent, Runtime::OreNodeComponent>([&](Runtime::Entity, Runtime::TransformComponent&, Runtime::OreNodeComponent& ore)
                                                                                 { ore.remainingKg = std::max(0.0, ore.remainingKg - 10.0 * dt); });
                });
  ecs.RunSystems(5.0);
  CHECK(std::abs(ecs.Get<Runtime::OreNodeComponent>(e1).remainingKg - 950.0) < 1e-9);
  ecs.DestroyEntity(e2);
  CHECK_FALSE(ecs.Alive(e2));
  CHECK(ecs.EntityCount() == 1);
}
