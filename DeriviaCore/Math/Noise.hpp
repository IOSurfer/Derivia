#pragma once
#include <Eigen/Core>
#include <cstdint>

namespace Derivia::Math
{
/// Underlying gradient/lattice basis used by fractal noise operators.
enum class NoiseBasis
{
  Value,
  Perlin,
  Simplex
};

/// Scalar value and partial derivatives sampled from a 2D differentiable noise field.
struct NoiseSample2D
{
  double value; ///< Noise amplitude in [-1, 1].
  double dx;    ///< Analytical partial derivative df/dx.
  double dy;    ///< Analytical partial derivative df/dy.
};

/// Scalar value and Cartesian gradient sampled from a 3D differentiable noise field.
struct NoiseSample3D
{
  double value;             ///< Noise amplitude in [-1, 1].
  Eigen::Vector3d gradient; ///< Analytical Cartesian gradient (df/dx, df/dy, df/dz).
};

/// Closest-feature distances and owning Voronoi cell hash from Worley cellular noise.
struct WorleySample
{
  double f1;            ///< Distance to the nearest feature point (>= 0).
  double f2;            ///< Distance to the second-nearest feature point (>= f1).
  double edge;          ///< Cellular boundary distance metric f2 - f1 (>= 0).
  std::uint64_t cellId; ///< Deterministic identifier of the nearest feature cell.
};

/// Parameters controlling multi-octave fractal synthesis (fBm, Ridged, Billow).
struct FractalParameters
{
  int octaves = 4;                        ///< Number of harmonic octaves in [1, 16].
  double frequency = 1.0;                 ///< Base spatial frequency (> 0).
  double lacunarity = 2.0;                ///< Frequency multiplier per octave (> 0).
  double gain = 0.5;                      ///< Amplitude multiplier per octave (> 0).
  double ridgePower = 2.0;                ///< Sharpness exponent for ridged multifractal (> 0).
  NoiseBasis basis = NoiseBasis::Simplex; ///< Single-octave scalar basis function.
  void Validate() const;
};

/// Deterministic 64-bit SplitMix hash over 2D integer lattice coordinates.
std::uint64_t Hash2D(std::int64_t ix, std::int64_t iy, std::uint64_t seed = 0) noexcept;

/// Deterministic 64-bit SplitMix hash over 3D integer lattice coordinates.
std::uint64_t Hash3D(std::int64_t ix, std::int64_t iy, std::int64_t iz, std::uint64_t seed = 0) noexcept;

/// Map a 64-bit hash deterministically onto the unit interval [0, 1).
double Hash01(std::uint64_t hash) noexcept;

/// 2D quintic-interpolated value noise in [-1, 1].
double Value2D(double x, double y, std::uint64_t seed = 0) noexcept;

/// 3D quintic-interpolated value noise in [-1, 1].
double Value3D(Eigen::Vector3d p, std::uint64_t seed = 0) noexcept;

/// 2D improved Perlin gradient noise with analytical partial derivatives.
NoiseSample2D Perlin2DGrad(double x, double y, std::uint64_t seed = 0) noexcept;

/// 3D improved Perlin gradient noise with analytical Cartesian gradient.
NoiseSample3D Perlin3DGrad(Eigen::Vector3d p, std::uint64_t seed = 0) noexcept;

/// 2D improved Perlin gradient noise in [-1, 1].
double Perlin2D(double x, double y, std::uint64_t seed = 0) noexcept;

/// 3D improved Perlin gradient noise in [-1, 1].
double Perlin3D(Eigen::Vector3d p, std::uint64_t seed = 0) noexcept;

/// 2D Simplex gradient noise in [-1, 1].
double Simplex2D(double x, double y, std::uint64_t seed = 0) noexcept;

/// 3D Simplex gradient noise in [-1, 1].
double Simplex3D(Eigen::Vector3d p, std::uint64_t seed = 0) noexcept;

/// 2D Euclidean Worley cellular noise returning F1, F2 and ridge distance F2 - F1.
WorleySample Worley2D(double x, double y, std::uint64_t seed = 0, double jitter = 1.0);

/// 3D Euclidean Worley cellular noise returning F1, F2 and ridge distance F2 - F1.
WorleySample Worley3D(Eigen::Vector3d p, std::uint64_t seed = 0, double jitter = 1.0);

/// 2D normalized fractional Brownian motion in [-1, 1].
double Fbm2D(double x, double y, std::uint64_t seed = 0, const FractalParameters& params = {});

/// 3D normalized fractional Brownian motion in [-1, 1].
double Fbm3D(Eigen::Vector3d p, std::uint64_t seed = 0, const FractalParameters& params = {});

/// 2D ridged multifractal noise in [0, 1] emphasizing sharp crests.
double Ridged2D(double x, double y, std::uint64_t seed = 0, const FractalParameters& params = {});

/// 3D ridged multifractal noise in [0, 1] emphasizing sharp crests.
double Ridged3D(Eigen::Vector3d p, std::uint64_t seed = 0, const FractalParameters& params = {});

/// 2D rounded billow multifractal noise in [0, 1].
double Billow2D(double x, double y, std::uint64_t seed = 0, const FractalParameters& params = {});

/// 3D rounded billow multifractal noise in [0, 1].
double Billow3D(Eigen::Vector3d p, std::uint64_t seed = 0, const FractalParameters& params = {});

/// 2D coordinate domain warping using two independent fBm displacement fields.
Eigen::Vector2d DomainWarp2D(double x, double y, double amplitude, std::uint64_t seed = 0, const FractalParameters& params = {});

/// 3D coordinate domain warping using three independent fBm displacement fields.
Eigen::Vector3d DomainWarp3D(Eigen::Vector3d p, double amplitude, std::uint64_t seed = 0, const FractalParameters& params = {});

/// Analytical divergence-free 2D curl vector field derived from Perlin2DGrad.
Eigen::Vector2d Curl2D(double x, double y, std::uint64_t seed = 0, double frequency = 1.0);

/// Analytical divergence-free 3D curl vector field derived from a 3-component Perlin3DGrad potential.
Eigen::Vector3d Curl3D(Eigen::Vector3d p, std::uint64_t seed = 0, double frequency = 1.0);

/// Distance metric for Worley / cellular noise.
enum class WorleyMetric
{
  Euclidean,
  Manhattan,
  Chebyshev
};

/// 2D Worley cellular noise supporting Euclidean, Manhattan, Chebyshev metrics and optional smooth-min F1.
WorleySample Worley2DMetric(double x, double y, std::uint64_t seed = 0, double jitter = 1.0, WorleyMetric metric = WorleyMetric::Euclidean, double smoothness = 0.0);

/// Multi-octave Swiss / Jordan erosion-weighted derivative-damped turbulence result.
struct SwissSample2D
{
  double value;       ///< Normalized turbulence amplitude in [0, 1].
  double slopeFactor; ///< Accumulated slope damping factor in (0, 1].
};

/// 2D Swiss derivative-damped turbulence (smooth eroded valleys, crisp rocky ridges).
SwissSample2D Swiss2D(double x, double y, std::uint64_t seed = 0, const FractalParameters& params = {}, double warpStrength = 0.15, double slopeDamp = 1.0);

/// Sparse anisotropic Gabor convolution noise (Lagae et al. SIGGRAPH 2009) in roughly [-1, 1].
double Gabor2D(double x, double y, std::uint64_t seed = 0, double frequency = 1.0, double bandwidth = 0.5, double angleRad = 0.0, int impulsesPerCell = 8, double isotropy = 0.0);

/// Musgrave multifractal synthesis modes.
enum class MultifractalMode
{
  Hybrid,
  HeteroTerrain,
  RidgedHybrid
};

/// 2D Musgrave Hybrid / Hetero-Terrain / Ridged-Hybrid multifractal noise (normalized near [0, 1]).
double Multifractal2D(double x,
                      double y,
                      std::uint64_t seed = 0,
                      const FractalParameters& params = {},
                      MultifractalMode mode = MultifractalMode::Hybrid,
                      double hExp = 0.75,
                      double offset = 0.7);

/// Multi-octave analytical divergence-free 2D curl vector field plus underlying streamfunction.
struct CurlSample2D
{
  double vx;             ///< Divergence-free velocity X component.
  double vy;             ///< Divergence-free velocity Y/Z component.
  double streamfunction; ///< Underlying scalar streamfunction in [-1, 1].
};

/// Multi-octave analytical divergence-free 2D curl field derived from Perlin2DGrad.
CurlSample2D CurlFbm2D(double x, double y, std::uint64_t seed = 0, const FractalParameters& params = {});
} // namespace Derivia::Math
