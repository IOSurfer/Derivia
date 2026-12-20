#include "DeriviaCore/Math/Spatial/Aabb.hpp"
#include "DeriviaCore/Math/Spatial/Bvh.hpp"
#include "DeriviaCore/Math/Spatial/DynamicBvh.hpp"
#include "DeriviaCore/Math/Spatial/KdTree.hpp"
#include "DeriviaCore/Math/Spatial/SpatialHashGrid.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <random>
#include <set>
#include <vector>

using namespace Derivia::Math::Spatial;

namespace
{
bool IntersectRayAabbExact(const Aabb3& box, const Ray3& ray, double& hitT)
{
  double tn = 0.0, tf = 0.0;
  if (!box.IntersectRay(ray, tn, tf))
    return false;
  hitT = tn;
  return true;
}
} // namespace

TEST_CASE("Bvh binned-SAH queries and front-to-back raycast match brute force")
{
  std::mt19937_64 rng(20261220ULL);
  std::uniform_real_distribution<double> posDist(-100.0, 100.0);
  std::uniform_real_distribution<double> extDist(0.5, 6.0);
  std::uniform_real_distribution<double> dirDist(-1.0, 1.0);

  constexpr int kCount = 500;
  std::vector<BvhPrimitive> prims;
  prims.reserve(kCount);
  for (int i = 0; i < kCount; ++i)
  {
    const Eigen::Vector3d c(posDist(rng), posDist(rng), posDist(rng));
    const Eigen::Vector3d h(extDist(rng), extDist(rng), extDist(rng));
    Aabb3 b;
    b.min = c - h;
    b.max = c + h;
    prims.push_back({ b, c, i });
  }

  Bvh bvh;
  bvh.Build(prims, 4);
  REQUIRE_FALSE(bvh.Empty());
  REQUIRE(bvh.PrimitiveCount() == kCount);

  // AABB overlap parity.
  for (int q = 0; q < 20; ++q)
  {
    const Eigen::Vector3d c(posDist(rng), posDist(rng), posDist(rng));
    const Eigen::Vector3d h(15.0, 15.0, 15.0);
    Aabb3 qb{ c - h, c + h };
    std::set<int> got, expected;
    bvh.QueryAabb(qb,
                  [&](int id)
                  {
                    if (prims[id].bounds.Overlaps(qb))
                      got.insert(id);
                    return true;
                  });
    for (const auto& p : prims)
      if (p.bounds.Overlaps(qb))
        expected.insert(p.id);
    CHECK(got == expected);
  }

  // Sphere overlap parity.
  for (int q = 0; q < 20; ++q)
  {
    const Eigen::Vector3d c(posDist(rng), posDist(rng), posDist(rng));
    constexpr double r = 22.0;
    std::set<int> got, expected;
    bvh.QuerySphere(c,
                    r,
                    [&](int id)
                    {
                      if (prims[id].bounds.OverlapsSphere(c, r * r))
                        got.insert(id);
                      return true;
                    });
    for (const auto& p : prims)
      if (p.bounds.OverlapsSphere(c, r * r))
        expected.insert(p.id);
    CHECK(got == expected);
  }

  // Front-to-back raycast parity.
  for (int q = 0; q < 64; ++q)
  {
    const Eigen::Vector3d o(posDist(rng), posDist(rng), posDist(rng));
    Eigen::Vector3d d(dirDist(rng), dirDist(rng), dirDist(rng));
    if (d.norm() < 1e-3)
      d = Eigen::Vector3d(1.0, 0.0, 0.0);
    d.normalize();
    const Ray3 ray = Ray3::FromOriginDir(o, d, 0.0, 500.0);

    const BvhHit hit = bvh.Raycast(ray, [&](int id, const Ray3& r, double& hitT) { return IntersectRayAabbExact(prims[id].bounds, r, hitT); });

    BvhHit expected{};
    double bestT = ray.tMax;
    for (const auto& p : prims)
    {
      double ht = bestT;
      if (IntersectRayAabbExact(p.bounds, ray, ht) && ht >= ray.tMin && ht < bestT)
      {
        bestT = ht;
        expected.id = p.id;
        expected.t = ht;
      }
    }
    CHECK(hit.id == expected.id);
    if (expected.id >= 0)
      CHECK(hit.t == Catch::Approx(expected.t).margin(1e-9));
  }

  // Nearest-point parity.
  for (int q = 0; q < 20; ++q)
  {
    const Eigen::Vector3d pt(posDist(rng), posDist(rng), posDist(rng));
    const auto [gotId, gotD2] = bvh.Nearest(pt, [&](int id, const Eigen::Vector3d& p) { return prims[id].bounds.DistanceSqToPoint(p); });
    int expId = -1;
    double expD2 = kSpatialInfinity;
    for (const auto& pr : prims)
    {
      const double d2 = pr.bounds.DistanceSqToPoint(pt);
      if (d2 < expD2)
      {
        expD2 = d2;
        expId = pr.id;
      }
    }
    CHECK(gotD2 == Catch::Approx(expD2).margin(1e-9));
    CHECK(gotId >= 0);
    CHECK(expId >= 0);
  }
}

