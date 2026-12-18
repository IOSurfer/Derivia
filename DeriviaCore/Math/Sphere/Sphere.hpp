#pragma once
#include <Eigen/Core>
#include <vector>
#include <span>

namespace Derivia::Math
{
using Vec = Eigen::Vector3d;
/// Equal intervals in longitude and sine of latitude. Cells wrap east to west.
class EqualAreaGrid
{
public:
  explicit EqualAreaGrid(int rings);
  int Size() const { return 2 * rings * rings; }
  double Area(double radius) const;
  Vec Center(int index) const;
  int Locate(Vec direction) const;
  std::vector<int> Neighbors(int index) const;

private:
  int rings;
};

Vec Rotate(Vec point, Vec angularVelocity, double dt);
struct Harmonic
{
  int degree, order;
  double cosine, sine;
};
/// Real Schmidt semi-normalized basis on a unit sphere, without the Condon-Shortley phase.
Eigen::Vector2d SphericalHarmonic(Vec direction, int degree, int order);
/// Negative Cartesian gradient of the internal potential. Position in reference radii.
Vec InternalField(Vec relativePosition, std::span<const Harmonic> coefficients);
} // namespace Derivia::Math
