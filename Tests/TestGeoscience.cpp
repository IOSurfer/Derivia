#include "DeriviaCore/Geoscience/Chunks.hpp"
#include "DeriviaCore/Geoscience/Geodynamics.hpp"
#include "DeriviaCore/Geoscience/Hydrogeology.hpp"
#include "DeriviaCore/Geoscience/Landscape.hpp"
#include "DeriviaCore/Geoscience/Petrology.hpp"
#include "DeriviaCore/Geoscience/Structure.hpp"
#include "DeriviaCore/Geoscience/Surface.hpp"
#include "DeriviaCore/Geoscience/SurfaceProcesses.hpp"
#include "DeriviaCore/Geoscience/Terrain.hpp"
#include "DeriviaCore/Runtime/Session.hpp"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <fstream>
#include <numbers>
#include <set>

using namespace Derivia;
namespace
{
std::string Load(std::string path)
{
  std::ifstream stream("Data/" + path + ".json");
  if (!stream)
    throw std::runtime_error(path);
  return { std::istreambuf_iterator<char>(stream), {} };
}
Runtime::Scenario Example(bool igrf = false)
{
  auto json = Load("example");
  if (igrf)
    json.replace(json.find("procedural"), 10, "igrf14_2025");
  return Runtime::Parse(json, Load("compositions"), Load("igrf14-2025"));
}
} // namespace

TEST_CASE("Spherical cells cover the unit sphere and share symmetric edges")
{
  Math::EqualAreaGrid grid(13);
  CHECK(std::abs(grid.Area(1) * grid.Size() - 4 * std::numbers::pi) < 1e-12);
  for (int i = 0; i < grid.Size(); ++i)
  {
    auto p = grid.Center(i);
    CHECK(grid.Locate(p) == i);
    CHECK(std::abs(p.norm() - 1) < 1e-14);
    for (int j : grid.Neighbors(i))
    {
      auto neighbors = grid.Neighbors(j);
      CHECK(std::find(neighbors.begin(), neighbors.end(), i) != neighbors.end());
    }
  }
  CHECK(grid.Locate({ -1, 0., 0 }) == grid.Locate({ -1, -0., 0 }));
  CHECK_THROWS(grid.Locate(Math::Vec::Zero()));
}

TEST_CASE("The dipole is regular at the poles and decays as inverse radius cubed")
{
  Geo::Parameters p;
  p.multipoleFraction = 0;
  p.tiltDegrees = 0;
  auto model = Geo::MagneticModel(p);
  CHECK(Math::InternalField({ 0, 0, 1 }, model).isApprox(Math::Vec(0, 0, -60000)));
  CHECK(Math::InternalField({ 2, 0, 0 }, model).isApprox(Math::Vec(0, 0, 3750)));
  CHECK_THROWS(Math::InternalField({ 0, 0, 0 }, model));
}

TEST_CASE("Schmidt synthesis matches ppigrf 2.2.0 at epoch 2025.0")
{
  Runtime::Session s(Example(true));
  CHECK(s.FieldNT({ 1, 0, 0 }).isApprox(Math::Vec(16088.07242647, -1930.2383785, 27554.31627383), 1e-9));
  double k = std::sqrt(0.5);
  Math::Vec normal(0, k, k), south(0, k, -k), east(-1, 0, 0);
  Math::Vec field = s.FieldNT(normal * (7000 / 6371.2));
  CHECK(std::abs(normal.dot(field) + 38522.76891221) < 1e-4);
  CHECK(std::abs(south.dot(field) + 17622.16806362) < 1e-4);
  CHECK(std::abs(east.dot(field) - 304.89599379) < 1e-4);
}

TEST_CASE("Rigid drift preserves spacing and parcel inventories")
{
  Geo::Parameters p;
  p.plateCount = 1;
  p.level = 2;
  Geo::Evolution sim(p);
  auto initial = sim.Read();
  sim.Advance(10, {});
  auto& a = sim.Read().parcels;
  auto& b = initial.parcels;
  CHECK(!a[0].normal.isApprox(b[0].normal));
  CHECK(std::abs(a[0].normal.dot(a[1].normal) - b[0].normal.dot(b[1].normal)) < 1e-12);
  CHECK(a[0].Inventory() == b[0].Inventory());
}

TEST_CASE("Transfers cross layers top down and invalid steps are atomic")
{
  Geo::Parameters p;
  p.level = 1;
  p.continentalFraction = 1;
  p.crustMixing = 0;
  Geo::Evolution sim(p);
  auto initial = sim.Read();
  double top = initial.parcels[0].layers.back().kg.sum();
  Geo::Operator move = [top](auto&) { return std::vector<Geo::Transfer>{ { 0, 1, top * 1.1 } }; };
  std::array<Geo::Operator, 2> invalid{ move, [](auto&) { return std::vector<Geo::Transfer>{ { 0, 2, 1e35 } }; } };
  CHECK_THROWS(sim.Advance(1, invalid));
  CHECK(sim.Read().timeMyr == 0);
  CHECK(sim.Read().parcels[0].normal == initial.parcels[0].normal);
  CHECK(sim.Read().Inventory() == initial.Inventory());
  auto events = sim.Advance(1, std::span(&move, 1));
  REQUIRE(events.size() == 2);
  CHECK(events[0].kg.x() == top);
  CHECK(events[1].kg.y() > 0);
  CHECK(sim.Read().parcels[1].layers.back().depositedMyr == 1);
}

TEST_CASE("Reference chemistry conserves reported masses across erosion and distinguishes missing elements")
{
  auto scenario = Example();
  scenario.verbosity = Runtime::Level::Debug;
  std::vector<Runtime::LogRecord> log;
  Runtime::Session s(scenario, [&](auto r) { log.push_back(r); });
  auto before = s.Read().Inventory();
  for (int i = 0; i < 10; ++i)
    s.Tick();
  REQUIRE_FALSE(s.Events().empty());
  CHECK(log.size() == 11);
  CHECK(s.Catalog().size() == 73);
  auto after = s.Read().Inventory();
  for (auto& [symbol, entry] : s.Catalog())
  {
    auto initial = s.Query(before, symbol);
    auto final = s.Query(after, symbol);
    CHECK(std::abs(initial.knownKg - final.knownKg) < initial.knownKg * 1e-10);
  }
  CHECK(s.Query(after, "Au").coveredKg < after.sum());
  CHECK(s.Query(after, "Cu").coveredKg == after.sum());
  CHECK(s.Query(Geo::Mixture(1, 0, 0), "Au").knownKg < 2e-9);
  for (auto& parcel : s.Read().parcels)
  {
    double previous = 0;
    for (auto& layer : parcel.layers)
    {
      REQUIRE(layer.kg.minCoeff() >= 0);
      REQUIRE(layer.depositedMyr >= previous);
      previous = layer.depositedMyr;
    }
  }
}

TEST_CASE("Configuration validates units and magnetic settings do not affect crust")
{
  auto s = Example();
  Geo::Evolution a(s.parameters);
  s.parameters.tiltDegrees = 66;
  Geo::Evolution b(s.parameters);
  CHECK(a.Read().Inventory() == b.Read().Inventory());
  CHECK(a.Read().omega == b.Read().omega);
  s.parameters.plateSpeedCmYr = -1;
  CHECK_THROWS(Geo::Evolution{ s.parameters });
  CHECK_THROWS(Runtime::Parse("{}", "{}", "[]"));
}

TEST_CASE("Regional crust mixing changes surface chemistry without creating material")
{
  Geo::Parameters p;
  p.level = 2;
  p.continentalFraction = 1;
  p.crustMixing = 0;
  Geo::Evolution unmixed(p);
  p.crustMixing = 0.7;
  Geo::Evolution mixed(p);
  CHECK(unmixed.Read().Inventory().isApprox(mixed.Read().Inventory()));
  CHECK(mixed.Read().parcels.front().layers.back().kg.y() > 0);
  std::vector<bool> occupied(p.plateCount);
  for (auto& parcel : mixed.Read().parcels)
    occupied[parcel.plate] = true;
  CHECK(std::all_of(occupied.begin(), occupied.end(), [](bool b) { return b; }));
}

