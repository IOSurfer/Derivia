#include "DeriviaCore/Math/Calculus.hpp"
#include <catch2/catch_test_macros.hpp>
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
