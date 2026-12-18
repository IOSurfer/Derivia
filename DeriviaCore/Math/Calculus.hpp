#pragma once
#include "Sphere/Sphere.hpp"
#include <array>

namespace Derivia::Math
{
/// Full-column-rank least squares via pivoted QR. Rejects underdetermined systems.
Eigen::VectorXd LeastSquares(const Eigen::MatrixXd& design, const Eigen::VectorXd& observations);
/// Shortest arc length between nonzero directions on a sphere.
double Geodesic(Vec a, Vec b, double radius);
/// Material derivative of a scalar advected with velocity v.
double MaterialDerivative(double localRate, Vec velocity, Vec gradient);
/// Jacobian convention is J(i,j) = partial_j v_i.
double Divergence(const Eigen::Matrix3d& jacobian);
Vec Curl(const Eigen::Matrix3d& jacobian);
double Laplacian(const Eigen::Matrix3d& hessian);

/// Differential geometry at a regular point of a parametric surface X(u,v).
struct Surface
{
  Eigen::Matrix2d metric;                     ///< First fundamental form.
  Eigen::Matrix2d second;                     ///< Second fundamental form using the oriented normal Xu cross Xv.
  std::array<Eigen::Matrix2d, 2> christoffel; ///< Second-kind symbols indexed by upper index.
  static Surface At(Vec du, Vec dv, Vec duu, Vec duv, Vec dvv);
  /// The gradient and Hessian here are ordinary coordinate partials.
  double LaplaceBeltrami(Eigen::Vector2d partials, Eigen::Matrix2d hessian) const;
};
} // namespace Derivia::Math