TEST_CASE("Selective extraction enriches copper and conserves all known elements near depletion")
{
  auto scenario = Example();
  scenario.parameters.level = 1;
  Geo::Evolution e(scenario.parameters, scenario.elements);
  const auto original = e.Read().Elements(scenario.elements);
  double stock = e.Read().parcels.front().mantle.back().kg.sum();
  Geo::Operator melt = [&](const Geo::Step&) { return std::vector<Geo::Transfer>{ { 0, 0, stock * 0.1, Geo::Process::Melting, Geo::Reservoir::Mantle, Geo::Reservoir::Melt } }; };
  e.Advance(1, std::span(&melt, 1));
  auto& layer = e.Read().parcels.front().melt.back();
  auto index = std::distance(scenario.elements.begin(), scenario.elements.find("Cu"));
  CHECK(layer.elements[index] / layer.kg.sum() > scenario.elements.at("Cu").fraction.z());
  double mass = layer.kg.sum();
  Geo::Operator leach = [&](const Geo::Step&)
  { return std::vector<Geo::Transfer>{ { 0, 0, std::nextafter(mass, 0.), Geo::Process::Leaching, Geo::Reservoir::Melt, Geo::Reservoir::Fluid } }; };
  e.Advance(1, std::span(&leach, 1));
  const auto& residue = e.Read().parcels.front().melt.back();
  CHECK(std::abs(residue.elements.sum() / residue.kg.sum() - 1) < 1e-10);
  CHECK(e.Read().Elements(scenario.elements).isApprox(original));
}

TEST_CASE("A committed interval reports ordered provenance and process families")
{
  auto scenario = Example();
  scenario.parameters.level = 3;
  scenario.parameters.processes.diffusion = 12;
  Runtime::Session s(scenario);
  std::array<bool, 11> seen{};
  int windows = 0;
  for (int i = 0; i < 8; ++i)
    s.Tick(3,
           [&](auto& state, Runtime::Interval tick)
           {
             ++windows;
             CHECK(tick.end == state.timeMyr);
             CHECK(tick.start == tick.end - 3);
             for (auto& event : tick.events)
             {
               seen[static_cast<int>(event.process)] = true;
               REQUIRE(event.id > event.parent);
               if (event.parent)
               {
                 auto trace = s.Trace(event.id);
                 REQUIRE(trace.size() >= 2);
                 CHECK(trace[1] == event.parent);
               }
             }
           });
  CHECK(windows == 8);
  for (int i = 0; i < 10; ++i)
  {
    CAPTURE(i);
    CHECK(seen[i]);
  }
  CHECK_THROWS(s.Trace(0));
}

TEST_CASE("Typed overrides preserve unmodified settings and reject invalid processes")
{
  auto config = Runtime::Configure(Load("example"), R"({"processes":{"gap_reach":0},"steps":3})");
  auto parse = [&](std::string data) { return Runtime::Parse(data, Load("compositions"), ""); };
  auto s = parse(config);
  CHECK(s.steps == 3);
  CHECK(s.parameters.processes.reach == 0);
  CHECK(s.parameters.processes.partition.at("Ni") == 3);
  CHECK_THROWS(parse(Runtime::Configure(config, R"({"processes":{"melt_per_myr":-1}})")));
  CHECK_THROWS(parse(Runtime::Configure(config, R"({"processes":{"partition":{"Xx":1}}})")));
  CHECK_THROWS(parse(Runtime::Configure(config, R"({"processes":{"typo":0}})")));
}

TEST_CASE("Drainage-limited incision is bounded by capped erosion")
{
  Geo::Parameters p;
  p.level = 2;
  p.continentalFraction = 1;
  Geo::Evolution e(p);
  Geo::Step step{ e.Read(), e.Grid(), e.Radius(), 1 };
  auto limited = Geo::Erosion(100, 1e-5)(step);
  auto capped = Geo::Erosion(100)(step);
  REQUIRE_FALSE(limited.empty());
  REQUIRE(limited.size() == capped.size());
  for (size_t i = 0; i < limited.size(); ++i)
  {
    CHECK(limited[i].from == capped[i].from);
    CHECK(limited[i].kg < capped[i].kg);
  }
}

TEST_CASE("Hillslope requests respect donor budgets and preserve source inventories")
{
  auto scenario = Example();
  scenario.parameters.level = 2;
  Geo::Evolution e(scenario.parameters, scenario.elements);
  Geo::Step step(e.Read(), e.Grid(), e.Radius(), 100);
  CHECK(Geo::Hillslope(0)(step).empty());
  auto slope = Geo::Hillslope(1e6);
  auto transfers = slope(step);
  REQUIRE_FALSE(transfers.empty());
  std::vector<double> sent(e.Grid().Size());
  for (auto& t : transfers)
  {
    REQUIRE(t.kg > 0);
    sent[t.from] += t.kg;
  }
  for (int i = 0; i < e.Grid().Size(); ++i)
    REQUIRE(sent[i] <= 0.100000001 * e.Read().parcels[i].Inventory().sum());
  auto start = e.Read().Elements(scenario.elements);
  auto channels = e.Read().Inventory();
  e.Advance(100, std::span(&slope, 1));
  CHECK(e.Read().Inventory().isApprox(channels, 1e-10));
  CHECK(e.Read().Elements(scenario.elements).isApprox(start, 1e-10));
}

TEST_CASE("Fixed chunks partition every surviving batch without losing ancestry")
{
  auto scenario = Example();
  scenario.parameters.level = 2;
  Runtime::Session s(scenario);
  double radius = scenario.parameters.radiusKm * 1000;
  Geo::ChunkIndex initial(s.Grid(), s.Read(), radius);
  for (int i = 0; i < s.Grid().Size(); ++i)
  {
    auto chunk = initial.Generate(i);
    REQUIRE(chunk.columns.size() == 1);
    REQUIRE(chunk.columns.front().parcel == i);
  }
  for (int i = 0; i < 5; ++i)
    s.Tick();
  auto before = s.Read().Elements(s.Catalog());
  auto inventory = s.Read().Inventory();
  Geo::ChunkIndex index(s.Grid(), s.Read(), radius);
  Geo::State collected;
  std::map<uint64_t, double> shares;
  bool split = false, traced = false;
  for (int i = 0; i < s.Grid().Size(); ++i)
  {
    auto chunk = index.Generate(i);
    double area = 0;
    split |= chunk.columns.size() > 1;
    for (auto& c : chunk.columns)
    {
      area += c.areaM2;
      const auto& p = s.Read().parcels[c.parcel];
      Geo::Parcel copy{ c.plate, chunk.center, c.crust, c.mantle, c.melt, c.fluid };
      for (auto stack : { Geo::Reservoir::Crust, Geo::Reservoir::Mantle, Geo::Reservoir::Fluid, Geo::Reservoir::Melt })
      {
        const auto& src = p.Stack(stack);
        const auto& dst = copy.Stack(stack);
        REQUIRE(src.size() == dst.size());
        for (size_t j = 0; j < src.size(); ++j)
        {
          REQUIRE(src[j].origin == dst[j].origin);
          REQUIRE(src[j].depositedMyr == dst[j].depositedMyr);
          shares[src[j].origin] += dst[j].kg.sum() / src[j].kg.sum();
          if (!traced && dst[j].depositedMyr > 0)
          {
            REQUIRE(s.Trace(dst[j].origin).size() >= 2);
            traced = true;
          }
        }
      }
      collected.parcels.push_back(std::move(copy));
    }
    REQUIRE(std::abs(area / chunk.areaM2 - 1) < 1e-10);
  }
  REQUIRE(split);
  REQUIRE(traced);
  for (auto [id, sum] : shares)
    REQUIRE(std::abs(sum - 1) < 1e-10);
  CHECK(collected.Inventory().isApprox(inventory, 1e-10));
  auto after = collected.Elements(s.Catalog());
  for (int j = 0; j < after.size(); ++j)
    CHECK(std::abs(after[j] - before[j]) <= 1e-10 * std::max(1., before[j]));
  s.Tick();
  CHECK(index.Generate(0).timeMyr < s.Read().timeMyr);
  CHECK_THROWS(index.Generate(-1));
}

