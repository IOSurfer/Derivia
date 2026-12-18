#include "Sphere.hpp"
#include <Eigen/Geometry>
#include <unsupported/Eigen/AutoDiff>
#include <numbers>
#include <stdexcept>
#include <algorithm>

namespace Derivia::Math
{
using std::numbers::pi;
EqualAreaGrid::EqualAreaGrid(int rings)
  : rings(rings)
{
  if (rings < 2 || rings > 4096)
    throw std::invalid_argument("Invalid ring count");
}
double EqualAreaGrid::Area(double r) const
{
  if (!(r > 0 && std::isfinite(r)))
    throw std::invalid_argument("Invalid radius");
  return 4 * pi * r * r / Size();
}
Vec EqualAreaGrid::Center(int i) const
{
  if (i < 0 || i >= Size())
    throw std::out_of_range("Cell index");
  int w = 2 * rings;
  double z = 1 - 2 * (i / w + 0.5) / rings;
  double lon = 2 * pi * ((i % w + 0.5) / w - 0.5);
  double r = std::sqrt(1 - z * z);
  return { r * std::cos(lon), r * std::sin(lon), z };
}
int EqualAreaGrid::Locate(Vec p) const
{
  double length = p.stableNorm();
  if (!(length > 0 && std::isfinite(length)))
    throw std::invalid_argument("Invalid direction");
  int x = int((std::atan2(p.y(), p.x()) / pi + 1) * rings) % (2 * rings);
  int y = std::clamp(int((1 - p.z() / length) * rings / 2), 0, rings - 1);
  return y * 2 * rings + x;
}
std::vector<int> EqualAreaGrid::Neighbors(int i) const
{
  if (i < 0 || i >= Size())
    throw std::out_of_range("Cell index");
  int w = 2 * rings, x = i % w;
  std::vector<int> result{ i - x + (x + w - 1) % w, i - x + (x + 1) % w };
  if (i >= w)
    result.push_back(i - w);
  if (i + w < Size())
    result.push_back(i + w);
  return result;
}

Vec Rotate(Vec p, Vec omega, double dt)
{
  if (!p.allFinite() || !omega.allFinite() || !std::isfinite(dt))
    throw std::invalid_argument("Invalid rotation");
  double speed = omega.norm();
  if (speed == 0)
    return p;
  return Eigen::AngleAxisd(speed * dt, omega / speed) * p;
}

namespace
{
template <class Scalar>
Scalar Potential(Scalar x, Scalar y, Scalar z, std::span<const Harmonic> coefficients)
{
  using std::sqrt;
  Scalar r2 = x * x + y * y + z * z;
  Scalar inverse = 1.0 / sqrt(r2);
  Scalar potential(0.);
  constexpr int maxDegree = 13;
  Scalar c[maxDegree + 1][maxDegree + 1], s[maxDegree + 1][maxDegree + 1], radial[maxDegree + 1];
  c[0][0] = 1.;
  s[0][0] = 0.;
  radial[0] = inverse;
  // Cartesian solid harmonics avoid a longitude singularity at either pole.
  for (int n = 1; n <= maxDegree; ++n)
  {
    radial[n] = radial[n - 1] / r2;
    c[n][n] = (2 * n - 1) * (x * c[n - 1][n - 1] - y * s[n - 1][n - 1]);
    s[n][n] = (2 * n - 1) * (x * s[n - 1][n - 1] + y * c[n - 1][n - 1]);
    for (int m = 0; m < n; ++m)
    {
      for (auto* table : { c, s })
      {
        Scalar v = (2 * n - 1) * z * table[n - 1][m];
        if (m < n - 1)
          v -= (n + m - 1) * r2 * table[n - 2][m];
        table[n][m] = v / (n - m);
      }
    }
  }
  for (auto [n, m, g, h] : coefficients)
  {
    if (n < 1 || n > maxDegree || m < 0 || m > n || !std::isfinite(g) || !std::isfinite(h))
      throw std::invalid_argument("Invalid harmonic");
    double schmidt = m == 0 ? 1 : std::sqrt(2 * std::tgamma(n - m + 1.) / std::tgamma(n + m + 1.));
    potential += schmidt * radial[n] * (g * c[n][m] + h * s[n][m]);
  }
  return potential;
}
} // namespace
Eigen::Vector2d SphericalHarmonic(Vec p, int n, int m)
{
  if (!p.allFinite() || p.norm() < 1e-12)
    throw std::invalid_argument("Invalid direction");
  p.normalize();
  Harmonic c{ n, m, 1, 0 }, s{ n, m, 0, 1 };
  return { Potential(p.x(), p.y(), p.z(), std::span(&c, 1)), Potential(p.x(), p.y(), p.z(), std::span(&s, 1)) };
}
Vec InternalField(Vec p, std::span<const Harmonic> coefficients)
{
  using Scalar = Eigen::AutoDiffScalar<Vec>;
  if (!p.allFinite() || p.norm() < 1e-6)
    throw std::invalid_argument("Invalid field position");
  return -Potential(Scalar(p.x(), 3, 0), Scalar(p.y(), 3, 1), Scalar(p.z(), 3, 2), coefficients).derivatives();
}
} // namespace Derivia::Math
