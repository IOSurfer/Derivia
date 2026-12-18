#include "Coordinates.hpp"
#include <Eigen/Geometry>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace Derivia::Math
{
namespace
{
constexpr double pi = std::numbers::pi;
constexpr double rad = pi / 180;
double Wrap(double angle, double half)
{
  double result = std::remainder(angle, 2 * half);
  return result == half ? -half : result;
}
void Check(double radius, double angle, double low, double high, double longitude)
{
  if (!(radius > 0 && std::isfinite(radius) && angle >= low && angle <= high && std::isfinite(longitude)))
    throw std::invalid_argument("Invalid spherical coordinates");
}

Eigen::Matrix3d Rotation(Vec omega, double dt)
{
  double speed = omega.norm();
  if (!std::isfinite(speed) || !std::isfinite(dt) || !std::isfinite(speed * dt))
    throw std::invalid_argument("Invalid rotation");
  if (!speed)
    return Eigen::Matrix3d::Identity();
  return Eigen::AngleAxisd(speed * dt, omega / speed).toRotationMatrix();
}
} // namespace

Spherical ToSpherical(Geographic p)
{
  Check(p.radius, p.latitudeDeg, -90, 90, p.longitudeDeg);
  return { p.radius, (90 - p.latitudeDeg) * rad, std::abs(p.latitudeDeg) == 90 ? 0 : Wrap(p.longitudeDeg, 180) * rad };
}
Geographic ToGeographic(Spherical p)
{
  Check(p.radius, p.colatitudeRad, 0, pi, p.azimuthRad);
  return { p.colatitudeRad == 0 || p.colatitudeRad == pi ? 0 : Wrap(p.azimuthRad, pi) / rad, 90 - p.colatitudeRad / rad, p.radius };
}
Spherical ToSpherical(Vec point)
{
  double r = point.stableNorm();
  if (!(r > 0 && std::isfinite(r)))
    throw std::invalid_argument("Expected a finite nonzero position");
  double xy = std::hypot(point.x(), point.y());
  return { r, std::atan2(xy, point.z()), xy == 0 ? 0 : Wrap(std::atan2(point.y(), point.x()), pi) };
}
Geographic ToGeographic(Vec p)
{
  return ToGeographic(ToSpherical(p));
}
Vec ToCartesian(Spherical p)
{
  Check(p.radius, p.colatitudeRad, 0, pi, p.azimuthRad);
  double xy = p.colatitudeRad == pi ? 0 : p.radius * std::sin(p.colatitudeRad);
  double lon = Wrap(p.azimuthRad, pi);
  return { xy * std::cos(lon), xy * std::sin(lon), p.radius * std::cos(p.colatitudeRad) };
}
Vec ToCartesian(Geographic p)
{
  return ToCartesian(ToSpherical(p));
}

Vertices SphericalToCartesian(VertexView p)
{
  if (!p.allFinite() || (p.row(0).array() <= 0).any() || (p.row(1).array() < 0).any() || (p.row(1).array() > pi).any())
    throw std::invalid_argument("Invalid spherical batch");
  Vertices result(3, p.cols());
  Eigen::Array<double, 1, Eigen::Dynamic> lon = p.row(2).unaryExpr([](double a) { return Wrap(a, pi); });
  Eigen::Array<double, 1, Eigen::Dynamic> xy = (p.row(1).array() == pi).select(0., p.row(0).array() * p.row(1).array().sin());
  result.row(0) = xy * lon.cos();
  result.row(1) = xy * lon.sin();
  result.row(2) = p.row(0).array() * p.row(1).array().cos();
  return result;
}
Vertices GeographicToCartesian(VertexView p)
{
  if ((p.row(1).array().abs() > 90).any())
    throw std::invalid_argument("Invalid geographic latitude");
  Vertices spherical(3, p.cols());
  spherical.row(0) = p.row(2);
  spherical.row(1) = (90 - p.row(1).array()) * rad;
  spherical.row(2) = p.row(0).unaryExpr([](double lon) { return Wrap(lon, 180) * rad; });
  return SphericalToCartesian(spherical);
}
Vertices CartesianToSpherical(VertexView p)
{
  if (!p.allFinite())
    throw std::invalid_argument("Invalid position matrix");
  Vertices result(3, p.cols());
  auto xy = p.row(0).binaryExpr(p.row(1), [](double x, double y) { return std::hypot(x, y); }).eval();
  result.row(0) = xy.binaryExpr(p.row(2), [](double a, double z) { return std::hypot(a, z); });
  if (!result.row(0).allFinite() || (result.row(0).array() == 0).any())
    throw std::invalid_argument("Invalid radius");
  result.row(1) = xy.binaryExpr(p.row(2), [](double a, double z) { return std::atan2(a, z); });
  result.row(2) = p.row(0).binaryExpr(p.row(1), [](double x, double y) { return x == 0 && y == 0 ? 0 : Wrap(std::atan2(y, x), pi); });
  return result;
}
Vertices CartesianToGeographic(VertexView p)
{
  Vertices spherical = CartesianToSpherical(p);
  Vertices result(3, p.cols());
  result.row(0) = spherical.row(2) / rad;
  result.row(1) = 90 - spherical.row(1).array() / rad;
  result.row(2) = spherical.row(0);
  return result;
}
Vec Rotate(Vec p, Vec omega, double dt)
{
  if (!p.allFinite())
    throw std::invalid_argument("Invalid position");
  return Rotation(omega, dt) * p;
}
Vertices RotateBatch(VertexView p, Vec omega, double dt)
{
  if (!p.allFinite())
    throw std::invalid_argument("Invalid positions");
  return Rotation(omega, dt) * p;
}
} // namespace Derivia::Math