TEST_CASE("Subdivided local chunks conserve strata, elements and provenance across plate contacts")
{
  auto scenario = Example();
  scenario.parameters.level = 2;
  scenario.parameters.plateSpeedCmYr = 20;
  Runtime::Session s(scenario);
  const double radius = scenario.parameters.radiusKm * 1000.0;

  Geo::ChunkIndex initial(s.Grid(), s.Read(), radius);
  for (int i = 0; i < s.Grid().Size(); ++i)
  {
    auto local = initial.Subdivide(i, 4);
    double area = 0;
    for (const auto& subcell : local.subcells)
    {
      area += subcell.areaM2;
      CHECK_FALSE(subcell.plateBoundary);
      CHECK(std::abs(subcell.surfaceMeters - s.Read().parcels[i].Height(initial.Generate(i).areaM2)) < 1e-8);
    }
    CHECK(std::abs(area / local.areaM2 - 1.0) < 1e-10);
  }

  for (int step = 0; step < 6; ++step)
    s.Tick();
  const auto before = s.Read().Elements(s.Catalog());
  const auto inventory = s.Read().Inventory();
  Geo::ChunkIndex index(s.Grid(), s.Read(), radius);

  Geo::State collected;
  bool foundBoundary = false;
  bool foundSplitSidePlates = false;
  bool foundDeposit = false;
  bool checkedEquivalence = false;

  for (int i = 0; i < s.Grid().Size(); ++i)
  {
    auto coarse = index.Generate(i);
    auto one = index.Subdivide(i, 1);
    REQUIRE(one.subcells.size() == 1);
    CHECK(std::abs(one.subcells[0].areaM2 / coarse.areaM2 - 1.0) < 1e-10);
    REQUIRE(one.subcells[0].columns.size() == coarse.columns.size());
    if (!checkedEquivalence && coarse.columns.size() > 1)
    {
      for (size_t k = 0; k < coarse.columns.size(); ++k)
      {
        CHECK(one.subcells[0].columns[k].parcel == coarse.columns[k].parcel);
        CHECK(one.subcells[0].columns[k].crust.size() == coarse.columns[k].crust.size());
        for (size_t l = 0; l < coarse.columns[k].crust.size(); ++l)
          CHECK(one.subcells[0].columns[k].crust[l].kg.isApprox(coarse.columns[k].crust[l].kg, 1e-11));
      }
      checkedEquivalence = true;
    }

    auto local = index.Subdivide(i, 4);
    CHECK(local.cell == i);
    CHECK(local.resolution == 4);
    CHECK(std::abs(local.frame.east.cross(local.frame.north).dot(local.frame.up) - 1.0) < 1e-12);

    double area = 0;
    std::set<int> interiorPlates;
    bool cellHasBoundary = false;
    for (const auto& subcell : local.subcells)
    {
      area += subcell.areaM2;
      CHECK(subcell.surfaceMeters >= local.minSurfaceMeters - 1e-9);
      CHECK(subcell.surfaceMeters <= local.maxSurfaceMeters + 1e-9);
      CHECK(std::abs((subcell.thicknessMeters - 12000.0) - subcell.surfaceMeters) < 1e-9);

      if (subcell.plateBoundary)
      {
        foundBoundary = true;
        cellHasBoundary = true;
      }
      else
        interiorPlates.insert(subcell.dominantPlate);

      if (!subcell.strata.empty())
      {
        CHECK(subcell.strata.back().topDepthMeters == 0.0);
        double expectedDepth = 0.0;
        for (size_t k = subcell.strata.size(); k > 0; --k)
        {
          const auto& st = subcell.strata[k - 1];
          CHECK(std::abs(st.topDepthMeters - expectedDepth) < 1e-9);
          expectedDepth += st.thicknessMeters;
          CHECK(std::abs(st.bottomDepthMeters - expectedDepth) < 1e-9);
        }
        CHECK(std::abs(expectedDepth - subcell.thicknessMeters) < 1e-9);
      }

      for (const auto& site : subcell.deposits)
      {
        CHECK(site.layer.elements.size() == static_cast<Eigen::Index>(s.Catalog().size()));
        CHECK(s.Mass(site.layer, "Cu") > 0.0);
        CHECK(s.Trace(site.layer.origin).size() >= 2);
        foundDeposit = true;
      }

      for (const auto& col : subcell.columns)
        collected.parcels.push_back({ col.plate, subcell.center, col.crust, col.mantle, col.melt, col.fluid });
    }
    if (cellHasBoundary && interiorPlates.size() >= 2)
      foundSplitSidePlates = true;
    REQUIRE(std::abs(area / local.areaM2 - 1.0) < 1e-10);
  }

  CHECK(checkedEquivalence);
  CHECK(foundBoundary);
  CHECK(foundSplitSidePlates);
  CHECK(foundDeposit);
  CHECK(collected.Inventory().isApprox(inventory, 1e-10));
  const auto after = collected.Elements(s.Catalog());
  for (int j = 0; j < after.size(); ++j)
    CHECK(std::abs(after[j] - before[j]) <= 1e-10 * std::max(1.0, before[j]));

  CHECK_THROWS(index.Subdivide(-1, 4));
  CHECK_THROWS(index.Subdivide(s.Grid().Size(), 4));
  CHECK_THROWS(index.Subdivide(0, 0));
  CHECK_THROWS(index.Subdivide(0, 33));
}

TEST_CASE("Local landscape evolution conserves rock channels, elements and provenance")
{
  auto scenario = Example();
  scenario.parameters.level = 2;
  scenario.parameters.plateSpeedCmYr = 20;
  Runtime::Session s(scenario);
  for (int step = 0; step < 6; ++step)
    s.Tick();

  const double radius = scenario.parameters.radiusKm * 1000.0;
  Geo::ChunkIndex index(s.Grid(), s.Read(), radius);

  int multiPlateCell = -1;
  int singlePlateCell = -1;
  for (int cell = 0; cell < s.Grid().Size(); ++cell)
  {
    auto local = index.Subdivide(cell, 4);
    std::set<int> plates;
    for (const auto& sub : local.subcells)
      plates.insert(sub.dominantPlate);
    if (plates.size() > 1 && multiPlateCell < 0)
      multiPlateCell = cell;
    if (plates.size() == 1 && local.subcells.front().thicknessMeters > 1000.0 && singlePlateCell < 0)
      singlePlateCell = cell;
    if (multiPlateCell >= 0 && singlePlateCell >= 0)
      break;
  }
  REQUIRE(multiPlateCell >= 0);
  REQUIRE(singlePlateCell >= 0);

  const auto boundaryChunk = index.Subdivide(multiPlateCell, 4);
  const auto zeroStep = Geo::EvolveLandscape(boundaryChunk, { .steps = 0 });
  CHECK(zeroStep.elapsedMyr == 0.0);
  CHECK(zeroStep.totalTransportedKg == 0.0);
  REQUIRE(zeroStep.metrics.size() == boundaryChunk.subcells.size());
  for (size_t q = 0; q < boundaryChunk.subcells.size(); ++q)
  {
    CHECK(zeroStep.metrics[q].netThicknessChangeMeters == 0.0);
    CHECK(zeroStep.metrics[q].drainageAreaM2 >= boundaryChunk.subcells[q].areaM2 - 1e-6);
  }

  for (int testCell : { multiPlateCell, singlePlateCell })
  {
    for (double uplift : { 0.0, 250.0 })
    {
      const auto initial = index.Subdivide(testCell, 4);
      Geo::State beforeState;
      for (const auto& sub : initial.subcells)
        for (const auto& col : sub.columns)
          beforeState.parcels.push_back({ col.plate, sub.center, col.crust, col.mantle, col.melt, col.fluid });
      const auto beforeInv = beforeState.Inventory();
      const auto beforeElems = beforeState.Elements(s.Catalog());

      Geo::LandscapeParameters params;
      params.steps = 20;
      params.dtMyr = 0.05;
      params.diffusivityKm2Myr = 0.25;
      params.streamPowerMyr = 0.35;
      params.incisionCapMetersMyr = 150.0;
      params.upliftMetersMyr = uplift;

      const auto evolved = Geo::EvolveLandscape(initial, params);
      CHECK(std::abs(evolved.elapsedMyr - 1.0) < 1e-12);
      if (uplift > 0.0)
        CHECK(evolved.totalTransportedKg > 0.0);

      Geo::State afterState;
      bool hasEroded = false, hasDeposited = false;
      for (size_t q = 0; q < evolved.chunk.subcells.size(); ++q)
      {
        const auto& sub = evolved.chunk.subcells[q];
        const auto& m = evolved.metrics[q];
        CHECK(std::abs((m.baseElevationMeters + sub.thicknessMeters) - sub.surfaceMeters) < 1e-9);
        if (m.netThicknessChangeMeters < -1e-6)
          hasEroded = true;
        if (m.netThicknessChangeMeters > 1e-6)
          hasDeposited = true;

        if (!sub.strata.empty())
        {
          CHECK(sub.strata.back().topDepthMeters == 0.0);
          double depth = 0.0;
          for (size_t k = sub.strata.size(); k > 0; --k)
          {
            const auto& st = sub.strata[k - 1];
            CHECK(std::abs(st.topDepthMeters - depth) < 1e-9);
            depth += st.thicknessMeters;
            CHECK(std::abs(st.bottomDepthMeters - depth) < 1e-9);
            const auto chain = s.Trace(st.layer.origin);
            CHECK_FALSE(chain.empty());
          }
          CHECK(std::abs(depth - sub.thicknessMeters) < 1e-9);
        }
        for (const auto& site : sub.deposits)
          CHECK_FALSE(s.Trace(site.layer.origin).empty());
        for (const auto& col : sub.columns)
          afterState.parcels.push_back({ col.plate, sub.center, col.crust, col.mantle, col.melt, col.fluid });
      }
      if (uplift > 0.0)
      {
        CHECK(hasEroded);
        CHECK(hasDeposited);
      }

      CHECK(afterState.Inventory().isApprox(beforeInv, 1e-10));
      const auto afterElems = afterState.Elements(s.Catalog());
      for (Eigen::Index j = 0; j < afterElems.size(); ++j)
        CHECK(std::abs(afterElems[j] - beforeElems[j]) <= 1e-10 * std::max(1.0, beforeElems[j]));
    }
  }

  Geo::LandscapeParameters bad;
  bad.steps = -1;
  CHECK_THROWS(Geo::EvolveLandscape(boundaryChunk, bad));
  bad = {};
  bad.dtMyr = 0.0;
  CHECK_THROWS(Geo::EvolveLandscape(boundaryChunk, bad));
  bad = {};
  bad.diffusivityKm2Myr = -0.1;
  CHECK_THROWS(Geo::EvolveLandscape(boundaryChunk, bad));
  bad = {};
  bad.erodibility = Geo::Mixture(1.0, 0.0, 0.5);
  CHECK_THROWS(Geo::EvolveLandscape(boundaryChunk, bad));
}

