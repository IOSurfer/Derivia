#include "DeriviaCore/World/Planet.hpp"
#include <catch2/catch_test_macros.hpp>
#include <cmath>

using namespace Derivia::World;

TEST_CASE("Longitude wraps and sampling is reproducible")
{
  Planet a(42, 48), b(42, 48), other(43, 48);
  CHECK(&a.At(-1, 0) == &a.At(47, 0));
  CHECK_THROWS(a.At(0, -1));
  CHECK_THROWS(Planet(1, 17));
  CHECK(a.At(0, 0).Present().elevation != other.At(0, 0).Present().elevation);
  for (int i = 0; i < 48; ++i)
  {
    CHECK(a.At(i, 10).Present().elevation == b.At(i, 10).Present().elevation);
    CHECK(a.At(i, 10).humidity == b.At(i, 10).humidity);
  }
}

TEST_CASE("Column history, ocean masks and layer boundaries agree")
{
  Planet p(42, 48);
  int ocean = 0, mineralized = 0, changed = 0;
  for (auto& c : p.Columns())
  {
    CHECK(std::abs(c.normal.norm() - 1) < 1e-10);
    CHECK(c.magnetic.norm() >= 29.999);
    CHECK(c.magnetic.norm() <= 60.001);
    CHECK(std::isfinite(c.temperature));
    CHECK(c.humidity >= 0);
    CHECK(c.humidity <= 1);
    CHECK(c.current.allFinite());
    if (c.Ocean())
      ++ocean;
    else
      CHECK(c.current.isZero());
    CHECK(Sample(c, 0) == (c.Ocean() ? Layer::Water : Layer::Sediment));
    CHECK(Sample(c, 100000) == Layer::Mantle);
    CHECK(c.crust > c.sediment);
    double last = 0;
    for (auto& h : c.history)
    {
      CHECK(h.plate >= 0);
      CHECK(h.plate < p.Plates().size());
      CHECK(h.vein >= last);
      CHECK(h.vein <= 1);
      last = h.vein;
    }
    mineralized += last > 0.15;
    changed += c.history.front().plate != c.Present().plate;
  }
  CHECK(ocean > 0);
  CHECK(ocean < p.Columns().size());
  CHECK(mineralized > 0);
  CHECK(changed > 0);
  CHECK_THROWS(Sample(p.At(0, 0), -1));
}
