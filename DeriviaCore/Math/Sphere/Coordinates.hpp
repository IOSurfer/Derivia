#pragma once
#include "Sphere.hpp"

namespace Derivia::Math
{
/// East longitude, north latitude (degrees), positive geocentric radius.
struct Geographic
{
  double longitudeDeg, latitudeDeg, radius = 1;
};
/// Physics convention. Colatitude is measured from +Z, azimuth east from +X.
struct Spherical
{
  double radius, colatitudeRad, azimuthRad;
};
Vec ToCartesian(Geographic point);
Vec ToCartesian(Spherical point);
Geographic ToGeographic(Vec point);
Spherical ToSpherical(Vec point);
Geographic ToGeographic(Spherical point);
Spherical ToSpherical(Geographic point);

/// Column-major 3 x N. Each column follows the corresponding scalar argument order.
using Vertices = Eigen::Matrix<double, 3, Eigen::Dynamic>;
using VertexView = Eigen::Ref<const Vertices>;
Vertices GeographicToCartesian(VertexView points);
Vertices SphericalToCartesian(VertexView points);
Vertices CartesianToGeographic(VertexView points);
Vertices CartesianToSpherical(VertexView points);
/// Apply one Euler rotation to all columns without changing their radii.
Vertices RotateBatch(VertexView points, Vec angularVelocity, double dt);
} // namespace Derivia::Math
