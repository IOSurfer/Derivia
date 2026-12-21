#include "Noise.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace Derivia::Math
{
namespace
{
constexpr double kSqrt2 = 1.41421356237309504880;

inline std::uint64_t SplitMix64(std::uint64_t x) noexcept
{
  x += 0x9e3779b97f4a7c15ULL;
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
  return x ^ (x >> 31);
}

inline double Fade(double t) noexcept
{
  return t * t * t * (t * (t * 6.0 - 15.0) + 10.0);
}

inline double FadeDeriv(double t) noexcept
{
  return 30.0 * t * t * (t - 1.0) * (t - 1.0);
}

inline Eigen::Vector2d Grad2Unit(std::uint64_t h) noexcept
{
  static const std::array<Eigen::Vector2d, 16> kTable = []
  {
    std::array<Eigen::Vector2d, 16> t{};
    for (size_t i = 0; i < 16; ++i)
    {
      const double a = (2.0 * std::numbers::pi * static_cast<double>(i)) / 16.0;
      t[i] = Eigen::Vector2d(std::cos(a), std::sin(a));
    }
    return t;
  }();
  return kTable[static_cast<size_t>(h & 15ULL)];
}

inline Eigen::Vector3d Grad3Edge(std::uint64_t h) noexcept
{
  static const std::array<Eigen::Vector3d, 12> kTable = { {
    { 1, 1, 0 },
    { -1, 1, 0 },
    { 1, -1, 0 },
    { -1, -1, 0 },
    { 1, 0, 1 },
    { -1, 0, 1 },
    { 1, 0, -1 },
    { -1, 0, -1 },
    { 0, 1, 1 },
    { 0, -1, 1 },
    { 0, 1, -1 },
    { 0, -1, -1 },
  } };
  return kTable[static_cast<size_t>((h >> 4) % 12ULL)];
}

inline double EvalBasis2D(double x, double y, std::uint64_t seed, NoiseBasis basis) noexcept
{
  switch (basis)
  {
    case NoiseBasis::Value: return Value2D(x, y, seed);
    case NoiseBasis::Perlin: return Perlin2D(x, y, seed);
    case NoiseBasis::Simplex: return Simplex2D(x, y, seed);
  }
  return Simplex2D(x, y, seed);
}

inline double EvalBasis3D(Eigen::Vector3d p, std::uint64_t seed, NoiseBasis basis) noexcept
{
  switch (basis)
  {
    case NoiseBasis::Value: return Value3D(p, seed);
    case NoiseBasis::Perlin: return Perlin3D(p, seed);
    case NoiseBasis::Simplex: return Simplex3D(p, seed);
  }
  return Simplex3D(p, seed);
}
} // namespace

void FractalParameters::Validate() const
{
  if (octaves < 1 || octaves > 16)
    throw std::invalid_argument("noise_octaves");
  if (!std::isfinite(frequency) || frequency <= 0.0)
    throw std::invalid_argument("noise_frequency");
  if (!std::isfinite(lacunarity) || lacunarity <= 0.0)
    throw std::invalid_argument("noise_lacunarity");
  if (!std::isfinite(gain) || gain <= 0.0 || gain > 2.0)
    throw std::invalid_argument("noise_gain");
  if (!std::isfinite(ridgePower) || ridgePower <= 0.0 || ridgePower > 16.0)
    throw std::invalid_argument("noise_ridge_power");
}

std::uint64_t Hash2D(std::int64_t ix, std::int64_t iy, std::uint64_t seed) noexcept
{
  std::uint64_t h = SplitMix64(seed ^ static_cast<std::uint64_t>(ix) * 0x9e3779b97f4a7c15ULL);
  return SplitMix64(h ^ static_cast<std::uint64_t>(iy) * 0xbf58476d1ce4e5b9ULL);
}

std::uint64_t Hash3D(std::int64_t ix, std::int64_t iy, std::int64_t iz, std::uint64_t seed) noexcept
{
  std::uint64_t h = SplitMix64(seed ^ static_cast<std::uint64_t>(ix) * 0x9e3779b97f4a7c15ULL);
  h = SplitMix64(h ^ static_cast<std::uint64_t>(iy) * 0xbf58476d1ce4e5b9ULL);
  return SplitMix64(h ^ static_cast<std::uint64_t>(iz) * 0x94d049bb133111ebULL);
}

double Hash01(std::uint64_t hash) noexcept
{
  return static_cast<double>(hash >> 11) * (1.0 / 9007199254740992.0);
}

double Value2D(double x, double y, std::uint64_t seed) noexcept
{
  const double fxFloor = std::floor(x);
  const double fyFloor = std::floor(y);
  const auto ix = static_cast<std::int64_t>(fxFloor);
  const auto iy = static_cast<std::int64_t>(fyFloor);
  const double tx = x - fxFloor;
  const double ty = y - fyFloor;
  const double u = Fade(tx);
  const double v = Fade(ty);

  const double v00 = 2.0 * Hash01(Hash2D(ix, iy, seed)) - 1.0;
  const double v10 = 2.0 * Hash01(Hash2D(ix + 1, iy, seed)) - 1.0;
  const double v01 = 2.0 * Hash01(Hash2D(ix, iy + 1, seed)) - 1.0;
  const double v11 = 2.0 * Hash01(Hash2D(ix + 1, iy + 1, seed)) - 1.0;

  const double nx0 = v00 + u * (v10 - v00);
  const double nx1 = v01 + u * (v11 - v01);
  return nx0 + v * (nx1 - nx0);
}

double Value3D(Eigen::Vector3d p, std::uint64_t seed) noexcept
{
  const double fxFloor = std::floor(p.x());
  const double fyFloor = std::floor(p.y());
  const double fzFloor = std::floor(p.z());
  const auto ix = static_cast<std::int64_t>(fxFloor);
  const auto iy = static_cast<std::int64_t>(fyFloor);
  const auto iz = static_cast<std::int64_t>(fzFloor);
  const double u = Fade(p.x() - fxFloor);
  const double v = Fade(p.y() - fyFloor);
  const double w = Fade(p.z() - fzFloor);

  auto val = [&](int dx, int dy, int dz) { return 2.0 * Hash01(Hash3D(ix + dx, iy + dy, iz + dz, seed)) - 1.0; };
  const double c000 = val(0, 0, 0), c100 = val(1, 0, 0), c010 = val(0, 1, 0), c110 = val(1, 1, 0);
  const double c001 = val(0, 0, 1), c101 = val(1, 0, 1), c011 = val(0, 1, 1), c111 = val(1, 1, 1);

  const double x00 = c000 + u * (c100 - c000);
  const double x10 = c010 + u * (c110 - c010);
  const double x01 = c001 + u * (c101 - c001);
  const double x11 = c011 + u * (c111 - c011);
  const double y0 = x00 + v * (x10 - x00);
  const double y1 = x01 + v * (x11 - x01);
  return y0 + w * (y1 - y0);
}

NoiseSample2D Perlin2DGrad(double x, double y, std::uint64_t seed) noexcept
{
  const double fxFloor = std::floor(x);
  const double fyFloor = std::floor(y);
  const auto ix = static_cast<std::int64_t>(fxFloor);
  const auto iy = static_cast<std::int64_t>(fyFloor);
  const double tx = x - fxFloor;
  const double ty = y - fyFloor;

  const double wx1 = Fade(tx), wx0 = 1.0 - wx1;
  const double wy1 = Fade(ty), wy0 = 1.0 - wy1;
  const double dwx1 = FadeDeriv(tx), dwx0 = -dwx1;
  const double dwy1 = FadeDeriv(ty), dwy0 = -dwy1;

  double val = 0.0, dx = 0.0, dy = 0.0;
  for (int oy = 0; oy <= 1; ++oy)
  {
    const double wy = oy == 0 ? wy0 : wy1;
    const double dwy = oy == 0 ? dwy0 : dwy1;
    const double ry = ty - static_cast<double>(oy);
    for (int ox = 0; ox <= 1; ++ox)
    {
      const double wx = ox == 0 ? wx0 : wx1;
      const double dwx = ox == 0 ? dwx0 : dwx1;
      const double rx = tx - static_cast<double>(ox);
      const Eigen::Vector2d g = Grad2Unit(Hash2D(ix + ox, iy + oy, seed));
      const double dotVal = g.x() * rx + g.y() * ry;
      val += wx * wy * dotVal;
      dx += dwx * wy * dotVal + wx * wy * g.x();
      dy += wx * dwy * dotVal + wx * wy * g.y();
    }
  }
  return { kSqrt2 * val, kSqrt2 * dx, kSqrt2 * dy };
}

NoiseSample3D Perlin3DGrad(Eigen::Vector3d p, std::uint64_t seed) noexcept
{
  const double fxFloor = std::floor(p.x());
  const double fyFloor = std::floor(p.y());
  const double fzFloor = std::floor(p.z());
  const auto ix = static_cast<std::int64_t>(fxFloor);
  const auto iy = static_cast<std::int64_t>(fyFloor);
  const auto iz = static_cast<std::int64_t>(fzFloor);
  const double tx = p.x() - fxFloor;
  const double ty = p.y() - fyFloor;
  const double tz = p.z() - fzFloor;

  const double wx1 = Fade(tx), wx0 = 1.0 - wx1;
  const double wy1 = Fade(ty), wy0 = 1.0 - wy1;
  const double wz1 = Fade(tz), wz0 = 1.0 - wz1;
  const double dwx1 = FadeDeriv(tx), dwx0 = -dwx1;
  const double dwy1 = FadeDeriv(ty), dwy0 = -dwy1;
  const double dwz1 = FadeDeriv(tz), dwz0 = -dwz1;

  double val = 0.0;
  Eigen::Vector3d grad = Eigen::Vector3d::Zero();
  for (int oz = 0; oz <= 1; ++oz)
  {
    const double wz = oz == 0 ? wz0 : wz1;
    const double dwz = oz == 0 ? dwz0 : dwz1;
    const double rz = tz - static_cast<double>(oz);
    for (int oy = 0; oy <= 1; ++oy)
    {
      const double wy = oy == 0 ? wy0 : wy1;
      const double dwy = oy == 0 ? dwy0 : dwy1;
      const double ry = ty - static_cast<double>(oy);
      for (int ox = 0; ox <= 1; ++ox)
      {
        const double wx = ox == 0 ? wx0 : wx1;
        const double dwx = ox == 0 ? dwx0 : dwx1;
        const double rx = tx - static_cast<double>(ox);
        const Eigen::Vector3d g = Grad3Edge(Hash3D(ix + ox, iy + oy, iz + oz, seed));
        const double dotVal = g.x() * rx + g.y() * ry + g.z() * rz;
        val += wx * wy * wz * dotVal;
        grad.x() += dwx * wy * wz * dotVal + wx * wy * wz * g.x();
        grad.y() += wx * dwy * wz * dotVal + wx * wy * wz * g.y();
        grad.z() += wx * wy * dwz * dotVal + wx * wy * wz * g.z();
      }
    }
  }
  return { val, grad };
}

double Perlin2D(double x, double y, std::uint64_t seed) noexcept
{
  return Perlin2DGrad(x, y, seed).value;
}

double Perlin3D(Eigen::Vector3d p, std::uint64_t seed) noexcept
{
  return Perlin3DGrad(p, seed).value;
}

double Simplex2D(double x, double y, std::uint64_t seed) noexcept
{
  constexpr double F2 = 0.5 * (1.73205080756887729353 - 1.0);
  constexpr double G2 = (3.0 - 1.73205080756887729353) / 6.0;

  const double s = (x + y) * F2;
  const double iFloor = std::floor(x + s);
  const double jFloor = std::floor(y + s);
  const auto i = static_cast<std::int64_t>(iFloor);
  const auto j = static_cast<std::int64_t>(jFloor);

  const double t = (iFloor + jFloor) * G2;
  const double x0 = x - (iFloor - t);
  const double y0 = y - (jFloor - t);
  const int i1 = x0 > y0 ? 1 : 0;
  const int j1 = x0 > y0 ? 0 : 1;

  const double x1 = x0 - i1 + G2;
  const double y1 = y0 - j1 + G2;
  const double x2 = x0 - 1.0 + 2.0 * G2;
  const double y2 = y0 - 1.0 + 2.0 * G2;

  auto contrib = [&](std::int64_t ci, std::int64_t cj, double dx, double dy) noexcept -> double
  {
    double t2 = 0.5 - dx * dx - dy * dy;
    if (t2 <= 0.0)
      return 0.0;
    t2 *= t2;
    const Eigen::Vector2d g = Grad2Unit(Hash2D(ci, cj, seed));
    return t2 * t2 * (g.x() * dx + g.y() * dy);
  };

  const double sum = contrib(i, j, x0, y0) + contrib(i + i1, j + j1, x1, y1) + contrib(i + 1, j + 1, x2, y2);
  return std::clamp(70.0 * sum, -1.0, 1.0);
}

double Simplex3D(Eigen::Vector3d p, std::uint64_t seed) noexcept
{
  constexpr double F3 = 1.0 / 3.0;
  constexpr double G3 = 1.0 / 6.0;

  const double s = (p.x() + p.y() + p.z()) * F3;
  const double iFloor = std::floor(p.x() + s);
  const double jFloor = std::floor(p.y() + s);
  const double kFloor = std::floor(p.z() + s);
  const auto i = static_cast<std::int64_t>(iFloor);
  const auto j = static_cast<std::int64_t>(jFloor);
  const auto k = static_cast<std::int64_t>(kFloor);

  const double t = (iFloor + jFloor + kFloor) * G3;
  const double x0 = p.x() - (iFloor - t);
  const double y0 = p.y() - (jFloor - t);
  const double z0 = p.z() - (kFloor - t);

  int i1, j1, k1, i2, j2, k2;
  if (x0 >= y0)
  {
    if (y0 >= z0)
    {
      i1 = 1;
      j1 = 0;
      k1 = 0;
      i2 = 1;
      j2 = 1;
      k2 = 0;
    }
    else if (x0 >= z0)
    {
      i1 = 1;
      j1 = 0;
      k1 = 0;
      i2 = 1;
      j2 = 0;
      k2 = 1;
    }
    else
    {
      i1 = 0;
      j1 = 0;
      k1 = 1;
      i2 = 1;
      j2 = 0;
      k2 = 1;
    }
  }
  else
  {
    if (y0 < z0)
    {
      i1 = 0;
      j1 = 0;
      k1 = 1;
      i2 = 0;
      j2 = 1;
      k2 = 1;
    }
    else if (x0 < z0)
    {
      i1 = 0;
      j1 = 1;
      k1 = 0;
      i2 = 0;
      j2 = 1;
      k2 = 1;
    }
    else
    {
      i1 = 0;
      j1 = 1;
      k1 = 0;
      i2 = 1;
      j2 = 1;
      k2 = 0;
    }
  }

  const double x1 = x0 - i1 + G3, y1 = y0 - j1 + G3, z1 = z0 - k1 + G3;
  const double x2 = x0 - i2 + 2.0 * G3, y2 = y0 - j2 + 2.0 * G3, z2 = z0 - k2 + 2.0 * G3;
  const double x3 = x0 - 1.0 + 3.0 * G3, y3 = y0 - 1.0 + 3.0 * G3, z3 = z0 - 1.0 + 3.0 * G3;

  auto contrib = [&](std::int64_t ci, std::int64_t cj, std::int64_t ck, double dx, double dy, double dz) noexcept -> double
  {
    double t2 = 0.6 - dx * dx - dy * dy - dz * dz;
    if (t2 <= 0.0)
      return 0.0;
    t2 *= t2;
    const Eigen::Vector3d g = Grad3Edge(Hash3D(ci, cj, ck, seed));
    return t2 * t2 * (g.x() * dx + g.y() * dy + g.z() * dz);
  };

  const double sum =
    contrib(i, j, k, x0, y0, z0) + contrib(i + i1, j + j1, k + k1, x1, y1, z1) + contrib(i + i2, j + j2, k + k2, x2, y2, z2) + contrib(i + 1, j + 1, k + 1, x3, y3, z3);
  return std::clamp(32.0 * sum, -1.0, 1.0);
}

WorleySample Worley2D(double x, double y, std::uint64_t seed, double jitter)
{
  if (!std::isfinite(jitter) || jitter < 0.0 || jitter > 1.0)
    throw std::invalid_argument("worley_jitter");

  const double fxFloor = std::floor(x);
  const double fyFloor = std::floor(y);
  const auto ix = static_cast<std::int64_t>(fxFloor);
  const auto iy = static_cast<std::int64_t>(fyFloor);

  double f1 = std::numeric_limits<double>::infinity();
  double f2 = std::numeric_limits<double>::infinity();
  std::uint64_t bestId = 0;

  for (int dy = -1; dy <= 1; ++dy)
  {
    for (int dx = -1; dx <= 1; ++dx)
    {
      const std::int64_t cx = ix + dx;
      const std::int64_t cy = iy + dy;
      const std::uint64_t h = Hash2D(cx, cy, seed);
      const double ox = 0.5 + jitter * (Hash01(h) - 0.5);
      const double oy = 0.5 + jitter * (Hash01(SplitMix64(h)) - 0.5);
      const double px = static_cast<double>(cx) + ox - x;
      const double py = static_cast<double>(cy) + oy - y;
      const double d = std::hypot(px, py);
      if (d < f1)
      {
        f2 = f1;
        f1 = d;
        bestId = h;
      }
      else if (d < f2)
      {
        f2 = d;
      }
    }
  }
  return { f1, f2, f2 - f1, bestId };
}

WorleySample Worley3D(Eigen::Vector3d p, std::uint64_t seed, double jitter)
{
  if (!std::isfinite(jitter) || jitter < 0.0 || jitter > 1.0)
    throw std::invalid_argument("worley_jitter");

  const double fxFloor = std::floor(p.x());
  const double fyFloor = std::floor(p.y());
  const double fzFloor = std::floor(p.z());
  const auto ix = static_cast<std::int64_t>(fxFloor);
  const auto iy = static_cast<std::int64_t>(fyFloor);
  const auto iz = static_cast<std::int64_t>(fzFloor);

  double f1 = std::numeric_limits<double>::infinity();
  double f2 = std::numeric_limits<double>::infinity();
  std::uint64_t bestId = 0;

  for (int dz = -1; dz <= 1; ++dz)
  {
    for (int dy = -1; dy <= 1; ++dy)
    {
      for (int dx = -1; dx <= 1; ++dx)
      {
        const std::int64_t cx = ix + dx;
        const std::int64_t cy = iy + dy;
        const std::int64_t cz = iz + dz;
        const std::uint64_t h1 = Hash3D(cx, cy, cz, seed);
        const std::uint64_t h2 = SplitMix64(h1);
        const std::uint64_t h3 = SplitMix64(h2);
        const double ox = 0.5 + jitter * (Hash01(h1) - 0.5);
        const double oy = 0.5 + jitter * (Hash01(h2) - 0.5);
        const double oz = 0.5 + jitter * (Hash01(h3) - 0.5);
        const double qx = static_cast<double>(cx) + ox - p.x();
        const double qy = static_cast<double>(cy) + oy - p.y();
        const double qz = static_cast<double>(cz) + oz - p.z();
        const double d = std::sqrt(qx * qx + qy * qy + qz * qz);
        if (d < f1)
        {
          f2 = f1;
          f1 = d;
          bestId = h1;
        }
        else if (d < f2)
        {
          f2 = d;
        }
      }
    }
  }
  return { f1, f2, f2 - f1, bestId };
}

double Fbm2D(double x, double y, std::uint64_t seed, const FractalParameters& params)
{
  params.Validate();
  double sum = 0.0, norm = 0.0, amp = 1.0, freq = params.frequency;
  for (int o = 0; o < params.octaves; ++o)
  {
    sum += amp * EvalBasis2D(x * freq, y * freq, seed ^ static_cast<std::uint64_t>(o) * 0x517cc1b727220a95ULL, params.basis);
    norm += amp;
    amp *= params.gain;
    freq *= params.lacunarity;
  }
  return sum / norm;
}

double Fbm3D(Eigen::Vector3d p, std::uint64_t seed, const FractalParameters& params)
{
  params.Validate();
  double sum = 0.0, norm = 0.0, amp = 1.0, freq = params.frequency;
  for (int o = 0; o < params.octaves; ++o)
  {
    sum += amp * EvalBasis3D(p * freq, seed ^ static_cast<std::uint64_t>(o) * 0x517cc1b727220a95ULL, params.basis);
    norm += amp;
    amp *= params.gain;
    freq *= params.lacunarity;
  }
  return sum / norm;
}

double Ridged2D(double x, double y, std::uint64_t seed, const FractalParameters& params)
{
  params.Validate();
  double sum = 0.0, norm = 0.0, amp = 1.0, freq = params.frequency;
  for (int o = 0; o < params.octaves; ++o)
  {
    const double n = EvalBasis2D(x * freq, y * freq, seed ^ static_cast<std::uint64_t>(o) * 0x9e3779b97f4a7c15ULL, params.basis);
    const double ridge = std::pow(std::max(0.0, 1.0 - std::abs(n)), params.ridgePower);
    sum += amp * ridge;
    norm += amp;
    amp *= params.gain;
    freq *= params.lacunarity;
  }
  return sum / norm;
}

double Ridged3D(Eigen::Vector3d p, std::uint64_t seed, const FractalParameters& params)
{
  params.Validate();
  double sum = 0.0, norm = 0.0, amp = 1.0, freq = params.frequency;
  for (int o = 0; o < params.octaves; ++o)
  {
    const double n = EvalBasis3D(p * freq, seed ^ static_cast<std::uint64_t>(o) * 0x9e3779b97f4a7c15ULL, params.basis);
    const double ridge = std::pow(std::max(0.0, 1.0 - std::abs(n)), params.ridgePower);
    sum += amp * ridge;
    norm += amp;
    amp *= params.gain;
    freq *= params.lacunarity;
  }
  return sum / norm;
}

double Billow2D(double x, double y, std::uint64_t seed, const FractalParameters& params)
{
  params.Validate();
  double sum = 0.0, norm = 0.0, amp = 1.0, freq = params.frequency;
  for (int o = 0; o < params.octaves; ++o)
  {
    const double n = EvalBasis2D(x * freq, y * freq, seed ^ static_cast<std::uint64_t>(o) * 0xbf58476d1ce4e5b9ULL, params.basis);
    sum += amp * std::abs(n);
    norm += amp;
    amp *= params.gain;
    freq *= params.lacunarity;
  }
  return sum / norm;
}

double Billow3D(Eigen::Vector3d p, std::uint64_t seed, const FractalParameters& params)
{
  params.Validate();
  double sum = 0.0, norm = 0.0, amp = 1.0, freq = params.frequency;
  for (int o = 0; o < params.octaves; ++o)
  {
    const double n = EvalBasis3D(p * freq, seed ^ static_cast<std::uint64_t>(o) * 0xbf58476d1ce4e5b9ULL, params.basis);
    sum += amp * std::abs(n);
    norm += amp;
    amp *= params.gain;
    freq *= params.lacunarity;
  }
  return sum / norm;
}

Eigen::Vector2d DomainWarp2D(double x, double y, double amplitude, std::uint64_t seed, const FractalParameters& params)
{
  if (!std::isfinite(amplitude))
    throw std::invalid_argument("warp_amplitude");
  const double wx = Fbm2D(x, y, seed, params);
  const double wy = Fbm2D(x + 5.2, y + 1.3, seed ^ 0x94d049bb133111ebULL, params);
  return { x + amplitude * wx, y + amplitude * wy };
}

Eigen::Vector3d DomainWarp3D(Eigen::Vector3d p, double amplitude, std::uint64_t seed, const FractalParameters& params)
{
  if (!std::isfinite(amplitude))
    throw std::invalid_argument("warp_amplitude");
  const double wx = Fbm3D(p, seed, params);
  const double wy = Fbm3D(p + Eigen::Vector3d(5.2, 1.3, 2.8), seed ^ 0x94d049bb133111ebULL, params);
  const double wz = Fbm3D(p + Eigen::Vector3d(-3.1, 7.4, -1.7), seed ^ 0x517cc1b727220a95ULL, params);
  return p + amplitude * Eigen::Vector3d(wx, wy, wz);
}

Eigen::Vector2d Curl2D(double x, double y, std::uint64_t seed, double frequency)
{
  if (!std::isfinite(frequency) || frequency <= 0.0)
    throw std::invalid_argument("curl_frequency");
  const NoiseSample2D s = Perlin2DGrad(x * frequency, y * frequency, seed);
  return { s.dy * frequency, -s.dx * frequency };
}

Eigen::Vector3d Curl3D(Eigen::Vector3d p, std::uint64_t seed, double frequency)
{
  if (!std::isfinite(frequency) || frequency <= 0.0)
    throw std::invalid_argument("curl_frequency");
  const Eigen::Vector3d q = p * frequency;
  const NoiseSample3D a = Perlin3DGrad(q, seed);
  const NoiseSample3D b = Perlin3DGrad(q + Eigen::Vector3d(17.3, -9.1, 4.7), seed ^ 0x9e3779b97f4a7c15ULL);
  const NoiseSample3D c = Perlin3DGrad(q + Eigen::Vector3d(-6.4, 21.8, -11.2), seed ^ 0xbf58476d1ce4e5b9ULL);
  return Eigen::Vector3d(c.gradient.y() - b.gradient.z(), a.gradient.z() - c.gradient.x(), b.gradient.x() - a.gradient.y()) * frequency;
}

WorleySample Worley2DMetric(double x, double y, std::uint64_t seed, double jitter, WorleyMetric metric, double smoothness)
{
  jitter = std::clamp(jitter, 0.0, 1.0);
  smoothness = std::clamp(smoothness, 0.0, 1.0);
  const auto gx = static_cast<std::int64_t>(std::floor(x));
  const auto gy = static_cast<std::int64_t>(std::floor(y));
  double f1 = std::numeric_limits<double>::max();
  double f2 = std::numeric_limits<double>::max();
  double smoothAcc = 0.0;
  std::uint64_t bestId = 0;

  for (int dy = -1; dy <= 1; ++dy)
  {
    for (int dx = -1; dx <= 1; ++dx)
    {
      const std::int64_t cx = gx + dx;
      const std::int64_t cy = gy + dy;
      const std::uint64_t h = Hash2D(cx, cy, seed);
      const double px = static_cast<double>(cx) + 0.5 + (Hash01(h) - 0.5) * jitter;
      const double py = static_cast<double>(cy) + 0.5 + (Hash01(SplitMix64(h ^ 0x517cc1b727220a95ULL)) - 0.5) * jitter;
      const double adx = std::abs(x - px);
      const double ady = std::abs(y - py);
      double d = 0.0;
      switch (metric)
      {
        case WorleyMetric::Euclidean: d = std::hypot(adx, ady); break;
        case WorleyMetric::Manhattan: d = adx + ady; break;
        case WorleyMetric::Chebyshev: d = std::max(adx, ady); break;
      }
      if (smoothness > 1e-4)
        smoothAcc += std::exp(-d / std::max(0.04, smoothness * 0.5));
      if (d < f1)
      {
        f2 = f1;
        f1 = d;
        bestId = h;
      }
      else if (d < f2)
      {
        f2 = d;
      }
    }
  }
  const double edge = std::max(0.0, f2 - f1);
  if (smoothness > 1e-4 && smoothAcc > 1e-12)
  {
    const double sMin = -std::max(0.04, smoothness * 0.5) * std::log(smoothAcc);
    f1 = std::max(0.0, sMin);
  }
  return { f1, f2, edge, bestId };
}

SwissSample2D Swiss2D(double x, double y, std::uint64_t seed, const FractalParameters& params, double warpStrength, double slopeDamp)
{
  params.Validate();
  double sum = 0.0;
  double norm = 0.0;
  double amp = 1.0;
  double freq = params.frequency;
  double dsumX = 0.0;
  double dsumY = 0.0;
  const double wStr = std::clamp(warpStrength, 0.0, 2.0);
  const double sDamp = std::clamp(slopeDamp, 0.0, 4.0);

  for (int o = 0; o < params.octaves; ++o)
  {
    const std::uint64_t os = seed ^ static_cast<std::uint64_t>(o) * 0x9e3779b97f4a7c15ULL;
    const NoiseSample2D s = Perlin2DGrad((x + wStr * dsumX) * freq, (y + wStr * dsumY) * freq, os);
    const double v = 1.0 - std::abs(s.value);
    const double sgn = (s.value >= 0.0) ? -1.0 : 1.0;
    const double slopeWeight = 1.0 / (1.0 + sDamp * (dsumX * dsumX + dsumY * dsumY));
    sum += amp * v * slopeWeight;
    norm += amp;
    dsumX += amp * sgn * s.dx;
    dsumY += amp * sgn * s.dy;
    amp *= params.gain * std::clamp(0.45 + 0.55 * v, 0.25, 1.0);
    freq *= params.lacunarity;
  }
  const double finalSlopeFactor = 1.0 / (1.0 + sDamp * (dsumX * dsumX + dsumY * dsumY));
  return { norm > 1e-9 ? std::clamp(sum / norm, 0.0, 1.0) : 0.0, finalSlopeFactor };
}

double Gabor2D(double x, double y, std::uint64_t seed, double frequency, double bandwidth, double angleRad, int impulsesPerCell, double isotropy)
{
  const double f0 = std::clamp(frequency, 1e-5, 10.0);
  const double a = std::clamp(bandwidth, 0.08, 2.5);
  const int nImp = std::clamp(impulsesPerCell, 1, 16);
  const double iso = std::clamp(isotropy, 0.0, 1.0);

  // Kernel support radius where Gaussian envelope exp(-pi * a^2 * r^2) < 0.015
  const double kernelR = std::sqrt(-std::log(0.015) / std::numbers::pi) / a;
  const double cellSz = std::max(0.25, kernelR);
  const double sx = x * f0;
  const double sy = y * f0;
  const auto gx = static_cast<std::int64_t>(std::floor(sx / cellSz));
  const auto gy = static_cast<std::int64_t>(std::floor(sy / cellSz));

  const double baseCos = std::cos(angleRad);
  const double baseSin = std::sin(angleRad);
  double sum = 0.0;
  for (int dy = -1; dy <= 1; ++dy)
  {
    for (int dx = -1; dx <= 1; ++dx)
    {
      const std::int64_t cx = gx + dx;
      const std::int64_t cy = gy + dy;
      std::uint64_t h = Hash2D(cx, cy, seed ^ 0x6AB02ULL);
      for (int k = 0; k < nImp; ++k)
      {
        h = SplitMix64(h);
        const double ix = (static_cast<double>(cx) + Hash01(h)) * cellSz;
        h = SplitMix64(h);
        const double iy = (static_cast<double>(cy) + Hash01(h)) * cellSz;
        const double rx = sx - ix;
        const double ry = sy - iy;
        const double r2 = rx * rx + ry * ry;
        if (r2 >= kernelR * kernelR)
          continue;

        h = SplitMix64(h);
        const double w = 2.0 * Hash01(h) - 1.0;
        double kx = baseCos, ky = baseSin;
        if (iso > 1e-4)
        {
          h = SplitMix64(h);
          const double randAng = (2.0 * Hash01(h) - 1.0) * std::numbers::pi * iso;
          const double ang = angleRad + randAng;
          kx = std::cos(ang);
          ky = std::sin(ang);
        }
        const double gauss = std::exp(-std::numbers::pi * a * a * r2);
        const double carrier = std::cos(2.0 * std::numbers::pi * (rx * kx + ry * ky));
        sum += w * gauss * carrier;
      }
    }
  }
  const double variance = (static_cast<double>(nImp) / (cellSz * cellSz)) / (4.0 * a * a);
  const double scale = 1.0 / std::max(0.25, std::sqrt(std::max(1e-6, variance)) * 2.2);
  return std::clamp(sum * scale, -1.0, 1.0);
}

double Multifractal2D(double x, double y, std::uint64_t seed, const FractalParameters& params, MultifractalMode mode, double hExp, double offset)
{
  params.Validate();
  const double H = std::clamp(hExp, 0.1, 2.0);
  const double off = std::clamp(offset, 0.1, 2.5);
  double freq = params.frequency;
  double result = 0.0;
  double weight = 1.0;
  double maxPossible = 0.0;

  for (int o = 0; o < params.octaves; ++o)
  {
    const std::uint64_t os = seed ^ static_cast<std::uint64_t>(o) * 0xbf58476d1ce4e5b9ULL;
    const double n = EvalBasis2D(x * freq, y * freq, os, params.basis);
    const double expW = std::pow(params.lacunarity, -H * static_cast<double>(o));
    double signal = 0.0;
    if (mode == MultifractalMode::RidgedHybrid)
    {
      signal = std::pow(std::max(0.0, off - std::abs(n)), params.ridgePower);
    }
    else
    {
      signal = std::max(0.0, (n * 0.5 + 0.5) + (off - 0.5));
    }

    if (o == 0)
    {
      result = signal * expW;
      weight = std::clamp(signal, 0.0, 1.5);
      maxPossible = (off + 0.5) * expW;
    }
    else
    {
      if (mode == MultifractalMode::HeteroTerrain)
      {
        const double inc = signal * expW * std::clamp(result, 0.0, 2.0);
        result += inc;
        maxPossible += (off + 0.5) * expW * 1.4;
      }
      else
      {
        const double inc = signal * expW * weight;
        result += inc;
        weight = std::clamp(weight * signal, 0.0, 1.5);
        maxPossible += (off + 0.5) * expW * 1.25;
      }
    }
    freq *= params.lacunarity;
  }
  return maxPossible > 1e-9 ? std::clamp(result / maxPossible, 0.0, 1.5) : 0.0;
}

CurlSample2D CurlFbm2D(double x, double y, std::uint64_t seed, const FractalParameters& params)
{
  params.Validate();
  double psi = 0.0;
  double vx = 0.0;
  double vy = 0.0;
  double normPsi = 0.0;
  double normVel = 0.0;
  double amp = 1.0;
  double freq = params.frequency;
  for (int o = 0; o < params.octaves; ++o)
  {
    const std::uint64_t os = seed ^ static_cast<std::uint64_t>(o) * 0x94d049bb133111ebULL;
    const NoiseSample2D s = Perlin2DGrad(x * freq, y * freq, os);
    psi += amp * s.value;
    // Divergence-free curl: (d(psi)/dy, -d(psi)/dx)
    vx += amp * s.dy;
    vy -= amp * s.dx;
    normPsi += amp;
    normVel += amp;
    amp *= params.gain;
    freq *= params.lacunarity;
  }
  const double invP = normPsi > 1e-9 ? 1.0 / normPsi : 1.0;
  const double invV = normVel > 1e-9 ? 1.0 / normVel : 1.0;
  return { vx * invV, vy * invV, std::clamp(psi * invP, -1.0, 1.0) };
}
} // namespace Derivia::Math
