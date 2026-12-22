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

double Quintic(double t)
{
  t = std::clamp(t, 0.0, 1.0);
  return t * t * t * (t * (t * 6.0 - 15.0) + 10.0);
}

double SmoothMax(double a, double b, double k)
{
  if (k <= 1e-9)
    return std::max(a, b);
  const double h = std::clamp(0.5 + 0.5 * (b - a) / k, 0.0, 1.0);
  return a + (b - a) * h + k * h * (1.0 - h);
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

/// Rotate unit vector `(ax, az)` by angle `rad`.
void RotateVec(double ax, double az, double rad, double& outX, double& outZ)
{
  const double c = std::cos(rad);
  const double s = std::sin(rad);
  outX = ax * c - az * s;
  outZ = ax * s + az * c;
}

/// Smooth 2x2 tile-anchored partition-of-unity blend for continuous directional operators.
/// Each corner anchor `(cx * S, cz * S)` queries its own local terrain direction and evaluates
/// the operator in anchor-relative coordinates `(|dx|, |dz| <= S)`, eliminating origin lever-arm
/// frequency blowup at arbitrary planetary coordinates.
template <typename EvalFn>
void EvalFlowPatch2x2(const LocalFrame& f, AlignMode mode, double fallbackDeg, double tileSizeM, EvalFn&& fn)
{
  const double s = std::max(120.0, tileSizeM);
  const int gx = static_cast<int>(std::floor(f.wx / s));
  const int gz = static_cast<int>(std::floor(f.wz / s));
  const double fx = f.wx / s - static_cast<double>(gx);
  const double fz = f.wz / s - static_cast<double>(gz);
  const double wx0 = Quintic(1.0 - fx);
  const double wx1 = 1.0 - wx0;
  const double wz0 = Quintic(1.0 - fz);
  const double wz1 = 1.0 - wz0;

  const double wxs[2] = { wx0, wx1 };
  const double wzs[2] = { wz0, wz1 };
  for (int j = 0; j < 2; ++j)
  {
    const int cz = gz + j;
    const double pz = static_cast<double>(cz) * s;
    for (int i = 0; i < 2; ++i)
    {
      const double w = wxs[i] * wzs[j];
      if (w <= 1e-6)
        continue;
      const int cx = gx + i;
      const double px = static_cast<double>(cx) * s;
      double ax = 1.0, az = 0.0;
      ResolveAxisAt(f, px, pz, mode, fallbackDeg, ax, az);
      const double rx = f.wx - px;
      const double rz = f.wz - pz;
      const double u = rx * ax + rz * az;
      const double v = -rx * az + rz * ax;
      fn(cx, cz, u, v, w);
    }
  }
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
  if (name == "river")
    return AlignMode::River;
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
  else if (mode == AlignMode::River)
  {
    if (f.riverMask > 0.01)
    {
      x = f.riverFlowX;
      z = f.riverFlowZ;
    }
    else
    {
      x = f.slopeX;
      z = f.slopeZ;
    }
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

void ResolveAxisAt(const LocalFrame& f, double px, double pz, AlignMode mode, double fallbackDeg, double& ax, double& az)
{
  if (mode != AlignMode::None && f.axisQuery != nullptr)
  {
    double qx = 0.0, qz = 0.0;
    if (f.axisQuery(f.axisCtx, px, pz, mode, qx, qz))
    {
      const double len = std::hypot(qx, qz);
      if (len > 1e-4)
      {
        ax = qx / len;
        az = qz / len;
        return;
      }
    }
  }
  ResolveAxis(f, mode, fallbackDeg, ax, az);
}

// ---------------------------------------------------------------------------------------
// Fold belt: origin-invariant, curved virgate ("hair-bundle") fold plumes with en-echelon
// plunging terminations and 2-order self-similar parasitic fold hierarchy.
FoldSample SampleFoldRidges(const FoldParams& p, const LocalFrame& f, double ampScale)
{
  const double wl = std::max(60.0, p.wavelengthM);
  const double tileS = std::clamp(wl * 2.75, 420.0, 5200.0);
  const double rU = tileS * 1.18;
  const double rV = tileS * 1.14;
  constexpr double kJitter = 0.48;
  const AlignMode alignMode = p.alignToStrike ? AlignMode::Strike : AlignMode::None;
  const double tc = std::clamp(0.5 - 0.3 * p.asymmetry, 0.15, 0.5);
  const double sharp = std::max(0.6, p.ridgeSharpness);
  const double relEff = std::max(1.0, p.reliefM) * ampScale;

  // World-space sinuous warp (strictly origin-invariant, shared across overlapping tiles)
  const double bendBase = Fbm(f.wx / (wl * 2.9), f.wz / (wl * 2.9), p.seed ^ 0xF01DULL, 3) * wl * 0.42;
  const double bendFine = Fbm(f.wx / (wl * 1.35) + 7.3, f.wz / (wl * 1.35) - 4.1, p.seed ^ 0xF02EULL, 2) * wl * 0.14;

  auto evalPlumeOrder = [&](double ordWl, double ordTileS, double splayAmt, double rotDeg, std::uint64_t salt, double& outProf, double& outEnv)
  {
    const double ru = ordTileS * 1.18;
    const double rv = ordTileS * 1.14;
    const int gx0 = static_cast<int>(std::floor(f.wx / ordTileS));
    const int gz0 = static_cast<int>(std::floor(f.wz / ordTileS));
    double bestProf = 0.0;
    double bestEnv = 0.0;
    for (int dzc = -1; dzc <= 1; ++dzc)
    {
      for (int dxc = -1; dxc <= 1; ++dxc)
      {
        const int cx = gx0 + dxc;
        const int cz = gz0 + dzc;
        const double px = (static_cast<double>(cx) + 0.5 + (CellHash(p.seed, cx, cz, salt ^ 0x11ULL) - 0.5) * kJitter) * ordTileS;
        const double pz = (static_cast<double>(cz) + 0.5 + (CellHash(p.seed, cx, cz, salt ^ 0x22ULL) - 0.5) * kJitter) * ordTileS;
        const double rx = f.wx - px;
        const double rz = f.wz - pz;
        if (std::abs(rx) > ru * 1.42 || std::abs(rz) > ru * 1.42)
          continue;

        double ax = 1.0, az = 0.0;
        ResolveAxisAt(f, px, pz, alignMode, p.fallbackStrikeDeg, ax, az);
        // Subtle per-plume orientation dispersion + secondary splay angle
        const double yawJitter = (CellHash(p.seed, cx, cz, salt ^ 0x33ULL) - 0.5) * 26.0;
        const double rotSign = (CellHash(p.seed, cx, cz, salt ^ 0x35ULL) > 0.5) ? 1.0 : -1.0;
        RotateVec(ax, az, (yawJitter + rotSign * rotDeg) * kDegToRad, ax, az);

        const double u = rx * ax + rz * az;
        const double v = -rx * az + rz * ax;
        const double nu = std::abs(u) / ru;
        const double nv = std::abs(v) / rv;
        if (nu >= 1.0 || nv >= 1.0)
          continue;

        const double bundleEnv = (1.0 - Smooth(0.42, 1.0, nu)) * (1.0 - Smooth(0.42, 1.0, nv));
        if (bundleEnv <= 1e-4)
          continue;

        // Graceful parabolic sweep + hair-bundle splaying from root (s=0) toward diverging tips (s=1)
        const double kappa = (CellHash(p.seed, cx, cz, salt ^ 0x44ULL) - 0.5) * 0.54;
        const double s = std::clamp((u / ru) * 0.5 + 0.5, 0.0, 1.0);
        const double splayK = 1.0 + splayAmt * (s * s * (1.2 - 0.2 * s));
        const double vArc = v - kappa * (u * u) / ordTileS + bendBase * (ordWl / wl) + bendFine;
        const double vSplay = vArc / splayK;

        const double phaseOff = CellHash(p.seed, cx, cz, salt ^ 0x55ULL);
        const double phase = vSplay / ordWl + phaseOff;
        const int strandId = static_cast<int>(std::floor(phase));
        const double t = phase - static_cast<double>(strandId);

        // Per-strand amplitude & finite staggered plunge: some ridges die out naturally into terrain
        const double hAmp = CellHash(p.seed, cx * 41 + strandId, cz * 59 - strandId * 7, salt ^ 0x66ULL);
        const double strandWeight = (hAmp < 0.16) ? (0.12 + hAmp * 1.5) : (0.58 + 0.52 * hAmp);
        const double uMid = (CellHash(p.seed, cx * 29 - strandId, cz * 37 + strandId * 5, salt ^ 0x77ULL) - 0.5) * 0.45 * ru;
        const double uSpan = ru * (0.48 + 0.48 * CellHash(p.seed, cx * 19 + strandId * 3, cz * 43, salt ^ 0x88ULL));
        const double strandPlunge = 1.0 - Smooth(0.32, 1.0, std::abs(u - uMid) / std::max(80.0, uSpan));

        // Vergent fold cross-section (asymmetric forelimb / backlimb)
        const double sv = (t < tc) ? (0.5 * t / tc) : (0.5 + 0.5 * (t - tc) / (1.0 - tc));
        const double base = 0.5 - 0.5 * std::cos(2.0 * kPi * sv);
        const double prof = std::pow(std::clamp(base, 0.0, 1.0), sharp) * strandWeight * strandPlunge * bundleEnv;
        bestProf = SmoothMax(bestProf, prof, 0.14);
        bestEnv = std::max(bestEnv, bundleEnv * strandPlunge);
      }
    }
    outProf = std::clamp(bestProf, 0.0, 1.25);
    outEnv = std::clamp(bestEnv, 0.0, 1.0);
  };

  // Order 1: Master virgate fold belt
  double prof1 = 0.0, env1 = 0.0;
  evalPlumeOrder(wl, tileS, 0.52, 0.0, 0x101ULL, prof1, env1);

  // Order 2: Self-similar splayed secondary parasitic fold ribs branching off Order 1
  double prof2 = 0.0, env2 = 0.0;
  evalPlumeOrder(wl * 0.46, std::clamp(tileS * 0.54, 240.0, 2600.0), 0.62, 24.0, 0x202ULL, prof2, env2);

  // Combine self-similar orders smoothly + broad along-strike plunge modulation
  const double macroPlunge = 0.72 + 0.28 * (0.5 + 0.5 * Fbm(f.wx / std::max(300.0, p.plungeWavelengthM), f.wz / std::max(300.0, p.plungeWavelengthM), p.seed ^ 0x9A1ULL, 2));
  const double combinedProf = SmoothMax(prof1, prof2 * 0.44 * (0.40 + 0.60 * env1), 0.12) * macroPlunge;

  // Order 3: Rocky crest crags & fine spurs
  const double crag = p.cragAmpM * Ridged(f.wx * 0.0085, f.wz * 0.0085, p.seed ^ 0xC4A6ULL, 3) * Smooth(0.15, 0.85, combinedProf);

  FoldSample out;
  out.height = std::max(0.0, relEff * combinedProf + crag * ampScale);
  out.crest = Smooth(0.58, 0.92, combinedProf);
  out.valley = 1.0 - Smooth(0.06, 0.34, combinedProf);
  return out;
}

// ---------------------------------------------------------------------------------------
// Braided river plain: continuous anastomosing threads separated by elongated gravel bars.
// In river-belt mode, evaluates directly in continuous curvilinear river coordinates (u, v)
// with world-space FBM wandering -- completely eliminating 2x2 flow-patch diagonal seams and
// disconnected worm fragments while confining channels strictly inside the valley corridor.
BraidSample SampleBraidedChannels(const BraidParams& p, const LocalFrame& f, double riverMask, double widthScale)
{
  const int n = std::clamp(p.channelCount, 1, 12);
  const double lane = std::max(8.0, p.laneWidthM);
  const double w = std::max(2.0, p.channelWidthM * std::clamp(widthScale, 0.3, 3.0));
  const double wwl = std::max(60.0, p.wanderWavelengthM);

  double chMax = 0.0;
  BraidSample out;

  if (p.riverBelt)
  {
    out.belt = Smooth(0.02, 0.24, riverMask);
    if (out.belt <= 1.0e-5)
      return out;

    double fx = f.riverFlowX;
    double fz = f.riverFlowZ;
    const double fLen = std::hypot(fx, fz);
    if (fLen > 1.0e-4)
    {
      fx /= fLen;
      fz /= fLen;
    }
    else
    {
      ResolveAxis(f, AlignMode::River, p.fallbackDeg, fx, fz);
    }

    const double u = f.wx * fx + f.wz * fz;
    const double v = (std::abs(f.riverSignedDistM) < 5.0e4) ? f.riverSignedDistM : (-f.wx * fz + f.wz * fx);
    const double halfBelt = std::max(lane * static_cast<double>(n) * 0.42, 85.0);
    const double wanderAmp = std::min(p.wanderM, halfBelt * 0.46);
    const double mainIdx = 0.5 * static_cast<double>(n - 1);

    for (int k = 0; k < n; ++k)
    {
      const std::uint64_t ks = p.seed ^ (static_cast<std::uint64_t>(k + 1) * 0x9E3779B97F4A7C15ULL);
      const double laneFrac = (n > 1) ? ((static_cast<double>(k) / static_cast<double>(n - 1)) * 2.0 - 1.0) : 0.0;
      const double baseV = laneFrac * halfBelt * 0.72;
      const double nLow = Fbm(f.wx / wwl + k * 7.31, f.wz / wwl - k * 5.17, ks, 2);
      const double nSin = std::sin((u / (wwl * 0.44)) + static_cast<double>(k) * 1.93 + 1.65 * nLow);
      const double ck = baseV + wanderAmp * (0.52 * nLow + 0.48 * nSin);

      const bool isPrimary = (std::abs(static_cast<double>(k) - mainIdx) <= 0.55);
      const double widthVar = 0.72 + 0.56 * (0.5 + 0.5 * Fbm(f.wx / (wwl * 0.65) + k * 3.1, f.wz / (wwl * 0.65) + 1.7, ks ^ 0x77ULL, 1));
      const double halfW = 0.5 * w * widthVar * (isPrimary ? 1.28 : 0.92);
      const double dist = std::abs(v - ck);
      const double thread = 1.0 - Smooth(0.32 * halfW, 1.18 * halfW, dist);
      chMax = std::max(chMax, thread);
    }

    // Smoothly taper outer braid threads near the valley wall edge so threads stay inside the corridor
    const double edgeTaper = 1.0 - Smooth(halfBelt * 0.85, halfBelt * 1.28, std::abs(v));
    chMax = std::clamp(chMax * (0.30 + 0.70 * edgeTaper), 0.0, 1.0);
  }
  else
  {
    const double period = lane * static_cast<double>(n);
    const double tileS = std::clamp(std::max(period * 2.4, wwl * 2.0), 400.0, 3200.0);
    double chAccum = 0.0;
    EvalFlowPatch2x2(f,
                     AlignMode::Slope,
                     p.fallbackDeg,
                     tileS,
                     [&](int cx, int cz, double u, double v, double weight)
                     {
                       const double uOff = CellHash(p.seed, cx, cz, 0xB01ULL) * wwl;
                       const double vOff = CellHash(p.seed, cx, cz, 0xB02ULL) * period;
                       double chLocal = 0.0;
                       for (int k = 0; k < n; ++k)
                       {
                         const std::uint64_t ks = p.seed ^ (static_cast<std::uint64_t>(k + 1) * 0x9E3779B97F4A7C15ULL);
                         const double ck = (static_cast<double>(k) + 0.5) * lane + p.wanderM * Fbm((u + uOff) / wwl + k * 13.7, k * 7.1, ks, 2);
                         const double wk = w * (0.55 + 0.9 * (0.5 + 0.5 * Fbm((u + uOff) / (wwl * 0.6), k * 3.3 + 1.1, ks ^ 0x77ULL, 1)));
                         double d = (v + vOff) - ck;
                         d -= period * std::round(d / period);
                         chLocal = std::max(chLocal, 1.0 - Smooth(0.35 * wk, wk, std::abs(d)));
                       }
                       chAccum += chLocal * weight;
                     });
    chMax = std::clamp(chAccum, 0.0, 1.0);
    out.belt = 1.0;
  }

  out.channel = chMax * out.belt;
  out.depth = p.depthM * std::pow(chMax, 0.8) * out.belt;
  out.bar = out.belt * (1.0 - out.channel);
  return out;
}

// ---------------------------------------------------------------------------------------
// Distributary fan: alluvial fans (bajada) and river deltas, aligned at each fan apex.
FanSample SampleDistributaryFan(const FanParams& p, const LocalFrame& f, double ampScale)
{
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
      double ax = 1.0, az = 0.0;
      ResolveAxisAt(f, apx, apz, AlignMode::Slope, 0.0, ax, az);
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

// ---------------------------------------------------------------------------------------
// Volcanic edifices: stratovolcano, shield, caldera.
// Strictly zero radial gullies inside summit/caldera craters; organic 2-order branching
// meandering barrancos on outer flanks only.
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

      const std::uint64_t cSeed =
        p.seed ^ (static_cast<std::uint64_t>(static_cast<std::int64_t>(cx) * 73856093LL) ^ static_cast<std::uint64_t>(static_cast<std::int64_t>(cz) * 19349663LL));
      const double rho = d / radius;
      // Subtle organic rim undulation so calderas and volcanic bases are not compass circles
      const double rimWarp = 1.0 + 0.08 * Fbm(dx / std::max(80.0, radius * 0.42), dz / std::max(80.0, radius * 0.42), cSeed ^ 0xA10ULL, 2);
      const double crEff = std::clamp(cr * rimWarp, 0.0, 0.48);

      double h = hk * std::pow(std::max(0.0, 1.0 - std::pow(rho, a)), b);
      double craterM = 0.0;
      if (crEff > 1e-3 && rho < crEff)
      {
        const double rimBase = hk * std::pow(std::max(0.0, 1.0 - std::pow(cr, a)), b);
        const double rimLocal = hk * std::pow(std::max(0.0, 1.0 - std::pow(crEff, a)), b);
        const double floorH = rimBase - p.craterDepthM * ampScale;
        const double floorT = 1.0 - Smooth(0.62 * crEff, crEff, rho);
        h = rimLocal * (1.0 - floorT) + floorH * floorT;
        craterM = floorT;
      }

      // Outer flank gate: strictly starts OUTSIDE the crater rim for ALL crater ratios (including 0.36+ calderas!)
      const double flankStart = std::min(0.80, crEff * 1.12 + 0.04);
      const double flankPeak = std::min(0.89, flankStart + 0.14);
      const double flankW = Smooth(flankStart, flankPeak, rho) * (1.0 - Smooth(0.76, 0.98, rho)) * (1.0 - Smooth(0.0, 0.05, craterM));

      // Cartesian domain-warped meandering 2-order branching radial barrancos (outer flanks only!)
      if (p.gullyCount > 0 && flankW > 1e-4)
      {
        const double warpScale = std::max(60.0, radius * 0.24);
        const double wDx = dx + Fbm(f.wx / warpScale, f.wz / warpScale, cSeed ^ 0xA11ULL, 3) * (radius * 0.12);
        const double wDz = dz + Fbm(f.wx / warpScale + 6.7, f.wz / warpScale - 4.3, cSeed ^ 0xA12ULL, 3) * (radius * 0.12);
        const double phiW = std::atan2(wDz, wDx);

        // Order 1: primary barrancos with per-gully depth variation
        const double n1 = static_cast<double>(p.gullyCount);
        const double ph1 = (phiW + kPi) / (2.0 * kPi) * n1;
        const int gIdx1 = static_cast<int>(std::floor(ph1));
        const double gAmp1 = 0.45 + 0.75 * CellHash(cSeed, gIdx1, 1, 0xB1ULL);
        const double gDist1 = std::abs(WrapHalf(ph1 - 0.5)) * 2.0;
        const double carve1 = (1.0 - Smooth(0.0, 0.34, gDist1)) * gAmp1;

        // Order 2: bifurcating lower-flank secondary rills appearing below mid-flank
        const double n2 = n1 * 2.0;
        const double ph2 = (phiW + kPi) / (2.0 * kPi) * n2 + 0.25 + 0.35 * Fbm(rho * 4.0, phiW * 2.0, cSeed ^ 0xB2ULL, 2);
        const int gIdx2 = static_cast<int>(std::floor(ph2));
        const double gAmp2 = 0.35 + 0.65 * CellHash(cSeed, gIdx2, 2, 0xB3ULL);
        const double gDist2 = std::abs(WrapHalf(ph2 - 0.5)) * 2.0;
        const double lowerGate = Smooth(flankPeak + 0.06, std::min(0.92, flankPeak + 0.24), rho);
        const double carve2 = (1.0 - Smooth(0.0, 0.30, gDist2)) * gAmp2 * 0.52 * lowerGate;

        const double totalCarve = SmoothMax(carve1, carve2, 0.18);
        h -= totalCarve * p.gullyDepthM * flankW * (hk / std::max(1.0, p.heightM));
      }

      const double phiRaw = std::atan2(dz, dx);
      const double lobes = std::max(0.0, Fbm(f.wx / std::max(80.0, radius * 0.22), f.wz / std::max(80.0, radius * 0.22), cSeed ^ 0x3BULL, 3));
      const double lobeRadial = Smooth(std::max(0.32, crEff + 0.12), std::min(0.85, std::max(0.55, crEff + 0.32)), rho) * (1.0 - Smooth(0.84, 1.0, rho));
      const double lavaM = lobes * lobeRadial * (0.7 + 0.3 * std::sin(phiRaw * 3.0 + CellHash(p.seed, cx, cz, 0x55) * 6.28)) * (1.0 - Smooth(0.0, 0.05, craterM));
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

// ---------------------------------------------------------------------------------------
// Dendritic gully network: origin-invariant flow-patch multi-order valleys.
GullySample SampleGullyNetwork(const GullyParams& p, const LocalFrame& f, double ampScale)
{
  const double stretch = 1.0 + 2.5 * std::clamp(p.anisotropy, 0.0, 1.0);
  const double wu = p.warpM * Fbm(f.wx * 0.004, f.wz * 0.004, p.seed ^ 0x3A1ULL, 2);
  const double wv = p.warpM * Fbm(f.wx * 0.004 + 9.1, f.wz * 0.004 - 4.7, p.seed ^ 0x3A2ULL, 2);
  const double wr = std::clamp(p.widthRatio, 0.03, 0.6);
  const double floorG = 1.0 - std::clamp(p.plateauFraction, 0.0, 0.9);
  const int orders = std::clamp(p.orders, 1, 4);
  const double tileS = std::clamp(p.spacingM * 3.5, 420.0, 2800.0);

  double incAccum = 0.0;
  double gullyAccum = 0.0;
  EvalFlowPatch2x2(f,
                   AlignMode::Slope,
                   p.fallbackDeg,
                   tileS,
                   [&](int cx, int cz, double u, double v, double weight)
                   {
                     const double uSeed = CellHash(p.seed, cx, cz, 0x3A3ULL) * 37.0;
                     const double vSeed = CellHash(p.seed, cx, cz, 0x3A4ULL) * 37.0;
                     double incision = 0.0;
                     double gullyMax = 0.0;
                     double gate = 1.0;
                     for (int o = 0; o < orders; ++o)
                     {
                       const double lam = std::max(10.0, p.spacingM * std::pow(0.5, o));
                       const double n = Fbm((u + wu) / (lam * stretch) + uSeed, (v + wv) / lam + vSeed, p.seed ^ (static_cast<std::uint64_t>(o + 1) * 0x2545F4914F6CDD1DULL), 2);
                       const double an = std::abs(n);
                       const double lin = std::clamp(1.0 - an / wr, 0.0, 1.0);
                       const double prof = std::pow(lin, std::max(0.6, p.sharpness));
                       incision += p.depthM * std::pow(0.55, o) * prof * gate;
                       gullyMax = std::max(gullyMax, lin * gate);
                       gate *= floorG + (1.0 - floorG) * Smooth(wr * 4.0, wr * 0.8, an);
                     }
                     incAccum += incision * weight;
                     gullyAccum += gullyMax * weight;
                   });

  GullySample out;
  out.incision = std::max(0.0, incAccum * ampScale);
  out.gully = Smooth(0.35, 0.85, gullyAccum);
  out.interfluve = 1.0 - Smooth(0.05, 0.35, incAccum / std::max(1.0, p.depthM));
  return out;
}

// ---------------------------------------------------------------------------------------
// Fault blocks: origin-invariant tile-anchored curved en-echelon horst/graben & rifts.
FaultSample SampleFaultBlocks(const FaultParams& p, const LocalFrame& f, double ampScale)
{
  const AlignMode alignMode = p.alignToStrike ? AlignMode::Strike : AlignMode::None;
  const double tileS = p.rift ? std::clamp(p.riftSpacingM * 1.15, 3200.0, 9600.0) : std::clamp(p.blockWidthM * 2.4, 1400.0, 5600.0);

  double hAcc = 0.0;
  double scAcc = 0.0;
  double grAcc = 0.0;

  EvalFlowPatch2x2(f,
                   alignMode,
                   p.fallbackStrikeDeg,
                   tileS,
                   [&](int cx, int cz, double u, double v, double weight)
                   {
                     const double uCurve = Fbm(f.wx / (tileS * 0.9), f.wz / (tileS * 0.9), p.seed ^ 0xB10ULL, 2);
                     const double kappa = (CellHash(p.seed, cx, cz, 0xB11ULL) - 0.5) * 0.28;
                     if (!p.rift)
                     {
                       const double bw = std::max(100.0, p.blockWidthM);
                       const double vw = v - kappa * (u * u) / tileS + uCurve * bw * 0.24 + CellHash(p.seed, cx, cz, 0xB12ULL) * bw;
                       const double cyc = vw / bw;
                       const int bi = static_cast<int>(std::floor(cyc));
                       const double t = cyc - static_cast<double>(bi);
                       auto blockHeight = [&](int idx, double tt)
                       {
                         const double off = p.throwM * (2.0 * CellHash(p.seed, cx * 31 + idx, cz * 47, 0x51) - 1.0);
                         const bool tiltRight = CellHash(p.seed, cx * 31 + idx, cz * 47, 0x52) > 0.5;
                         // En-echelon relay-ramp taper: fault throw dies out smoothly toward block tips
                         const double alongN = Fbm(u / (bw * 2.8) + idx * 1.9, static_cast<double>(cx + cz) * 0.7, p.seed ^ 0xD3CULL, 2);
                         const double decay = Smooth(-0.55, 0.35, alongN);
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
                       hAcc += h * weight;
                       scAcc += std::clamp(scarp, 0.0, 1.0) * weight;
                       grAcc += Smooth(0.0, -p.throwM * 0.4, h) * weight;
                     }
                     else
                     {
                       const double period = std::max(1000.0, p.riftSpacingM);
                       // En-echelon structural relay bending along tectonic strike (never ruler-straight across cells)
                       const double riftSwirl = Fbm(f.wx / (period * 0.72), f.wz / (period * 0.72), p.seed ^ 0xB25ULL, 2) * p.riftWidthM * 0.65;
                       const double vv = v - kappa * 1.45 * (u * u) / tileS + uCurve * p.riftWidthM * 0.42 + riftSwirl;
                       const double dv = vv - std::round(vv / period) * period;
                       const double x = std::abs(dv) / std::max(50.0, p.riftWidthM * 0.5);
                       const double depth = p.riftDepthM * (0.75 + 0.25 * Fbm(f.wx / (period * 0.4), f.wz / (period * 0.4), p.seed ^ 0xB21ULL, 2));
                       const double alongGate = 0.65 + 0.35 * Smooth(-0.55, 0.40, Fbm(u / (period * 0.85) + cx * 1.7, cz * 2.3, p.seed ^ 0xB27ULL, 2));
                       const int steps = std::clamp(p.stepCount, 1, 6);
                       double h = 0.0, gr = 0.0, sc = 0.0;
                       if (x < 1.0)
                       {
                         const double q = std::clamp((x - 0.4) / 0.6, 0.0, 1.0);
                         const double sf = q * static_cast<double>(steps);
                         const double si = std::floor(std::min(sf, static_cast<double>(steps) - 1e-9));
                         const double fr = sf - si;
                         const double stair = (si + Smooth(0.72, 1.0, fr)) / static_cast<double>(steps);
                         h = (-depth * (1.0 - stair) + p.shoulderM * stair) * alongGate;
                         gr = (1.0 - Smooth(0.85, 1.0, x)) * alongGate;
                         sc = q > 0.0 ? Smooth(0.7, 0.8, fr) * (1.0 - Smooth(0.96, 1.0, fr)) * alongGate : 0.0;
                       }
                       else
                       {
                         h = p.shoulderM * std::exp(-(x - 1.0) * 1.5) * alongGate;
                       }
                       hAcc += h * weight;
                       scAcc += sc * weight;
                       grAcc += gr * weight;
                     }
                   });

  FaultSample out;
  out.height = hAcc * ampScale;
  out.scarp = std::clamp(scAcc, 0.0, 1.0);
  out.graben = std::clamp(grAcc, 0.0, 1.0);
  return out;
}

// ---------------------------------------------------------------------------------------
// Ice sheet: origin-invariant wind-aligned sastrugi and slope-aligned crevasse fields.
IceSample SampleIceSheet(const IceParams& p, const LocalFrame& f, double bedHeight, double macroBase)
{
  const double lam = std::max(200.0, p.undulationWavelengthM);
  double surf = macroBase + p.thicknessM + p.undulationM * Fbm(f.wx / lam, f.wz / lam, p.seed ^ 0x1CEULL, 3);

  const double sastWarp = Fbm(f.wx * 0.02, f.wz * 0.02, p.seed ^ 0x5A5ULL, 2) * 3.0;
  double sastAcc = 0.0;
  EvalFlowPatch2x2(
    f, AlignMode::Wind, 20.0, 420.0, [&](int /*cx*/, int /*cz*/, double u, double /*v*/, double weight) { sastAcc += std::sin(2.0 * kPi * u / 7.0 + sastWarp) * weight; });
  surf += p.sastrugiAmpM * sastAcc;

  const double fieldN = Fbm(f.wx * 0.0012, f.wz * 0.0012, p.seed ^ 0xC2EULL, 3);
  const double thr = 0.6 - 1.2 * std::clamp(p.crevasseFieldFraction, 0.0, 1.0);
  const double field = Smooth(thr, thr + 0.12, fieldN);
  const double spacing = std::max(6.0, p.crevasseSpacingM);
  const double crevWarp = Fbm(f.wx * 0.006, f.wz * 0.006, p.seed ^ 0xC2FULL, 2) * spacing * 0.6;
  double crevAcc = 0.0;
  if (field > 1e-4)
  {
    EvalFlowPatch2x2(f,
                     AlignMode::Slope,
                     0.0,
                     std::clamp(spacing * 12.0, 260.0, 1200.0),
                     [&](int /*cx*/, int /*cz*/, double u, double /*v*/, double weight)
                     {
                       const double c = 1.0 - Smooth(0.04, 0.12, std::abs(WrapHalf((u + crevWarp) / spacing)));
                       crevAcc += c * weight;
                     });
  }
  const double crev = std::clamp(crevAcc, 0.0, 1.0);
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
      double ax = 1.0, az = 0.0;
      if (p.align == AlignMode::None)
      {
        const double ang = 2.0 * kPi * CellHash(p.seed, cx, cz, 0x44);
        ax = std::cos(ang);
        az = std::sin(ang);
      }
      else
      {
        ResolveAxisAt(f, ccx, ccz, p.align, p.fallbackDeg, ax, az);
        // Smooth aerodynamic/structural corridor steering + subtle per-feature scatter so yardangs/drumlins curve organically
        const double flowScale = std::max(750.0, cs * 8.5);
        const double swirlDeg = Fbm(ccx / flowScale, ccz / flowScale, p.seed ^ 0x57A9ULL, 2) * 26.0 + (CellHash(p.seed, cx, cz, 0x45) - 0.5) * 14.0;
        RotateVec(ax, az, swirlDeg * kDegToRad, ax, az);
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

// ---------------------------------------------------------------------------------------
// Longitudinal (seif) dunes: origin-invariant wind-aligned sinuous dune tiles.
DunePatternSample SampleLinearDune(const LocalFrame& f, double wavelengthM, double heightM, double interduneFlat, std::uint64_t seed)
{
  const double wl = std::max(20.0, wavelengthM);
  const double active = std::max(0.2, 1.0 - std::clamp(interduneFlat, 0.0, 0.75));
  const double halfRunM = active * wl * 0.5;
  const double tileS = std::clamp(wl * 6.0, 480.0, 2400.0);
  const double worldWarp = Fbm(f.wx / (wl * 3.8), f.wz / (wl * 3.8), seed ^ 0x5E1FULL, 2) * wl * 0.62;
  const double env = 0.65 + 0.35 * Fbm(f.wx / (wl * 3.2), f.wz / (wl * 3.2), seed ^ 0x5E20ULL, 2);
  const double hMax = std::min(heightM * env, kSandReposeTan * halfRunM / 1.35);

  DunePatternSample out;
  EvalFlowPatch2x2(f,
                   AlignMode::Wind,
                   28.0,
                   tileS,
                   [&](int cx, int cz, double u, double v, double weight)
                   {
                     const double swirlDeg = Fbm(static_cast<double>(cx) * 0.42, static_cast<double>(cz) * 0.42, seed ^ 0x5E23ULL, 2) * 28.0;
                     const double sRad = swirlDeg * kDegToRad;
                     const double vRot = -u * std::sin(sRad) + v * std::cos(sRad);
                     const double vOff = CellHash(seed, cx, cz, 0x5E21ULL) * wl;
                     const double d = std::abs(WrapHalf((vRot + worldWarp + vOff) / wl)) * 2.0;
                     const double x = d / active;
                     if (x < 1.0)
                     {
                       const double c = 1.0 - x;
                       out.height += hMax * std::pow(c, 1.35) * weight;
                       out.crest += Smooth(0.85, 1.0, c) * weight;
                       out.slip += Smooth(0.1, 0.3, c) * (1.0 - Smooth(0.7, 0.9, c)) * weight;
                       out.interdune += (1.0 - Smooth(0.0, 0.15, c)) * weight;
                     }
                     else
                     {
                       out.interdune += weight;
                     }
                   });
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

// ---------------------------------------------------------------------------------------
// Transverse / barchanoid dunes: origin-invariant wind-aligned patches.
DunePatternSample SampleTransverseDune(const TransverseDuneParams& p, const LocalFrame& f)
{
  const double wl = std::max(20.0, p.wavelengthM);
  const double hMax = std::max(1.0, p.heightM);
  const double lobeW = wl * 1.45;
  const double activeSpan = std::max(0.18, 1.0 - p.interduneFlat);
  const double crestPh = p.interduneFlat + activeSpan * p.stossRatio;
  const double slipSpanFrac = std::max(0.08, 1.0 - crestPh);
  const double slipRunM = wl * slipSpanFrac;
  const double crossFactor = std::hypot(1.0, (2.0 * kPi * 0.42 * p.crescentBow) / 1.45);
  const double maxReposeH = (0.86 * slipRunM * 0.645) / crossFactor;
  const double tileS = std::clamp(wl * 6.0, 480.0, 2400.0);
  const AlignMode alignMode = p.alignToWind ? AlignMode::Wind : AlignMode::None;

  const double vWarpW = Fbm(f.wx / (wl * 2.6), f.wz / (wl * 2.6), p.seed ^ 0x1A2BULL, 2) * (wl * 0.55);
  const double uShiftW = Fbm(f.wx / (wl * 2.4) + 7.3, f.wz / (wl * 2.4) - 4.1, p.seed ^ 0x3C4DULL, 2) * (wl * 0.62);
  const double ripNoise = Fbm(f.wx * 0.04, f.wz * 0.04, p.seed ^ 0x88ULL, 2) * 3.5;

  DunePatternSample out;
  EvalFlowPatch2x2(f,
                   alignMode,
                   p.fallbackWindDeg,
                   tileS,
                   [&](int cx, int cz, double u, double v, double weight)
                   {
                     const double swirlDeg = Fbm(static_cast<double>(cx) * 0.38, static_cast<double>(cz) * 0.38, p.seed ^ 0xD09ULL, 2) * 26.0;
                     const double sRad = swirlDeg * kDegToRad;
                     const double csR = std::cos(sRad);
                     const double snR = std::sin(sRad);
                     const double uLoc = u * csR + v * snR;
                     const double vLoc = -u * snR + v * csR;
                     const double uOff = CellHash(p.seed, cx, cz, 0xD01ULL) * wl;
                     const double vOff = CellHash(p.seed, cx, cz, 0xD02ULL) * lobeW;
                     const double lobePhase = ((vLoc + vWarpW + vOff) / lobeW) * 2.0 * kPi;
                     const double lobeCos = std::cos(lobePhase);
                     const double hornAdvance = p.crescentBow * wl * 0.42 * (1.0 - lobeCos);
                     const double hornHeightEnv = 0.68 + 0.32 * (0.5 + 0.5 * lobeCos);
                     const double hEff = std::min(hMax * hornHeightEnv, maxReposeH);

                     const double cyc = (uLoc + uShiftW + uOff - hornAdvance) / wl;
                     const double ph = cyc - std::floor(cyc);
                     double prof = 0.0, slipM = 0.0, crestM = 0.0, interM = 0.0;
                     if (ph < p.interduneFlat)
                     {
                       prof = 0.0;
                       interM = 1.0 - Smooth(p.interduneFlat * 0.65, p.interduneFlat, ph) * 0.35;
                     }
                     else if (ph < crestPh)
                     {
                       const double ts = (ph - p.interduneFlat) / std::max(0.05, crestPh - p.interduneFlat);
                       prof = std::pow(ts, 1.28) * (1.0 - 0.14 * ts * ts) / 0.86;
                       const double ripples = 0.5 + 0.5 * std::sin(u * 0.52 + ripNoise);
                       prof += (p.rippleAmpM / std::max(4.0, hEff)) * ripples * Smooth(0.12, 0.85, ts);
                       crestM = Smooth(0.84, 1.0, ts);
                       interM = (1.0 - Smooth(0.0, 0.18, ts)) * 0.65;
                     }
                     else
                     {
                       const double tl = std::clamp((ph - crestPh) / slipSpanFrac, 0.0, 1.0);
                       constexpr double c = 0.14;
                       double dropInt = 0.0;
                       if (tl < c)
                       {
                         const double s = tl / c;
                         dropInt = c * (s * s * s - 0.5 * s * s * s * s);
                       }
                       else if (tl <= 1.0 - c)
                       {
                         dropInt = 0.5 * c + (tl - c);
                       }
                       else
                       {
                         const double s = (1.0 - tl) / c;
                         dropInt = (1.0 - c) - c * (s * s * s - 0.5 * s * s * s * s);
                       }
                       prof = 1.0 - dropInt / (1.0 - c);
                       slipM = Smooth(0.03, 0.16, tl) * (1.0 - Smooth(0.84, 0.98, tl));
                       crestM = 1.0 - Smooth(0.0, 0.16, tl);
                       interM = Smooth(0.86, 1.0, tl);
                     }
                     out.height += std::max(0.0, prof * hEff) * weight;
                     out.slip += std::clamp(slipM, 0.0, 1.0) * weight;
                     out.crest += std::clamp(crestM, 0.0, 1.0) * weight;
                     out.interdune += std::clamp(interM, 0.0, 1.0) * weight;
                   });
  return out;
}

// ---------------------------------------------------------------------------------------
// Glacial U-troughs & fjords: origin-invariant, curved, hair-bundle splayed branching
// valley networks (Order 1 master trunks + Order 2 splayed tributary arms combined via
// SmoothMax into natural Y-junctions) with serrated inter-trough aretes and cirque tarns.
GlacialSample SampleGlacialTrough(const GlacialParams& p, const LocalFrame& f, double baseH, double iceS)
{
  const double spacing = std::clamp(p.spacingM, 120.0, 2400.0);
  const double halfW = std::clamp(p.halfWidthM, 30.0, 640.0);
  const double depthEff = std::clamp(p.depthM, 8.0, 180.0) * iceS;
  const double uExp = std::clamp(p.uExponent, 1.5, 4.0);
  const double areteSharp = std::clamp(p.areteSharpness, 1.0, 3.5);
  const AlignMode alignMode = p.alignToSlope ? AlignMode::Slope : AlignMode::None;
  constexpr double kJitter = 0.48;

  // World-space sinuous warp shared smoothly across all chunks
  const double warpMain = Fbm(f.wx / (spacing * 2.2), f.wz / (spacing * 2.2), p.seed ^ 0x51CULL, 3) * (spacing * 0.36);
  const double warpFine = Fbm(f.wx / (spacing * 0.95) + 5.1, f.wz / (spacing * 0.95) - 3.7, p.seed ^ 0x51DULL, 2) * (spacing * 0.12);

  auto evalTroughOrder = [&](double ordSp,
                             double ordHw,
                             double ordDepth,
                             double splayAmt,
                             double rotDeg,
                             std::uint64_t salt,
                             double& outCarve,
                             double& outTrough,
                             double& outMoraine,
                             double& outTarn,
                             double& outCirque)
  {
    const double tileS = std::clamp(ordSp * 2.55, 420.0, 5200.0);
    const double ru = tileS * 1.18;
    const double rv = tileS * 1.14;
    const int gx0 = static_cast<int>(std::floor(f.wx / tileS));
    const int gz0 = static_cast<int>(std::floor(f.wz / tileS));

    double bestCarve = 0.0;
    double bestTrough = 0.0;
    double bestMoraine = 0.0;
    double bestTarn = 0.0;
    double bestCirque = 0.0;

    for (int dzc = -1; dzc <= 1; ++dzc)
    {
      for (int dxc = -1; dxc <= 1; ++dxc)
      {
        const int cx = gx0 + dxc;
        const int cz = gz0 + dzc;
        const double px = (static_cast<double>(cx) + 0.5 + (CellHash(p.seed, cx, cz, salt ^ 0x11ULL) - 0.5) * kJitter) * tileS;
        const double pz = (static_cast<double>(cz) + 0.5 + (CellHash(p.seed, cx, cz, salt ^ 0x22ULL) - 0.5) * kJitter) * tileS;
        const double rx = f.wx - px;
        const double rz = f.wz - pz;
        if (std::abs(rx) > ru * 1.42 || std::abs(rz) > ru * 1.42)
          continue;

        double dx = 1.0, dz = 0.0;
        ResolveAxisAt(f, px, pz, alignMode, p.fallbackSlopeDeg, dx, dz);
        const double yawJitter = (CellHash(p.seed, cx, cz, salt ^ 0x33ULL) - 0.5) * 22.0;
        const double rotSign = (CellHash(p.seed, cx, cz, salt ^ 0x35ULL) > 0.5) ? 1.0 : -1.0;
        RotateVec(dx, dz, (yawJitter + rotSign * rotDeg) * kDegToRad, dx, dz);

        const double u = rx * dx + rz * dz;
        const double v = -rx * dz + rz * dx;
        const double nu = std::abs(u) / ru;
        const double nv = std::abs(v) / rv;
        if (nu >= 1.0 || nv >= 1.0)
          continue;

        const double bundleEnv = (1.0 - Smooth(0.45, 1.0, nu)) * (1.0 - Smooth(0.45, 1.0, nv));
        if (bundleEnv <= 1e-4)
          continue;

        // Curved glacial path + hair-bundle splay (converging inland at s=0, fanning seaward at s=1)
        const double kappa = (CellHash(p.seed, cx, cz, salt ^ 0x44ULL) - 0.5) * 0.48;
        const double s = std::clamp((u / ru) * 0.5 + 0.5, 0.0, 1.0);
        const double splayK = 1.0 + splayAmt * (s * s * (1.2 - 0.2 * s));
        const double vArc = v - kappa * (u * u) / tileS + warpMain * (ordSp / spacing) + warpFine;
        const double vSplay = vArc / splayK;

        const double phaseOff = CellHash(p.seed, cx, cz, salt ^ 0x55ULL);
        const double phase = vSplay / ordSp + phaseOff;
        const int strandId = static_cast<int>(std::round(phase));
        const double distToAxis = std::abs(phase - static_cast<double>(strandId)) * ordSp * splayK;

        // Individual fjord/trough variation: staggered lengths & widths so some branches end naturally inland
        const double hStr = CellHash(p.seed, cx * 43 + strandId, cz * 61 - strandId * 5, salt ^ 0x66ULL);
        if (hStr < 0.14)
          continue;
        const double wScale = 0.76 + 0.46 * hStr;
        const double dScale = 0.72 + 0.40 * CellHash(p.seed, cx * 37 - strandId, cz * 53 + strandId, salt ^ 0x67ULL);
        const double uHead = -ru * (0.25 + 0.72 * CellHash(p.seed, cx * 23 + strandId, cz * 41, salt ^ 0x77ULL));
        const double uEnd = ru * (0.35 + 0.65 * CellHash(p.seed, cx * 29 - strandId, cz * 47, salt ^ 0x78ULL));
        const double alongGate = Smooth(uHead, uHead + ru * 0.32, u) * (1.0 - Smooth(uEnd - ru * 0.30, uEnd, u));
        const double strandEnv = bundleEnv * alongGate;
        if (strandEnv <= 1e-4)
          continue;

        const double wEff = std::min(ordHw * wScale * (0.85 + 0.22 * iceS), ordSp * 0.44);
        const double normD = distToAxis / std::max(12.0, wEff);
        if (normD >= 1.35)
          continue;

        const double uProf = std::min(1.0, std::pow(normD, uExp));
        const double shoulder = Smooth(1.0, 1.35, normD);
        const double carve = ordDepth * dScale * (1.0 - uProf) * (1.0 - shoulder) * strandEnv;
        const double trM = (1.0 - Smooth(0.45, 0.92, normD)) * strandEnv;
        const double mrM = Smooth(0.78, 1.02, normD) * (1.0 - Smooth(1.02, 1.32, normD)) * strandEnv;

        bestCarve = SmoothMax(bestCarve, carve, ordDepth * 0.16);
        bestTrough = SmoothMax(bestTrough, trM, 0.12);
        bestMoraine = std::max(bestMoraine, mrM);

        // Over-deepened armchair cirque / riegel tarn basins along trough floors (sparse & organically shaped)
        if (p.cirqueStrength > 1e-4 && trM > 0.20)
        {
          const double cPeriod = ordSp * 1.95;
          const double uLocal = u + Fbm(f.wx * 0.0028, f.wz * 0.0028, p.seed ^ 0xC12ULL, 2) * 115.0;
          const double vWarpTarn = Fbm(f.wx * 0.0042 + 3.1, f.wz * 0.0042 - 7.3, p.seed ^ 0xC14ULL, 2) * 0.22;
          const int cCell = static_cast<int>(std::floor(uLocal / cPeriod));
          const double cFrac = uLocal / cPeriod - static_cast<double>(cCell);
          const double cRoll = CellHash(p.seed, cx * 17 + strandId, cz * 31 + cCell, salt ^ 0xC13ULL);
          if (cRoll < 0.14 * p.cirqueStrength)
          {
            const double sizeScale = 0.65 + 0.70 * CellHash(p.seed, cx * 23 + strandId, cz * 37 + cCell, salt ^ 0xC15ULL);
            const double alongDist = std::abs(cFrac - 0.5) / std::max(0.14, 0.24 * sizeScale);
            const double alongBowl = 1.0 - Smooth(0.25, 1.0, alongDist + vWarpTarn);
            const double riegelLip = Smooth(0.80, 0.90, cFrac) * (1.0 - Smooth(0.90, 0.99, cFrac));
            const double basinMask = alongBowl * Smooth(0.42, 0.88, trM);
            const double scoop = basinMask * (4.0 * p.cirqueStrength) - riegelLip * trM * (2.2 * p.cirqueStrength);
            const double tarn = Smooth(0.48, 0.76, basinMask) * p.cirqueStrength;
            bestCirque = std::max(bestCirque, scoop);
            bestTarn = std::max(bestTarn, tarn);
          }
        }
      }
    }

    outCarve = bestCarve;
    outTrough = std::clamp(bestTrough, 0.0, 1.0);
    outMoraine = std::clamp(bestMoraine, 0.0, 1.0);
    outTarn = std::clamp(bestTarn, 0.0, 1.0);
    outCirque = bestCirque;
  };

  // Order 1: Master curving splayed glacial troughs / fjord trunks
  double carve1 = 0.0, tr1 = 0.0, mr1 = 0.0, tn1 = 0.0, cq1 = 0.0;
  evalTroughOrder(spacing, halfW, depthEff, 0.56, 0.0, 0x301ULL, carve1, tr1, mr1, tn1, cq1);

  // Order 2: Self-similar branching tributary glacial troughs / hanging fjord arms (+-28 deg)
  double carve2 = 0.0, tr2 = 0.0, mr2 = 0.0, tn2 = 0.0, cq2 = 0.0;
  evalTroughOrder(spacing * 0.56, halfW * 0.52, depthEff * 0.58, 0.65, 28.0, 0x402ULL, carve2, tr2, mr2, tn2, cq2);

  // SmoothMax creates genuine Y-junction valley/fjord confluences where tributaries meet main trunks
  const double carve = SmoothMax(carve1, carve2, depthEff * 0.16);
  const double troughM = std::clamp(SmoothMax(tr1, tr2 * 0.85, 0.10), 0.0, 1.0);
  const double moraineM = std::clamp(std::max(mr1, mr2 * 0.7) * (1.0 - troughM), 0.0, 1.0);
  const double tarnM = std::clamp(std::max(tn1, tn2 * 0.75), 0.0, 1.0);
  const double cirqueScoop = std::max(cq1, cq2 * 0.65);

  // Knife-edge serrated aretes & pyramidal horns grow strictly on inter-trough divides
  const double divideMask = 1.0 - Smooth(0.02, 0.62, troughM);
  const double hornRidge = Ridged(f.wx / std::max(120.0, spacing * 0.42), f.wz / std::max(120.0, spacing * 0.42), p.seed ^ 0xA7EULL, 3);
  const double fineSerr = 0.68 + 0.32 * std::abs(Ridged(f.wx * 0.0065, f.wz * 0.0065, p.seed ^ 0xA7FULL, 2));
  const double areteM = std::pow(std::clamp(divideMask * (0.45 + 0.55 * hornRidge), 0.0, 1.0), areteSharp);
  const double areteAdd = p.areteHeightM * iceS * areteM * fineSerr;

  double hFinal = baseH - carve + areteAdd + moraineM * 3.2 - cirqueScoop;
  if (tarnM > 0.005 || cirqueScoop > 0.35)
  {
    const double flatWeight = Smooth(0.005, 0.28, std::max(tarnM, cirqueScoop * 0.22)) * 0.94;
    const double refFloor = baseH - depthEff - 2.6;
    hFinal = hFinal * (1.0 - flatWeight) + refFloor * flatWeight;
  }

  GlacialSample out;
  out.height = hFinal;
  out.trough = troughM;
  out.arete = std::clamp(areteM, 0.0, 1.0);
  out.tarn = tarnM;
  out.moraine = moraineM;
  return out;
}

// ---------------------------------------------------------------------------------------
// Tilted strata cuestas: origin-invariant, curved, plunging en-echelon asymmetric cuesta
// arcs with stepped escarpments, transverse water gaps, and secondary hogback ribs.
StrataSample SampleTiltedStrata(const StrataParams& p, const LocalFrame& f, double baseH, double strainS)
{
  const double wl = std::clamp(p.wavelengthM, 35.0, 2000.0);
  const double relEff = std::clamp(p.reliefM, 6.0, 150.0) * strainS;
  const double dipR = std::clamp(p.dipRatio, 0.55, 0.92);
  const double foldW = std::clamp(p.foldWarpM, 0.0, 600.0);
  const int nSteps = std::clamp(p.bedSteps, 1, 8);
  const AlignMode alignMode = p.alignToStrike ? AlignMode::Strike : AlignMode::None;
  constexpr double kJitter = 0.48;
  constexpr double kValeF = 0.14;
  const double crestPh = kValeF + (1.0 - kValeF) * dipR;

  const double plungeWarp = Fbm(f.wx / (wl * 2.4), f.wz / (wl * 2.4), p.seed ^ 0xF01DULL, 3) * foldW * strainS;
  const double gapNoise = Fbm(f.wx / (wl * 1.8) + 11.2, f.wz / (wl * 1.8) - 6.7, p.seed ^ 0x6A9ULL, 3);
  const double waterGap = 1.0 - 0.58 * Smooth(0.30, 0.62, gapNoise);

  auto evalCuestaOrder = [&](double ordWl, double ordTileS, double splayAmt, double rotDeg, std::uint64_t salt, double& outProf, double& outScarp, double& outDip)
  {
    const double ru = ordTileS * 1.18;
    const double rv = ordTileS * 1.14;
    const int gx0 = static_cast<int>(std::floor(f.wx / ordTileS));
    const int gz0 = static_cast<int>(std::floor(f.wz / ordTileS));

    double bestProf = 0.0;
    double bestScarp = 0.0;
    double bestDip = 0.0;
    for (int dzc = -1; dzc <= 1; ++dzc)
    {
      for (int dxc = -1; dxc <= 1; ++dxc)
      {
        const int cx = gx0 + dxc;
        const int cz = gz0 + dzc;
        const double px = (static_cast<double>(cx) + 0.5 + (CellHash(p.seed, cx, cz, salt ^ 0x11ULL) - 0.5) * kJitter) * ordTileS;
        const double pz = (static_cast<double>(cz) + 0.5 + (CellHash(p.seed, cx, cz, salt ^ 0x22ULL) - 0.5) * kJitter) * ordTileS;
        const double rx = f.wx - px;
        const double rz = f.wz - pz;
        if (std::abs(rx) > ru * 1.42 || std::abs(rz) > ru * 1.42)
          continue;

        double sx = 1.0, sz = 0.0;
        ResolveAxisAt(f, px, pz, alignMode, p.fallbackStrikeDeg, sx, sz);
        const double yawJitter = (CellHash(p.seed, cx, cz, salt ^ 0x33ULL) - 0.5) * 20.0;
        const double rotSign = (CellHash(p.seed, cx, cz, salt ^ 0x35ULL) > 0.5) ? 1.0 : -1.0;
        RotateVec(sx, sz, (yawJitter + rotSign * rotDeg) * kDegToRad, sx, sz);

        const double uStrike = rx * sx + rz * sz;
        const double vDip = -rx * sz + rz * sx;
        const double nu = std::abs(uStrike) / ru;
        const double nv = std::abs(vDip) / rv;
        if (nu >= 1.0 || nv >= 1.0)
          continue;

        const double bundleEnv = (1.0 - Smooth(0.42, 1.0, nu)) * (1.0 - Smooth(0.42, 1.0, nv));
        if (bundleEnv <= 1e-4)
          continue;

        const double kappa = (CellHash(p.seed, cx, cz, salt ^ 0x44ULL) - 0.5) * 0.44;
        const double s = std::clamp((uStrike / ru) * 0.5 + 0.5, 0.0, 1.0);
        const double splayK = 1.0 + splayAmt * (s * s * (1.2 - 0.2 * s));
        const double vArc = vDip - kappa * (uStrike * uStrike) / ordTileS + plungeWarp * (ordWl / wl);
        const double vSplay = vArc / splayK;

        const double phaseOff = CellHash(p.seed, cx, cz, salt ^ 0x55ULL);
        const double cyc = vSplay / ordWl + phaseOff;
        const int bedIdx = static_cast<int>(std::floor(cyc));
        const double ph = cyc - static_cast<double>(bedIdx);

        const double hBed = CellHash(p.seed, cx * 37 + bedIdx, cz * 53 - bedIdx * 5, salt ^ 0x66ULL);
        const double bedAmp = (hBed < 0.15) ? (0.15 + hBed * 1.6) : (0.62 + 0.52 * hBed);
        const double uMid = (CellHash(p.seed, cx * 23 - bedIdx, cz * 41 + bedIdx, salt ^ 0x77ULL) - 0.5) * 0.42 * ru;
        const double uSpan = ru * (0.48 + 0.48 * CellHash(p.seed, cx * 19 + bedIdx, cz * 47, salt ^ 0x78ULL));
        const double bedPlunge = 1.0 - Smooth(0.32, 1.0, std::abs(uStrike - uMid) / std::max(70.0, uSpan));

        double prof = 0.0, scarpM = 0.0, dipM = 0.0;
        if (ph >= kValeF && ph < crestPh)
        {
          const double td = (ph - kValeF) / std::max(0.1, crestPh - kValeF);
          prof = std::pow(td, 1.12);
          dipM = Smooth(0.10, 0.35, td) * (1.0 - Smooth(0.92, 1.0, td));
        }
        else if (ph >= crestPh)
        {
          const double ts = (ph - crestPh) / std::max(0.05, 1.0 - crestPh);
          double descend = 1.0 - ts;
          if (nSteps > 1)
          {
            const double sf = descend * static_cast<double>(nSteps);
            const double si = std::floor(sf);
            const double rem = sf - si;
            const double bench = (si + Smooth(0.18, 0.82, rem)) / static_cast<double>(nSteps);
            descend = descend * 0.42 + bench * 0.58;
          }
          prof = std::max(0.0, descend);
          scarpM = Smooth(0.03, 0.16, ts) * (1.0 - Smooth(0.86, 0.99, ts));
        }

        const double wProf = prof * bedAmp * bedPlunge * bundleEnv;
        if (wProf > bestProf)
        {
          bestScarp = std::max(bestScarp, scarpM * bedPlunge * bundleEnv);
          bestDip = std::max(bestDip, dipM * bedPlunge * bundleEnv);
        }
        bestProf = SmoothMax(bestProf, wProf, 0.12);
      }
    }
    outProf = std::clamp(bestProf, 0.0, 1.25);
    outScarp = std::clamp(bestScarp, 0.0, 1.0);
    outDip = std::clamp(bestDip, 0.0, 1.0);
  };

  // Order 1: Sweeping plunging cuesta arcs
  double p1 = 0.0, sc1 = 0.0, dp1 = 0.0;
  evalCuestaOrder(wl, std::clamp(wl * 2.8, 420.0, 4800.0), 0.40, 0.0, 0x501ULL, p1, sc1, dp1);

  // Order 2: Self-similar secondary minor hogback / caprock benches
  double p2 = 0.0, sc2 = 0.0, dp2 = 0.0;
  evalCuestaOrder(wl * 0.48, std::clamp(wl * 1.45, 240.0, 2400.0), 0.48, 18.0, 0x602ULL, p2, sc2, dp2);

  const double prof = SmoothMax(p1, p2 * 0.36, 0.10) * waterGap;
  StrataSample out;
  out.height = baseH + prof * relEff;
  out.scarp = std::clamp(std::max(sc1, sc2 * 0.55) * waterGap, 0.0, 1.0);
  out.dip = std::clamp(std::max(dp1, dp2 * 0.55), 0.0, 1.0);
  out.vale = std::clamp(1.0 - Smooth(0.04, 0.28, prof) + (1.0 - waterGap) * 0.45, 0.0, 1.0);
  return out;
}
} // namespace Derivia::WorldGen::Geomorph