TEST_CASE("Differential lithology erosion exposes buried strata on uplifted local chunks")
{
  auto scenario = Example();
  scenario.parameters.level = 2;
  Runtime::Session s(scenario);
  Geo::ChunkIndex index(s.Grid(), s.Read(), scenario.parameters.radiusKm * 1000.0);
  auto synthetic = index.Subdivide(0, 4);

  const int catSize = static_cast<int>(s.Catalog().size());
  Eigen::VectorXd basementElems = Eigen::VectorXd::Zero(catSize);
  const auto cuIdx = static_cast<Eigen::Index>(std::distance(s.Catalog().begin(), s.Catalog().find("Cu")));

  for (auto& sub : synthetic.subcells)
  {
    sub.strata.clear();
    sub.deposits.clear();
    sub.columns.resize(1);
    sub.columns[0].mantle.clear();
    sub.columns[0].melt.clear();
    sub.columns[0].fluid.clear();

    const bool centerRidge = std::hypot(sub.eastMeters, sub.northMeters) <= 0.65 * std::hypot(synthetic.subcells.front().eastMeters, synthetic.subcells.front().northMeters);
    const double baseKg = 3000.0 * (centerRidge ? 1500.0 : 800.0) * sub.areaM2;
    basementElems.setZero();
    basementElems[cuIdx] = 0.01 * baseKg;
    basementElems[0] = baseKg - basementElems[cuIdx];

    Geo::Layer basement{ 0.0, Geo::Mixture(0.0, 0.0, baseKg), 1, basementElems };
    const double baseThick = basement.kg.sum() / 3000.0 / sub.areaM2;
    if (centerRidge)
    {
      const double capKg = 2700.0 * 40.0 * sub.areaM2;
      Geo::Layer cap{ 1.0, Geo::Mixture(capKg, 0.0, 0.0), 2, {} };
      const double capThick = cap.kg.sum() / 2700.0 / sub.areaM2;
      sub.strata.push_back({ 0, 0, baseThick, capThick, capThick + baseThick, basement });
      sub.strata.push_back({ 0, 0, capThick, 0.0, capThick, cap });
      sub.thicknessMeters = baseThick + capThick;
    }
    else
    {
      sub.strata.push_back({ 0, 0, baseThick, 0.0, baseThick, basement });
      sub.thicknessMeters = baseThick;
    }
    sub.surfaceMeters = sub.thicknessMeters - 12000.0;
    sub.columns[0].crust.clear();
    for (const auto& st : sub.strata)
      sub.columns[0].crust.push_back(st.layer);
  }

  Geo::LandscapeParameters diffParams;
  diffParams.steps = 30;
  diffParams.dtMyr = 0.1;
  diffParams.diffusivityKm2Myr = 0.8;
  diffParams.streamPowerMyr = 0.9;
  diffParams.incisionCapMetersMyr = 400.0;
  diffParams.upliftMetersMyr = 300.0;
  diffParams.erodibility = Geo::Mixture(1.5, 0.5, 0.25);

  Geo::LandscapeParameters hardUniform = diffParams;
  hardUniform.erodibility = Geo::Mixture(0.25, 0.25, 0.25);

  const auto diffResult = Geo::EvolveLandscape(synthetic, diffParams);
  const auto hardResult = Geo::EvolveLandscape(synthetic, hardUniform);

  CHECK(diffResult.totalTransportedKg > hardResult.totalTransportedKg);
  CHECK(diffResult.exposedOutcropCount > 0);
  CHECK(diffResult.exposedDepositCount > 0);

  double initialCu = 0.0, finalCu = 0.0;
  for (const auto& sub : synthetic.subcells)
    for (const auto& st : sub.strata)
      if (st.layer.elements.size() > 0)
        initialCu += st.layer.elements[cuIdx];
  for (const auto& sub : diffResult.chunk.subcells)
    for (const auto& st : sub.strata)
      if (st.layer.elements.size() > 0)
        finalCu += st.layer.elements[cuIdx];
  CHECK(std::abs(finalCu - initialCu) <= 1e-10 * initialCu);
}

TEST_CASE("Geomagnetic polarity reversals and stationary mantle plumes conserve mass")
{
  bool sawNormal = false, sawReversed = false;
  for (int step = 0; step <= 40; ++step)
  {
    const double t = step * 0.5;
    const int p = Geo::MagneticPolarity(t, 42);
    REQUIRE((p == 1 || p == -1));
    CHECK(Geo::MagneticPolarity(t, 42) == p);
    sawNormal |= p == 1;
    sawReversed |= p == -1;
  }
  CHECK(sawNormal);
  CHECK(sawReversed);
  CHECK_THROWS(Geo::MagneticPolarity(-1.0, 42));
  CHECK_THROWS(Geo::MagneticPolarity(1.0, 42, 0.0));

  auto scenario = Example();
  scenario.parameters.level = 2;
  Geo::Evolution evo(scenario.parameters, scenario.elements);
  const auto beforeInv = evo.Read().Inventory();
  const auto beforeElems = evo.Read().Elements(scenario.elements);

  std::vector<Geo::Operator> ops{ Geo::Tectonics(scenario.parameters.processes),
                                  Geo::MantlePlumes({ .seed = 42, .count = 4, .radiusDegrees = 18.0, .meltRate = 0.2 }),
                                  Geo::Magmatism(scenario.parameters.processes) };
  bool sawMelting = false;
  for (int k = 0; k < 4; ++k)
    for (const auto& ev : evo.Advance(1.0, ops))
      if (ev.process == Geo::Process::Melting)
        sawMelting = true;
  CHECK(sawMelting);
  CHECK(evo.Read().Inventory().isApprox(beforeInv, 1e-10));
  const auto afterElems = evo.Read().Elements(scenario.elements);
  for (Eigen::Index j = 0; j < afterElems.size(); ++j)
    CHECK(std::abs(afterElems[j] - beforeElems[j]) <= 1e-10 * std::max(1.0, beforeElems[j]));

  Geo::PlumeParameters bad;
  bad.count = -1;
  CHECK_THROWS(Geo::MantlePlumes(bad));
  bad = {};
  bad.radiusDegrees = 0.0;
  CHECK_THROWS(Geo::MantlePlumes(bad));
}