TEST_CASE("DynamicBvh maintains valid balanced tree under insert, move and remove")
{
  std::mt19937_64 rng(777888ULL);
  std::uniform_real_distribution<double> posDist(-80.0, 80.0);
  std::uniform_real_distribution<double> deltaDist(-4.0, 4.0);
  std::uniform_real_distribution<double> dirDist(-1.0, 1.0);

  constexpr int kCount = 300;
  DynamicBvh dbvh(0.5, 2.0);
  struct Body
  {
    int proxy = -1;
    Aabb3 tight;
    bool alive = true;
  };
  std::vector<Body> bodies(kCount);

  for (int i = 0; i < kCount; ++i)
  {
    const Eigen::Vector3d c(posDist(rng), posDist(rng), posDist(rng));
    const Eigen::Vector3d h(1.5, 1.5, 1.5);
    bodies[i].tight = { c - h, c + h };
    bodies[i].proxy = dbvh.Insert(i, bodies[i].tight);
  }
  REQUIRE(dbvh.ProxyCount() == kCount);
  REQUIRE(dbvh.Validate());

  // Tiny jitter inside fat AABB should trigger O(1) no-op (return false).
  const Eigen::Vector3d tiny(0.05, 0.05, 0.05);
  Aabb3 tinyBox{ bodies[0].tight.min + tiny, bodies[0].tight.max + tiny };
  CHECK_FALSE(dbvh.Update(bodies[0].proxy, tinyBox, tiny));

  // Move bodies across 5 cycles and remove a subset.
  for (int step = 0; step < 5; ++step)
  {
    for (int i = 0; i < kCount; ++i)
    {
      if (!bodies[i].alive)
        continue;
      const Eigen::Vector3d d(deltaDist(rng), deltaDist(rng), deltaDist(rng));
      bodies[i].tight.min += d;
      bodies[i].tight.max += d;
      dbvh.Update(bodies[i].proxy, bodies[i].tight, d);
    }
    if (step == 2)
    {
      for (int i = 0; i < kCount; i += 5)
      {
        dbvh.Remove(bodies[i].proxy);
        bodies[i].alive = false;
      }
    }
    REQUIRE(dbvh.Validate());
  }

  // Exact query parity against alive tight boxes.
  for (int q = 0; q < 20; ++q)
  {
    const Eigen::Vector3d c(posDist(rng), posDist(rng), posDist(rng));
    const Eigen::Vector3d h(18.0, 18.0, 18.0);
    Aabb3 qb{ c - h, c + h };
    std::set<int> got, expected;
    dbvh.QueryAabb(qb,
                   [&](int id)
                   {
                     if (bodies[id].tight.Overlaps(qb))
                       got.insert(id);
                     return true;
                   });
    for (int i = 0; i < kCount; ++i)
      if (bodies[i].alive && bodies[i].tight.Overlaps(qb))
        expected.insert(i);
    CHECK(got == expected);
  }

  for (int q = 0; q < 32; ++q)
  {
    const Eigen::Vector3d o(posDist(rng), posDist(rng), posDist(rng));
    Eigen::Vector3d d(dirDist(rng), dirDist(rng), dirDist(rng));
    if (d.norm() < 1e-3)
      d = Eigen::Vector3d(0.0, 1.0, 0.0);
    d.normalize();
    const Ray3 ray = Ray3::FromOriginDir(o, d, 0.0, 400.0);

    const BvhHit hit = dbvh.Raycast(ray, [&](int id, const Ray3& r, double& hitT) { return IntersectRayAabbExact(bodies[id].tight, r, hitT); });
    BvhHit expected{};
    double bestT = ray.tMax;
    for (int i = 0; i < kCount; ++i)
    {
      if (!bodies[i].alive)
        continue;
      double ht = bestT;
      if (IntersectRayAabbExact(bodies[i].tight, ray, ht) && ht >= ray.tMin && ht < bestT)
      {
        bestT = ht;
        expected.id = i;
        expected.t = ht;
      }
    }
    CHECK(hit.id == expected.id);
    if (expected.id >= 0)
      CHECK(hit.t == Catch::Approx(expected.t).margin(1e-9));
  }
}

