#include "DeriviaCore/Geoscience/Chunks.hpp"
#include "DeriviaCore/Runtime/Session.hpp"
#include <catch2/catch_test_macros.hpp>
#include <fstream>
#include <numbers>
#include <algorithm>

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
