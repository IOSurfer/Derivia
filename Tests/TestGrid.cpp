#include "DeriviaCore/Math/Sphere/Remap.hpp"
#include "DeriviaCore/Math/Sphere/Grid.hpp"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <numbers>
#include <numeric>
#include <set>

using namespace Derivia::Math;
TEST_CASE("Icosphere dual partitions the sphere and has one edge per adjacent pair")
{
  CHECK_THROWS(Icosphere(-1));
  CHECK_THROWS(Icosphere(8));
  for (int level : { 0, 1, 2, 4 })
  {
    Icosphere g(level);
    CHECK_THROWS(g.Locate(Vec::Zero()));
    CHECK_THROWS(g.CellArea(0, -1));
    REQUIRE(g.Size() == 10 * (1 << (2 * level)) + 2);
    REQUIRE(g.Edges().size() == 3 * g.Size() - 6);
    int pentagons = 0;
    double area = 0;
    std::set<std::pair<int, int>> adjacency;
    for (int i = 0; i < g.Size(); ++i)
    {
      REQUIRE(g.Locate(g.Center(i)) == i);
      REQUIRE(g.SolidAngle(i) > 0);
      area += g.CellArea(i, 2);
      auto n = g.Neighbors(i);
      if (n.size() == 5)
        ++pentagons;
      else
        REQUIRE(n.size() == 6);
      for (int j : n)
        REQUIRE(adjacency.emplace(i, j).second);
    }
    CHECK(pentagons == 12);
    CHECK(std::abs(area - 16 * std::numbers::pi) < 1e-10);
    for (auto& e : g.Edges())
    {
      REQUIRE(adjacency.erase({ e.a, e.b }) == 1);
      REQUIRE(adjacency.erase({ e.b, e.a }) == 1);
      REQUIRE(e.width > 0);
      REQUIRE(e.distance > 0);
      for (auto p : { e.start, e.end })
      {
        REQUIRE(std::abs(p.norm() - 1) < 1e-12);
        REQUIRE(std::abs(p.dot(g.Center(e.a) - g.Center(e.b))) < 1e-12);
      }
    }
    REQUIRE(adjacency.empty());
    for (int j = 1; j <= 100; ++j)
    {
      Vec p(std::cos(j * 2.), std::sin(j * 3.), std::cos(j * 4.));
      double best = p.dot(g.Center(g.Locate(p)));
      for (int i = 0; i < g.Size(); ++i)
        if (p.dot(g.Center(i)) > best + 1e-13)
          FAIL("Missed nearest site");
    }
  }
}

TEST_CASE("Shared edge flux cancels globally and dissipates scalar variance")
{
  Icosphere g(3);
  std::vector<double> field(g.Size(), 4);
  auto rates = DiffusiveFlux(g, field, 1);
  CHECK(std::ranges::all_of(rates, [](double x) { return x == 0; }));
  rates[0] = 5;
  auto single = NetInflow(g, rates);
  CHECK(single[g.Edges()[0].a] == -5);
  CHECK(single[g.Edges()[0].b] == 5);
  for (int i = 0; i < g.Size(); ++i)
    field[i] = g.Center(i).z();
  rates = DiffusiveFlux(g, field, 1);
  auto change = NetInflow(g, rates);
  double work = 0, loss = 0, error = 0;
  for (int i = 0; i < g.Size(); ++i)
  {
    work += field[i] * change[i];
    error += std::abs(change[i] + 2 * field[i] * g.SolidAngle(i));
  }
  for (auto& e : g.Edges())
    loss += std::pow(field[e.a] - field[e.b], 2) * e.width / e.distance;
  CHECK(work < 0);
  CHECK(std::abs(work + loss) < 1e-11);
  CHECK(std::abs(std::accumulate(change.begin(), change.end(), 0.)) < 1e-12);
  CHECK(error < 0.2);
  CHECK_THROWS(DiffusiveFlux(g, field, -1));
  CHECK_THROWS(NetInflow(g, field));
}

TEST_CASE("Hemisphere overlaps split ties and close at the poles")
{
  Icosphere grid(2);
  std::vector<Vec> sites{ Vec::UnitZ(), Vec::UnitZ(), -Vec::UnitZ() };
  auto weights = ConservativeRemap(grid, sites);
  double areas[3]{};
  for (auto& row : weights)
    for (auto& link : row)
      areas[link.source] += link.steradians;
  CHECK(std::abs(areas[0] - std::numbers::pi) < 1e-11);
  CHECK(areas[0] == areas[1]);
  CHECK(std::abs(areas[2] - 2 * std::numbers::pi) < 1e-11);
  sites[0] = Vec::Zero();
  CHECK_THROWS(ConservativeRemap(grid, sites));
}