TEST_CASE("GDH1 subsidence, glacio-eustatic sea level and bimodal hypsometry match physical limits")
{
  CHECK(Geo::ThermalSubsidenceGDH1(0.0) == 0.0);
  const double d20 = Geo::ThermalSubsidenceGDH1(20.0);
  const double d100 = Geo::ThermalSubsidenceGDH1(100.0);
  const double d500 = Geo::ThermalSubsidenceGDH1(500.0);
  CHECK(d20 >= 1500.0);
  CHECK(d20 <= 1950.0);
  CHECK(d100 >= 2800.0);
  CHECK(d100 <= 3160.0);
  CHECK(std::abs(d500 - 3151.0) < 1.0);
  CHECK(d20 < d100);
  CHECK(d100 < d500);
  CHECK_THROWS(Geo::ThermalSubsidenceGDH1(-1.0));

  auto scenario = Example();
  scenario.parameters.level = 2;
  Runtime::Session s(scenario);
  for (int step = 0; step < 4; ++step)
    s.Tick();
  const double radius = scenario.parameters.radiusKm * 1000.0;
  double totalArea = 0.0;
  for (int i = 0; i < s.Grid().Size(); ++i)
    totalArea += s.Grid().CellArea(i, radius);

  const Geo::SurfaceParameters warmParams;
  const auto warm = Geo::ComputeSurface(s.Grid(), s.Read(), radius, warmParams);
  const double targetWater = warmParams.meanOceanDepthMeters * totalArea;
  const double warmWaterEquiv = warm.oceanVolumeM3 + warm.iceVolumeM3 * (warmParams.iceDensityKgM3 / warmParams.waterDensityKgM3);
  CHECK(std::abs(warmWaterEquiv - targetWater) <= 1e-9 * targetWater);
  CHECK(warm.landFraction > 0.1);
  CHECK(warm.landFraction < 0.9);
  CHECK(warm.meanLandElevationMeters > 0.0);
  CHECK(warm.meanOceanDepthMeters > 1000.0);
  CHECK(warm.hypsometry.continentalModeMeters > 0.0);
  CHECK(warm.hypsometry.oceanicModeMeters < -1500.0);
  CHECK(warm.hypsometry.bimodalSeparationMeters > 2000.0);

  auto coldParams = warmParams;
  coldParams.equatorTempC = 10.0;
  const auto cold = Geo::ComputeSurface(s.Grid(), s.Read(), radius, coldParams);
  CHECK(cold.iceVolumeM3 > warm.iceVolumeM3);
  CHECK(cold.seaLevelMeters < warm.seaLevelMeters);
  const double coldWaterEquiv = cold.oceanVolumeM3 + cold.iceVolumeM3 * (coldParams.iceDensityKgM3 / coldParams.waterDensityKgM3);
  CHECK(std::abs(coldWaterEquiv - targetWater) <= 1e-9 * targetWater);

  auto wetParams = warmParams;
  wetParams.meanOceanDepthMeters *= 1.5;
  const auto wet = Geo::ComputeSurface(s.Grid(), s.Read(), radius, wetParams);
  CHECK(wet.seaLevelMeters > warm.seaLevelMeters);
  CHECK(wet.landFraction < warm.landFraction);

  auto dryParams = warmParams;
  dryParams.meanOceanDepthMeters = 0.0;
  const auto dry = Geo::ComputeSurface(s.Grid(), s.Read(), radius, dryParams);
  CHECK(dry.oceanVolumeM3 == 0.0);
  CHECK(dry.iceVolumeM3 == 0.0);
  CHECK(dry.landFraction == 1.0);
}

TEST_CASE("Priority-Flood hydrology is acyclic and climate couples into local landscapes")
{
  auto scenario = Example();
  scenario.parameters.level = 2;
  Runtime::Session s(scenario);
  for (int step = 0; step < 4; ++step)
    s.Tick();
  const double radius = scenario.parameters.radiusKm * 1000.0;
  Geo::ChunkIndex index(s.Grid(), s.Read(), radius);
  const auto surface = Geo::ComputeSurface(s.Grid(), index);

  double expectedLandDischarge = 0.0, oceanInflow = 0.0;
  double eqTemp = 0.0, eqArea = 0.0, poleTemp = 0.0, poleArea = 0.0;
  for (int i = 0; i < s.Grid().Size(); ++i)
  {
    const auto& cell = surface.cells[i];
    const double a = s.Grid().CellArea(i, radius);
    CHECK(cell.filledElevationMeters >= cell.elevationMeters - 1e-12);
    CHECK(cell.lakeDepthMeters >= 0.0);

    const double absZ = std::abs(s.Grid().Center(i).z());
    if (absZ < 0.26)
    {
      eqTemp += a * cell.temperatureC;
      eqArea += a;
    }
    else if (absZ > 0.86)
    {
      poleTemp += a * cell.temperatureC;
      poleArea += a;
    }

    if (cell.waterDepthMeters > 0.0)
    {
      CHECK(cell.downstreamCell == -1);
      oceanInflow += cell.dischargeM3S;
    }
    else
    {
      expectedLandDischarge += a * cell.precipitationMetersYr / 31557600.0;
      int cur = i;
      int hops = 0;
      while (cur >= 0 && surface.cells[cur].waterDepthMeters == 0.0 && hops < s.Grid().Size())
      {
        cur = surface.cells[cur].downstreamCell;
        ++hops;
      }
      REQUIRE(hops < s.Grid().Size());
      REQUIRE(cur >= 0);
      CHECK(surface.cells[cur].waterDepthMeters > 0.0);
    }
  }
  CHECK(eqTemp / eqArea > poleTemp / poleArea);
  CHECK(std::abs(oceanInflow - expectedLandDischarge) <= 1e-9 * std::max(1.0, expectedLandDischarge));

  int landCell = 0;
  for (int i = 0; i < s.Grid().Size(); ++i)
    if (surface.cells[i].waterDepthMeters == 0.0 && index.Subdivide(i, 4).subcells.size() >= 6)
    {
      landCell = i;
      break;
    }
  const auto chunk = index.Subdivide(landCell, 4);
  Geo::LandscapeParameters base;
  base.steps = 12;
  base.upliftMetersMyr = 200.0;

  auto arid = base;
  arid.precipitationMetersYr = 0.15;
  auto humid = base;
  humid.precipitationMetersYr = 2.5;
  const auto aridRes = Geo::EvolveLandscape(chunk, arid);
  const auto humidRes = Geo::EvolveLandscape(chunk, humid);
  CHECK(humidRes.totalTransportedKg > aridRes.totalTransportedKg);

  auto submerged = humid;
  submerged.diffusivityKm2Myr = 0.0;
  submerged.seaLevelMeters = 1.0e6;
  const auto submergedRes = Geo::EvolveLandscape(chunk, submerged);
  CHECK(submergedRes.totalTransportedKg == 0.0);

  auto glacial = humid;
  glacial.glacierErosionMetersMyr = 80.0;
  const auto glacialRes = Geo::EvolveLandscape(chunk, glacial);
  CHECK(glacialRes.totalTransportedKg > humidRes.totalTransportedKg);
}

