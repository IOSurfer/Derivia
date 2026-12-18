#include "DeriviaCore/Math/Sphere/Coordinates.hpp"
#include "DeriviaCore/Math/Calculus.hpp"
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <numbers>

using namespace Derivia::Math;
TEST_CASE("Least squares and Cartesian derivatives use consistent coordinate conventions")
{
  Eigen::Matrix<double, 3, 2> a;
  a << 1, 0, 1, 1, 1, 2;
  CHECK(LeastSquares(a, Vec(1, 3, 5)).isApprox(Eigen::Vector2d(1, 2)));
  CHECK_THROWS(LeastSquares(Eigen::Matrix2d::Zero(), Eigen::Vector2d::Zero()));
  Eigen::Matrix3d j;
  j << 0, -2, 0, 2, 0, 0, 0, 0, 3;
  CHECK(Divergence(j) == 3);
  CHECK(Curl(j) == Vec(0, 0, 4));
  CHECK(Laplacian(2 * Eigen::Matrix3d::Identity()) == 6);
  CHECK(MaterialDerivative(1, { 0, 2, 1 }, { 1, 2, 3 }) == 8);
  CHECK(std::abs(Geodesic(Vec::UnitX(), -Vec::UnitX(), 2) - 2 * std::numbers::pi) < 1e-12);
}

TEST_CASE("Spherical forms reproduce the degree-one Laplace-Beltrami eigenvalue")
{
  double c = std::sqrt(0.5);
  auto s = Surface::At({ 0, c, 0 }, { -c, 0, c }, { -c, 0, 0 }, { 0, -c, 0 }, { -c, 0, -c });
  CHECK(std::abs(s.metric(0, 0) - 0.5) < 1e-12);
  CHECK(s.second.isApprox(-s.metric));
  CHECK(std::abs(s.christoffel[1](0, 0) - 0.5) < 1e-12);
  Eigen::Matrix2d h = Eigen::Matrix2d::Zero();
  h(1, 1) = -c;
  CHECK(std::abs(s.LaplaceBeltrami({ 0, c }, h) + 2 * c) < 1e-12);
  CHECK(SphericalHarmonic({ c, 0, c }, 1, 0).isApprox(Eigen::Vector2d(c, 0)));
  CHECK_THROWS(Surface::At(Vec::UnitX(), Vec::UnitX(), Vec::Zero(), Vec::Zero(), Vec::Zero()));
}

TEST_CASE("Geographic and spherical coordinates share a canonical seam and poles")
{
  CHECK(ToCartesian(Geographic{ 90, 0, 2 }).isApprox(2 * Vec::UnitY()));
  CHECK(ToCartesian(Geographic{ -120, -90, 3 }) == -3 * Vec::UnitZ());
  CHECK(ToGeographic(Vec(-1, 0, 0)).longitudeDeg == -180);
  CHECK(ToGeographic(Vec(0, 0, 3)).longitudeDeg == 0);
  CHECK(ToSpherical(Geographic{ 450, 0 }).azimuthRad == std::numbers::pi / 2);
  CHECK_THROWS(ToSpherical(Vec::Zero()));
  CHECK_THROWS(ToCartesian(Geographic{ 10, 91 }));
  CHECK_THROWS(ToCartesian(Spherical{ -1, 0, 0 }));
}

TEST_CASE("Batch coordinates and rotations agree with scalar evaluations")
{
  Vertices geo(3, 4096);
  for (int i = 0; i < geo.cols(); ++i)
    geo.col(i) = Vec(i * 0.3 - 540, i % 181 - 90, 1 + i % 6371);
  const auto points = GeographicToCartesian(geo);
  const auto spherical = CartesianToSpherical(points);
  const auto roundTrip = CartesianToGeographic(points);
  CHECK(GeographicToCartesian(roundTrip).isApprox(points));
  CHECK(SphericalToCartesian(spherical).isApprox(points));
  const Vec omega(.1, -.2, .3);
  const auto rotated = RotateBatch(points, omega, 1.4);
  for (int i = 0; i < geo.cols(); ++i)
  {
    REQUIRE(points.col(i).isApprox(ToCartesian(Geographic{ geo(0, i), geo(1, i), geo(2, i) })));
    REQUIRE(rotated.col(i).isApprox(Rotate(points.col(i), omega, 1.4)));
    REQUIRE(std::abs(roundTrip(0, i) - ToGeographic(Vec(points.col(i))).longitudeDeg) < 1e-10);
  }
  CHECK(CartesianToGeographic(Vertices(3, 0)).cols() == 0);
  CHECK_THROWS(CartesianToGeographic(Vertices::Zero(3, 1)));
  geo(1, 0) = std::nextafter(-90., -91.);
  CHECK_THROWS(GeographicToCartesian(geo));
}
