#include "DeriviaCore/Math/Noise.hpp"
#include <catch2/catch_test_macros.hpp>
#include <cmath>

using namespace Derivia;

TEST_CASE("2D and 3D procedural noise bases are deterministic and bounded")
{
  CHECK(Math::Value2D(1.37, -2.41, 42) == Math::Value2D(1.37, -2.41, 42));
  CHECK(Math::Perlin2D(1.37, -2.41, 42) == Math::Perlin2D(1.37, -2.41, 42));
  CHECK(Math::Simplex2D(1.37, -2.41, 42) == Math::Simplex2D(1.37, -2.41, 42));
  CHECK(Math::Perlin3D({ 0.4, -1.7, 2.3 }, 99) == Math::Perlin3D({ 0.4, -1.7, 2.3 }, 99));
  CHECK(Math::Simplex3D({ 0.4, -1.7, 2.3 }, 99) == Math::Simplex3D({ 0.4, -1.7, 2.3 }, 99));
  CHECK(Math::Perlin3D({ 0.4, -1.7, 2.3 }, 99) != Math::Perlin3D({ 0.4, -1.7, 2.3 }, 100));

  for (int i = -40; i <= 40; ++i)
  {
    const double x = i * 0.27 - 3.1;
    const double y = i * 0.19 + 1.7;
    const Eigen::Vector3d p(x, y, i * 0.23 - 0.5);

    const double v2 = Math::Value2D(x, y, 7);
    const double v3 = Math::Value3D(p, 7);
    const double p2 = Math::Perlin2D(x, y, 7);
    const double p3 = Math::Perlin3D(p, 7);
    const double s2 = Math::Simplex2D(x, y, 7);
    const double s3 = Math::Simplex3D(p, 7);
    CHECK(v2 >= -1.0);
    CHECK(v2 <= 1.0);
    CHECK(v3 >= -1.0);
    CHECK(v3 <= 1.0);
    CHECK(p2 >= -1.0);
    CHECK(p2 <= 1.0);
    CHECK(p3 >= -1.0);
    CHECK(p3 <= 1.0);
    CHECK(s2 >= -1.0);
    CHECK(s2 <= 1.0);
    CHECK(s3 >= -1.0);
    CHECK(s3 <= 1.0);

    const auto w2 = Math::Worley2D(x, y, 7);
    const auto w3 = Math::Worley3D(p, 7);
    CHECK(w2.f1 >= 0.0);
    CHECK(w2.f2 >= w2.f1);
    CHECK(std::abs(w2.edge - (w2.f2 - w2.f1)) < 1e-12);
    CHECK(w3.f1 >= 0.0);
    CHECK(w3.f2 >= w3.f1);
    CHECK(std::abs(w3.edge - (w3.f2 - w3.f1)) < 1e-12);

    const Math::FractalParameters fp{ .octaves = 4, .frequency = 1.2, .lacunarity = 2.1, .gain = 0.5 };
    CHECK(std::abs(Math::Fbm2D(x, y, 7, fp)) <= 1.0);
    CHECK(std::abs(Math::Fbm3D(p, 7, fp)) <= 1.0);
    const double r2 = Math::Ridged2D(x, y, 7, fp);
    const double r3 = Math::Ridged3D(p, 7, fp);
    const double b2 = Math::Billow2D(x, y, 7, fp);
    const double b3 = Math::Billow3D(p, 7, fp);
    CHECK(r2 >= 0.0);
    CHECK(r2 <= 1.0);
    CHECK(r3 >= 0.0);
    CHECK(r3 <= 1.0);
    CHECK(b2 >= 0.0);
    CHECK(b2 <= 1.0);
    CHECK(b3 >= 0.0);
    CHECK(b3 <= 1.0);
  }
}

TEST_CASE("Analytical Perlin gradients and curl fields satisfy calculus identities")
{
  const double h = 1.0e-5;
  const double px = 1.37, py = -2.14, pz = 0.83;

  const auto s2 = Math::Perlin2DGrad(px, py, 17);
  const double numDx2 = (Math::Perlin2D(px + h, py, 17) - Math::Perlin2D(px - h, py, 17)) / (2.0 * h);
  const double numDy2 = (Math::Perlin2D(px, py + h, 17) - Math::Perlin2D(px, py - h, 17)) / (2.0 * h);
  CHECK(std::abs(s2.dx - numDx2) < 1.0e-5);
  CHECK(std::abs(s2.dy - numDy2) < 1.0e-5);

  const Eigen::Vector3d p(px, py, pz);
  const auto s3 = Math::Perlin3DGrad(p, 17);
  const double numDx3 = (Math::Perlin3D(p + Eigen::Vector3d(h, 0, 0), 17) - Math::Perlin3D(p - Eigen::Vector3d(h, 0, 0), 17)) / (2.0 * h);
  const double numDy3 = (Math::Perlin3D(p + Eigen::Vector3d(0, h, 0), 17) - Math::Perlin3D(p - Eigen::Vector3d(0, h, 0), 17)) / (2.0 * h);
  const double numDz3 = (Math::Perlin3D(p + Eigen::Vector3d(0, 0, h), 17) - Math::Perlin3D(p - Eigen::Vector3d(0, 0, h), 17)) / (2.0 * h);
  CHECK(std::abs(s3.gradient.x() - numDx3) < 1.0e-5);
  CHECK(std::abs(s3.gradient.y() - numDy3) < 1.0e-5);
  CHECK(std::abs(s3.gradient.z() - numDz3) < 1.0e-5);

  const auto c2x1 = Math::Curl2D(px + h, py, 21, 1.4);
  const auto c2x0 = Math::Curl2D(px - h, py, 21, 1.4);
  const auto c2y1 = Math::Curl2D(px, py + h, 21, 1.4);
  const auto c2y0 = Math::Curl2D(px, py - h, 21, 1.4);
  const double div2 = (c2x1.x() - c2x0.x()) / (2.0 * h) + (c2y1.y() - c2y0.y()) / (2.0 * h);
  CHECK(std::abs(div2) < 1.0e-4);

  const auto c3x1 = Math::Curl3D(p + Eigen::Vector3d(h, 0, 0), 21, 1.4);
  const auto c3x0 = Math::Curl3D(p - Eigen::Vector3d(h, 0, 0), 21, 1.4);
  const auto c3y1 = Math::Curl3D(p + Eigen::Vector3d(0, h, 0), 21, 1.4);
  const auto c3y0 = Math::Curl3D(p - Eigen::Vector3d(0, h, 0), 21, 1.4);
  const auto c3z1 = Math::Curl3D(p + Eigen::Vector3d(0, 0, h), 21, 1.4);
  const auto c3z0 = Math::Curl3D(p - Eigen::Vector3d(0, 0, h), 21, 1.4);
  const double div3 = (c3x1.x() - c3x0.x()) / (2.0 * h) + (c3y1.y() - c3y0.y()) / (2.0 * h) + (c3z1.z() - c3z0.z()) / (2.0 * h);
  CHECK(std::abs(div3) < 1.0e-4);

  const auto warped = Math::DomainWarp2D(px, py, 0.35, 7);
  CHECK(warped != Eigen::Vector2d(px, py));
  const auto warped3 = Math::DomainWarp3D(p, 0.35, 7);
  CHECK(warped3 != p);

  Math::FractalParameters bad;
  bad.octaves = 0;
  CHECK_THROWS(Math::Fbm2D(px, py, 0, bad));
  CHECK_THROWS(Math::Worley2D(px, py, 0, 1.5));
  CHECK_THROWS(Math::Curl3D(p, 0, 0.0));
}