TEST_CASE("Petrology classifies P-T metamorphic facies, mineral deposits and drill cores")
{
  CHECK(Geo::ClassifyFacies(100.0, 0.2) == Geo::MetamorphicFacies::Unmetamorphosed);
  CHECK(Geo::ClassifyFacies(220.0, 0.2) == Geo::MetamorphicFacies::Zeolite);
  CHECK(Geo::ClassifyFacies(380.0, 0.35) == Geo::MetamorphicFacies::Greenschist);
  CHECK(Geo::ClassifyFacies(580.0, 0.6) == Geo::MetamorphicFacies::Amphibolite);
  CHECK(Geo::ClassifyFacies(780.0, 0.8) == Geo::MetamorphicFacies::Granulite);
  CHECK(Geo::ClassifyFacies(380.0, 0.9) == Geo::MetamorphicFacies::Blueschist);
  CHECK(Geo::ClassifyFacies(620.0, 1.5) == Geo::MetamorphicFacies::Eclogite);
  CHECK_THROWS(Geo::ClassifyFacies(300.0, -0.1));

  auto scenario = Example();
  scenario.parameters.level = 2;
  Runtime::Session s(scenario);
  for (int k = 0; k < 5; ++k)
    s.Tick();
  Geo::ChunkIndex index(s.Grid(), s.Read(), scenario.parameters.radiusKm * 1000.0);

  const Geo::Subcell* target = nullptr;
  Geo::LocalChunk holder;
  for (int cell = 0; cell < s.Grid().Size() && !target; ++cell)
  {
    holder = index.Subdivide(cell, 4);
    for (const auto& sub : holder.subcells)
      if (!sub.deposits.empty() && sub.thicknessMeters > 5000.0)
      {
        target = &sub;
        break;
      }
  }
  REQUIRE(target != nullptr);

  const double coreDepth = std::min(15000.0, 0.75 * target->thicknessMeters);
  const auto core = Geo::SampleCore(*target, coreDepth, s.Catalog(), s.Events());
  CHECK(std::abs(core.totalDepthMeters - coreDepth) < 1e-9);
  REQUIRE_FALSE(core.intervals.empty());

  double prevTemp = -1e9, prevPress = -1e9;
  for (const auto& iv : core.intervals)
  {
    CHECK(iv.bottomDepthMeters > iv.topDepthMeters);
    CHECK(iv.temperatureC > prevTemp);
    CHECK(iv.pressureGPa > prevPress);
    prevTemp = iv.temperatureC;
    prevPress = iv.pressureGPa;
  }
  CHECK_THROWS(Geo::SampleCore(*target, 0.0, s.Catalog(), s.Events()));
}

TEST_CASE("Special surface processes evaluate reefs, arid dunes and mass-conserving impact craters")
{
  auto scenario = Example();
  scenario.parameters.level = 2;
  Runtime::Session s(scenario);
  for (int k = 0; k < 4; ++k)
    s.Tick();
  const double radius = scenario.parameters.radiusKm * 1000.0;
  Geo::ChunkIndex index(s.Grid(), s.Read(), radius);

  auto reefParams = Geo::SurfaceParameters{};
  reefParams.meanOceanDepthMeters = 2200.0;
  auto surf = Geo::ComputeSurface(s.Grid(), index, reefParams);
  surf.cells[0].waterDepthMeters = 15.0;
  surf.cells[0].temperatureC = 26.0;
  const auto reefRates = Geo::EvaluateReefGrowth(surf);
  CHECK(reefRates[0] > 100.0);

  surf.cells[1].waterDepthMeters = 0.0;
  surf.cells[1].iceThicknessMeters = 0.0;
  surf.cells[1].precipitationMetersYr = 0.05;
  const auto aeolianPot = Geo::EvaluateAeolianPotential(surf);
  CHECK(aeolianPot[1] > 5.0);

  int richCell = 0;
  for (int cell = 0; cell < s.Grid().Size(); ++cell)
    if (index.Subdivide(cell, 4).subcells.size() >= 8)
    {
      richCell = cell;
      break;
    }
  const auto chunk = index.Subdivide(richCell, 4);
  Geo::State beforeState;
  for (const auto& sub : chunk.subcells)
    for (const auto& col : sub.columns)
      beforeState.parcels.push_back({ col.plate, sub.center, col.crust, col.mantle, col.melt, col.fluid });
  const auto beforeInv = beforeState.Inventory();
  const auto beforeElems = beforeState.Elements(s.Catalog());

  const auto dunes = Geo::ApplyAeolianTransport(chunk, { 0.25, 40.0, 0.2 }, 8, 0.05);
  CHECK(dunes.totalTransportedKg > 0.0);
  Geo::State afterDunes;
  for (const auto& sub : dunes.chunk.subcells)
    for (const auto& col : sub.columns)
      afterDunes.parcels.push_back({ col.plate, sub.center, col.crust, col.mantle, col.melt, col.fluid });
  CHECK(afterDunes.Inventory().isApprox(beforeInv, 1e-10));
  const auto duneElems = afterDunes.Elements(s.Catalog());
  for (Eigen::Index j = 0; j < duneElems.size(); ++j)
    CHECK(std::abs(duneElems[j] - beforeElems[j]) <= 1e-10 * std::max(1.0, beforeElems[j]));

  const auto crater = Geo::ApplyImpactCrater(chunk, { chunk.subcells[0].eastMeters, chunk.subcells[0].northMeters, 400000.0, 800.0 });
  CHECK(crater.totalTransportedKg > 0.0);
  Geo::State afterCrater;
  for (const auto& sub : crater.chunk.subcells)
    for (const auto& col : sub.columns)
      afterCrater.parcels.push_back({ col.plate, sub.center, col.crust, col.mantle, col.melt, col.fluid });
  CHECK(afterCrater.Inventory().isApprox(beforeInv, 1e-10));
  const auto craterElems = afterCrater.Elements(s.Catalog());
  for (Eigen::Index j = 0; j < craterElems.size(); ++j)
    CHECK(std::abs(craterElems[j] - beforeElems[j]) <= 1e-10 * std::max(1.0, beforeElems[j]));
}

TEST_CASE("Column-integrated 3D folds, faults, intrusions and slope collapse preserve stratigraphy")
{
  auto scenario = Example();
  scenario.parameters.level = 2;
  Runtime::Session s(scenario);
  for (int k = 0; k < 4; ++k)
    s.Tick();
  Geo::ChunkIndex index(s.Grid(), s.Read(), scenario.parameters.radiusKm * 1000.0);

  int multiCell = 0;
  for (int cell = 0; cell < s.Grid().Size(); ++cell)
    if (index.Subdivide(cell, 4).subcells.size() >= 8)
    {
      multiCell = cell;
      break;
    }
  const auto initial = index.Subdivide(multiCell, 4);
  const auto folded = Geo::ApplyFold(initial, { 0.4, 250000.0, 500.0, 0.0 });
  const auto faulted = Geo::ApplyFault(folded, { 0.0, 0.0, 0.0, 1.0472, 220000.0 });
  CHECK(faulted.maxSurfaceMeters - faulted.minSurfaceMeters > 100000.0);

  const auto collapsed = Geo::ApplySlopeCollapse(faulted, { 0.25, 16 });
  CHECK(collapsed.totalTransportedKg > 0.0);

  Geo::State beforeState, afterCollapse;
  for (const auto& sub : initial.subcells)
    for (const auto& col : sub.columns)
      beforeState.parcels.push_back({ col.plate, sub.center, col.crust, col.mantle, col.melt, col.fluid });
  for (const auto& sub : collapsed.chunk.subcells)
    for (const auto& col : sub.columns)
      afterCollapse.parcels.push_back({ col.plate, sub.center, col.crust, col.mantle, col.melt, col.fluid });
  CHECK(afterCollapse.Inventory().isApprox(beforeState.Inventory(), 1e-10));

  const auto& cSub = initial.subcells[0];
  Geo::IntrusionParameters intr;
  intr.centerEastMeters = cSub.eastMeters;
  intr.centerNorthMeters = cSub.northMeters;
  intr.centerDepthMeters = 0.4 * cSub.thicknessMeters;
  intr.radiusEastMeters = 250000.0;
  intr.radiusNorthMeters = 250000.0;
  intr.halfHeightMeters = 400.0;
  intr.originId = 999999;
  const auto intruded = Geo::ApplyIntrusion(initial, intr);
  const auto core = Geo::SampleCore(intruded.subcells[0], intruded.subcells[0].thicknessMeters, s.Catalog(), s.Events());
  bool foundIntrusion = false;
  for (const auto& iv : core.intervals)
    if (iv.stratum.layer.origin == 999999)
      foundIntrusion = true;
  CHECK(foundIntrusion);
  CHECK(intruded.subcells[0].thicknessMeters > cSub.thicknessMeters);
}