TEST_CASE("Local tangent frames are right-handed at poles and mid-latitudes")
{
  for (const Vec& dir : std::array<Vec, 4>{ Vec::UnitZ(), -Vec::UnitZ(), Vec::UnitX(), Vec(1, 2, -0.5).normalized() })
  {
    TangentFrame frame = LocalFrame(dir);
    CHECK(std::abs(frame.east.norm() - 1) < 1e-12);
    CHECK(std::abs(frame.north.norm() - 1) < 1e-12);
    CHECK(std::abs(frame.up.norm() - 1) < 1e-12);
    CHECK(std::abs(frame.east.dot(frame.north)) < 1e-12);
    CHECK(frame.east.cross(frame.north).isApprox(frame.up, 1e-12));
    CHECK(TangentOffset(frame, frame.up, 6371000.0).isApprox(Eigen::Vector2d::Zero(), 1e-12));
    Vec eastStep = (frame.up + 0.05 * frame.east + 0.03 * frame.north).normalized();
    auto xy = TangentOffset(frame, eastStep, 100.0);
    CHECK(std::abs(xy.x() - 5.0) < 1e-11);
    CHECK(std::abs(xy.y() - 3.0) < 1e-11);
  }
  auto eq = LocalFrame(Vec::UnitX());
  CHECK(eq.east.isApprox(Vec::UnitY(), 1e-12));
  CHECK(eq.north.isApprox(Vec::UnitZ(), 1e-12));
  CHECK_THROWS(LocalFrame(Vec::Zero()));
  CHECK_THROWS(TangentOffset(eq, -Vec::UnitX(), 1.0));
  CHECK_THROWS(TangentOffset(eq, Vec::UnitX(), 0.0));
}

TEST_CASE("Subcell partition conserves cell area and source overlap weights")
{
  Icosphere grid(2);
  std::vector<Vec> sites{ Vec::UnitZ(), Vec::UnitZ(), -Vec::UnitZ(), Vec(1, 1, 0.2).normalized() };
  auto remap = ConservativeRemap(grid, sites);
  auto polygons = CellPolygons(grid);
  REQUIRE(static_cast<int>(polygons.size()) == grid.Size());

  for (int cell = 0; cell < grid.Size(); ++cell)
  {
    auto single = SubdivideCell(grid, cell, 1, sites, remap[cell]);
    REQUIRE(single.size() == 1);
    CHECK(std::abs(single[0].solidAngle - grid.SolidAngle(cell)) < 1e-11);
    REQUIRE(single[0].overlaps.size() == remap[cell].size());
    for (size_t k = 0; k < remap[cell].size(); ++k)
    {
      CHECK(single[0].overlaps[k].source == remap[cell][k].source);
      CHECK(std::abs(single[0].overlaps[k].fraction - remap[cell][k].fraction) < 1e-12);
    }

    auto patches = SubdivideCell(polygons[cell], grid.Center(cell), grid.SolidAngle(cell), 4, sites, remap[cell]);
    REQUIRE(patches.size() >= 4);
    double totalArea = 0;
    std::map<int, double> steradianSum, fractionSum;
    for (const auto& patch : patches)
    {
      totalArea += patch.solidAngle;
      CHECK(patch.solidAngle > 0);
      CHECK(patch.boundary.size() >= 3);
      CHECK(grid.Locate(patch.center) == cell);
      for (const auto& ov : patch.overlaps)
      {
        steradianSum[ov.source] += ov.steradians;
        fractionSum[ov.source] += ov.fraction;
      }
    }
    CHECK(std::abs(totalArea - grid.SolidAngle(cell)) < 1e-11);
    for (const auto& expected : remap[cell])
    {
      CHECK(std::abs(steradianSum[expected.source] - expected.steradians) < 1e-11);
      CHECK(std::abs(fractionSum[expected.source] - expected.fraction) < 1e-12);
    }
  }

  CHECK_THROWS(SubdivideCell(grid, -1, 4, sites, remap[0]));
  CHECK_THROWS(SubdivideCell(grid, grid.Size(), 4, sites, remap[0]));
  CHECK_THROWS(SubdivideCell(grid, 0, 0, sites, remap[0]));
  CHECK_THROWS(SubdivideCell(grid, 0, 33, sites, remap[0]));
}
