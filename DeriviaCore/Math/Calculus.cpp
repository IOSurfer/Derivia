#include "Calculus.hpp"
#include <Eigen/Geometry>
#include <Eigen/QR>
#include <Eigen/LU>
#include <stdexcept>

namespace Derivia::Math
{
Eigen::VectorXd LeastSquares(const Eigen::MatrixXd& a, const Eigen::VectorXd& b)
{
  if (!a.cols() || a.rows() != b.size() || a.rows() < a.cols() || !a.allFinite() || !b.allFinite())
    throw std::invalid_argument("Invalid design matrix");
  auto qr = a.colPivHouseholderQr();
  if (qr.rank() != a.cols())
    throw std::domain_error("Rank deficient fit");
  return qr.solve(b);
}
double Geodesic(Vec a, Vec b, double radius)
{
  if (!(radius > 0 && std::isfinite(radius)) || !a.allFinite() || !b.allFinite() || a.isZero(0) || b.isZero(0))
    throw std::invalid_argument("Invalid sphere");
  a.normalize();
  b.normalize();
  return radius * std::atan2(a.cross(b).norm(), a.dot(b));
}
double MaterialDerivative(double rate, Vec v, Vec gradient)
{
  return rate + v.dot(gradient);
}
double Divergence(const Eigen::Matrix3d& j)
{
  return j.trace();
}
Vec Curl(const Eigen::Matrix3d& j)
{
  return { j(2, 1) - j(1, 2), j(0, 2) - j(2, 0), j(1, 0) - j(0, 1) };
}
double Laplacian(const Eigen::Matrix3d& h)
{
  return h.trace();
}
Surface Surface::At(Vec u, Vec v, Vec uu, Vec uv, Vec vv)
{
  Eigen::Matrix<double, 3, 2> j;
  j << u, v;
  Vec normal = u.cross(v);
  if (!j.allFinite() || !uu.allFinite() || !uv.allFinite() || !vv.allFinite() || normal.norm() <= 1e-12 * u.norm() * v.norm())
    throw std::domain_error("Singular surface chart");
  normal.normalize();
  Surface result;
  result.metric = j.transpose() * j;
  const Eigen::Matrix<double, 2, 3> dual = result.metric.inverse() * j.transpose();
  for (int i = 0; i < 2; ++i)
    for (int k = 0; k < 2; ++k)
    {
      auto& d = i == k ? (i ? vv : uu) : uv;
      result.second(i, k) = normal.dot(d);
      for (int l = 0; l < 2; ++l)
        result.christoffel[l](i, k) = dual.row(l).dot(d);
    }
  return result;
}
double Surface::LaplaceBeltrami(Eigen::Vector2d d, Eigen::Matrix2d h) const
{
  for (int i = 0; i < 2; ++i)
    h -= d[i] * christoffel[i];
  return (metric.inverse() * h).trace();
}
} // namespace Derivia::Math