TEST_CASE("Darcy and Kozeny-Carman karst evolution focuses flow into high-permeability conduits")
{
  auto scenario = Example();
  scenario.parameters.level = 2;
  Runtime::Session s(scenario);
  Geo::ChunkIndex index(s.Grid(), s.Read(), scenario.parameters.radiusKm * 1000.0);
  const auto chunk = Geo::ApplyFold(index.Subdivide(0, 4), { 0.0, 400000.0, 300.0, 0.0 });

  const auto karst = Geo::EvolveAquifer(chunk, { .steps = 25, .dtYr = 500.0, .initialPorosity = 0.08, .dissolutionRateS = 2.0e-4, .carbonateFraction = 1.0 });
  CHECK(karst.totalDissolvedKg > 0.0);
  CHECK(karst.maxPermeabilityGain > 1.2);
  CHECK(karst.breakthroughCount > 0);
  bool hasSpringTravertine = false;
  for (const auto& sub : karst.subcells)
  {
    CHECK(std::isfinite(sub.headMeters));
    CHECK(sub.porosity >= 0.01);
    CHECK(sub.permeabilityM2 > 0.0);
    if (sub.travertineMeters > 0.0)
      hasSpringTravertine = true;
  }
  CHECK(hasSpringTravertine);

  const auto insoluble = Geo::EvolveAquifer(chunk, { .steps = 10, .carbonateFraction = 0.0 });
  CHECK(insoluble.totalDissolvedKg == 0.0);
  CHECK(insoluble.breakthroughCount == 0);
}

TEST_CASE("3D three-cell circulation, Stommel ocean gyres and heat transport couple into temperature")
{
  auto scenario = Example();
  scenario.parameters.level = 3;
  Runtime::Session s(scenario);
  for (int k = 0; k < 5; ++k)
    s.Tick();
  const double radius = scenario.parameters.radiusKm * 1000.0;
  const Geo::ChunkIndex index(s.Grid(), s.Read(), radius);

  const Geo::SurfaceParameters coupledParams;
  const auto coupled = Geo::ComputeSurface(s.Grid(), index, coupledParams);

  double omegaWeighted = 0.0, omegaScaleSum = 0.0;
  double eqOmega = 0.0, eqArea = 0.0, subtropOmega = 0.0, subtropArea = 0.0;
  double oceanMaxPsi = 0.0, oceanMaxSpeed = 0.0, warmOceanAnomaly = 0.0, coldOceanAnomaly = 0.0;
  for (int i = 0; i < s.Grid().Size(); ++i)
  {
    const auto& cell = coupled.cells[i];
    const auto c = s.Grid().Center(i);
    const auto frame = Math::LocalFrame(c);
    const double a = s.Grid().CellArea(i, radius);
    const double latDeg = std::abs(std::asin(std::clamp(c.z(), -1.0, 1.0))) * 180.0 / 3.14159265358979323846;

    omegaWeighted += a * cell.verticalWindMS;
    omegaScaleSum += 0.02 * a;
    CHECK(std::abs((cell.surfaceWindMS + cell.upperWindMS).dot(frame.north)) <= 1e-11);

    if (latDeg < 10.0)
    {
      eqOmega += a * cell.verticalWindMS;
      eqArea += a;
    }
    else if (latDeg > 22.0 && latDeg < 38.0)
    {
      subtropOmega += a * cell.verticalWindMS;
      subtropArea += a;
    }

    if (cell.waterDepthMeters == 0.0)
    {
      CHECK(cell.oceanStreamfunction == 0.0);
      CHECK(cell.oceanCurrentMS.norm() == 0.0);
    }
    else
    {
      oceanMaxPsi = std::max(oceanMaxPsi, std::abs(cell.oceanStreamfunction));
      oceanMaxSpeed = std::max(oceanMaxSpeed, cell.oceanCurrentMS.norm());
      warmOceanAnomaly = std::max(warmOceanAnomaly, cell.temperatureAnomalyC);
      coldOceanAnomaly = std::min(coldOceanAnomaly, cell.temperatureAnomalyC);
    }
    CHECK(std::abs(cell.temperatureAnomalyC - (cell.temperatureC - cell.radiativeTempC)) <= 1e-12);
  }
  CHECK(std::abs(omegaWeighted) <= 1e-11 * omegaScaleSum);
  CHECK(eqOmega / eqArea > 0.005);
  CHECK(subtropOmega / subtropArea < -0.005);
  CHECK(oceanMaxPsi > 1.0);
  CHECK(oceanMaxSpeed > 0.02);
  CHECK(warmOceanAnomaly > 0.3);
  CHECK(coldOceanAnomaly < -0.3);

  auto uncoupledParams = coupledParams;
  uncoupledParams.oceanHeatTransport = 0.0;
  uncoupledParams.atmosphereHeatTransport = 0.0;
  uncoupledParams.subsidenceWarmingC = 0.0;
  const auto uncoupled = Geo::ComputeSurface(s.Grid(), index, uncoupledParams);
  double maxUncoupledAnomaly = 0.0;
  for (const auto& cell : uncoupled.cells)
    maxUncoupledAnomaly = std::max(maxUncoupledAnomaly, std::abs(cell.temperatureAnomalyC));
  CHECK(maxUncoupledAnomaly <= 1e-12);

  auto bad = coupledParams;
  bad.oceanHeatTransport = -0.1;
  CHECK_THROWS(Geo::ComputeSurface(s.Grid(), index, bad));
  bad = coupledParams;
  bad.atmosphereHeatTransport = 12.0;
  CHECK_THROWS(Geo::ComputeSurface(s.Grid(), index, bad));
  bad = coupledParams;
  bad.subsidenceDryness = 1.0;
  CHECK_THROWS(Geo::ComputeSurface(s.Grid(), index, bad));
  bad = coupledParams;
  bad.stommelBoundaryFraction = 0.005;
  CHECK_THROWS(Geo::ComputeSurface(s.Grid(), index, bad));

  const auto coarse = Geo::ComputeSurface(s.Grid(), index, Geo::SurfaceParameters::GeologicalCoarse());
  const auto fine = Geo::ComputeSurface(s.Grid(), index, Geo::SurfaceParameters::RegionalFine());
  double coarsePeak = 0.0, finePeak = 0.0;
  for (int i = 0; i < s.Grid().Size(); ++i)
  {
    coarsePeak = std::max(coarsePeak, coarse.cells[i].oceanCurrentMS.norm());
    finePeak = std::max(finePeak, fine.cells[i].oceanCurrentMS.norm());
  }
  CHECK(finePeak >= coarsePeak);
}

