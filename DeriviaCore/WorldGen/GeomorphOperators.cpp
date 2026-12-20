#include "DeriviaCore/WorldGen/GeomorphOperators.hpp"

#include "DeriviaCore/Math/Noise.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace Derivia::WorldGen::Geomorph
{
namespace
{
constexpr double kPi = std::numbers::pi;
constexpr double kDegToRad = std::numbers::pi / 180.0;
/// tan(33 deg): dry-sand angle of repose used to cap aeolian bedform heights.
constexpr double kSandReposeTan = 0.649;

std::uint64_t Mix(std::uint64_t x)
{
  x ^= x >> 30;
  x *= 0xbf58476d1ce4e5b9ULL;
  x ^= x >> 27;
  x *= 0x94d049bb133111ebULL;
  x ^= x >> 31;
  return x;
}

double CellHash(std::uint64_t seed, int cx, int cz, std::uint64_t salt)
{
  const std::uint64_t h =
    Mix(seed ^ salt ^ (static_cast<std::uint64_t>(static_cast<std::int64_t>(cx)) * 73856093ULL) ^ (static_cast<std::uint64_t>(static_cast<std::int64_t>(cz)) * 19349663ULL));
  return static_cast<double>(h & 0xFFFFFFULL) / static_cast<double>(0x1000000ULL);
}

double LineHash(std::uint64_t seed, int i, std::uint64_t salt)
{
  return CellHash(seed, i, 0x5bd1, salt);
}

double Smooth(double e0, double e1, double x)
{
  if (std::abs(e1 - e0) < 1e-9)
    return x >= e1 ? 1.0 : 0.0;
  const double t = std::clamp((x - e0) / (e1 - e0), 0.0, 1.0);
  return t * t * (3.0 - 2.0 * t);
}

Math::FractalParameters Octaves(int n)
{
  Math::FractalParameters fp{};
  fp.octaves = n;
  fp.frequency = 1.0;
  return fp;
}

double Fbm(double x, double z, std::uint64_t seed, int octaves)
{
  return Math::Fbm2D(x, z, seed, Octaves(octaves));
}

double Ridged(double x, double z, std::uint64_t seed, int octaves)
{
  return Math::Ridged2D(x, z, seed, Octaves(octaves));
}

/// Signed distance-to-centre of a periodic coordinate, in [-0.5, 0.5).
double WrapHalf(double x)
{
  return x - std::floor(x + 0.5);
}
} // namespace

AlignMode ParseAlignMode(const std::string& name)
{
  if (name == "wind")
    return AlignMode::Wind;
  if (name == "slope")
    return AlignMode::Slope;
  if (name == "strike")
    return AlignMode::Strike;
  return AlignMode::None;
}

void ResolveAxis(const LocalFrame& f, AlignMode mode, double fallbackDeg, double& ax, double& az)
{
  double x = std::cos(fallbackDeg * kDegToRad);
  double z = std::sin(fallbackDeg * kDegToRad);
  if (mode == AlignMode::Wind && f.windSpeed > 0.15)
  {
    x = f.windX;
    z = f.windZ;
  }
  else if (mode == AlignMode::Slope)
  {
    x = f.slopeX;
    z = f.slopeZ;
  }
  else if (mode == AlignMode::Strike)
  {
    x = f.strikeX;
    z = f.strikeZ;
  }
  const double len = std::hypot(x, z);
  if (len > 1e-4)
  {
    ax = x / len;
    az = z / len;
  }
  else
  {
    ax = std::cos(fallbackDeg * kDegToRad);
    az = std::sin(fallbackDeg * kDegToRad);
  }
}

FoldSample SampleFoldRidges(const FoldParams& p, const LocalFrame& f, double ampScale)
{
  double sx = 1.0, sz = 0.0;
  ResolveAxis(f, p.alignToStrike ? AlignMode::Strike : AlignMode::None, p.fallbackStrikeDeg, sx, sz);
  const double dx = -sz, dz = sx;
  const double wl = std::max(60.0, p.wavelengthM);
  const double u = f.wx * sx + f.wz * sz;
  const double v = f.wx * dx + f.wz * dz;
  const double warp = Fbm(u / (wl * 3.1), v / (wl * 2.2), p.seed ^ 0xF01DULL, 3) * wl * 0.35;
  const double phase = (v + warp) / wl;
  const double t = phase - std::floor(phase);
  // Vergent folds: move the crest toward the forelimb so one limb is steeper than the other.
  const double tc = std::clamp(0.5 - 0.3 * p.asymmetry, 0.15, 0.5);
  const double s = t < tc ? 0.5 * t / tc : 0.5 + 0.5 * (t - tc) / (1.0 - tc);
  const double base = 0.5 - 0.5 * std::cos(2.0 * kPi * s);
  const double prof = std::pow(std::clamp(base, 0.0, 1.0), std::max(0.6, p.ridgeSharpness));
  const double plungeNoise = Fbm(u / (p.plungeWavelengthM * 0.7), v / (wl * 4.0), p.seed ^ 0x9A1ULL, 2);
  const double plunge = 0.55 + 0.45 * (0.5 + 0.5 * std::sin(2.0 * kPi * u / std::max(200.0, p.plungeWavelengthM) + plungeNoise * 2.0));
  const double crag = p.cragAmpM * Ridged(f.wx * 0.011, f.wz * 0.011, p.seed ^ 0xC4A6ULL, 3) * prof;

  FoldSample out;
  out.height = std::max(0.0, (p.reliefM * prof * plunge + crag) * ampScale);
  out.crest = Smooth(0.7, 0.95, prof);
  out.valley = 1.0 - Smooth(0.05, 0.3, prof);
  return out;
}

BraidSample SampleBraidedChannels(const BraidParams& p, const LocalFrame& f, double riverMask, double widthScale)
{
  double ax = 1.0, az = 0.0;
  ResolveAxis(f, AlignMode::Slope, p.fallbackDeg, ax, az);
  const double u = f.wx * ax + f.wz * az;
  const double v = -f.wx * az + f.wz * ax;
  const int n = std::clamp(p.channelCount, 1, 12);
  const double lane = std::max(8.0, p.laneWidthM);
  const double period = lane * static_cast<double>(n);
  const double w = std::max(2.0, p.channelWidthM * std::clamp(widthScale, 0.3, 3.0));
  const double wwl = std::max(40.0, p.wanderWavelengthM);

  double chMax = 0.0;
  for (int k = 0; k < n; ++k)
  {
    const std::uint64_t ks = p.seed ^ (static_cast<std::uint64_t>(k + 1) * 0x9E3779B97F4A7C15ULL);
    const double ck = (static_cast<double>(k) + 0.5) * lane + p.wanderM * Fbm(u / wwl + k * 13.7, k * 7.1, ks, 2);
    const double wk = w * (0.55 + 0.9 * (0.5 + 0.5 * Fbm(u / (wwl * 0.6), k * 3.3 + 1.1, ks ^ 0x77ULL, 1)));
    double d = v - ck;
    d -= period * std::round(d / period);
    chMax = std::max(chMax, 1.0 - Smooth(0.35 * wk, wk, std::abs(d)));
  }

  BraidSample out;
  out.belt = p.riverBelt ? Smooth(0.02, 0.22, riverMask) : 1.0;
  out.channel = chMax * out.belt;
  out.depth = p.depthM * std::pow(chMax, 0.8) * out.belt;
  out.bar = out.belt * (1.0 - out.channel);
  return out;
}

FanSample SampleDistributaryFan(const FanParams& p, const LocalFrame& f, double ampScale)
{
  double ax = 1.0, az = 0.0;
  ResolveAxis(f, AlignMode::Slope, 0.0, ax, az);
  const double spacing = std::max(200.0, p.spacingM);
  const double halfA = std::clamp(p.halfAngleDeg, 15.0, 170.0) * kDegToRad;
  const int range = std::clamp(static_cast<int>(std::ceil(p.radiusM / spacing)) + 1, 1, 3);
  const int gx0 = static_cast<int>(std::floor(f.wx / spacing));
  const int gz0 = static_cast<int>(std::floor(f.wz / spacing));

  FanSample out;
  double bestSurf = -1.0;
  for (int dzc = -range; dzc <= range; ++dzc)
  {
    for (int dxc = -range; dxc <= range; ++dxc)
    {
      const int cx = gx0 + dxc;
      const int cz = gz0 + dzc;
      const double apx = (cx + 0.5 + (CellHash(p.seed, cx, cz, 0x11) - 0.5) * p.jitter) * spacing;
      const double apz = (cz + 0.5 + (CellHash(p.seed, cx, cz, 0x22) - 0.5) * p.jitter) * spacing;
      const double sizeK = 0.75 + 0.5 * CellHash(p.seed, cx, cz, 0x33);
      const double radius = std::max(60.0, p.radiusM * sizeK);
      const double rx = f.wx - apx;
      const double rz = f.wz - apz;
      const double r = std::hypot(rx, rz);
      if (r >= radius)
        continue;
      const double along = rx * ax + rz * az;
      const double cross = -rx * az + rz * ax;
      const double theta = std::atan2(cross, along);
      // Near the apex the fan merges with the mountain front instead of ending in a scarp.
      const double angGate = Smooth(halfA, halfA * 0.72, std::abs(theta));
      const double gate = angGate + (1.0 - angGate) * (1.0 - Smooth(0.0, radius * 0.25, r));
      const double rho = r / radius;
      const double surf = p.apexHeightM * sizeK * ampScale * std::pow(1.0 - rho, std::max(1.05, p.profileExp)) * gate;
      if (surf <= bestSurf)
        continue;
      bestSurf = surf;

      const double nThreads =
        std::clamp(static_cast<double>(std::max(1, p.channelCount)) * std::exp2(std::floor(std::log2(1.0 + r / std::max(40.0, p.bifurcationRadiusM)))), 1.0, 32.0);
      const double wander = p.meanderM / std::max(r, 30.0) * Fbm(r / 180.0, cx * 3.1 + cz * 1.7, p.seed ^ 0x5E1ULL, 2);
      const double tw = (theta + halfA) / (2.0 * halfA) * nThreads + wander * nThreads;
      const double arc = std::abs(WrapHalf(tw - 0.5)) * (2.0 * halfA / nThreads) * r;
      const double ch = (1.0 - Smooth(0.4 * p.channelWidthM, p.channelWidthM, arc)) * angGate * (1.0 - Smooth(0.85, 1.0, rho));
      out.channel = ch;
      out.fan = gate * (1.0 - Smooth(0.9, 1.0, rho));
      out.height = surf - p.channelDepthM * ch;
      out.lobe = out.fan * (1.0 - ch);
    }
  }
  return out;
}

VolcanoSample SampleVolcanoCone(const VolcanoParams& p, const LocalFrame& f, double ampScale)
{
  const double cs = std::max(100.0, p.cellSizeM);
  const double rr = std::clamp(p.radiusRatio, 0.1, 0.9);
  const int range = rr > 0.45 ? 2 : 1;
  const int gx0 = static_cast<int>(std::floor(f.wx / cs));
  const int gz0 = static_cast<int>(std::floor(f.wz / cs));
  const double a = std::clamp(p.profileA, 0.5, 4.0);
  const double b = std::clamp(p.profileB, 1.0, 4.0);
  const double cr = std::clamp(p.craterRadiusRatio, 0.0, 0.45);

  VolcanoSample out;
  double best = 0.0;
  bool any = false;
  for (int dzc = -range; dzc <= range; ++dzc)
  {
    for (int dxc = -range; dxc <= range; ++dxc)
    {
      const int cx = gx0 + dxc;
      const int cz = gz0 + dzc;
      if (CellHash(p.seed, cx, cz, 0x01) > p.presence)
        continue;
      const double ccx = (cx + 0.5 + (CellHash(p.seed, cx, cz, 0x11) - 0.5) * p.jitter) * cs;
      const double ccz = (cz + 0.5 + (CellHash(p.seed, cx, cz, 0x22) - 0.5) * p.jitter) * cs;
      const double radius = cs * rr * (0.75 + 0.5 * CellHash(p.seed, cx, cz, 0x33));
      const double hk = p.heightM * (0.6 + 0.4 * CellHash(p.seed, cx, cz, 0x44)) * ampScale;
      const double dx = f.wx - ccx;
      const double dz = f.wz - ccz;
      const double d = std::hypot(dx, dz);
      if (d >= radius)
        continue;
      const double rho = d / radius;
      const double phiWarp = 0.35 / std::max(1.0, static_cast<double>(p.gullyCount) / 8.0);
      const double phi = std::atan2(dz, dx) + Fbm(rho * 3.0, cx * 1.3 + cz * 0.7, p.seed ^ 0xA11ULL, 2) * phiWarp;

      double h = hk * std::pow(std::max(0.0, 1.0 - std::pow(rho, a)), b);
      double craterM = 0.0;
      if (cr > 1e-3 && rho < cr)
      {
        const double rim = hk * std::pow(std::max(0.0, 1.0 - std::pow(cr, a)), b);
        const double floorT = 1.0 - Smooth(0.55 * cr, cr, rho);
        h = rim - p.craterDepthM * ampScale * floorT;
        craterM = floorT;
      }
      const double flankW = Smooth(cr * 1.4 + 0.02, 0.35, rho) * (1.0 - Smooth(0.75, 0.98, rho));
      if (p.gullyCount > 0)
      {
        const double g = std::abs(std::sin(phi * static_cast<double>(p.gullyCount) * 0.5));
        h -= (1.0 - Smooth(0.0, 0.32, g)) * p.gullyDepthM * flankW * (hk / std::max(1.0, p.heightM));
      }
      const double lobes = std::max(0.0, Fbm(phi * 2.2, rho * 4.0, p.seed ^ (static_cast<std::uint64_t>(cx * 31 + cz) * 0x3BULL), 3));
      const double lavaM = lobes * Smooth(0.35, 0.6, rho) * (1.0 - Smooth(0.85, 1.0, rho));
      h += p.lavaLobeAmpM * ampScale * lavaM;

      if (!any || h > best)
      {
        best = h;
        any = true;
        out.crater = craterM;
        out.flank = 1.0 - Smooth(0.85, 1.0, rho);
        out.lava = lavaM;
      }
    }
  }
  out.height = any ? best : 0.0;
  return out;
}

GullySample SampleGullyNetwork(const GullyParams& p, const LocalFrame& f, double ampScale)
{
  double ax = 1.0, az = 0.0;
  ResolveAxis(f, AlignMode::Slope, p.fallbackDeg, ax, az);
  const double u = f.wx * ax + f.wz * az;
  const double v = -f.wx * az + f.wz * ax;
  const double stretch = 1.0 + 2.5 * std::clamp(p.anisotropy, 0.0, 1.0);
  const double wu = p.warpM * Fbm(f.wx * 0.004, f.wz * 0.004, p.seed ^ 0x3A1ULL, 2);
  const double wv = p.warpM * Fbm(f.wx * 0.004 + 9.1, f.wz * 0.004 - 4.7, p.seed ^ 0x3A2ULL, 2);
  const double wr = std::clamp(p.widthRatio, 0.03, 0.6);
  const double floorG = 1.0 - std::clamp(p.plateauFraction, 0.0, 0.9);
  const int orders = std::clamp(p.orders, 1, 4);

  double incision = 0.0;
  double gullyMax = 0.0;
  double gate = 1.0;
  for (int o = 0; o < orders; ++o)
  {
    const double lam = std::max(10.0, p.spacingM * std::pow(0.5, o));
    const double n = Fbm((u + wu) / (lam * stretch), (v + wv) / lam, p.seed ^ (static_cast<std::uint64_t>(o + 1) * 0x2545F4914F6CDD1DULL), 2);
    const double an = std::abs(n);
    const double lin = std::clamp(1.0 - an / wr, 0.0, 1.0);
    const double prof = std::pow(lin, std::max(0.6, p.sharpness));
    incision += p.depthM * std::pow(0.55, o) * prof * gate;
    gullyMax = std::max(gullyMax, lin * gate);
    // Tributaries of the next order live on the flanks of this order's valleys (dendritic hierarchy).
    gate *= floorG + (1.0 - floorG) * Smooth(wr * 4.0, wr * 0.8, an);
  }

  GullySample out;
  out.incision = std::max(0.0, incision * ampScale);
  out.gully = Smooth(0.35, 0.85, gullyMax);
  out.interfluve = 1.0 - Smooth(0.05, 0.35, incision / std::max(1.0, p.depthM));
  return out;
}

FaultSample SampleFaultBlocks(const FaultParams& p, const LocalFrame& f, double ampScale)
{
  double sx = 1.0, sz = 0.0;
  ResolveAxis(f, p.alignToStrike ? AlignMode::Strike : AlignMode::None, p.fallbackStrikeDeg, sx, sz);
  const double u = f.wx * sx + f.wz * sz;
  const double v = -f.wx * sz + f.wz * sx;
  FaultSample out;

  if (!p.rift)
  {
    const double bw = std::max(100.0, p.blockWidthM);
    const double vw = v + Fbm(u / (bw * 3.0), v / (bw * 3.0), p.seed ^ 0xB10ULL, 2) * bw * 0.18;
    const double cyc = vw / bw;
    const int bi = static_cast<int>(std::floor(cyc));
    const double t = cyc - std::floor(cyc);
    auto blockHeight = [&](int idx, double tt)
    {
      const double off = p.throwM * (2.0 * LineHash(p.seed, idx, 0x51) - 1.0);
      const bool tiltRight = LineHash(p.seed, idx, 0x52) > 0.5;
      const double decay = 0.55 + 0.45 * Smooth(-0.4, 0.4, Fbm(u / (bw * 4.0), idx * 1.7, p.seed ^ 0xD3CULL, 2));
      const double tilt = p.tiltFraction * p.throwM * ((tiltRight ? tt : 1.0 - tt) - 0.5);
      return (off * (1.0 - p.tiltFraction * 0.5) + tilt) * decay;
    };
    const double sw = std::clamp(p.scarpWidthM / bw, 0.01, 0.4);
    double h = blockHeight(bi, t);
    double scarp = 0.0;
    if (t > 1.0 - sw)
    {
      const double s = Smooth(1.0 - sw, 1.0, t);
      const double hn = blockHeight(bi + 1, 0.0);
      const double hEnd = blockHeight(bi, 1.0);
      h = h + (hn - hEnd) * s;
      scarp = 4.0 * s * (1.0 - s) * std::clamp(std::abs(hn - hEnd) / std::max(1.0, p.throwM * 0.3), 0.0, 1.0);
    }
    out.height = h * ampScale;
    out.scarp = std::clamp(scarp, 0.0, 1.0);
    out.graben = Smooth(0.0, -p.throwM * 0.4, h);
    return out;
  }

  const double period = std::max(1000.0, p.riftSpacingM);
  const double vv = v + Fbm(u / (period * 0.6), v / period, p.seed ^ 0xB20ULL, 2) * p.riftWidthM * 0.25;
  const double dv = vv - std::round(vv / period) * period;
  const double x = std::abs(dv) / std::max(50.0, p.riftWidthM * 0.5);
  const double depth = p.riftDepthM * (0.8 + 0.2 * Fbm(u / (period * 0.4), 3.3, p.seed ^ 0xB21ULL, 2));
  const int steps = std::clamp(p.stepCount, 1, 6);
  if (x < 1.0)
  {
    const double q = std::clamp((x - 0.4) / 0.6, 0.0, 1.0);
    const double sf = q * static_cast<double>(steps);
    const double si = std::floor(std::min(sf, static_cast<double>(steps) - 1e-9));
    const double fr = sf - si;
    const double stair = (si + Smooth(0.72, 1.0, fr)) / static_cast<double>(steps);
    out.height = (-depth * (1.0 - stair) + p.shoulderM * stair) * ampScale;
    out.graben = 1.0 - Smooth(0.85, 1.0, x);
    out.scarp = q > 0.0 ? Smooth(0.7, 0.8, fr) * (1.0 - Smooth(0.96, 1.0, fr)) : 0.0;
  }
  else
  {
    out.height = p.shoulderM * std::exp(-(x - 1.0) * 1.5) * ampScale;
  }
  return out;
}

IceSample SampleIceSheet(const IceParams& p, const LocalFrame& f, double bedHeight, double macroBase)
{
  const double lam = std::max(200.0, p.undulationWavelengthM);
  double surf = macroBase + p.thicknessM + p.undulationM * Fbm(f.wx / lam, f.wz / lam, p.seed ^ 0x1CEULL, 3);
  double wx = 1.0, wz = 0.0;
  ResolveAxis(f, AlignMode::Wind, 20.0, wx, wz);
  surf += p.sastrugiAmpM * std::sin(2.0 * kPi * (f.wx * wx + f.wz * wz) / 7.0 + Fbm(f.wx * 0.02, f.wz * 0.02, p.seed ^ 0x5A5ULL, 2) * 3.0);

  const double fieldN = Fbm(f.wx * 0.0012, f.wz * 0.0012, p.seed ^ 0xC2EULL, 3);
  const double thr = 0.6 - 1.2 * std::clamp(p.crevasseFieldFraction, 0.0, 1.0);
  const double field = Smooth(thr, thr + 0.12, fieldN);
  double fx = 1.0, fz = 0.0;
  ResolveAxis(f, AlignMode::Slope, 0.0, fx, fz);
  const double spacing = std::max(6.0, p.crevasseSpacingM);
  const double uf = f.wx * fx + f.wz * fz + Fbm(f.wx * 0.006, f.wz * 0.006, p.seed ^ 0xC2FULL, 2) * spacing * 0.6;
  const double crev = 1.0 - Smooth(0.04, 0.12, std::abs(WrapHalf(uf / spacing)));
  const double iceSurf = surf - p.crevasseDepthM * crev * field;

  IceSample out;
  out.height = std::max(bedHeight, iceSurf);
  out.nunatak = Smooth(-2.0, 4.0, bedHeight - iceSurf);
  out.ice = 1.0 - out.nunatak;
  out.crevasse = crev * field * out.ice;
  return out;
}

StampShape ParseStampShape(const std::string& name)
{
  if (name == "cone")
    return StampShape::Cone;
  if (name == "crater")
    return StampShape::Crater;
  if (name == "bowl")
    return StampShape::Bowl;
  if (name == "column")
    return StampShape::Column;
  if (name == "mesa")
    return StampShape::Mesa;
  if (name == "ridge")
    return StampShape::Ridge;
  return StampShape::Dome;
}

StampSample SampleFeatureStamp(const StampParams& p, const LocalFrame& f, double densityScale, double ampScale)
{
  const double cs = std::max(8.0, p.cellSizeM);
  const double elong = std::clamp(p.elongation, 1.0, 8.0);
  const double sizeVar = std::clamp(p.sizeVariation, 0.0, 0.9);
  const int range = std::clamp(static_cast<int>(std::ceil(p.radiusRatio * elong * (1.0 + sizeVar) * 1.25 + p.warpM / cs)), 1, 3);
  const double dens = std::clamp(p.density * densityScale, 0.0, 1.0);
  const int gx0 = static_cast<int>(std::floor(f.wx / cs));
  const int gz0 = static_cast<int>(std::floor(f.wz / cs));
  double baseAx = 1.0, baseAz = 0.0;
  ResolveAxis(f, p.align, p.fallbackDeg, baseAx, baseAz);
  double qx = f.wx, qz = f.wz;
  if (p.warpM > 0.0)
  {
    qx += p.warpM * Fbm(f.wx / (cs * 1.3), f.wz / (cs * 1.3), p.seed ^ 0x7A1ULL, 2);
    qz += p.warpM * Fbm(f.wx / (cs * 1.3) + 5.7, f.wz / (cs * 1.3) - 2.9, p.seed ^ 0x7A2ULL, 2);
  }

  double posMax = 0.0, negMin = 0.0, maskMax = 0.0, waterMax = 0.0;
  for (int dzc = -range; dzc <= range; ++dzc)
  {
    for (int dxc = -range; dxc <= range; ++dxc)
    {
      const int cx = gx0 + dxc;
      const int cz = gz0 + dzc;
      const double hVal = CellHash(p.seed, cx, cz, 0x01);
      if (hVal > dens + 0.08)
        continue;
      const double densGate = Smooth(hVal - 0.08, hVal + 0.08, dens);
      const double ccx = (cx + 0.5 + (CellHash(p.seed, cx, cz, 0x11) - 0.5) * p.jitter) * cs;
      const double ccz = (cz + 0.5 + (CellHash(p.seed, cx, cz, 0x22) - 0.5) * p.jitter) * cs;
      const double sizeK = 1.0 + sizeVar * (2.0 * CellHash(p.seed, cx, cz, 0x33) - 1.0);
      const double radius = std::max(2.0, cs * p.radiusRatio * sizeK);
      const double hk = std::abs(p.heightM) * sizeK * ampScale * densGate;
      double ax = baseAx, az = baseAz;
      if (p.align == AlignMode::None)
      {
        const double ang = 2.0 * kPi * CellHash(p.seed, cx, cz, 0x44);
        ax = std::cos(ang);
        az = std::sin(ang);
      }
      const double rx = qx - ccx;
      const double rz = qz - ccz;
      const double along = rx * ax + rz * az;
      const double cross = -rx * az + rz * ax;
      const double rho = std::hypot(along / elong, cross) / radius;
      if (rho >= 1.25)
        continue;

      double h = 0.0;
      double water = 0.0;
      switch (p.shape)
      {
        case StampShape::Cone:
        {
          h = hk * std::pow(std::max(0.0, 1.0 - rho), 1.15);
          const double cr = std::clamp(p.craterRatio, 0.0, 0.6);
          if (cr > 1e-3 && rho < cr)
          {
            const double rim = hk * std::pow(1.0 - cr, 1.15);
            h = rim - hk * 0.35 * (1.0 - Smooth(0.5 * cr, cr, rho));
          }
          break;
        }
        case StampShape::Crater:
        {
          const double floorT = 1.0 - Smooth(0.45, 0.75, rho);
          const double rimT = Smooth(0.55, 0.8, rho) * (1.0 - Smooth(0.85, 1.2, rho));
          h = -hk * floorT + hk * p.rimRatio * rimT;
          water = p.waterFill ? Smooth(0.5, 0.62, floorT) : 0.0;
          break;
        }
        case StampShape::Bowl:
        {
          const double t = 1.0 - Smooth(0.0, 1.0, rho);
          h = -hk * Smooth(0.0, 0.55, t);
          water = p.waterFill ? Smooth(0.5, 0.56, t) : 0.0;
          break;
        }
        case StampShape::Dome: h = hk * std::pow(std::max(0.0, 1.0 - rho * rho), 1.6); break;
        case StampShape::Column: h = hk * (1.0 - Smooth(0.62, 0.92, rho)) * (1.0 + 0.06 * Fbm(f.wx * 0.08, f.wz * 0.08, p.seed ^ 0xC01ULL, 2)); break;
        case StampShape::Mesa: h = hk * (1.0 - std::pow(Smooth(0.55, 1.0, rho), 0.6)); break;
        case StampShape::Ridge: h = hk * std::pow(std::max(0.0, 1.0 - rho * rho), 1.2); break;
      }
      if (h > 0.0)
        posMax = std::max(posMax, h);
      else
        negMin = std::min(negMin, h);
      maskMax = std::max(maskMax, 1.0 - Smooth(0.7, 1.0, rho));
      waterMax = std::max(waterMax, water);
    }
  }
  StampSample out;
  out.delta = posMax + negMin;
  out.mask = maskMax;
  out.water = waterMax;
  return out;
}

DunePatternSample SampleLinearDune(const LocalFrame& f, double wavelengthM, double heightM, double interduneFlat, std::uint64_t seed)
{
  double ax = 1.0, az = 0.0;
  ResolveAxis(f, AlignMode::Wind, 28.0, ax, az);
  const double wl = std::max(20.0, wavelengthM);
  const double u = f.wx * ax + f.wz * az;
  const double v = -f.wx * az + f.wz * ax;
  const double vw = v + Fbm(u / (wl * 4.0), v / (wl * 4.0), seed ^ 0x5E1FULL, 2) * wl * 0.45;
  const double d = std::abs(WrapHalf(vw / wl)) * 2.0;
  const double active = std::max(0.2, 1.0 - std::clamp(interduneFlat, 0.0, 0.75));
  const double x = d / active;
  const double env = 0.7 + 0.3 * Fbm(u / (wl * 2.5), v / (wl * 6.0), seed ^ 0x5E20ULL, 2);
  const double halfRunM = active * wl * 0.5;
  const double hMax = std::min(heightM * env, kSandReposeTan * halfRunM / 1.35);

  DunePatternSample out;
  if (x < 1.0)
  {
    const double c = 1.0 - x;
    out.height = hMax * std::pow(c, 1.35);
    out.crest = Smooth(0.85, 1.0, c);
    out.slip = Smooth(0.1, 0.3, c) * (1.0 - Smooth(0.7, 0.9, c));
    out.interdune = 1.0 - Smooth(0.0, 0.15, c);
  }
  else
  {
    out.interdune = 1.0;
  }
  return out;
}

DunePatternSample SampleStarDune(const LocalFrame& f, double wavelengthM, double heightM, std::uint64_t seed)
{
  const double cs = std::max(30.0, wavelengthM * 1.6);
  const int gx0 = static_cast<int>(std::floor(f.wx / cs));
  const int gz0 = static_cast<int>(std::floor(f.wz / cs));
  DunePatternSample out;
  double best = 0.0;
  for (int dzc = -1; dzc <= 1; ++dzc)
  {
    for (int dxc = -1; dxc <= 1; ++dxc)
    {
      const int cx = gx0 + dxc;
      const int cz = gz0 + dzc;
      const double ccx = (cx + 0.5 + (CellHash(seed, cx, cz, 0x11) - 0.5) * 0.6) * cs;
      const double ccz = (cz + 0.5 + (CellHash(seed, cx, cz, 0x22) - 0.5) * 0.6) * cs;
      const double radius = cs * 0.8;
      const double dx = f.wx - ccx;
      const double dz = f.wz - ccz;
      const double r = std::hypot(dx, dz);
      if (r >= radius * 1.4)
        continue;
      const double arms = 3.0 + std::floor(CellHash(seed, cx, cz, 0x33) * 3.0);
      const double rot = 2.0 * kPi * CellHash(seed, cx, cz, 0x44);
      const double phi = std::atan2(dz, dx) + Fbm(r / (radius * 0.6), cx * 2.1 + cz, seed ^ 0x57A1ULL, 2) * 0.5;
      const double armM = std::pow(0.5 + 0.5 * std::cos(arms * (phi - rot)), 4.0);
      const double hk = std::min(heightM * (0.7 + 0.3 * CellHash(seed, cx, cz, 0x55)), kSandReposeTan * radius * 0.7);
      const double peak = r < radius ? std::pow(1.0 - r / radius, 1.4) : 0.0;
      const double armFade = Smooth(0.0, radius * 0.25, r);
      const double armFall = std::exp(-r / (radius * 0.9)) * (1.0 - Smooth(radius * 0.6, radius * 1.4, r));
      const double h = hk * std::max(peak * (0.6 + 0.4 * armM * armFade), armM * armFade * armFall * 0.55);
      if (h > best)
      {
        best = h;
        out.crest = Smooth(0.6, 0.95, armM) * Smooth(0.0, 0.3, armFall);
        out.slip = Smooth(0.2, 0.5, armM) * (1.0 - Smooth(0.85, 1.0, armM));
      }
    }
  }
  out.height = best;
  out.interdune = 1.0 - Smooth(0.0, std::max(1.0, heightM * 0.12), best);
  return out;
}
} // namespace Derivia::WorldGen::Geomorph
