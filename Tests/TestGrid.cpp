#include "DeriviaCore/Math/Sphere/Remap.hpp"
#include "DeriviaCore/Math/Sphere/Grid.hpp"
#include <catch2/catch_test_macros.hpp>
#include <algorithm>
#include <cmath>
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