TEST_CASE("Hierarchical low-poly terrain combines coarse slopes with fine subcell relief")
{
  auto scenario = Example();
  scenario.parameters.level = 2;
  Runtime::Session s(scenario);
  for (int k = 0; k < 4; ++k)
    s.Tick();
  const double radius = scenario.parameters.radiusKm * 1000.0;
  const Geo::ChunkIndex index(s.Grid(), s.Read(), radius);
  const auto surface = Geo::ComputeSurface(s.Grid(), index, Geo::SurfaceParameters::GeologicalCoarse());

  int targetCell = 0;
  for (int cell = 0; cell < s.Grid().Size(); ++cell)
    if (index.Subdivide(cell, 4).subcells.size() >= 6)
    {
      targetCell = cell;
      break;
    }

  const auto chunk = index.Subdivide(targetCell, 4);
  auto params = Geo::MakeLowPolyParameters(s.Grid(), surface, targetCell, radius, 7);
  params.resolution = 12;
  const auto terrain = Geo::BuildLowPolyTerrain(chunk, params, &s.Catalog(), s.Events());

  REQUIRE(terrain.vertices.size() == 13 * 13);
  REQUIRE(terrain.triangles.size() == 12 * 12 * 2);
  CHECK(terrain.maxElevationMeters >= terrain.minElevationMeters);

  // Perimeter vertices must remain unjittered on the bounding rectangle for watertight stitching.
  double minE = terrain.vertices.front().eastMeters, maxE = minE;
  double minN = terrain.vertices.front().northMeters, maxN = minN;
  for (const auto& v : terrain.vertices)
  {
    minE = std::min(minE, v.eastMeters);
    maxE = std::max(maxE, v.eastMeters);
    minN = std::min(minN, v.northMeters);
    maxN = std::max(maxN, v.northMeters);
  }
  for (int iy = 0; iy <= params.resolution; ++iy)
  {
    for (int ix = 0; ix <= params.resolution; ++ix)
    {
      const auto& v = terrain.vertices[static_cast<size_t>(iy) * (params.resolution + 1) + ix];
      if (ix == 0)
        CHECK(std::abs(v.eastMeters - minE) < 1e-6);
      if (ix == params.resolution)
        CHECK(std::abs(v.eastMeters - maxE) < 1e-6);
      if (iy == 0)
        CHECK(std::abs(v.northMeters - minN) < 1e-6);
      if (iy == params.resolution)
        CHECK(std::abs(v.northMeters - maxN) < 1e-6);
    }
  }
  for (const auto& tri : terrain.triangles)
  {
    CHECK(std::abs(tri.normal.norm() - 1.0) < 1e-9);
    CHECK(tri.normal.z() > 0.0);
    CHECK(tri.slopeRadians >= 0.0);
  }

  const auto faulted = Geo::ApplyFault(chunk, { 0.0, 0.0, 0.0, 0.8, 12000.0 });
  const auto faultedTerrain = Geo::BuildLowPolyTerrain(faulted, params, &s.Catalog(), s.Events());
  CHECK(faultedTerrain.meanSlopeRadians > terrain.meanSlopeRadians);

  const std::string obj = Geo::ExportLowPolyOBJ(faultedTerrain);
  CHECK(obj.find("v ") != std::string::npos);
  CHECK(obj.find("vn ") != std::string::npos);
  CHECK(obj.find("f ") != std::string::npos);

  auto badParams = params;
  badParams.vertexJitterFraction = 0.6;
  CHECK_THROWS(Geo::BuildLowPolyTerrain(chunk, badParams));
}

TEST_CASE("Data-driven petrology catalog classifies rock assemblages and metallogenic systems")
{
  const auto petrologyCatalog = Runtime::ParsePetrologyCatalog(Load("petrology"));
  CHECK(petrologyCatalog.rocks.size() >= 12);
  CHECK(petrologyCatalog.deposits.size() >= 8);
  CHECK_THROWS(Runtime::ParsePetrologyCatalog("{}"));
  CHECK_THROWS(Runtime::ParsePetrologyCatalog(R"({"rocks":[{"name":"X","lithology":"unknown","minerals":[]}],"deposits":[]})"));

  const auto scenario = Example();
  const auto& cat = scenario.elements;
  const int catSize = static_cast<int>(cat.size());
  auto elIdx = [&](const std::string& sym) { return static_cast<Eigen::Index>(std::distance(cat.begin(), cat.find(sym))); };

  auto makeSubcell = [&](double areaM2, const Geo::Mixture& kg, std::uint64_t origin, const std::string& enrichSym, double enrichRatio)
  {
    Geo::Subcell sub{};
    sub.areaM2 = areaM2;
    Eigen::VectorXd elems = Eigen::VectorXd::Zero(catSize);
    for (int i = 0; const auto& [sym, comp] : cat)
      elems[i++] = comp.fraction.dot(kg);
    if (!enrichSym.empty())
      elems[elIdx(enrichSym)] *= enrichRatio;
    Geo::Layer layer{ 1.0, kg, origin, elems };
    const double rho = (kg[0] > 0.5 * kg.sum()) ? 2700.0 : 3000.0;
    const double thick = kg.sum() / rho / areaM2;
    sub.thicknessMeters = thick;
    sub.surfaceMeters = thick - 12000.0;
    sub.strata.push_back({ 0, 0, thick, 0.0, thick, layer });
    return sub;
  };

  std::vector<Geo::Event> events{
    { .timeMyr = 1.0,
      .from = 0,
      .to = 0,
      .sourceMyr = 0.0,
      .kg = Geo::Mixture::Zero(),
      .process = Geo::Process::Emplacement,
      .source = Geo::Reservoir::Melt,
      .destination = Geo::Reservoir::Crust,
      .id = 101,
      .parent = 0,
      .speedCmYr = 0.0 },
    { .timeMyr = 1.0,
      .from = 0,
      .to = 0,
      .sourceMyr = 0.0,
      .kg = Geo::Mixture::Zero(),
      .process = Geo::Process::Precipitation,
      .source = Geo::Reservoir::Fluid,
      .destination = Geo::Reservoir::Crust,
      .id = 102,
      .parent = 0,
      .speedCmYr = 0.0 },
  };
  const double area = 1.0e8;
  const Geo::ThermalProfile shallowThermal{ 20.0, 25.0, 9.81 };
  const Geo::ThermalProfile deepThermal{ 450.0, 30.0, 9.81 };

  // Shallow emplacement felsic + Cu enrichment -> Granite / Granodiorite / Porphyry Cu-Mo-Au
  const auto porphyrySub = makeSubcell(area, Geo::Mixture(2700.0 * 5000.0 * area, 0.0, 0.0), 101, "Cu", 3.0);
  const auto porphyryCore = Geo::SampleCore(porphyrySub, 5000.0, cat, events, shallowThermal, &petrologyCatalog);
  REQUIRE(porphyryCore.intervals.size() == 1);
  CHECK(porphyryCore.intervals[0].rockName == "Granite");
  CHECK_FALSE(porphyryCore.intervals[0].minerals.empty());
  CHECK(porphyryCore.intervals[0].deposit == Geo::DepositClass::PorphyryCu);
  CHECK(porphyryCore.intervals[0].depositName == "Porphyry Cu-Mo-Au");
  CHECK_FALSE(porphyryCore.intervals[0].oreMinerals.empty());

  // Precipitation + Cu enrichment -> Quartz-Sulfide Hydrothermal Vein / Hydrothermal Cu-Zn Vein
  const auto veinSub = makeSubcell(area, Geo::Mixture(2700.0 * 500.0 * area, 0.0, 0.0), 102, "Cu", 2.5);
  const auto veinCore = Geo::SampleCore(veinSub, 500.0, cat, events, shallowThermal, &petrologyCatalog);
  CHECK(veinCore.intervals[0].rockName == "Quartz-Sulfide Hydrothermal Vein");
  CHECK(veinCore.intervals[0].deposit == Geo::DepositClass::HydrothermalVein);
  CHECK(veinCore.intervals[0].depositName == "Hydrothermal Cu-Zn Vein");

  // Deep high-pressure mafic + Ni enrichment -> Eclogite / Magmatic Ni-Cu-PGE
  const auto eclogiteSub = makeSubcell(area, Geo::Mixture(0.0, 0.0, 3000.0 * 85000.0 * area), 0, "Ni", 2.5);
  const auto eclogiteCore = Geo::SampleCore(eclogiteSub, 85000.0, cat, events, deepThermal, &petrologyCatalog);
  CHECK(eclogiteCore.intervals[0].facies == Geo::MetamorphicFacies::Eclogite);
  CHECK(eclogiteCore.intervals[0].rockName == "Eclogite");
  CHECK(eclogiteCore.intervals[0].deposit == Geo::DepositClass::MagmaticNiCu);
  CHECK(eclogiteCore.intervals[0].depositName == "Magmatic Ni-Cu-PGE");

  // Rare-metal La enrichment -> LCT Rare-Metal Pegmatite
  const auto pegSub = makeSubcell(area, Geo::Mixture(2700.0 * 5000.0 * area, 0.0, 0.0), 101, "La", 3.0);
  const auto pegCore = Geo::SampleCore(pegSub, 5000.0, cat, events, shallowThermal, &petrologyCatalog);
  CHECK(pegCore.intervals[0].deposit == Geo::DepositClass::PegmatiteRareMetal);
  CHECK(pegCore.intervals[0].depositName == "LCT Rare-Metal Pegmatite");
}