TEST_CASE("KdTree2 and KdTree3 match brute-force 1-NN, k-NN and radius queries")
{
  std::mt19937_64 rng(991122ULL);
  std::uniform_real_distribution<double> coord(-50.0, 50.0);
  constexpr int kN = 1000;
  constexpr int kQ = 50;
  constexpr int kK = 8;
  constexpr double kRadius = 11.5;

  std::vector<Eigen::Vector2d> pts2(kN);
  std::vector<Eigen::Vector3d> pts3(kN);
  for (int i = 0; i < kN; ++i)
  {
    pts2[i] = Eigen::Vector2d(coord(rng), coord(rng));
    pts3[i] = Eigen::Vector3d(coord(rng), coord(rng), coord(rng));
  }

  KdTree2 tree2;
  tree2.Build(pts2, 10);
  KdTree3 tree3;
  tree3.Build(pts3, 10);

  for (int q = 0; q < kQ; ++q)
  {
    const Eigen::Vector2d q2(coord(rng), coord(rng));
    std::vector<KdNearestResult> brute2;
    brute2.reserve(kN);
    std::set<int> expRad2;
    for (int i = 0; i < kN; ++i)
    {
      const double d2 = (pts2[i] - q2).squaredNorm();
      brute2.push_back({ i, d2 });
      if (d2 <= kRadius * kRadius)
        expRad2.insert(i);
    }
    std::sort(brute2.begin(), brute2.end(), [](const auto& a, const auto& b) { return a.distSq < b.distSq; });

    CHECK(tree2.Nearest(q2).distSq == Catch::Approx(brute2[0].distSq).margin(1e-9));
    const auto knn2 = tree2.KNearest(q2, kK);
    REQUIRE(static_cast<int>(knn2.size()) == kK);
    for (int j = 0; j < kK; ++j)
      CHECK(knn2[j].distSq == Catch::Approx(brute2[j].distSq).margin(1e-9));

    std::set<int> gotRad2;
    tree2.RadiusSearch(q2,
                       kRadius,
                       [&](int idx, double)
                       {
                         gotRad2.insert(idx);
                         return true;
                       });
    CHECK(gotRad2 == expRad2);

    const Eigen::Vector3d q3(coord(rng), coord(rng), coord(rng));
    std::vector<KdNearestResult> brute3;
    brute3.reserve(kN);
    std::set<int> expRad3;
    for (int i = 0; i < kN; ++i)
    {
      const double d2 = (pts3[i] - q3).squaredNorm();
      brute3.push_back({ i, d2 });
      if (d2 <= kRadius * kRadius)
        expRad3.insert(i);
    }
    std::sort(brute3.begin(), brute3.end(), [](const auto& a, const auto& b) { return a.distSq < b.distSq; });

    CHECK(tree3.Nearest(q3).distSq == Catch::Approx(brute3[0].distSq).margin(1e-9));
    const auto knn3 = tree3.KNearest(q3, kK);
    REQUIRE(static_cast<int>(knn3.size()) == kK);
    for (int j = 0; j < kK; ++j)
      CHECK(knn3[j].distSq == Catch::Approx(brute3[j].distSq).margin(1e-9));

    std::set<int> gotRad3;
    tree3.RadiusSearch(q3,
                       kRadius,
                       [&](int idx, double)
                       {
                         gotRad3.insert(idx);
                         return true;
                       });
    CHECK(gotRad3 == expRad3);
  }
}

TEST_CASE("CompactHashGrid2/3 and DynamicHashGrid2 match brute-force radius and clearance queries")
{
  std::mt19937_64 rng(445566ULL);
  std::uniform_real_distribution<double> coord(0.0, 128.0);
  std::uniform_real_distribution<double> radDist(1.5, 9.0);
  constexpr int kN = 800;
  constexpr double kCell = 8.0;
  constexpr double kQueryR = 13.5;

  std::vector<Eigen::Vector2d> pts2(kN);
  std::vector<Eigen::Vector3d> pts3(kN);
  for (int i = 0; i < kN; ++i)
  {
    pts2[i] = Eigen::Vector2d(coord(rng), coord(rng));
    pts3[i] = Eigen::Vector3d(coord(rng), coord(rng), coord(rng));
  }

  CompactHashGrid2 hg2;
  hg2.Build(pts2, kCell);
  CompactHashGrid3 hg3;
  hg3.Build(pts3, kCell);

  for (int q = 0; q < 25; ++q)
  {
    const Eigen::Vector2d q2(coord(rng), coord(rng));
    std::set<int> got2, exp2;
    hg2.QueryRadius(q2,
                    kQueryR,
                    [&](int idx, double)
                    {
                      const auto ins = got2.insert(idx);
                      CHECK(ins.second); // Must never emit duplicate indices even on hash collisions.
                      return true;
                    });
    for (int i = 0; i < kN; ++i)
      if ((pts2[i] - q2).squaredNorm() <= kQueryR * kQueryR)
        exp2.insert(i);
    CHECK(got2 == exp2);

    const Eigen::Vector3d q3(coord(rng), coord(rng), coord(rng));
    std::set<int> got3, exp3;
    hg3.QueryRadius(q3,
                    kQueryR,
                    [&](int idx, double)
                    {
                      const auto ins = got3.insert(idx);
                      CHECK(ins.second);
                      return true;
                    });
    for (int i = 0; i < kN; ++i)
      if ((pts3[i] - q3).squaredNorm() <= kQueryR * kQueryR)
        exp3.insert(i);
    CHECK(got3 == exp3);
  }

  // Variable-radius DynamicHashGrid2 self-thinning parity.
  DynamicHashGrid2 dyn;
  dyn.Reset(0.0, 0.0, 128.0, 8.0);
  struct Item
  {
    double x, z, r;
  };
  std::vector<Item> accepted;
  for (int i = 0; i < 400; ++i)
  {
    const double x = coord(rng);
    const double z = coord(rng);
    const double r = radDist(rng);
    bool bruteConflict = false;
    for (const auto& a : accepted)
    {
      if (std::hypot(x - a.x, z - a.z) < 0.5 * (r + a.r))
      {
        bruteConflict = true;
        break;
      }
    }
    const bool gridConflict = dyn.HasConflict(x, z, r, 0.5);
    CHECK(gridConflict == bruteConflict);
    if (!gridConflict)
    {
      dyn.Insert(x, z, r, static_cast<int>(accepted.size()));
      accepted.push_back({ x, z, r });
    }
  }
  CHECK(dyn.EntryCount() == static_cast<int>(accepted.size()));
}
