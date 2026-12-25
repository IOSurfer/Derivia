#include "DeriviaCore/WorldGen/FloraMorphology.hpp"

#include <Eigen/Core>
#include <Eigen/Geometry>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <map>
#include <numbers>
#include <queue>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace Derivia::WorldGen
{
namespace
{
using Json = nlohmann::json;
using Vec3 = Eigen::Vector3d;
using Mat3 = Eigen::Matrix3d;

constexpr double kPi = std::numbers::pi;
constexpr double kTau = 2.0 * std::numbers::pi;
constexpr double kDegToRad = std::numbers::pi / 180.0;

struct Rgb
{
  float r = 0.35f;
  float g = 0.55f;
  float b = 0.32f;
};

Rgb ClampRgb(Rgb c)
{
  return { std::clamp(c.r, 0.0f, 1.0f), std::clamp(c.g, 0.0f, 1.0f), std::clamp(c.b, 0.0f, 1.0f) };
}

Rgb LerpRgb(Rgb a, Rgb b, float t)
{
  const float u = std::clamp(t, 0.0f, 1.0f);
  return ClampRgb({ a.r + (b.r - a.r) * u, a.g + (b.g - a.g) * u, a.b + (b.b - a.b) * u });
}

Rgb Lighten(Rgb c, float amt)
{
  const float u = std::clamp(amt, 0.0f, 1.0f);
  return ClampRgb({ c.r + (1.0f - c.r) * u, c.g + (1.0f - c.g) * u, c.b + (1.0f - c.b) * u });
}

Rgb Darken(Rgb c, float amt)
{
  const float k = std::clamp(1.0f - amt, 0.0f, 1.0f);
  return ClampRgb({ c.r * k, c.g * k, c.b * k });
}

Rgb ParseHexColor(const std::string& raw, Rgb fallback)
{
  std::string s = raw;
  s.erase(std::remove_if(s.begin(), s.end(), [](unsigned char ch) { return std::isspace(ch) != 0; }), s.end());
  if (!s.empty() && s[0] == '#')
    s.erase(s.begin());
  if (s.size() != 6 && s.size() != 8)
    return fallback;
  auto hexVal = [](char ch) -> int
  {
    if (ch >= '0' && ch <= '9')
      return ch - '0';
    if (ch >= 'a' && ch <= 'f')
      return 10 + (ch - 'a');
    if (ch >= 'A' && ch <= 'F')
      return 10 + (ch - 'A');
    return -1;
  };
  int vals[6];
  for (int i = 0; i < 6; ++i)
  {
    vals[i] = hexVal(s[i]);
    if (vals[i] < 0)
      return fallback;
  }
  return ClampRgb(
    { static_cast<float>(vals[0] * 16 + vals[1]) / 255.0f, static_cast<float>(vals[2] * 16 + vals[3]) / 255.0f, static_cast<float>(vals[4] * 16 + vals[5]) / 255.0f });
}

/// Deterministic splitmix64 PRNG so C++ and Godot builds always produce identical morphology.
class SplitMixRng
{
public:
  explicit SplitMixRng(std::uint64_t seed)
    : state_(seed ? seed : 0x9e3779b97f4a7c15ULL)
  {
  }

  std::uint64_t NextU64()
  {
    std::uint64_t z = (state_ += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
  }

  double Uniform01() { return static_cast<double>(NextU64() >> 11) * (1.0 / 9007199254740992.0); }

  double Range(double lo, double hi) { return lo + (hi - lo) * Uniform01(); }

private:
  std::uint64_t state_;
};

std::uint64_t HashStr64(const std::string& s)
{
  std::uint64_t h = 0xcbf29ce484222325ULL;
  for (unsigned char c : s)
  {
    h ^= static_cast<std::uint64_t>(c);
    h *= 0x100000001b3ULL;
  }
  return h;
}

struct MorphTri
{
  Vec3 a;
  Vec3 b;
  Vec3 c;
  Rgb color;
};

struct SkeletonAnchor
{
  Vec3 pos{ 0.0, 0.0, 0.0 };
  Vec3 dir{ 0.0, 1.0, 0.0 };
  double rad = 0.15;
  double frac = 0.5;
};

struct MorphPayload
{
  std::vector<MorphTri> tris;
  std::vector<SkeletonAnchor> tips;
  std::vector<SkeletonAnchor> nodes;
  std::vector<SkeletonAnchor> spine;
  float roughness = 0.84f;
  int triBudget = 4500;
  double targetHeightM = 0.0; ///< When > 0, OutputFlora uniformly rescales the mesh so its top reaches this height (m).
};

/// Emit a front-facing triangle under Godot's CW convention: outward normal = normalize((c - a) x (b - a)).
void PushOutwardTri(std::vector<MorphTri>& tris, const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& desiredOutward, Rgb col)
{
  const Vec3 n = (c - a).cross(b - a);
  if (n.squaredNorm() < 1.0e-12)
    return;
  if (desiredOutward.squaredNorm() > 1.0e-12 && n.dot(desiredOutward) < 0.0)
    tris.push_back({ a, c, b, col });
  else
    tris.push_back({ a, b, c, col });
}

void PushDoubleSidedTri(std::vector<MorphTri>& tris, const Vec3& a, const Vec3& b, const Vec3& c, Rgb frontCol, Rgb backCol)
{
  const Vec3 n = (c - a).cross(b - a);
  if (n.squaredNorm() < 1.0e-12)
    return;
  tris.push_back({ a, b, c, frontCol });
  tris.push_back({ a, c, b, backCol });
}

void BuildOrthonormalBasis(const Vec3& upIn, Vec3& u, Vec3& v)
{
  const Vec3 up = (upIn.squaredNorm() > 1.0e-10) ? upIn.normalized() : Vec3(0.0, 1.0, 0.0);
  const Vec3 ref = (std::abs(up.x()) < 0.8) ? Vec3(1.0, 0.0, 0.0) : Vec3(0.0, 0.0, 1.0);
  u = up.cross(ref).normalized();
  v = up.cross(u).normalized();
}

void AddCylinder(std::vector<MorphTri>& tris, const Vec3& baseP, const Vec3& topP, double rb, double rt, int segs, Rgb colBase, Rgb colTop)
{
  const Vec3 delta = topP - baseP;
  if (delta.squaredNorm() < 1.0e-8)
    return;
  const Vec3 up = delta.normalized();
  Vec3 u, v;
  BuildOrthonormalBasis(up, u, v);
  const int n = std::clamp(segs, 4, 12);
  const Rgb colMid = LerpRgb(colBase, colTop, 0.5f);
  for (int i = 0; i < n; ++i)
  {
    const double a0 = kTau * static_cast<double>(i) / static_cast<double>(n);
    const double a1 = kTau * static_cast<double>(i + 1) / static_cast<double>(n);
    const double am = 0.5 * (a0 + a1);
    const Vec3 r0 = u * std::cos(a0) + v * std::sin(a0);
    const Vec3 r1 = u * std::cos(a1) + v * std::sin(a1);
    const Vec3 outDir = u * std::cos(am) + v * std::sin(am);
    const Vec3 p0 = baseP + r0 * rb;
    const Vec3 p1 = baseP + r1 * rb;
    const Vec3 q0 = topP + r0 * rt;
    const Vec3 q1 = topP + r1 * rt;
    PushOutwardTri(tris, p0, p1, q0, outDir, colBase);
    PushOutwardTri(tris, p1, q1, q0, outDir, colMid);
  }
}

void AddPuff(std::vector<MorphTri>& tris, const Vec3& center, const Vec3& rad, Rgb col, Rgb tipCol, SplitMixRng& rng, int segs = 7)
{
  const int n = std::clamp(segs, 5, 10);
  const Vec3 top = center + Vec3(0.0, rad.y(), 0.0);
  const Vec3 bot = center - Vec3(0.0, rad.y() * 0.72, 0.0);
  std::vector<Vec3> ring;
  ring.reserve(static_cast<size_t>(n));
  for (int i = 0; i < n; ++i)
  {
    const double ang = kTau * static_cast<double>(i) / static_cast<double>(n);
    const double j = rng.Range(0.84, 1.16);
    ring.emplace_back(center.x() + std::cos(ang) * rad.x() * j, center.y() + rng.Range(-0.14, 0.14) * rad.y(), center.z() + std::sin(ang) * rad.z() * j);
  }
  for (int i = 0; i < n; ++i)
  {
    const int nxt = (i + 1) % n;
    const float shade = static_cast<float>(rng.Range(-0.06, 0.09));
    const Rgb upperBase = LerpRgb(col, tipCol, 0.55f);
    const Rgb tc = (shade >= 0.0f) ? Lighten(upperBase, shade) : Darken(upperBase, -shade);
    const Vec3 outUp = ((ring[i] + ring[nxt] + top) / 3.0) - center;
    const Vec3 outDn = ((ring[i] + ring[nxt] + bot) / 3.0) - center;
    PushOutwardTri(tris, ring[i], ring[nxt], top, outUp, tc);
    PushOutwardTri(tris, ring[nxt], ring[i], bot, outDn, Darken(col, 0.18f));
  }
}

void AddCone(std::vector<MorphTri>& tris, const Vec3& baseP, const Vec3& apexP, double rad, int segs, Rgb col, Rgb tipCol)
{
  const int n = std::clamp(segs, 5, 10);
  const Vec3 axis = apexP - baseP;
  const Vec3 up = (axis.squaredNorm() > 1.0e-8) ? axis.normalized() : Vec3(0.0, 1.0, 0.0);
  Vec3 u, v;
  BuildOrthonormalBasis(up, u, v);
  const Vec3 center = 0.5 * (baseP + apexP);
  const Rgb colBot = Darken(col, 0.16f);
  const Rgb colSide = LerpRgb(col, tipCol, 0.35f);
  for (int i = 0; i < n; ++i)
  {
    const double a0 = kTau * static_cast<double>(i) / static_cast<double>(n);
    const double a1 = kTau * static_cast<double>(i + 1) / static_cast<double>(n);
    const Vec3 p0 = baseP + (u * std::cos(a0) + v * std::sin(a0)) * rad;
    const Vec3 p1 = baseP + (u * std::cos(a1) + v * std::sin(a1)) * rad;
    const Vec3 outSide = ((p0 + p1 + apexP) / 3.0) - center;
    PushOutwardTri(tris, p0, p1, apexP, outSide, colSide);
    PushOutwardTri(tris, baseP, p1, p0, -up, colBot);
  }
}

void AddCanopyUmbrella(std::vector<MorphTri>& tris, const Vec3& pos, double rad, double thickness, Rgb col, Rgb tipCol, SplitMixRng& rng, int segs = 9)
{
  const int n = std::clamp(segs, 6, 12);
  const Vec3 apex = pos + Vec3(0.0, thickness, 0.0);
  const Vec3 under = pos - Vec3(0.0, thickness * 0.28, 0.0);
  std::vector<Vec3> outer;
  outer.reserve(static_cast<size_t>(n));
  for (int i = 0; i < n; ++i)
  {
    const double a = kTau * static_cast<double>(i) / static_cast<double>(n);
    const double j = rng.Range(0.86, 1.15);
    outer.emplace_back(pos.x() + std::cos(a) * rad * j, pos.y() + rng.Range(-0.08, 0.10) * thickness, pos.z() + std::sin(a) * rad * j);
  }
  const Rgb topC = LerpRgb(col, tipCol, 0.65f);
  const Rgb botC = Darken(col, 0.22f);
  for (int i = 0; i < n; ++i)
  {
    const int nxt = (i + 1) % n;
    PushOutwardTri(tris, outer[i], outer[nxt], apex, Vec3(0.0, 1.0, 0.0), Lighten(topC, static_cast<float>(rng.Range(0.0, 0.07))));
    PushOutwardTri(tris, outer[nxt], outer[i], under, Vec3(0.0, -1.0, 0.0), botC);
  }
}

void AddMushroomCap(std::vector<MorphTri>& tris, const Vec3& pos, double rad, double h, Rgb col, Rgb tipCol, int segs = 9)
{
  const int n = std::clamp(segs, 6, 12);
  const double midR = rad * 0.68;
  const double midY = pos.y() + h * 0.64;
  const Vec3 apex = pos + Vec3(0.0, h, 0.0);
  const Vec3 center = pos + Vec3(0.0, h * 0.35, 0.0);
  const Rgb gillC = Lighten(col, 0.28f);
  const Rgb rimC = Darken(col, 0.08f);
  const Rgb topC = LerpRgb(Lighten(col, 0.10f), tipCol, 0.45f);
  for (int i = 0; i < n; ++i)
  {
    const double a0 = kTau * static_cast<double>(i) / static_cast<double>(n);
    const double a1 = kTau * static_cast<double>(i + 1) / static_cast<double>(n);
    const Vec3 r0(pos.x() + std::cos(a0) * rad, pos.y(), pos.z() + std::sin(a0) * rad);
    const Vec3 r1(pos.x() + std::cos(a1) * rad, pos.y(), pos.z() + std::sin(a1) * rad);
    const Vec3 m0(pos.x() + std::cos(a0) * midR, midY, pos.z() + std::sin(a0) * midR);
    const Vec3 m1(pos.x() + std::cos(a1) * midR, midY, pos.z() + std::sin(a1) * midR);
    PushOutwardTri(tris, r0, r1, m0, ((r0 + r1 + m0) / 3.0) - center, rimC);
    PushOutwardTri(tris, r1, m1, m0, ((r1 + m1 + m0) / 3.0) - center, rimC);
    PushOutwardTri(tris, m0, m1, apex, Vec3(0.0, 1.0, 0.0), topC);
    PushOutwardTri(tris, pos, r1, r0, Vec3(0.0, -1.0, 0.0), gillC);
  }
}

void AddCrystalShard(std::vector<MorphTri>& tris, const Vec3& pos, const Vec3& upIn, double sz, double aspectY, Rgb col, Rgb tipCol, SplitMixRng& rng, int count = 3)
{
  const Vec3 baseU = (upIn.squaredNorm() > 1.0e-6) ? upIn.normalized() : Vec3(0.0, 1.0, 0.0);
  Vec3 tx, tz;
  BuildOrthonormalBasis(baseU, tx, tz);
  for (int k = 0; k < count; ++k)
  {
    const double yaw = kTau * static_cast<double>(k) / static_cast<double>(std::max(1, count)) + rng.Range(-0.3, 0.3);
    const double tilt = rng.Range(0.16, 0.52);
    const Vec3 dir = (baseU + (tx * std::cos(yaw) + tz * std::sin(yaw)) * tilt).normalized();
    const double lenK = sz * aspectY * rng.Range(0.72, 1.22);
    const double radK = sz * 0.22 * rng.Range(0.80, 1.18);
    const Vec3 mid = pos + dir * (lenK * 0.66);
    const Vec3 tip = pos + dir * lenK;
    const Rgb cBase = Lighten(col, static_cast<float>(rng.Range(0.0, 0.14)));
    const Rgb cTip = Lighten(LerpRgb(cBase, tipCol, 0.65f), 0.12f);
    AddCylinder(tris, pos, mid, radK * 0.68, radK, 5, cBase, cTip);
    AddCone(tris, mid, tip, radK, 5, cBase, cTip);
  }
}

void AddHangingVine(std::vector<MorphTri>& tris, const Vec3& pos, double lenM, Rgb col, Rgb tipCol, SplitMixRng& rng, int strands = 3)
{
  for (int s = 0; s < strands; ++s)
  {
    const Vec3 off(rng.Range(-0.55, 0.55), 0.0, rng.Range(-0.55, 0.55));
    const Vec3 top = pos + off;
    const double drop = std::max(0.45, std::min(std::max(0.6, top.y() - 0.12), lenM * rng.Range(0.65, 1.15)));
    if (drop < 0.35)
      continue;
    const Vec3 bot = top - Vec3(0.0, drop, 0.0);
    Vec3 a(rng.Range(-1.0, 1.0), 0.0, rng.Range(-1.0, 1.0));
    if (a.squaredNorm() < 1.0e-4)
      a = Vec3(1.0, 0.0, 0.0);
    a = a.normalized() * 0.14;
    const Vec3 mid = 0.5 * (top + bot) + a * 0.65;
    const Rgb c1 = Lighten(col, static_cast<float>(rng.Range(0.0, 0.08)));
    const Rgb c2 = LerpRgb(Darken(c1, 0.08f), tipCol, 0.5f);
    PushDoubleSidedTri(tris, top - a, top + a, mid, c1, Darken(c1, 0.10f));
    PushDoubleSidedTri(tris, mid - a * 0.8, mid + a * 0.8, bot, c2, Darken(c2, 0.12f));
  }
}

void AddFlowerRosette(std::vector<MorphTri>& tris, const Vec3& pos, double sz, double aspectY, Rgb col, Rgb tipCol, SplitMixRng& rng, int petals = 6)
{
  const Rgb centerC = Lighten(col, 0.28f);
  const Rgb outerC = LerpRgb(col, tipCol, 0.5f);
  for (int i = 0; i < petals; ++i)
  {
    const double ang = kTau * static_cast<double>(i) / static_cast<double>(petals) + rng.Range(-0.08, 0.08);
    const Vec3 d(std::cos(ang), 0.0, std::sin(ang));
    const Vec3 side(-std::sin(ang), 0.0, std::cos(ang));
    const Vec3 w = side * (sz * 0.28);
    const Vec3 mid = pos + d * (sz * 0.52) + Vec3(0.0, sz * 0.25 * aspectY, 0.0);
    const Vec3 tip = pos + d * sz + Vec3(0.0, sz * 0.08 * aspectY, 0.0);
    PushDoubleSidedTri(tris, pos, mid + w, mid - w, centerC, Darken(col, 0.12f));
    PushDoubleSidedTri(tris, mid - w, mid + w, tip, outerC, Darken(outerC, 0.14f));
  }
}

void AddPalmOrFernFronds(std::vector<MorphTri>& tris, const Vec3& pos, double sz, double aspectY, Rgb col, Rgb tipCol, SplitMixRng& rng, int fronds, bool segmentedFern)
{
  const Rgb baseC = Lighten(col, 0.06f);
  const Rgb endC = LerpRgb(col, tipCol, 0.55f);
  for (int i = 0; i < fronds; ++i)
  {
    const double ang = kTau * static_cast<double>(i) / static_cast<double>(fronds) + rng.Range(-0.12, 0.12);
    const Vec3 d(std::cos(ang), 0.0, std::sin(ang));
    const Vec3 side(-std::sin(ang), 0.0, std::cos(ang));
    const double widthFrac = segmentedFern ? 0.28 : 0.22;
    const Vec3 w = side * (sz * widthFrac);
    const Vec3 mid = pos + d * (sz * 0.58) + Vec3(0.0, sz * 0.24 * aspectY, 0.0);
    const Vec3 tip = pos + d * (sz * 1.18) - Vec3(0.0, sz * (segmentedFern ? 0.14 : 0.30) * aspectY, 0.0);
    PushDoubleSidedTri(tris, pos, mid + w, mid - w, baseC, Darken(baseC, 0.12f));
    PushDoubleSidedTri(tris, mid - w, mid + w, tip, endC, Darken(endC, 0.14f));
    if (segmentedFern)
    {
      const Vec3 q1 = pos + d * (sz * 0.30) + Vec3(0.0, sz * 0.16 * aspectY, 0.0);
      const Vec3 q2 = pos + d * (sz * 0.85) + Vec3(0.0, sz * 0.06 * aspectY, 0.0);
      PushDoubleSidedTri(tris, q1, q1 + w * 1.35 + d * (sz * 0.14), q1 + d * (sz * 0.20), endC, Darken(endC, 0.14f));
      PushDoubleSidedTri(tris, q1, q1 - w * 1.35 + d * (sz * 0.14), q1 + d * (sz * 0.20), endC, Darken(endC, 0.14f));
      PushDoubleSidedTri(tris, q2, q2 + w * 0.90 + d * (sz * 0.12), tip, endC, Darken(endC, 0.14f));
      PushDoubleSidedTri(tris, q2, q2 - w * 0.90 + d * (sz * 0.12), tip, endC, Darken(endC, 0.14f));
    }
  }
}

void AddSucculentPad(std::vector<MorphTri>& tris, const Vec3& pos, const Vec3& upIn, double sz, double aspectY, Rgb col, Rgb tipCol, SplitMixRng& rng)
{
  const Vec3 up = (upIn.squaredNorm() > 1.0e-6) ? upIn.normalized() : Vec3(0.0, 1.0, 0.0);
  const double h = sz * aspectY;
  const double r = sz * 0.36;
  const Vec3 mid = pos + up * (h * 0.55);
  const Vec3 top = pos + up * h;
  AddCylinder(tris, pos, mid, r * 0.72, r, 6, col, LerpRgb(col, tipCol, 0.45f));
  AddCone(tris, mid, top, r, 6, LerpRgb(col, tipCol, 0.45f), Lighten(tipCol, 0.10f));
  // Side ribbed pad arm
  if (rng.Uniform01() < 0.75)
  {
    const double ang = rng.Range(0.0, kTau);
    const Vec3 armDir = (Vec3(std::cos(ang) * 0.75, 0.65, std::sin(ang) * 0.75)).normalized();
    const Vec3 armBase = pos + up * (h * 0.42);
    const Vec3 armTip = armBase + armDir * (h * 0.58);
    AddCylinder(tris, armBase, armTip, r * 0.56, r * 0.44, 5, Darken(col, 0.05f), tipCol);
  }
}

void AddCoralFan(std::vector<MorphTri>& tris, const Vec3& pos, const Vec3& upIn, double sz, double aspectY, Rgb col, Rgb tipCol, SplitMixRng& rng, int branches = 7)
{
  const Vec3 up = (upIn.squaredNorm() > 1.0e-6) ? upIn.normalized() : Vec3(0.0, 1.0, 0.0);
  const double planeYaw = rng.Range(0.0, kTau);
  const Vec3 fanX(std::cos(planeYaw), 0.0, std::sin(planeYaw));
  const Vec3 fanZ(-std::sin(planeYaw), 0.0, std::cos(planeYaw));
  for (int i = 0; i < branches; ++i)
  {
    const double f = (branches > 1) ? (static_cast<double>(i) / static_cast<double>(branches - 1) - 0.5) * 2.0 : 0.0;
    const double a = f * 1.15 + rng.Range(-0.08, 0.08);
    const Vec3 dir = (up * std::cos(a) + fanX * std::sin(a) + fanZ * rng.Range(-0.14, 0.14)).normalized();
    const double len = sz * aspectY * (1.0 - 0.25 * std::abs(f)) * rng.Range(0.85, 1.15);
    const Vec3 mid = pos + dir * (len * 0.55);
    const Vec3 tip = pos + dir * len;
    const double r = sz * 0.075;
    AddCylinder(tris, pos, mid, r * 1.2, r * 0.8, 4, col, LerpRgb(col, tipCol, 0.5f));
    AddCylinder(tris, mid, tip, r * 0.8, r * 0.35, 4, LerpRgb(col, tipCol, 0.5f), tipCol);
    // Lateral fan webbing
    const Vec3 web = fanX * (sz * 0.12) + up * (len * 0.12);
    PushDoubleSidedTri(tris, mid, tip, mid + web, LerpRgb(col, tipCol, 0.65f), Darken(col, 0.12f));
  }
}

void AddKelpRibbon(std::vector<MorphTri>& tris, const Vec3& pos, double sz, double aspectY, Rgb col, Rgb tipCol, SplitMixRng& rng, int segs = 5)
{
  const int n = std::clamp(segs, 3, 7);
  const double totalH = sz * aspectY * 1.5;
  const double bladeW = sz * 0.28;
  const double yaw = rng.Range(0.0, kTau);
  const Vec3 side(std::cos(yaw), 0.0, std::sin(yaw));
  const Vec3 waveDir(-std::sin(yaw), 0.0, std::cos(yaw));
  Vec3 prevL = pos - side * (bladeW * 0.45);
  Vec3 prevR = pos + side * (bladeW * 0.45);
  for (int i = 1; i <= n; ++i)
  {
    const double t = static_cast<double>(i) / static_cast<double>(n);
    const double sway = std::sin(t * kTau * 0.85 + yaw) * sz * 0.24;
    const double w = bladeW * std::sin(std::clamp(t * kPi, 0.15, kPi - 0.15));
    const Vec3 c = pos + Vec3(0.0, t * totalH, 0.0) + waveDir * sway;
    const Vec3 curL = c - side * w;
    const Vec3 curR = c + side * w;
    const Rgb segCol = LerpRgb(col, tipCol, static_cast<float>(t));
    PushDoubleSidedTri(tris, prevL, prevR, curL, segCol, Darken(segCol, 0.14f));
    PushDoubleSidedTri(tris, prevR, curR, curL, segCol, Darken(segCol, 0.14f));
    prevL = curL;
    prevR = curR;
  }
}

void AddBambooLeafSpray(std::vector<MorphTri>& tris, const Vec3& pos, double sz, double aspectY, Rgb col, Rgb tipCol, SplitMixRng& rng, int sprays = 6)
{
  const int n = std::clamp(sprays, 3, 8);
  const double baseYaw = rng.Range(0.0, kTau);
  for (int i = 0; i < n; ++i)
  {
    const double ang = baseYaw + kTau * static_cast<double>(i) / static_cast<double>(n) + rng.Range(-0.22, 0.22);
    const double len = sz * rng.Range(0.82, 1.24);
    const double w = len * rng.Range(0.24, 0.34);
    const double rise = len * aspectY * rng.Range(0.08, 0.30);
    const double droop = len * aspectY * rng.Range(0.06, 0.24);
    const Vec3 out(std::cos(ang), 0.0, std::sin(ang));
    const Vec3 side(-std::sin(ang), 0.0, std::cos(ang));
    const Vec3 mid = pos + out * (len * 0.52) + Vec3(0.0, rise, 0.0);
    const Vec3 tip = pos + out * len + Vec3(0.0, rise - droop, 0.0);
    const Rgb cBase = Darken(col, static_cast<float>(rng.Range(0.0, 0.10)));
    const Rgb cTip = LerpRgb(col, tipCol, static_cast<float>(rng.Range(0.45, 0.92)));
    const Rgb cUnder = Darken(cBase, 0.16f);
    // Feathered lance-leaf fan: base -> mid-left/mid-right -> drooping tip
    PushDoubleSidedTri(tris, pos, mid - side * w, mid + side * w, cBase, cUnder);
    PushDoubleSidedTri(tris, mid - side * w, mid + side * w, tip, cTip, Darken(cTip, 0.14f));
  }
}

void AddPitcherTrap(std::vector<MorphTri>& tris, const Vec3& pos, double sz, double aspectY, Rgb col, Rgb tipCol, SplitMixRng& rng)
{
  const Vec3 top = pos - Vec3(0.0, sz * 0.25, 0.0);
  const Vec3 belly = top - Vec3(0.0, sz * 0.72 * aspectY, 0.0);
  const Vec3 bot = belly - Vec3(0.0, sz * 0.35 * aspectY, 0.0);
  const double rad = sz * 0.26;
  AddCylinder(tris, pos, top, sz * 0.03, sz * 0.03, 4, Darken(col, 0.2f), col);
  AddCylinder(tris, belly, top, rad * 1.15, rad * 0.82, 6, col, tipCol);
  AddCone(tris, belly, bot, rad * 1.15, 6, col, Darken(col, 0.18f));
  // Operculum lid
  const double a = rng.Range(0.0, kTau);
  const Vec3 lidBase = top + Vec3(std::cos(a) * rad * 0.7, 0.0, std::sin(a) * rad * 0.7);
  const Vec3 lidTip = top + Vec3(-std::cos(a) * rad * 0.5, rad * 0.55, -std::sin(a) * rad * 0.5);
  const Vec3 lidSide(-std::sin(a) * rad * 0.55, 0.0, std::cos(a) * rad * 0.55);
  PushDoubleSidedTri(tris, lidBase - lidSide, lidBase + lidSide, lidTip, Lighten(tipCol, 0.15f), Darken(tipCol, 0.10f));
}

void AddLayeredBough(std::vector<MorphTri>& tris, const Vec3& pos, double rad, double h, Rgb col, Rgb tipCol, SplitMixRng& rng, int lobes, bool drooping)
{
  const int n = std::clamp(lobes, 5, 10);
  const Vec3 apex = pos + Vec3(0.0, drooping ? (h * 0.45) : (h * 0.65), 0.0);
  const Rgb topC = LerpRgb(col, tipCol, 0.50f);
  const Rgb botC = Darken(col, 0.22f);
  for (int i = 0; i < n; ++i)
  {
    const double ang = kTau * static_cast<double>(i) / static_cast<double>(n) + rng.Range(-0.14, 0.14);
    const Vec3 d(std::cos(ang), 0.0, std::sin(ang));
    const Vec3 s(-std::sin(ang), 0.0, std::cos(ang));
    const double len = rad * rng.Range(0.84, 1.18);
    const double w = len * (drooping ? 0.34 : 0.42);
    const double midDrop = drooping ? (-h * 0.15) : (h * 0.18);
    const double tipDrop = drooping ? (-h * 0.72) : (-h * 0.18);
    const Vec3 mid = pos + d * (len * 0.56) + Vec3(0.0, midDrop, 0.0);
    const Vec3 tip = pos + d * len + Vec3(0.0, tipDrop, 0.0);
    const Vec3 lPt = mid - s * w;
    const Vec3 rPt = mid + s * w;
    const Rgb c1 = Lighten(topC, static_cast<float>(rng.Range(-0.04, 0.06)));
    const Rgb c2 = LerpRgb(c1, tipCol, 0.45f);
    PushDoubleSidedTri(tris, apex, rPt, lPt, c1, botC);
    PushDoubleSidedTri(tris, lPt, rPt, tip, c2, Darken(botC, 0.06f));
  }
}

void AddNeedlePlume(std::vector<MorphTri>& tris, const Vec3& pos, double sz, double aspectY, Rgb col, Rgb tipCol, SplitMixRng& rng, int pads = 3)
{
  for (int k = 0; k < pads; ++k)
  {
    const double a = kTau * static_cast<double>(k) / static_cast<double>(std::max(1, pads)) + rng.Range(-0.4, 0.4);
    const double offR = (k == 0) ? 0.0 : sz * rng.Range(0.28, 0.56);
    const Vec3 c = pos + Vec3(std::cos(a) * offR, rng.Range(-0.12, 0.24) * sz * aspectY, std::sin(a) * offR);
    AddCanopyUmbrella(tris, c, sz * rng.Range(0.68, 0.96), sz * aspectY * rng.Range(0.32, 0.48), col, tipCol, rng, 6);
  }
}

void AddLeafCluster(std::vector<MorphTri>& tris, const Vec3& pos, double sz, double aspectY, Rgb col, Rgb tipCol, SplitMixRng& rng, int leaves = 7)
{
  const int n = std::clamp(leaves, 4, 10);
  for (int i = 0; i < n; ++i)
  {
    const double yaw = kTau * static_cast<double>(i) / static_cast<double>(n) + rng.Range(-0.26, 0.26);
    const double elev = rng.Range(-0.22, 0.62);
    const Vec3 d(std::cos(yaw) * std::cos(elev), std::sin(elev), std::sin(yaw) * std::cos(elev));
    Vec3 s, up;
    BuildOrthonormalBasis(d, s, up);
    const double len = sz * rng.Range(0.65, 1.15);
    const double wid = len * rng.Range(0.34, 0.50);
    const Vec3 rootP = pos + d * (sz * rng.Range(0.05, 0.26)) + Vec3(0.0, rng.Range(-0.15, 0.22) * sz * aspectY, 0.0);
    const Vec3 mid = rootP + d * (len * 0.52) + up * (len * 0.14);
    const Vec3 tip = rootP + d * len - Vec3(0.0, len * 0.10, 0.0);
    const float sh = static_cast<float>(rng.Range(-0.08, 0.10));
    const Rgb baseC = (sh >= 0.0f) ? Lighten(col, sh) : Darken(col, -sh);
    const Rgb tipC = LerpRgb(baseC, tipCol, 0.55f);
    PushDoubleSidedTri(tris, rootP, mid + s * wid, mid - s * wid, baseC, Darken(baseC, 0.16f));
    PushDoubleSidedTri(tris, mid - s * wid, mid + s * wid, tip, tipC, Darken(tipC, 0.16f));
  }
}

void AddPagodaTier(std::vector<MorphTri>& tris, const Vec3& pos, double rad, double thickness, Rgb col, Rgb tipCol, SplitMixRng& rng, int segs = 8)
{
  AddCanopyUmbrella(tris, pos, rad * 1.18, thickness * 0.52, col, tipCol, rng, segs);
  AddCanopyUmbrella(tris,
                    pos + Vec3(rng.Range(-0.25, 0.25) * rad, thickness * 0.36, rng.Range(-0.25, 0.25) * rad),
                    rad * 0.78,
                    thickness * 0.38,
                    Lighten(col, 0.05f),
                    tipCol,
                    rng,
                    std::max(6, segs - 1));
}

void AddCerealEar(std::vector<MorphTri>& tris, const Vec3& pos, const Vec3& dirIn, double sz, double aspectY, Rgb col, Rgb tipCol, SplitMixRng& rng)
{
  Vec3 d = (dirIn.squaredNorm() > 1.0e-5) ? dirIn.normalized() : Vec3(0.0, 1.0, 0.0);
  const double yaw = rng.Range(0.0, kTau);
  const Vec3 arch(std::cos(yaw), 0.0, std::sin(yaw));
  const double earLen = sz * aspectY * 1.15;
  const double earR = sz * 0.16;
  const Vec3 mid = pos + (d * 0.65 + arch * 0.75).normalized() * (earLen * 0.52);
  const Vec3 tip = mid + (arch * 0.85 - Vec3(0.0, 0.55, 0.0)).normalized() * (earLen * 0.58);
  const Rgb earCol = LerpRgb(col, tipCol, 0.78f);
  AddCylinder(tris, pos, mid, earR * 0.55, earR, 5, col, earCol);
  AddCone(tris, mid, tip, earR, 5, earCol, Lighten(earCol, 0.12f));
  // Slender grass flag leaf near ear base
  const Vec3 side(-std::sin(yaw), 0.0, std::cos(yaw));
  const Vec3 lMid = pos - d * (earLen * 0.22) - arch * (sz * 0.48);
  const Vec3 lTip = lMid - arch * (sz * 0.45) - Vec3(0.0, sz * 0.32, 0.0);
  PushDoubleSidedTri(tris, pos - d * (earLen * 0.26), lMid + side * (sz * 0.11), lMid - side * (sz * 0.11), col, Darken(col, 0.12f));
  PushDoubleSidedTri(tris, lMid - side * (sz * 0.11), lMid + side * (sz * 0.11), lTip, col, Darken(col, 0.14f));
}

void AddBananaPaddle(std::vector<MorphTri>& tris, const Vec3& pos, const Vec3& dirIn, double sz, double aspectY, Rgb col, Rgb tipCol, SplitMixRng& rng, int count = 5)
{
  const int n = std::clamp(count, 1, 7);
  for (int i = 0; i < n; ++i)
  {
    Vec3 d;
    if (n == 1 && dirIn.squaredNorm() > 1.0e-5)
    {
      d = Vec3(dirIn.x(), 0.0, dirIn.z());
      if (d.squaredNorm() < 1.0e-4)
        d = Vec3(1.0, 0.0, 0.0);
      d.normalize();
    }
    else
    {
      const double ang = kTau * static_cast<double>(i) / static_cast<double>(n) + rng.Range(-0.18, 0.18);
      d = Vec3(std::cos(ang), 0.0, std::sin(ang));
    }
    const Vec3 side(-d.z(), 0.0, d.x());
    const double len = sz * rng.Range(0.90, 1.20);
    const double wid = len * 0.30;
    const Vec3 p1 = pos + d * (len * 0.38) + Vec3(0.0, len * 0.36 * aspectY, 0.0);
    const Vec3 p2 = pos + d * (len * 0.82) + Vec3(0.0, len * 0.16 * aspectY, 0.0);
    const Vec3 tip = pos + d * len - Vec3(0.0, len * 0.16 * aspectY, 0.0);
    const Rgb c1 = Lighten(col, static_cast<float>(rng.Range(0.0, 0.08)));
    const Rgb c2 = LerpRgb(c1, tipCol, 0.55f);
    PushDoubleSidedTri(tris, pos, p1 + side * wid, p1 - side * wid, c1, Darken(c1, 0.14f));
    PushDoubleSidedTri(tris, p1 - side * wid, p1 + side * wid, p2 + side * (wid * 0.82), c2, Darken(c2, 0.14f));
    PushDoubleSidedTri(tris, p1 - side * wid, p2 + side * (wid * 0.82), p2 - side * (wid * 0.82), c2, Darken(c2, 0.14f));
    PushDoubleSidedTri(tris, p2 - side * (wid * 0.82), p2 + side * (wid * 0.82), tip, tipCol, Darken(tipCol, 0.16f));
  }
}

void AddFanPalmFrond(std::vector<MorphTri>& tris, const Vec3& pos, double sz, double aspectY, Rgb col, Rgb tipCol, SplitMixRng& rng, int fans = 7)
{
  const int n = std::clamp(fans, 5, 9);
  for (int i = 0; i < n; ++i)
  {
    const double ang = kTau * static_cast<double>(i) / static_cast<double>(n) + rng.Range(-0.14, 0.14);
    const double lift = rng.Range(0.10, 0.45);
    const Vec3 d(std::cos(ang), lift * aspectY, std::sin(ang));
    const Vec3 dn = d.normalized();
    Vec3 side, up;
    BuildOrthonormalBasis(dn, side, up);
    const Vec3 hub = pos + dn * (sz * 0.55);
    AddCylinder(tris, pos, hub, sz * 0.03, sz * 0.02, 4, Darken(col, 0.15f), col);
    // Pleated palmate fan rays radiating from hub
    const int rays = 5;
    for (int r = 0; r < rays; ++r)
    {
      const double f = (static_cast<double>(r) / static_cast<double>(rays - 1) - 0.5) * 1.9;
      const Vec3 rd = (dn * std::cos(f) + side * std::sin(f) - Vec3(0.0, 0.18, 0.0)).normalized();
      const Vec3 rSide = rd.cross(up).normalized();
      const Vec3 rTip = hub + rd * (sz * 0.58);
      const Rgb fc = LerpRgb(col, tipCol, static_cast<float>(0.3 + 0.4 * std::abs(f)));
      PushDoubleSidedTri(tris, hub, rTip + rSide * (sz * 0.09), rTip - rSide * (sz * 0.09), fc, Darken(fc, 0.15f));
    }
  }
}

void AddAgaveSword(std::vector<MorphTri>& tris, const Vec3& pos, const Vec3& dirIn, double sz, double aspectY, Rgb col, Rgb tipCol, SplitMixRng& rng, int blades = 1)
{
  const int n = std::clamp(blades, 1, 9);
  for (int i = 0; i < n; ++i)
  {
    Vec3 d = (dirIn.squaredNorm() > 1.0e-5) ? dirIn.normalized() : Vec3(0.0, 1.0, 0.0);
    if (n > 1)
    {
      const double ang = kTau * static_cast<double>(i) / static_cast<double>(n) + rng.Range(-0.12, 0.12);
      const double elev = rng.Range(0.22, 0.92);
      d = Vec3(std::cos(ang) * std::cos(elev), std::sin(elev), std::sin(ang) * std::cos(elev)).normalized();
    }
    Vec3 s, up;
    BuildOrthonormalBasis(d, s, up);
    const double len = sz * aspectY * rng.Range(0.86, 1.16);
    const double w = sz * 0.22;
    const double th = sz * 0.09;
    const Vec3 mid = pos + d * (len * 0.50);
    const Vec3 tip = pos + d * len;
    const Vec3 lPt = mid - s * w;
    const Vec3 rPt = mid + s * w;
    const Vec3 topM = mid + up * th;
    const Vec3 botM = mid - up * th;
    const Rgb cTip = LerpRgb(col, tipCol, 0.72f);
    PushOutwardTri(tris, pos, rPt, topM, up, col);
    PushOutwardTri(tris, pos, topM, lPt, up, Lighten(col, 0.06f));
    PushOutwardTri(tris, topM, rPt, tip, up, cTip);
    PushOutwardTri(tris, lPt, topM, tip, up, Lighten(cTip, 0.06f));
    PushOutwardTri(tris, pos, botM, rPt, -up, Darken(col, 0.16f));
    PushOutwardTri(tris, pos, lPt, botM, -up, Darken(col, 0.16f));
    PushOutwardTri(tris, botM, tip, rPt, -up, Darken(cTip, 0.14f));
    PushOutwardTri(tris, lPt, tip, botM, -up, Darken(cTip, 0.14f));
  }
}

void AddLilyPad(std::vector<MorphTri>& tris, const Vec3& pos, double rad, Rgb col, Rgb tipCol, SplitMixRng& rng, int segs = 9)
{
  const int n = std::clamp(segs, 6, 12);
  const double slitAng = rng.Range(0.0, kTau);
  const Vec3 center(pos.x(), std::max(0.04, pos.y()), pos.z());
  const Rgb rimC = LerpRgb(col, tipCol, 0.35f);
  for (int i = 0; i < n - 1; ++i)
  {
    const double a0 = slitAng + 0.22 + (kTau - 0.44) * static_cast<double>(i) / static_cast<double>(n - 1);
    const double a1 = slitAng + 0.22 + (kTau - 0.44) * static_cast<double>(i + 1) / static_cast<double>(n - 1);
    const Vec3 p0(center.x() + std::cos(a0) * rad, center.y() + rad * 0.05, center.z() + std::sin(a0) * rad);
    const Vec3 p1(center.x() + std::cos(a1) * rad, center.y() + rad * 0.05, center.z() + std::sin(a1) * rad);
    PushDoubleSidedTri(tris, center, p1, p0, (i % 2 == 0) ? col : rimC, Darken(col, 0.22f));
  }
}

void AddCattailSpike(std::vector<MorphTri>& tris, const Vec3& pos, const Vec3& dirIn, double sz, double aspectY, Rgb col, Rgb tipCol, SplitMixRng& rng)
{
  const Vec3 d = (dirIn.squaredNorm() > 1.0e-5) ? dirIn.normalized() : Vec3(0.0, 1.0, 0.0);
  const double headLen = sz * aspectY * 0.55;
  const double headR = sz * 0.13;
  const Vec3 base = pos - d * (headLen * 0.65);
  const Vec3 top = pos + d * (headLen * 0.35);
  const Vec3 spikeTip = top + d * (headLen * 0.40);
  AddCylinder(tris, base, top, headR, headR * 0.95, 6, tipCol, Darken(tipCol, 0.14f));
  AddCone(tris, top, spikeTip, headR * 0.45, 5, col, Lighten(col, 0.10f));
  // Pair of slender reed blades flanking stem
  for (int b = 0; b < 2; ++b)
  {
    const double ang = rng.Range(0.0, kTau);
    const Vec3 bd(std::cos(ang), 0.0, std::sin(ang));
    const Vec3 bs(-bd.z(), 0.0, bd.x());
    const Vec3 bRoot = Vec3(pos.x(), std::max(0.02, pos.y() - sz * aspectY * 1.1), pos.z());
    const Vec3 bMid = bRoot + bd * (sz * 0.25) + Vec3(0.0, sz * aspectY * 0.65, 0.0);
    const Vec3 bTip = bMid + bd * (sz * 0.38) + Vec3(0.0, sz * aspectY * 0.35, 0.0);
    PushDoubleSidedTri(tris, bRoot, bMid + bs * (sz * 0.08), bMid - bs * (sz * 0.08), col, Darken(col, 0.14f));
    PushDoubleSidedTri(tris, bMid - bs * (sz * 0.08), bMid + bs * (sz * 0.08), bTip, Lighten(col, 0.06f), Darken(col, 0.14f));
  }
}

void AddCushionDome(std::vector<MorphTri>& tris, const Vec3& pos, double rad, double h, Rgb col, Rgb tipCol, SplitMixRng& rng, int lobes = 4)
{
  const int n = std::clamp(lobes, 2, 6);
  AddPuff(tris, Vec3(pos.x(), std::max(h * 0.42, pos.y()), pos.z()), Vec3(rad, h, rad), col, tipCol, rng, 7);
  for (int i = 0; i < n; ++i)
  {
    const double ang = kTau * static_cast<double>(i) / static_cast<double>(n) + rng.Range(-0.35, 0.35);
    const double d = rad * rng.Range(0.42, 0.72);
    const double subR = rad * rng.Range(0.45, 0.68);
    const double subH = h * rng.Range(0.55, 0.85);
    AddPuff(tris, Vec3(pos.x() + std::cos(ang) * d, std::max(subH * 0.38, pos.y() * 0.7), pos.z() + std::sin(ang) * d), Vec3(subR, subH, subR), Darken(col, 0.04f), tipCol, rng, 6);
  }
}

void AddFlowerSpike(std::vector<MorphTri>& tris, const Vec3& pos, const Vec3& dirIn, double sz, Rgb col, SplitMixRng& rng)
{
  const Vec3 d = (dirIn.squaredNorm() > 1.0e-5) ? dirIn.normalized() : Vec3(0.0, 1.0, 0.0);
  const double len = sz * 3.4;
  const int tiers = 4;
  for (int i = 0; i < tiers; ++i)
  {
    const double f = static_cast<double>(i) / static_cast<double>(tiers);
    const Vec3 p = pos + d * (f * len);
    const double r = sz * (0.58 - 0.32 * f);
    AddPuff(tris, p, Vec3(r, r * 1.15, r), LerpRgb(col, Lighten(col, 0.25f), static_cast<float>(f)), Lighten(col, 0.22f), rng, 5);
  }
}

void AddSunflowerDisc(std::vector<MorphTri>& tris, const Vec3& pos, double sz, Rgb petalCol, SplitMixRng& rng)
{
  const Rgb diskC = Darken(petalCol, 0.68f);
  AddPuff(tris, pos, Vec3(sz * 0.68, sz * 0.24, sz * 0.68), diskC, Darken(diskC, 0.15f), rng, 8);
  AddFlowerRosette(tris, pos + Vec3(0.0, sz * 0.06, 0.0), sz * 1.65, 0.22, petalCol, Lighten(petalCol, 0.18f), rng, 10);
}

void AddHangingFruit(std::vector<MorphTri>& tris, const Vec3& pos, double sz, Rgb col, SplitMixRng& rng)
{
  const Vec3 stemBot = pos - Vec3(0.0, sz * 0.85, 0.0);
  AddCylinder(tris, pos, stemBot, sz * 0.08, sz * 0.06, 4, Darken(col, 0.38f), Darken(col, 0.28f));
  AddPuff(tris, stemBot - Vec3(0.0, sz * 0.72, 0.0), Vec3(sz * 0.82, sz * 1.05, sz * 0.82), col, Lighten(col, 0.20f), rng, 6);
}

struct WeightedRule
{
  double weight = 1.0;
  std::string rhs;
};

/// Expand deterministic or stochastic weighted L-System rules.
/// Supports syntax: `A->F[+A][-A]`, `A(0.65)->F[+&A][-&A]/>A; A(0.35)->F[+A]/>A`.
std::string ExpandLSystem(const std::string& axiom, const std::vector<std::string>& rawRules, int iterations, SplitMixRng& rng)
{
  std::unordered_map<char, std::vector<WeightedRule>> ruleMap;
  auto trim = [](std::string s) -> std::string
  {
    const auto a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos)
      return "";
    const auto b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
  };

  for (const auto& raw : rawRules)
  {
    // Allow semicolon-separated stochastic alternatives inside a single rule field
    std::stringstream ss(raw);
    std::string part;
    while (std::getline(ss, part, ';'))
    {
      const std::string item = trim(part);
      const auto arrow = item.find("->");
      if (arrow == std::string::npos || arrow == 0)
        continue;
      const std::string lhsRaw = trim(item.substr(0, arrow));
      const std::string rhs = trim(item.substr(arrow + 2));
      if (lhsRaw.empty() || rhs.empty())
        continue;
      const char sym = lhsRaw[0];
      double w = 1.0;
      const auto lp = lhsRaw.find('(');
      const auto rp = lhsRaw.find(')');
      if (lp != std::string::npos && rp != std::string::npos && rp > lp + 1)
      {
        try
        {
          w = std::max(0.01, std::stod(lhsRaw.substr(lp + 1, rp - lp - 1)));
        }
        catch (...)
        {
          w = 1.0;
        }
      }
      ruleMap[sym].push_back({ w, rhs });
    }
  }

  std::string cur = axiom.empty() ? "F" : axiom;
  const int nIter = std::clamp(iterations, 0, 5);
  for (int it = 0; it < nIter; ++it)
  {
    std::string nextS;
    nextS.reserve(std::min<size_t>(cur.size() * 4, 3200));
    for (char ch : cur)
    {
      auto itR = ruleMap.find(ch);
      if (itR == ruleMap.end() || itR->second.empty())
      {
        nextS.push_back(ch);
      }
      else if (itR->second.size() == 1)
      {
        nextS += itR->second[0].rhs;
      }
      else
      {
        double sumW = 0.0;
        for (const auto& wr : itR->second)
          sumW += wr.weight;
        double pick = rng.Uniform01() * sumW;
        const std::string* chosen = &itR->second.back().rhs;
        for (const auto& wr : itR->second)
        {
          pick -= wr.weight;
          if (pick <= 0.0)
          {
            chosen = &wr.rhs;
            break;
          }
        }
        nextS += *chosen;
      }
      if (nextS.size() > 2800)
        break;
    }
    cur = std::move(nextS);
  }
  return cur;
}

const std::vector<FloraMorphNodeDef>& StaticNodeDefs()
{
  static const std::vector<FloraMorphNodeDef> kDefs = {
    { "LSystemTurtle",
      "Skeleton",
      "L-System Turtle 3D",
      "Stochastic 3D turtle grammar (F/A/B draw, +-&^/\\ rotate, [] branch, L anchor) with tropism and crown envelope pruning.",
      {},
      { { "skeleton", FloraMorphPinType::Skeleton } },
      {
        { "axiom", "string", 0.0, 0, false, "FA", 0.0, 0.0, {} },
        { "rule_1", "string", 0.0, 0, false, "A(0.7)->F[+&A][-&A]/>A; A(0.3)->F[+A]/>A", 0.0, 0.0, {} },
        { "rule_2", "string", 0.0, 0, false, "", 0.0, 0.0, {} },
        { "rule_3", "string", 0.0, 0, false, "", 0.0, 0.0, {} },
        { "rule_4", "string", 0.0, 0, false, "", 0.0, 0.0, {} },
        { "iterations", "int", 0.0, 3, false, "", 0.0, 5.0, {} },
        { "step_length", "float", 2.4, 0, false, "", 0.25, 10.0, {} },
        { "length_decay", "float", 0.72, 0, false, "", 0.40, 0.98, {} },
        { "base_radius", "float", 0.36, 0, false, "", 0.04, 2.0, {} },
        { "radius_decay", "float", 0.68, 0, false, "", 0.40, 0.96, {} },
        { "angle_deg", "float", 32.0, 0, false, "", 5.0, 85.0, {} },
        { "roll_deg", "float", 118.0, 0, false, "", 0.0, 180.0, {} },
        { "tropism", "float", 0.14, 0, false, "", -0.8, 0.8, {} },
        { "gnarl", "float", 0.12, 0, false, "", 0.0, 0.6, {} },
        { "envelope_shape", "enum", 0.0, 0, false, "none", 0.0, 0.0, { "none", "sphere", "cone", "umbrella", "columnar", "vase", "weeping" } },
        { "envelope_radius_m", "float", 6.0, 0, false, "", 1.0, 24.0, {} },
        { "segments", "int", 0.0, 6, false, "", 4.0, 10.0, {} },
        { "seed", "int", 0.0, 42, false, "", 0.0, 99999.0, {} },
        { "bark_color", "string", 0.0, 0, false, "#5c3d29", 0.0, 0.0, {} },
        { "tip_bark_color", "string", 0.0, 0, false, "#755238", 0.0, 0.0, {} },
      } },
    { "TrunkSpline",
      "Skeleton",
      "Parametric Trunk Spline",
      "Curved, buttressed, spiraled trunk spine suitable for palms, conifers, giant mushrooms, and emergent trunks.",
      {},
      { { "skeleton", FloraMorphPinType::Skeleton } },
      {
        { "height_m", "float", 10.5, 0, false, "", 0.8, 42.0, {} },
        { "base_radius", "float", 0.48, 0, false, "", 0.05, 3.0, {} },
        { "top_radius", "float", 0.12, 0, false, "", 0.02, 2.0, {} },
        { "buttress_flare", "float", 1.35, 0, false, "", 1.0, 2.8, {} },
        { "profile_mode", "enum", 0.0, 0, false, "taper", 0.0, 0.0, { "taper", "bottle_swollen", "fluted_column", "ringed_culm", "gnarled_twist" } },
        { "bend_amp", "float", 0.18, 0, false, "", 0.0, 1.2, {} },
        { "spiral_turns", "float", 0.15, 0, false, "", -2.0, 2.0, {} },
        { "steps", "int", 0.0, 7, false, "", 3.0, 16.0, {} },
        { "segments", "int", 0.0, 7, false, "", 4.0, 12.0, {} },
        { "seed", "int", 0.0, 42, false, "", 0.0, 99999.0, {} },
        { "bark_color", "string", 0.0, 0, false, "#5c3d29", 0.0, 0.0, {} },
        { "tip_bark_color", "string", 0.0, 0, false, "#6e4c34", 0.0, 0.0, {} },
      } },
    { "BranchWhorl",
      "Skeleton",
      "Radial Branch Whorls",
      "Attach multi-tier radial branches and optional secondary twigs along a skeleton spine.",
      { { "skeleton", FloraMorphPinType::Skeleton } },
      { { "skeleton", FloraMorphPinType::Skeleton } },
      {
        { "tiers", "int", 0.0, 5, false, "", 1.0, 10.0, {} },
        { "branches_per_tier", "int", 0.0, 5, false, "", 2.0, 12.0, {} },
        { "start_frac", "float", 0.32, 0, false, "", 0.05, 0.92, {} },
        { "end_frac", "float", 0.94, 0, false, "", 0.15, 1.0, {} },
        { "length_m", "float", 2.8, 0, false, "", 0.3, 12.0, {} },
        { "pitch_deg", "float", 42.0, 0, false, "", 5.0, 88.0, {} },
        { "droop", "float", 0.18, 0, false, "", -0.4, 0.8, {} },
        { "radius_scale", "float", 0.45, 0, false, "", 0.15, 0.95, {} },
        { "twig_split", "bool", 0.0, 0, false, "", 0.0, 1.0, {} },
        { "seed", "int", 0.0, 77, false, "", 0.0, 99999.0, {} },
        { "bark_color", "string", 0.0, 0, false, "#573b28", 0.0, 0.0, {} },
      } },
    { "AerialRoots",
      "Skeleton",
      "Aerial / Prop / Buttress Roots",
      "Generate banyan hanging roots, arching mangrove prop roots, or flared rainforest buttress fins anchored to y = 0.",
      { { "skeleton", FloraMorphPinType::Skeleton } },
      { { "skeleton", FloraMorphPinType::Skeleton } },
      {
        { "style", "enum", 0.0, 0, false, "banyan_drop", 0.0, 0.0, { "banyan_drop", "mangrove_prop", "buttress_fin" } },
        { "count", "int", 0.0, 8, false, "", 1.0, 24.0, {} },
        { "start_height_frac", "float", 0.48, 0, false, "", 0.10, 0.90, {} },
        { "spread_m", "float", 2.4, 0, false, "", 0.4, 8.0, {} },
        { "radius_m", "float", 0.09, 0, false, "", 0.02, 0.5, {} },
        { "seed", "int", 0.0, 108, false, "", 0.0, 99999.0, {} },
        { "bark_color", "string", 0.0, 0, false, "#4f3726", 0.0, 0.0, {} },
      } },
    { "SkeletonMerge",
      "Skeleton",
      "Skeleton Graft / Merge",
      "Combine two skeleton streams (e.g. thick buttressed trunk + L-System upper crown or multi-stem clump).",
      { { "a", FloraMorphPinType::Skeleton }, { "b", FloraMorphPinType::Skeleton } },
      { { "skeleton", FloraMorphPinType::Skeleton } },
      {
        { "offset_y_m", "float", 0.0, 0, false, "", -10.0, 25.0, {} },
        { "scale_b", "float", 1.0, 0, false, "", 0.2, 3.0, {} },
      } },
    { "ClumpArray",
      "Skeleton",
      "Multi-Stem Clump / Sheaf",
      "Generate multi-stem rhizome clumps, bamboo groves, cereal sheaves, coppiced birches, or mushroom fairy rings.",
      {},
      { { "skeleton", FloraMorphPinType::Skeleton } },
      {
        { "stem_count", "int", 0.0, 7, false, "", 2.0, 18.0, {} },
        { "clump_radius_m", "float", 0.55, 0, false, "", 0.05, 4.5, {} },
        { "height_m", "float", 3.5, 0, false, "", 0.2, 24.0, {} },
        { "height_variance", "float", 0.22, 0, false, "", 0.0, 0.65, {} },
        { "base_radius", "float", 0.06, 0, false, "", 0.01, 0.65, {} },
        { "top_radius", "float", 0.025, 0, false, "", 0.005, 0.40, {} },
        { "splay_angle_deg", "float", 16.0, 0, false, "", 0.0, 62.0, {} },
        { "arch_droop", "float", 0.14, 0, false, "", -0.2, 0.85, {} },
        { "internode_rings", "bool", 0.0, 0, false, "", 0.0, 1.0, {} },
        { "steps", "int", 0.0, 5, false, "", 2.0, 10.0, {} },
        { "segments", "int", 0.0, 5, false, "", 4.0, 8.0, {} },
        { "seed", "int", 0.0, 42, false, "", 0.0, 99999.0, {} },
        { "bark_color", "string", 0.0, 0, false, "#5a7c38", 0.0, 0.0, {} },
        { "tip_bark_color", "string", 0.0, 0, false, "#7ea04a", 0.0, 0.0, {} },
      } },
    { "PhyllotaxisRosette",
      "Skeleton",
      "Golden-Angle Phyllotaxis Rosette",
      "Emit 137.5-deg golden-angle basal spiral anchors for agaves, aloes, ferns, cabbages, lotus pads, and cushions.",
      {},
      { { "skeleton", FloraMorphPinType::Skeleton } },
      {
        { "leaf_count", "int", 0.0, 12, false, "", 4.0, 28.0, {} },
        { "layers", "int", 0.0, 2, false, "", 1.0, 4.0, {} },
        { "divergence_deg", "float", 137.5, 0, false, "", 30.0, 180.0, {} },
        { "radius_m", "float", 0.65, 0, false, "", 0.08, 4.5, {} },
        { "height_m", "float", 0.35, 0, false, "", 0.04, 3.0, {} },
        { "pitch_inner_deg", "float", 68.0, 0, false, "", 5.0, 88.0, {} },
        { "pitch_outer_deg", "float", 22.0, 0, false, "", 0.0, 75.0, {} },
        { "stem_radius", "float", 0.08, 0, false, "", 0.01, 0.6, {} },
        { "seed", "int", 0.0, 42, false, "", 0.0, 99999.0, {} },
        { "bark_color", "string", 0.0, 0, false, "#4b5e36", 0.0, 0.0, {} },
      } },
    { "VineClimber",
      "Skeleton",
      "Vine / Creeping Stolon / Arching Cane",
      "Generate ground-creeping stolons, coiled climbing vines, or arching bramble canes anchored at the root crown.",
      {},
      { { "skeleton", FloraMorphPinType::Skeleton } },
      {
        { "style", "enum", 0.0, 0, false, "arching_cane", 0.0, 0.0, { "ground_stolon", "helical_vine", "arching_cane" } },
        { "strand_count", "int", 0.0, 5, false, "", 2.0, 12.0, {} },
        { "length_m", "float", 2.4, 0, false, "", 0.4, 10.0, {} },
        { "height_m", "float", 1.5, 0, false, "", 0.15, 8.0, {} },
        { "coil_turns", "float", 1.5, 0, false, "", 0.0, 4.0, {} },
        { "radius_m", "float", 0.045, 0, false, "", 0.01, 0.25, {} },
        { "steps", "int", 0.0, 6, false, "", 3.0, 12.0, {} },
        { "seed", "int", 0.0, 42, false, "", 0.0, 99999.0, {} },
        { "bark_color", "string", 0.0, 0, false, "#524632", 0.0, 0.0, {} },
      } },
    { "FoliagePrimitive",
      "Botanical",
      "Foliage & Exotic Primitive",
      "Instantiate 16 botanical, exotic, or marine geometry primitives across skeleton tips, nodes, or apex.",
      { { "skeleton", FloraMorphPinType::Skeleton } },
      { { "geometry", FloraMorphPinType::Geometry } },
      {
        { "shape", "enum", 0.0, 0, false, "icosa_puff", 0.0, 0.0, { "icosa_puff",   "tiered_cone",   "palm_frond",    "fern_frond",  "canopy_umbrella", "succulent_pad",
                                                                    "mushroom_cap", "crystal_shard", "hanging_vine",  "broad_blade", "flower_rosette",  "bamboo_tuft",
                                                                    "coral_fan",    "kelp_ribbon",   "pitcher_trap",  "spiral_cone", "layered_bough",   "drooping_bough",
                                                                    "needle_plume", "leaf_cluster",  "pagoda_tier",   "cereal_ear",  "banana_paddle",   "fan_palm_frond",
                                                                    "agave_sword",  "lily_pad",      "cattail_spike", "cushion_dome" } },
        { "attach_mode", "enum", 0.0, 0, false, "tips", 0.0, 0.0, { "tips", "nodes", "apex", "all", "branches" } },
        { "size_m", "float", 1.85, 0, false, "", 0.2, 10.0, {} },
        { "aspect_y", "float", 0.78, 0, false, "", 0.2, 2.8, {} },
        { "density", "float", 1.0, 0, false, "", 0.15, 2.0, {} },
        { "jitter", "float", 0.18, 0, false, "", 0.0, 0.65, {} },
        { "seed", "int", 0.0, 17, false, "", 0.0, 99999.0, {} },
        { "color", "string", 0.0, 0, false, "#38824c", 0.0, 0.0, {} },
        { "tip_color", "string", 0.0, 0, false, "#52a35c", 0.0, 0.0, {} },
      } },
    { "FruitFlowerAccent",
      "Botanical",
      "Flower / Fruit / Spore Accent",
      "Attach secondary accents (berries, glowing pods, blossoms, cones, spore caps, crystal buds) to skeleton anchors.",
      { { "skeleton", FloraMorphPinType::Skeleton } },
      { { "geometry", FloraMorphPinType::Geometry } },
      {
        { "shape",
          "enum",
          0.0,
          0,
          false,
          "berry_cluster",
          0.0,
          0.0,
          { "berry_cluster", "glow_pod", "blossom", "cone_fruit", "spore_cap", "crystal_bud", "flower_spike", "sunflower_disc", "hanging_fruit", "grain_tassel" } },
        { "size_m", "float", 0.32, 0, false, "", 0.06, 2.0, {} },
        { "count_per_anchor", "int", 0.0, 2, false, "", 1.0, 6.0, {} },
        { "seed", "int", 0.0, 91, false, "", 0.0, 99999.0, {} },
        { "color", "string", 0.0, 0, false, "#e04850", 0.0, 0.0, {} },
      } },
    { "GeometryMerge",
      "Modifier",
      "Geometry Merge",
      "Merge two foliage or accent geometry layers into a single stream.",
      { { "a", FloraMorphPinType::Geometry }, { "b", FloraMorphPinType::Geometry } },
      { { "geometry", FloraMorphPinType::Geometry } },
      {} },
    { "DeformModifier",
      "Modifier",
      "Wind / Twist / Maturity Deform",
      "Apply maturity scaling, wind lean, helical twist, crown asymmetry, and optional ground-snap clamping.",
      { { "geometry", FloraMorphPinType::Geometry } },
      { { "geometry", FloraMorphPinType::Geometry } },
      {
        { "maturity_scale", "float", 1.0, 0, false, "", 0.25, 2.5, {} },
        { "wind_lean_x", "float", 0.0, 0, false, "", -1.2, 1.2, {} },
        { "wind_lean_z", "float", 0.0, 0, false, "", -1.2, 1.2, {} },
        { "twist_deg", "float", 0.0, 0, false, "", -180.0, 180.0, {} },
        { "asymmetry", "float", 0.0, 0, false, "", -0.8, 0.8, {} },
        { "snap_to_ground", "bool", 0.0, 0, false, "", 0.0, 1.0, {} },
      } },
    { "OutputFlora",
      "Output",
      "Flora Mesh Output",
      "Assemble final grounded flora mesh from skeleton, foliage, and accent streams with PBR roughness and tri budget.",
      { { "skeleton", FloraMorphPinType::Skeleton }, { "foliage", FloraMorphPinType::Geometry }, { "accent", FloraMorphPinType::Geometry } },
      {},
      {
        { "roughness", "float", 0.84, 0, false, "", 0.15, 0.98, {} },
        { "tri_budget", "int", 0.0, 3200, false, "", 200.0, 12000.0, {} },
        { "snap_to_ground", "bool", 0.0, 0, true, "", 0.0, 1.0, {} },
        { "target_height_m", "float", 0.0, 0, false, "", 0.0, 60.0, {} },
      } },
  };
  return kDefs;
}

const FloraMorphNodeDef* FindMorphNodeDef(const std::string& type)
{
  for (const auto& d : StaticNodeDefs())
    if (d.type == type)
      return &d;
  return nullptr;
}

struct ParsedMorphNode
{
  std::string id;
  std::string type;
  Json params = Json::object();
};

struct ParsedMorphEdge
{
  std::string fromNode;
  std::string fromPin;
  std::string toNode;
  std::string toPin;
};

struct ParsedMorphGraph
{
  std::vector<ParsedMorphNode> nodes;
  std::unordered_map<std::string, size_t> nodeIndex;
  std::vector<ParsedMorphEdge> edges;
};

double GetDoubleP(const ParsedMorphNode& n, const FloraMorphNodeDef* def, const std::string& name, double fallback)
{
  if (n.params.is_object() && n.params.contains(name) && n.params[name].is_number())
    return n.params[name].get<double>();
  if (def)
    for (const auto& p : def->params)
      if (p.name == name)
        return (p.type == "int") ? static_cast<double>(p.defaultInt) : p.defaultDouble;
  return fallback;
}

int GetIntP(const ParsedMorphNode& n, const FloraMorphNodeDef* def, const std::string& name, int fallback)
{
  if (n.params.is_object() && n.params.contains(name))
  {
    if (n.params[name].is_number_integer())
      return n.params[name].get<int>();
    if (n.params[name].is_number())
      return static_cast<int>(std::llround(n.params[name].get<double>()));
  }
  if (def)
    for (const auto& p : def->params)
      if (p.name == name)
        return p.defaultInt;
  return fallback;
}

bool GetBoolP(const ParsedMorphNode& n, const FloraMorphNodeDef* def, const std::string& name, bool fallback)
{
  if (n.params.is_object() && n.params.contains(name))
  {
    if (n.params[name].is_boolean())
      return n.params[name].get<bool>();
    if (n.params[name].is_number())
      return n.params[name].get<double>() != 0.0;
  }
  if (def)
    for (const auto& p : def->params)
      if (p.name == name)
        return p.defaultBool;
  return fallback;
}

std::string GetStrP(const ParsedMorphNode& n, const FloraMorphNodeDef* def, const std::string& name, const std::string& fallback)
{
  if (n.params.is_object() && n.params.contains(name) && n.params[name].is_string())
    return n.params[name].get<std::string>();
  if (def)
    for (const auto& p : def->params)
      if (p.name == name)
        return p.defaultString;
  return fallback;
}

bool ParseAndValidateInternal(const std::string& graphJson, ParsedMorphGraph& pg, FloraMorphValidation& rep)
{
  rep = FloraMorphValidation{};
  Json doc;
  try
  {
    doc = Json::parse(graphJson);
  }
  catch (const std::exception& e)
  {
    rep.errors.push_back(std::string("Invalid JSON: ") + e.what());
    return false;
  }
  if (!doc.is_object())
  {
    rep.errors.push_back("Flora morphology graph root must be a JSON object.");
    return false;
  }

  const auto& nodesJ = doc.contains("nodes") ? doc["nodes"] : Json::array();
  const auto& edgesJ = doc.contains("edges") ? doc["edges"] : Json::array();
  if (!nodesJ.is_array() || nodesJ.empty())
  {
    rep.errors.push_back("Graph has no nodes.");
    return false;
  }

  int outputCount = 0;
  for (const auto& nj : nodesJ)
  {
    if (!nj.is_object())
      continue;
    ParsedMorphNode nd{};
    nd.id = nj.value("id", "");
    nd.type = nj.value("type", "");
    nd.params = nj.value("params", Json::object());
    if (nd.id.empty())
    {
      rep.errors.push_back("Found node with empty id.");
      continue;
    }
    if (pg.nodeIndex.count(nd.id))
    {
      rep.errors.push_back("Duplicate node id: " + nd.id);
      continue;
    }
    if (!FindMorphNodeDef(nd.type))
      rep.errors.push_back("Unknown flora morphology node type '" + nd.type + "' on node '" + nd.id + "'.");
    if (nd.type == "OutputFlora")
      ++outputCount;
    pg.nodeIndex[nd.id] = pg.nodes.size();
    pg.nodes.push_back(std::move(nd));
  }
  rep.nodeCount = static_cast<int>(pg.nodes.size());

  if (outputCount == 0)
    rep.errors.push_back("Graph must contain an OutputFlora node.");
  else if (outputCount > 1)
    rep.warnings.push_back("Graph has multiple OutputFlora nodes; only the first will be used.");

  // Validate edges and build adjacency for Kahn topological sort
  std::unordered_map<std::string, int> inDeg;
  std::unordered_map<std::string, std::vector<std::string>> adj;
  for (const auto& nd : pg.nodes)
    inDeg[nd.id] = 0;

  if (edgesJ.is_array())
  {
    for (const auto& ej : edgesJ)
    {
      if (!ej.is_object())
        continue;
      ParsedMorphEdge e{};
      e.fromNode = ej.value("from_node", "");
      e.fromPin = ej.value("from_pin", "");
      e.toNode = ej.value("to_node", "");
      e.toPin = ej.value("to_pin", "");
      if (!pg.nodeIndex.count(e.fromNode))
      {
        rep.errors.push_back("Edge references missing from_node '" + e.fromNode + "'.");
        continue;
      }
      if (!pg.nodeIndex.count(e.toNode))
      {
        rep.errors.push_back("Edge references missing to_node '" + e.toNode + "'.");
        continue;
      }
      const auto* fDef = FindMorphNodeDef(pg.nodes[pg.nodeIndex[e.fromNode]].type);
      const auto* tDef = FindMorphNodeDef(pg.nodes[pg.nodeIndex[e.toNode]].type);
      if (fDef && tDef)
      {
        const FloraMorphPinDef* fp = nullptr;
        const FloraMorphPinDef* tp = nullptr;
        for (const auto& p : fDef->outputs)
          if (p.name == e.fromPin)
            fp = &p;
        for (const auto& p : tDef->inputs)
          if (p.name == e.toPin)
            tp = &p;
        if (!fp)
        {
          rep.errors.push_back("Missing output pin '" + e.fromPin + "' on node '" + e.fromNode + "'.");
          continue;
        }
        if (!tp)
        {
          rep.errors.push_back("Missing input pin '" + e.toPin + "' on node '" + e.toNode + "'.");
          continue;
        }
        // Allow Skeleton -> Geometry for DeformModifier convenience, disallow Geometry -> Skeleton.
        if (fp->type == FloraMorphPinType::Geometry && tp->type == FloraMorphPinType::Skeleton)
        {
          rep.errors.push_back("Incompatible pin wire: Geometry '" + e.fromNode + ":" + e.fromPin + "' -> Skeleton '" + e.toNode + ":" + e.toPin + "'.");
          continue;
        }
      }
      adj[e.fromNode].push_back(e.toNode);
      inDeg[e.toNode] += 1;
      pg.edges.push_back(std::move(e));
    }
  }
  rep.edgeCount = static_cast<int>(pg.edges.size());

  // Kahn's topological sort for cycle detection
  std::queue<std::string> q;
  for (const auto& nd : pg.nodes)
    if (inDeg[nd.id] == 0)
      q.push(nd.id);
  while (!q.empty())
  {
    const std::string u = q.front();
    q.pop();
    rep.topoOrder.push_back(u);
    for (const auto& v : adj[u])
    {
      if (--inDeg[v] == 0)
        q.push(v);
    }
  }
  if (static_cast<int>(rep.topoOrder.size()) != rep.nodeCount)
    rep.errors.push_back("Cycle detected in flora morphology DAG.");

  rep.ok = rep.errors.empty();
  return rep.ok;
}
} // namespace

const char* FloraMorphPinTypeToString(FloraMorphPinType t)
{
  return (t == FloraMorphPinType::Skeleton) ? "skeleton" : "geometry";
}

std::vector<FloraMorphNodeDef> FloraMorphologyEngine::GetNodeDefs()
{
  return StaticNodeDefs();
}

FloraMorphValidation FloraMorphologyEngine::ValidateGraph(const std::string& graphJson)
{
  ParsedMorphGraph pg;
  FloraMorphValidation rep;
  ParseAndValidateInternal(graphJson, pg, rep);
  return rep;
}

FloraMorphMeshResult FloraMorphologyEngine::EvaluateGraph(const std::string& graphJson, std::uint64_t seedOverride, int lodLevel, double maturityOverride)
{
  const auto t0 = std::chrono::steady_clock::now();
  FloraMorphMeshResult out{};
  out.lodLevel = std::clamp(lodLevel, 0, 1);

  ParsedMorphGraph pg;
  FloraMorphValidation val;
  if (!ParseAndValidateInternal(graphJson, pg, val))
  {
    out.ok = false;
    out.errors = std::move(val.errors);
    out.warnings = std::move(val.warnings);
    return out;
  }
  out.warnings = std::move(val.warnings);

  // Incoming lookup: toNode -> { toPin -> fromNode }
  std::unordered_map<std::string, std::unordered_map<std::string, std::string>> incoming;
  for (const auto& e : pg.edges)
    incoming[e.toNode][e.toPin] = e.fromNode;

  const bool isLod1 = (out.lodLevel >= 1);
  std::unordered_map<std::string, MorphPayload> results;

  auto getIn = [&](const std::string& nid, const std::string& pin) -> const MorphPayload*
  {
    auto itN = incoming.find(nid);
    if (itN == incoming.end())
      return nullptr;
    auto itP = itN->second.find(pin);
    if (itP == itN->second.end())
      return nullptr;
    auto itR = results.find(itP->second);
    return (itR != results.end()) ? &itR->second : nullptr;
  };

  std::string outputNodeId;
  for (const auto& nid : val.topoOrder)
  {
    const auto& nd = pg.nodes[pg.nodeIndex[nid]];
    const auto* def = FindMorphNodeDef(nd.type);
    if (!def)
      continue;

    const std::uint64_t baseSeed = static_cast<std::uint64_t>(std::max(0, GetIntP(nd, def, "seed", 42)));
    const std::uint64_t mixedSeed = (seedOverride != 0ULL) ? (seedOverride ^ (baseSeed * 0x9e3779b97f4a7c15ULL) ^ HashStr64(nid)) : (baseSeed ^ HashStr64(nid));
    SplitMixRng rng(mixedSeed);

    MorphPayload payload{};

    if (nd.type == "LSystemTurtle")
    {
      const std::string axiom = GetStrP(nd, def, "axiom", "FA");
      const std::vector<std::string> rules = {
        GetStrP(nd, def, "rule_1", "A(0.7)->F[+&A][-&A]/>A; A(0.3)->F[+A]/>A"),
        GetStrP(nd, def, "rule_2", ""),
        GetStrP(nd, def, "rule_3", ""),
        GetStrP(nd, def, "rule_4", ""),
      };
      int iters = std::clamp(GetIntP(nd, def, "iterations", 3), 0, 5);
      if (isLod1 && iters >= 3)
        iters -= 1;
      const std::string seq = ExpandLSystem(axiom, rules, iters, rng);

      const double stepLen = std::max(0.25, GetDoubleP(nd, def, "step_length", 2.4));
      const double lenDec = std::clamp(GetDoubleP(nd, def, "length_decay", 0.72), 0.40, 0.98);
      double rCur = std::max(0.04, GetDoubleP(nd, def, "base_radius", 0.36));
      const double rDec = std::clamp(GetDoubleP(nd, def, "radius_decay", 0.68), 0.40, 0.96);
      const double ang = GetDoubleP(nd, def, "angle_deg", 32.0) * kDegToRad;
      const double roll = GetDoubleP(nd, def, "roll_deg", 118.0) * kDegToRad;
      const double trop = std::clamp(GetDoubleP(nd, def, "tropism", 0.14), -0.8, 0.8);
      const double gnarl = std::clamp(GetDoubleP(nd, def, "gnarl", 0.12), 0.0, 0.6);
      const std::string envShape = GetStrP(nd, def, "envelope_shape", "none");
      const double envRad = std::max(1.0, GetDoubleP(nd, def, "envelope_radius_m", 6.0));
      int segs = std::clamp(GetIntP(nd, def, "segments", 6), 4, 10);
      if (isLod1)
        segs = std::max(4, segs - 2);
      const Rgb barkC = ParseHexColor(GetStrP(nd, def, "bark_color", "#5c3d29"), { 0.36f, 0.24f, 0.16f });
      const Rgb tipBarkC = ParseHexColor(GetStrP(nd, def, "tip_bark_color", "#755238"), Lighten(barkC, 0.15f));

      struct TurtleFrame
      {
        Vec3 pos;
        Mat3 basis;
        double len;
        double rad;
      };
      Vec3 pos(0.0, 0.0, 0.0);
      Mat3 basis = Mat3::Identity();
      double lCur = stepLen;
      std::vector<TurtleFrame> stack;
      bool drewSinceBranch = false;
      int segBudget = 0;
      const int maxSegs = isLod1 ? 120 : 280;

      for (char ch : seq)
      {
        if (segBudget >= maxSegs)
          break;
        if (ch == 'F' || ch == 'A' || ch == 'B' || ch == 'f')
        {
          Vec3 dir = basis.col(1).normalized();
          dir = (dir + Vec3(0.0, trop, 0.0) + Vec3(rng.Range(-gnarl, gnarl), 0.0, rng.Range(-gnarl, gnarl))).normalized();
          // Optional crown pruning envelope steers branches smoothly inside botanical silhouette
          Vec3 nxt = pos + dir * lCur;
          if (envShape != "none" && nxt.y() > stepLen * 0.8)
          {
            const double hr = std::hypot(nxt.x(), nxt.z());
            double maxR = envRad;
            if (envShape == "cone")
              maxR = envRad * std::clamp(1.15 - nxt.y() / std::max(2.0, envRad * 2.2), 0.15, 1.0);
            else if (envShape == "umbrella")
              maxR = envRad * (0.45 + 0.75 * std::clamp(nxt.y() / std::max(2.0, envRad * 1.4), 0.0, 1.0));
            else if (envShape == "columnar")
              maxR = envRad * 0.34;
            else if (envShape == "vase")
              maxR = envRad * (0.28 + 0.88 * std::clamp(nxt.y() / std::max(2.0, envRad * 1.5), 0.0, 1.0));
            else if (envShape == "weeping")
            {
              maxR = envRad * 0.92;
              if (stack.size() >= 2)
                nxt.y() -= lCur * 0.32;
            }
            if (hr > maxR && hr > 1.0e-4)
            {
              const double pull = maxR / hr;
              nxt.x() *= pull;
              nxt.z() *= pull;
              dir = (nxt - pos).normalized();
            }
          }
          const double rNxt = std::max(0.025, rCur * rDec);
          const float depthFrac = std::clamp(static_cast<float>(stack.size()) * 0.22f, 0.0f, 1.0f);
          if (ch != 'f')
          {
            AddCylinder(payload.tris, pos, nxt, rCur, rNxt, segs, LerpRgb(barkC, tipBarkC, depthFrac), LerpRgb(barkC, tipBarkC, std::min(1.0f, depthFrac + 0.2f)));
            const double frac = std::clamp(nxt.y() / std::max(1.0, stepLen * 4.0), 0.0, 1.0);
            payload.nodes.push_back({ nxt, dir, rNxt, frac });
            payload.spine.push_back({ nxt, dir, rNxt, frac });
            drewSinceBranch = true;
            ++segBudget;
          }
          pos = nxt;
          rCur = rNxt;
          lCur = std::max(0.22, lCur * lenDec);
        }
        else if (ch == '+')
        {
          basis = Eigen::AngleAxisd(ang + rng.Range(-gnarl, gnarl) * 0.6, basis.col(2)).toRotationMatrix() * basis;
        }
        else if (ch == '-')
        {
          basis = Eigen::AngleAxisd(-ang + rng.Range(-gnarl, gnarl) * 0.6, basis.col(2)).toRotationMatrix() * basis;
        }
        else if (ch == '&')
        {
          basis = Eigen::AngleAxisd(ang + rng.Range(-gnarl, gnarl) * 0.6, basis.col(0)).toRotationMatrix() * basis;
        }
        else if (ch == '^')
        {
          basis = Eigen::AngleAxisd(-ang + rng.Range(-gnarl, gnarl) * 0.6, basis.col(0)).toRotationMatrix() * basis;
        }
        else if (ch == '/' || ch == '>')
        {
          basis = Eigen::AngleAxisd(roll, basis.col(1)).toRotationMatrix() * basis;
        }
        else if (ch == '\\')
        {
          basis = Eigen::AngleAxisd(-roll, basis.col(1)).toRotationMatrix() * basis;
        }
        else if (ch == '!')
        {
          rCur = std::max(0.025, rCur * 0.80);
        }
        else if (ch == '[')
        {
          stack.push_back({ pos, basis, lCur, rCur });
          drewSinceBranch = false;
        }
        else if (ch == ']')
        {
          if (drewSinceBranch)
            payload.tips.push_back({ pos, basis.col(1).normalized(), rCur, std::clamp(pos.y() / std::max(1.0, stepLen * 4.0), 0.0, 1.0) });
          if (!stack.empty())
          {
            pos = stack.back().pos;
            basis = stack.back().basis;
            lCur = stack.back().len;
            rCur = stack.back().rad;
            stack.pop_back();
          }
          drewSinceBranch = false;
        }
        else if (ch == 'L')
        {
          payload.tips.push_back({ pos, basis.col(1).normalized(), rCur, std::clamp(pos.y() / std::max(1.0, stepLen * 4.0), 0.0, 1.0) });
        }
      }
      if (drewSinceBranch || payload.tips.empty())
        payload.tips.push_back({ pos, basis.col(1).normalized(), rCur, 1.0 });
    }
    else if (nd.type == "TrunkSpline")
    {
      const double h = std::max(0.8, GetDoubleP(nd, def, "height_m", 10.5));
      const double r0 = std::max(0.04, GetDoubleP(nd, def, "base_radius", 0.48));
      const double r1 = std::max(0.02, GetDoubleP(nd, def, "top_radius", 0.12));
      const double flare = std::clamp(GetDoubleP(nd, def, "buttress_flare", 1.35), 1.0, 2.8);
      const std::string profMode = GetStrP(nd, def, "profile_mode", "taper");
      const double bend = GetDoubleP(nd, def, "bend_amp", 0.18);
      const double spiral = GetDoubleP(nd, def, "spiral_turns", 0.15);
      int steps = std::clamp(GetIntP(nd, def, "steps", 7), 3, 16);
      int segs = std::clamp(GetIntP(nd, def, "segments", 7), 4, 12);
      if (isLod1)
      {
        steps = std::max(3, steps / 2);
        segs = std::max(4, segs - 2);
      }
      const Rgb barkC = ParseHexColor(GetStrP(nd, def, "bark_color", "#5c3d29"), { 0.36f, 0.24f, 0.16f });
      const Rgb tipBarkC = ParseHexColor(GetStrP(nd, def, "tip_bark_color", "#6e4c34"), Lighten(barkC, 0.12f));

      auto profileRadius = [&](double t, bool isBase) -> double
      {
        double r = r0 + (r1 - r0) * t;
        if (profMode == "bottle_swollen")
        {
          const double bulge = 1.0 + 0.72 * std::sin(std::clamp(t * 1.15, 0.0, 1.0) * kPi);
          r = r0 * bulge * (1.0 - 0.32 * t);
        }
        else if (profMode == "fluted_column")
        {
          r = r0 * (1.0 - 0.55 * std::pow(t, 1.15)) + r1 * std::pow(t, 1.15);
          if (t < 0.28)
            r *= 1.0 + (flare - 1.0) * (1.0 - t / 0.28);
        }
        else if (profMode == "ringed_culm")
        {
          r = r0 + (r1 - r0) * t;
          if (isBase)
            r *= std::min(1.35, flare);
        }
        else if (isBase)
        {
          r *= flare;
        }
        return std::max(0.015, r);
      };

      Vec3 prev(0.0, 0.0, 0.0);
      for (int s = 0; s < steps; ++s)
      {
        const double t0 = static_cast<double>(s) / static_cast<double>(steps);
        const double t1 = static_cast<double>(s + 1) / static_cast<double>(steps);
        double sw = std::sin(t1 * kPi) * bend * h * 0.22;
        double spA = t1 * kTau * spiral;
        if (profMode == "gnarled_twist")
        {
          sw = (0.14 + std::abs(bend) * 0.24) * h * std::sin(t1 * kPi * 1.35);
          spA = t1 * kTau * (0.45 + std::abs(spiral)) + rng.Range(-0.25, 0.25);
        }
        const Vec3 nxt(std::cos(spA) * sw, t1 * h, std::sin(spA) * sw);
        const double rb = profileRadius(t0, s == 0);
        const double rt = profileRadius(t1, false);
        AddCylinder(payload.tris, prev, nxt, rb, rt, segs, LerpRgb(barkC, tipBarkC, static_cast<float>(t0)), LerpRgb(barkC, tipBarkC, static_cast<float>(t1)));
        if (profMode == "ringed_culm" && !isLod1 && s < steps - 1)
        {
          const Vec3 dirR = (nxt - prev).normalized();
          AddCylinder(payload.tris, nxt - dirR * (rt * 0.14), nxt + dirR * (rt * 0.14), rt * 1.18, rt * 1.18, segs, Darken(barkC, 0.16f), Darken(barkC, 0.10f));
        }
        const Vec3 dir = (nxt - prev).normalized();
        payload.nodes.push_back({ nxt, dir, rt, t1 });
        payload.spine.push_back({ nxt, dir, rt, t1 });
        prev = nxt;
      }
      payload.tips.push_back({ prev, Vec3(0.0, 1.0, 0.0), r1, 1.0 });
    }
    else if (nd.type == "BranchWhorl")
    {
      if (const auto* src = getIn(nid, "skeleton"))
        payload = *src;
      if (!payload.spine.empty())
      {
        int tiers = std::clamp(GetIntP(nd, def, "tiers", 5), 1, 10);
        int perTier = std::clamp(GetIntP(nd, def, "branches_per_tier", 5), 2, 12);
        if (isLod1)
        {
          tiers = std::max(2, (tiers + 1) / 2);
          perTier = std::max(3, perTier - 2);
        }
        const double sf = std::clamp(GetDoubleP(nd, def, "start_frac", 0.32), 0.05, 0.92);
        const double ef = std::clamp(GetDoubleP(nd, def, "end_frac", 0.94), sf + 0.05, 1.0);
        const double blen = std::max(0.3, GetDoubleP(nd, def, "length_m", 2.8));
        const double pitch = GetDoubleP(nd, def, "pitch_deg", 42.0) * kDegToRad;
        const double droop = GetDoubleP(nd, def, "droop", 0.18);
        const double rscale = std::clamp(GetDoubleP(nd, def, "radius_scale", 0.45), 0.15, 0.95);
        const bool twigSplit = GetBoolP(nd, def, "twig_split", false) && !isLod1;
        Rgb bcol = ParseHexColor(GetStrP(nd, def, "bark_color", "#573b28"), { 0.35f, 0.24f, 0.16f });
        if (!payload.tris.empty() && (!nd.params.is_object() || !nd.params.contains("bark_color")))
          bcol = payload.tris.front().color;

        const size_t spineN = payload.spine.size();
        for (int ti = 0; ti < tiers; ++ti)
        {
          const double tf = (tiers > 1) ? static_cast<double>(ti) / static_cast<double>(tiers - 1) : 0.5;
          const double frac = sf + (ef - sf) * tf;
          const size_t sidx = std::min(spineN - 1, static_cast<size_t>(std::llround(frac * static_cast<double>(spineN - 1))));
          const auto& anc = payload.spine[sidx];
          const double tierLen = blen * (1.0 - 0.58 * tf);
          for (int bi = 0; bi < perTier; ++bi)
          {
            const double yaw = kTau * (static_cast<double>(bi) / static_cast<double>(perTier) + tf * 0.37) + rng.Range(-0.22, 0.22);
            const Vec3 horiz(std::cos(yaw), 0.0, std::sin(yaw));
            const Vec3 dir = (horiz * std::sin(pitch) + Vec3(0.0, std::cos(pitch), 0.0)).normalized();
            const Vec3 mid = anc.pos + dir * (tierLen * 0.55);
            const Vec3 tip = anc.pos + dir * tierLen - Vec3(0.0, droop * tierLen, 0.0);
            const int bSegs = isLod1 ? 4 : 5;
            AddCylinder(payload.tris, anc.pos, mid, anc.rad * rscale, anc.rad * rscale * 0.62, bSegs, bcol, Darken(bcol, 0.04f));
            AddCylinder(payload.tris, mid, tip, anc.rad * rscale * 0.62, std::max(0.025, anc.rad * rscale * 0.26), bSegs, Darken(bcol, 0.04f), Darken(bcol, 0.10f));
            payload.tips.push_back({ tip, (tip - mid).normalized(), anc.rad * rscale * 0.3, frac });
            if (twigSplit)
            {
              for (int sideSign : { -1, 1 })
              {
                const double subYaw = yaw + sideSign * 0.52;
                const Vec3 sDir = (Vec3(std::cos(subYaw), 0.35, std::sin(subYaw))).normalized();
                const Vec3 sTip = mid + sDir * (tierLen * 0.45);
                AddCylinder(payload.tris, mid, sTip, anc.rad * rscale * 0.36, 0.025, 4, Darken(bcol, 0.06f), Darken(bcol, 0.12f));
                payload.tips.push_back({ sTip, sDir, anc.rad * rscale * 0.2, frac });
              }
            }
          }
        }
      }
    }
    else if (nd.type == "AerialRoots")
    {
      if (const auto* src = getIn(nid, "skeleton"))
        payload = *src;
      const std::string style = GetStrP(nd, def, "style", "banyan_drop");
      int count = std::clamp(GetIntP(nd, def, "count", 8), 1, 24);
      if (isLod1)
        count = std::max(3, count / 2);
      const double hfrac = std::clamp(GetDoubleP(nd, def, "start_height_frac", 0.48), 0.10, 0.90);
      const double spr = std::max(0.4, GetDoubleP(nd, def, "spread_m", 2.4));
      const double rad = std::max(0.02, GetDoubleP(nd, def, "radius_m", 0.09));
      const Rgb rcol = ParseHexColor(GetStrP(nd, def, "bark_color", "#4f3726"), { 0.31f, 0.22f, 0.15f });
      double maxY = 4.0;
      for (const auto& sp : payload.spine)
        maxY = std::max(maxY, sp.pos.y());
      const double yTop = maxY * hfrac;
      const int segs = isLod1 ? 4 : 5;
      for (int i = 0; i < count; ++i)
      {
        const double ang = kTau * static_cast<double>(i) / static_cast<double>(count) + rng.Range(-0.28, 0.28);
        const double ca = std::cos(ang);
        const double sa = std::sin(ang);
        if (style == "mangrove_prop")
        {
          // Arching knee/prop root emerging from lower trunk and plunging outward into mud
          const double y0 = std::max(0.6, yTop * rng.Range(0.60, 1.10));
          const double rOut = spr * rng.Range(0.55, 1.05);
          const Vec3 p0(ca * 0.15, y0, sa * 0.15);
          const Vec3 pk(ca * rOut * 0.72, y0 * 0.62, sa * rOut * 0.72);
          const Vec3 p1(ca * rOut, -0.08, sa * rOut);
          AddCylinder(payload.tris, p0, pk, rad * 1.1, rad * 0.95, segs, rcol, Darken(rcol, 0.06f));
          AddCylinder(payload.tris, pk, p1, rad * 0.95, rad * 0.85, segs, Darken(rcol, 0.06f), Darken(rcol, 0.14f));
        }
        else if (style == "buttress_fin")
        {
          // Rainforest plank buttress fin flaring outward from lower trunk to ground
          const double y0 = std::max(0.9, yTop * rng.Range(0.75, 1.15));
          const double rOut = spr * rng.Range(0.55, 0.95);
          const Vec3 p0(ca * 0.18, y0, sa * 0.18);
          const Vec3 pm(ca * rOut * 0.48, y0 * 0.35, sa * rOut * 0.48);
          const Vec3 p1(ca * rOut, -0.05, sa * rOut);
          AddCylinder(payload.tris, p0, pm, rad * 1.35, rad * 1.75, segs, rcol, Darken(rcol, 0.05f));
          AddCylinder(payload.tris, pm, p1, rad * 1.75, rad * 1.10, segs, Darken(rcol, 0.05f), Darken(rcol, 0.12f));
        }
        else
        {
          // Banyan vertical hanging drop roots
          const double rStart = spr * rng.Range(0.28, 0.85);
          const Vec3 p0(ca * rStart, yTop * rng.Range(0.75, 1.15), sa * rStart);
          const Vec3 pm(ca * rStart * 1.08, p0.y() * 0.48, sa * rStart * 1.08);
          const Vec3 p1(ca * rStart * 1.18, -0.04, sa * rStart * 1.18);
          AddCylinder(payload.tris, p0, pm, rad * 0.85, rad, segs, rcol, Darken(rcol, 0.04f));
          AddCylinder(payload.tris, pm, p1, rad, rad * 1.25, segs, Darken(rcol, 0.04f), Darken(rcol, 0.10f));
        }
      }
    }
    else if (nd.type == "SkeletonMerge")
    {
      if (const auto* a = getIn(nid, "a"))
        payload = *a;
      if (const auto* b = getIn(nid, "b"))
      {
        const double offY = GetDoubleP(nd, def, "offset_y_m", 0.0);
        const double scB = std::clamp(GetDoubleP(nd, def, "scale_b", 1.0), 0.2, 3.0);
        const Vec3 shift(0.0, offY, 0.0);
        for (const auto& t : b->tris)
          payload.tris.push_back({ t.a * scB + shift, t.b * scB + shift, t.c * scB + shift, t.color });
        for (const auto& x : b->tips)
          payload.tips.push_back({ x.pos * scB + shift, x.dir, x.rad * scB, x.frac });
        for (const auto& x : b->nodes)
          payload.nodes.push_back({ x.pos * scB + shift, x.dir, x.rad * scB, x.frac });
        for (const auto& x : b->spine)
          payload.spine.push_back({ x.pos * scB + shift, x.dir, x.rad * scB, x.frac });
      }
    }
    else if (nd.type == "ClumpArray")
    {
      int stemCount = std::clamp(GetIntP(nd, def, "stem_count", 7), 2, 18);
      if (isLod1)
        stemCount = std::max(2, (stemCount + 1) / 2);
      const double clumpR = std::max(0.05, GetDoubleP(nd, def, "clump_radius_m", 0.55));
      const double baseH = std::max(0.20, GetDoubleP(nd, def, "height_m", 3.5));
      const double hVar = std::clamp(GetDoubleP(nd, def, "height_variance", 0.22), 0.0, 0.65);
      const double r0 = std::max(0.01, GetDoubleP(nd, def, "base_radius", 0.06));
      const double r1 = std::max(0.005, GetDoubleP(nd, def, "top_radius", 0.025));
      const double splay = GetDoubleP(nd, def, "splay_angle_deg", 16.0) * kDegToRad;
      const double droop = std::clamp(GetDoubleP(nd, def, "arch_droop", 0.14), -0.2, 0.85);
      const bool rings = GetBoolP(nd, def, "internode_rings", false) && !isLod1;
      int steps = std::clamp(GetIntP(nd, def, "steps", 5), 2, 10);
      int segs = std::clamp(GetIntP(nd, def, "segments", 5), 4, 8);
      if (isLod1)
      {
        steps = std::max(2, steps / 2);
        segs = 4;
      }
      const Rgb barkC = ParseHexColor(GetStrP(nd, def, "bark_color", "#5a7c38"), { 0.35f, 0.49f, 0.22f });
      const Rgb tipBarkC = ParseHexColor(GetStrP(nd, def, "tip_bark_color", "#7ea04a"), Lighten(barkC, 0.14f));

      for (int si = 0; si < stemCount; ++si)
      {
        const double ang = static_cast<double>(si) * (137.508 * kDegToRad) + rng.Range(-0.18, 0.18);
        const double radFrac = (si == 0) ? 0.0 : std::sqrt(static_cast<double>(si) / static_cast<double>(stemCount));
        const Vec3 baseP(std::cos(ang) * clumpR * radFrac, 0.0, std::sin(ang) * clumpR * radFrac);
        const Vec3 outD(std::cos(ang), 0.0, std::sin(ang));
        const double hI = baseH * (1.0 - 0.18 * radFrac) * rng.Range(1.0 - hVar, 1.0 + hVar);
        const double leanMag = std::tan(splay * (0.35 + 0.85 * radFrac)) * hI;
        Vec3 prev = baseP;
        Vec3 lastDir(0.0, 1.0, 0.0);
        for (int st = 0; st < steps; ++st)
        {
          const double t0 = static_cast<double>(st) / static_cast<double>(steps);
          const double t1 = static_cast<double>(st + 1) / static_cast<double>(steps);
          const double archOut = leanMag * std::pow(t1, 1.25);
          const double archY = hI * t1 - droop * hI * t1 * t1 * (0.45 + 0.55 * radFrac);
          const Vec3 nxt = baseP + outD * archOut + Vec3(0.0, std::max(0.04, archY), 0.0);
          const double rb = r0 + (r1 - r0) * t0;
          const double rt = r0 + (r1 - r0) * t1;
          AddCylinder(payload.tris, prev, nxt, rb, rt, segs, LerpRgb(barkC, tipBarkC, static_cast<float>(t0)), LerpRgb(barkC, tipBarkC, static_cast<float>(t1)));
          const Vec3 dir = (nxt - prev).normalized();
          if (rings && st < steps - 1)
            AddCylinder(payload.tris, nxt - dir * (rt * 0.22), nxt + dir * (rt * 0.22), rt * 1.26, rt * 1.26, segs, Darken(barkC, 0.22f), Darken(barkC, 0.14f));
          if (st >= steps / 2)
            payload.nodes.push_back({ nxt, dir, rt, t1 });
          if (si == 0)
            payload.spine.push_back({ nxt, dir, rt, t1 });
          prev = nxt;
          lastDir = dir;
        }
        payload.tips.push_back({ prev, lastDir, r1, 1.0 });
      }
    }
    else if (nd.type == "PhyllotaxisRosette")
    {
      int leafCount = std::clamp(GetIntP(nd, def, "leaf_count", 12), 4, 28);
      if (isLod1)
        leafCount = std::max(4, leafCount / 2);
      const int layers = std::clamp(GetIntP(nd, def, "layers", 2), 1, 4);
      const double divRad = GetDoubleP(nd, def, "divergence_deg", 137.5) * kDegToRad;
      const double radM = std::max(0.08, GetDoubleP(nd, def, "radius_m", 0.65));
      const double hM = std::max(0.04, GetDoubleP(nd, def, "height_m", 0.35));
      const double pIn = GetDoubleP(nd, def, "pitch_inner_deg", 68.0) * kDegToRad;
      const double pOut = GetDoubleP(nd, def, "pitch_outer_deg", 22.0) * kDegToRad;
      const double sRad = std::max(0.01, GetDoubleP(nd, def, "stem_radius", 0.08));
      const Rgb bcol = ParseHexColor(GetStrP(nd, def, "bark_color", "#4b5e36"), { 0.29f, 0.37f, 0.21f });

      // Compact grounded basal crown core
      AddCylinder(payload.tris, Vec3(0.0, 0.0, 0.0), Vec3(0.0, std::max(0.06, hM * 0.45), 0.0), sRad * 1.25, sRad * 0.85, isLod1 ? 5 : 6, Darken(bcol, 0.12f), bcol);
      payload.spine.push_back({ Vec3(0.0, std::max(0.06, hM * 0.45), 0.0), Vec3(0.0, 1.0, 0.0), sRad, 1.0 });

      for (int i = 0; i < leafCount; ++i)
      {
        const double frac = (leafCount > 1) ? static_cast<double>(i) / static_cast<double>(leafCount - 1) : 0.0;
        const int layerIdx = std::min(layers - 1, static_cast<int>(frac * layers));
        const double layerT = (layers > 1) ? static_cast<double>(layerIdx) / static_cast<double>(layers - 1) : frac;
        const double ang = static_cast<double>(i) * divRad + rng.Range(-0.08, 0.08);
        const double pitch = pIn + (pOut - pIn) * layerT;
        const double r = radM * (0.12 + 0.88 * frac);
        const double y = std::max(0.04, hM * (0.15 + 0.85 * (1.0 - layerT * 0.65)));
        const Vec3 dir(std::cos(ang) * std::cos(pitch), std::sin(pitch), std::sin(ang) * std::cos(pitch));
        const Vec3 ancPos(std::cos(ang) * r * 0.35, y, std::sin(ang) * r * 0.35);
        payload.tips.push_back({ ancPos, dir.normalized(), sRad * 0.4, 1.0 - layerT * 0.5 });
        payload.nodes.push_back({ ancPos, dir.normalized(), sRad * 0.4, 1.0 - layerT * 0.5 });
      }
    }
    else if (nd.type == "VineClimber")
    {
      const std::string style = GetStrP(nd, def, "style", "arching_cane");
      int strands = std::clamp(GetIntP(nd, def, "strand_count", 5), 2, 12);
      if (isLod1)
        strands = std::max(2, (strands + 1) / 2);
      const double lenM = std::max(0.4, GetDoubleP(nd, def, "length_m", 2.4));
      const double hM = std::max(0.15, GetDoubleP(nd, def, "height_m", 1.5));
      const double turns = std::clamp(GetDoubleP(nd, def, "coil_turns", 1.5), 0.0, 4.0);
      const double rad = std::max(0.01, GetDoubleP(nd, def, "radius_m", 0.045));
      int steps = std::clamp(GetIntP(nd, def, "steps", 6), 3, 12);
      if (isLod1)
        steps = std::max(3, steps / 2);
      const Rgb bcol = ParseHexColor(GetStrP(nd, def, "bark_color", "#524632"), { 0.32f, 0.27f, 0.20f });

      if (style == "helical_vine")
      {
        // Central trellis/host stake + coiling vines climbing it
        AddCylinder(payload.tris, Vec3(0.0, 0.0, 0.0), Vec3(0.0, hM, 0.0), rad * 2.1, rad * 1.1, isLod1 ? 4 : 5, Darken(bcol, 0.18f), bcol);
        payload.spine.push_back({ Vec3(0.0, hM, 0.0), Vec3(0.0, 1.0, 0.0), rad, 1.0 });
      }

      for (int si = 0; si < strands; ++si)
      {
        const double baseAng = kTau * static_cast<double>(si) / static_cast<double>(strands) + rng.Range(-0.25, 0.25);
        Vec3 prev(0.0, 0.02, 0.0);
        Vec3 lastDir(std::cos(baseAng), 0.4, std::sin(baseAng));
        for (int st = 1; st <= steps; ++st)
        {
          const double t = static_cast<double>(st) / static_cast<double>(steps);
          Vec3 nxt;
          if (style == "ground_stolon")
          {
            const double ang = baseAng + std::sin(t * kPi * 1.5 + si) * 0.45;
            const double r = lenM * t;
            const double y = 0.06 + hM * 0.38 * std::sin(t * kPi);
            nxt = Vec3(std::cos(ang) * r, y, std::sin(ang) * r);
          }
          else if (style == "helical_vine")
          {
            const double ang = baseAng + t * kTau * turns;
            const double r = rad * 2.6 + lenM * 0.14 * std::sin(t * kPi);
            nxt = Vec3(std::cos(ang) * r, t * hM, std::sin(ang) * r);
          }
          else
          {
            // Arching bramble / berry cane rising then gracefully arching back down
            const double ang = baseAng + rng.Range(-0.08, 0.08);
            const double r = lenM * 0.65 * t;
            const double y = hM * std::sin(t * kPi * 0.84) + 0.08;
            nxt = Vec3(std::cos(ang) * r, y, std::sin(ang) * r);
          }
          const double rA = rad * (1.0 - 0.55 * (t - 1.0 / steps));
          const double rB = rad * (1.0 - 0.55 * t);
          AddCylinder(payload.tris, prev, nxt, rA, rB, 4, bcol, Lighten(bcol, 0.08f));
          lastDir = (nxt - prev).normalized();
          if (st >= 2)
            payload.nodes.push_back({ nxt, lastDir, rB, t });
          prev = nxt;
        }
        payload.tips.push_back({ prev, lastDir, rad * 0.45, 1.0 });
      }
    }
    else if (nd.type == "FoliagePrimitive")
    {
      const auto* src = getIn(nid, "skeleton");
      if (src)
      {
        const std::string shape = GetStrP(nd, def, "shape", "icosa_puff");
        const std::string attach = GetStrP(nd, def, "attach_mode", "tips");
        const double sz = std::max(0.20, GetDoubleP(nd, def, "size_m", 1.85));
        const double ay = std::clamp(GetDoubleP(nd, def, "aspect_y", 0.78), 0.20, 2.8);
        const double dens = std::clamp(GetDoubleP(nd, def, "density", 1.0), 0.15, 2.0) * (isLod1 ? 0.65 : 1.0);
        const double jit = std::clamp(GetDoubleP(nd, def, "jitter", 0.18), 0.0, 0.65);
        const Rgb col = ParseHexColor(GetStrP(nd, def, "color", "#38824c"), { 0.22f, 0.51f, 0.30f });
        const Rgb tipCol = ParseHexColor(GetStrP(nd, def, "tip_color", ""), Lighten(col, 0.14f));

        std::vector<SkeletonAnchor> anchors;
        if (attach == "nodes")
          anchors = src->nodes;
        else if (attach == "apex")
        {
          if (!src->tips.empty())
            anchors.push_back(src->tips.front());
          else if (!src->spine.empty())
            anchors.push_back(src->spine.back());
        }
        else if (attach == "all")
        {
          anchors = src->tips;
          anchors.insert(anchors.end(), src->nodes.begin(), src->nodes.end());
        }
        else if (attach == "branches")
        {
          for (const auto& a : src->nodes)
            if (a.frac >= 0.30)
              anchors.push_back(a);
          if (anchors.empty())
            anchors = src->tips;
        }
        else
        {
          anchors = src->tips;
        }

        const int maxAnc = isLod1 ? 18 : 40;
        const size_t stepI = std::max<size_t>(1, (anchors.size() + static_cast<size_t>(maxAnc) - 1) / static_cast<size_t>(maxAnc));
        for (size_t ai = 0; ai < anchors.size(); ai += stepI)
        {
          if (ai > 0 && rng.Uniform01() > dens)
            continue;
          const auto& anc = anchors[ai];
          const double sK = sz * rng.Range(1.0 - jit, 1.0 + jit);
          const Rgb localCol = LerpRgb(col, tipCol, static_cast<float>(anc.frac * 0.45));

          if (shape == "tiered_cone" || shape == "spiral_cone")
          {
            const double coneR = sK * (1.05 - 0.72 * anc.frac);
            const double coneH = sK * ay * (0.95 - 0.38 * anc.frac);
            const Vec3 pOff = (shape == "spiral_cone") ? Vec3(std::cos(anc.frac * kTau * 2.0) * 0.15 * coneR, 0.0, std::sin(anc.frac * kTau * 2.0) * 0.15 * coneR) : Vec3::Zero();
            AddCone(payload.tris, anc.pos + pOff - Vec3(0.0, coneH * 0.25, 0.0), anc.pos + pOff + Vec3(0.0, coneH * 0.75, 0.0), coneR, isLod1 ? 6 : 8, localCol, tipCol);
          }
          else if (shape == "palm_frond")
          {
            AddPalmOrFernFronds(payload.tris, anc.pos, sK, ay, localCol, tipCol, rng, isLod1 ? 5 : 7, false);
          }
          else if (shape == "fern_frond")
          {
            AddPalmOrFernFronds(payload.tris, anc.pos, sK, ay, localCol, tipCol, rng, isLod1 ? 5 : 8, true);
          }
          else if (shape == "canopy_umbrella")
          {
            AddCanopyUmbrella(payload.tris, anc.pos, sK * 1.25, sK * ay * 0.42, localCol, tipCol, rng, isLod1 ? 6 : 9);
          }
          else if (shape == "succulent_pad")
          {
            AddSucculentPad(payload.tris, anc.pos, anc.dir, sK, ay, localCol, tipCol, rng);
          }
          else if (shape == "mushroom_cap")
          {
            const double scaleH = 0.55 + 0.45 * std::clamp(anc.pos.y() / 6.0, 0.2, 1.0);
            AddMushroomCap(payload.tris, anc.pos, sK * scaleH, sK * ay, localCol, tipCol, isLod1 ? 6 : 10);
          }
          else if (shape == "crystal_shard")
          {
            AddCrystalShard(payload.tris, anc.pos, anc.dir, sK, ay, localCol, tipCol, rng, isLod1 ? 2 : 3);
          }
          else if (shape == "hanging_vine")
          {
            AddHangingVine(payload.tris, anc.pos, sK * ay, localCol, tipCol, rng, isLod1 ? 2 : 3);
          }
          else if (shape == "broad_blade")
          {
            AddPalmOrFernFronds(payload.tris, anc.pos, sK * 0.85, ay, localCol, tipCol, rng, isLod1 ? 4 : 6, false);
          }
          else if (shape == "bamboo_tuft")
          {
            AddBambooLeafSpray(payload.tris, anc.pos, sK * 0.95, ay, localCol, tipCol, rng, isLod1 ? 3 : 6);
          }
          else if (shape == "flower_rosette")
          {
            AddFlowerRosette(payload.tris, anc.pos, sK, ay, localCol, tipCol, rng, isLod1 ? 5 : 6);
          }
          else if (shape == "coral_fan")
          {
            AddCoralFan(payload.tris, anc.pos, anc.dir, sK, ay, localCol, tipCol, rng, isLod1 ? 5 : 7);
          }
          else if (shape == "kelp_ribbon")
          {
            AddKelpRibbon(payload.tris, anc.pos, sK, ay, localCol, tipCol, rng, isLod1 ? 3 : 5);
          }
          else if (shape == "pitcher_trap")
          {
            AddPitcherTrap(payload.tris, anc.pos, sK, ay, localCol, tipCol, rng);
          }
          else if (shape == "layered_bough" || shape == "drooping_bough")
          {
            const double bR = sK * (1.05 - 0.62 * anc.frac);
            const double bH = sK * ay * (0.85 - 0.30 * anc.frac);
            AddLayeredBough(payload.tris, anc.pos, bR, bH, localCol, tipCol, rng, isLod1 ? 5 : 7, shape == "drooping_bough");
          }
          else if (shape == "needle_plume")
          {
            AddNeedlePlume(payload.tris, anc.pos, sK, ay, localCol, tipCol, rng, isLod1 ? 2 : 3);
          }
          else if (shape == "leaf_cluster")
          {
            AddLeafCluster(payload.tris, anc.pos, sK, ay, localCol, tipCol, rng, isLod1 ? 4 : 7);
          }
          else if (shape == "pagoda_tier")
          {
            const double pR = sK * (1.10 - 0.48 * anc.frac);
            AddPagodaTier(payload.tris, anc.pos, pR, sK * ay * 0.45, localCol, tipCol, rng, isLod1 ? 6 : 8);
          }
          else if (shape == "cereal_ear")
          {
            AddCerealEar(payload.tris, anc.pos, anc.dir, sK, ay, localCol, tipCol, rng);
          }
          else if (shape == "banana_paddle")
          {
            AddBananaPaddle(payload.tris, anc.pos, anc.dir, sK, ay, localCol, tipCol, rng, (attach == "apex") ? (isLod1 ? 4 : 6) : 1);
          }
          else if (shape == "fan_palm_frond")
          {
            AddFanPalmFrond(payload.tris, anc.pos, sK, ay, localCol, tipCol, rng, isLod1 ? 5 : 7);
          }
          else if (shape == "agave_sword")
          {
            AddAgaveSword(payload.tris, anc.pos, anc.dir, sK, ay, localCol, tipCol, rng, (attach == "apex") ? (isLod1 ? 5 : 8) : 1);
          }
          else if (shape == "lily_pad")
          {
            AddLilyPad(payload.tris, anc.pos, sK * rng.Range(0.75, 1.15), localCol, tipCol, rng, isLod1 ? 6 : 9);
          }
          else if (shape == "cattail_spike")
          {
            AddCattailSpike(payload.tris, anc.pos, anc.dir, sK, ay, localCol, tipCol, rng);
          }
          else if (shape == "cushion_dome")
          {
            AddCushionDome(payload.tris, anc.pos, sK, sK * ay * 0.55, localCol, tipCol, rng, isLod1 ? 2 : 4);
          }
          else
          {
            AddPuff(payload.tris, anc.pos, Vec3(sK, sK * ay, sK), localCol, tipCol, rng, isLod1 ? 5 : 7);
          }
        }
      }
    }
    else if (nd.type == "FruitFlowerAccent")
    {
      const auto* src = getIn(nid, "skeleton");
      if (src)
      {
        const std::string shape = GetStrP(nd, def, "shape", "berry_cluster");
        const double sz = std::max(0.06, GetDoubleP(nd, def, "size_m", 0.32));
        int cnt = std::clamp(GetIntP(nd, def, "count_per_anchor", 2), 1, 6);
        if (isLod1)
          cnt = 1;
        const Rgb col = ParseHexColor(GetStrP(nd, def, "color", "#e04850"), { 0.88f, 0.28f, 0.31f });
        const auto& anchors = !src->tips.empty() ? src->tips : src->nodes;
        const int maxAnc = isLod1 ? 10 : 24;
        const size_t stepI = std::max<size_t>(1, (anchors.size() + static_cast<size_t>(maxAnc) - 1) / static_cast<size_t>(maxAnc));
        for (size_t ai = 0; ai < anchors.size(); ai += stepI)
        {
          const Vec3& ap = anchors[ai].pos;
          for (int k = 0; k < cnt; ++k)
          {
            const Vec3 off(rng.Range(-0.60, 0.60), rng.Range(-0.40, 0.35), rng.Range(-0.60, 0.60));
            if (shape == "blossom")
              AddFlowerRosette(payload.tris, ap + off, sz * 2.1, 0.6, col, Lighten(col, 0.25f), rng, isLod1 ? 4 : 6);
            else if (shape == "cone_fruit")
              AddCone(payload.tris, ap + off + Vec3(0.0, sz, 0.0), ap + off - Vec3(0.0, sz * 1.4, 0.0), sz * 0.6, 5, col, Darken(col, 0.12f));
            else if (shape == "spore_cap")
              AddMushroomCap(payload.tris, ap + off, sz * 1.25, sz * 0.9, col, Lighten(col, 0.25f), 6);
            else if (shape == "crystal_bud")
              AddCrystalShard(payload.tris, ap + off, anchors[ai].dir, sz * 1.5, 1.35, col, Lighten(col, 0.30f), rng, 2);
            else if (shape == "flower_spike")
              AddFlowerSpike(payload.tris, ap + off * 0.4, anchors[ai].dir, sz, col, rng);
            else if (shape == "sunflower_disc")
              AddSunflowerDisc(payload.tris, ap + off * 0.3, sz * 1.4, col, rng);
            else if (shape == "hanging_fruit")
              AddHangingFruit(payload.tris, ap + off * 0.55, sz, col, rng);
            else if (shape == "grain_tassel")
              AddCerealEar(payload.tris, ap + off * 0.35, anchors[ai].dir, sz * 1.6, 1.1, col, Lighten(col, 0.25f), rng);
            else
              AddPuff(payload.tris, ap + off, Vec3(sz, sz * (shape == "glow_pod" ? 1.25 : 1.0), sz), col, Lighten(col, 0.18f), rng, 5);
          }
        }
      }
    }
    else if (nd.type == "GeometryMerge")
    {
      if (const auto* a = getIn(nid, "a"))
        payload.tris.insert(payload.tris.end(), a->tris.begin(), a->tris.end());
      if (const auto* b = getIn(nid, "b"))
        payload.tris.insert(payload.tris.end(), b->tris.begin(), b->tris.end());
    }
    else if (nd.type == "DeformModifier")
    {
      if (const auto* src = getIn(nid, "geometry"))
      {
        const double sc = std::clamp(GetDoubleP(nd, def, "maturity_scale", 1.0), 0.25, 2.5);
        const double lx = GetDoubleP(nd, def, "wind_lean_x", 0.0);
        const double lz = GetDoubleP(nd, def, "wind_lean_z", 0.0);
        const double tw = GetDoubleP(nd, def, "twist_deg", 0.0) * kDegToRad;
        const double asym = GetDoubleP(nd, def, "asymmetry", 0.0);
        const bool snapGround = GetBoolP(nd, def, "snap_to_ground", false);

        auto xform = [&](Vec3 v) -> Vec3
        {
          v *= sc;
          const double hNorm = std::max(0.0, v.y()) * 0.12;
          if (std::abs(tw) > 1.0e-4)
          {
            const double a = tw * hNorm;
            const double ca = std::cos(a);
            const double sa = std::sin(a);
            v = Vec3(v.x() * ca - v.z() * sa, v.y(), v.x() * sa + v.z() * ca);
          }
          v.x() += lx * v.y() * hNorm + asym * v.y() * 0.08;
          v.z() += lz * v.y() * hNorm;
          return v;
        };

        payload.tris.reserve(src->tris.size());
        double minY = std::numeric_limits<double>::infinity();
        for (const auto& t : src->tris)
        {
          MorphTri mt{ xform(t.a), xform(t.b), xform(t.c), t.color };
          minY = std::min({ minY, mt.a.y(), mt.b.y(), mt.c.y() });
          payload.tris.push_back(mt);
        }
        if (snapGround && std::isfinite(minY) && std::abs(minY) > 0.05)
        {
          const double dy = -minY - 0.03;
          for (auto& t : payload.tris)
          {
            t.a.y() += dy;
            t.b.y() += dy;
            t.c.y() += dy;
          }
        }
      }
    }
    else if (nd.type == "OutputFlora")
    {
      if (outputNodeId.empty())
      {
        outputNodeId = nid;
        const auto* sIn = getIn(nid, "skeleton");
        const auto* fIn = getIn(nid, "foliage");
        const auto* aIn = getIn(nid, "accent");
        if (sIn)
        {
          out.skeletonTriCount = static_cast<int>(sIn->tris.size());
          out.anchorTipCount = static_cast<int>(sIn->tips.size());
          out.anchorNodeCount = static_cast<int>(sIn->nodes.size());
          payload.tris.insert(payload.tris.end(), sIn->tris.begin(), sIn->tris.end());
        }
        if (fIn)
        {
          out.foliageTriCount = static_cast<int>(fIn->tris.size());
          payload.tris.insert(payload.tris.end(), fIn->tris.begin(), fIn->tris.end());
        }
        if (aIn)
        {
          out.accentTriCount = static_cast<int>(aIn->tris.size());
          payload.tris.insert(payload.tris.end(), aIn->tris.begin(), aIn->tris.end());
        }
        payload.roughness = static_cast<float>(std::clamp(GetDoubleP(nd, def, "roughness", 0.84), 0.15, 0.98));
        payload.triBudget = std::clamp(GetIntP(nd, def, "tri_budget", 3200), 200, 12000);
        payload.targetHeightM = std::clamp(GetDoubleP(nd, def, "target_height_m", 0.0), 0.0, 60.0);
        const bool snapGround = GetBoolP(nd, def, "snap_to_ground", true);
        if (snapGround && !payload.tris.empty())
        {
          double minY = std::numeric_limits<double>::infinity();
          for (const auto& t : payload.tris)
            minY = std::min({ minY, t.a.y(), t.b.y(), t.c.y() });
          if (std::isfinite(minY) && (minY > 0.08 || minY < -0.55))
          {
            const double dy = -minY - 0.03;
            for (auto& t : payload.tris)
            {
              t.a.y() += dy;
              t.b.y() += dy;
              t.c.y() += dy;
            }
          }
        }
      }
    }

    results[nid] = std::move(payload);
  }

  if (outputNodeId.empty() || !results.count(outputNodeId))
  {
    out.ok = false;
    out.errors.push_back("Failed to evaluate OutputFlora node.");
    return out;
  }

  auto& finalP = results[outputNodeId];
  double matScale = (maturityOverride > 0.0) ? std::clamp(maturityOverride, 0.20, 3.0) : 1.0;
  if (finalP.targetHeightM > 0.0 && !finalP.tris.empty())
  {
    double rawMinY = std::numeric_limits<double>::infinity();
    double rawMaxY = -std::numeric_limits<double>::infinity();
    for (const auto& t : finalP.tris)
    {
      rawMinY = std::min({ rawMinY, t.a.y(), t.b.y(), t.c.y() });
      rawMaxY = std::max({ rawMaxY, t.a.y(), t.b.y(), t.c.y() });
    }
    const double rawSpan = rawMaxY - std::min(0.0, rawMinY);
    if (rawSpan > 1.0e-3)
      matScale *= finalP.targetHeightM / rawSpan;
  }

  double postShiftY = 0.0;
  if (!finalP.tris.empty())
  {
    double scaledMinY = std::numeric_limits<double>::infinity();
    for (const auto& t : finalP.tris)
      scaledMinY = std::min({ scaledMinY, t.a.y() * matScale, t.b.y() * matScale, t.c.y() * matScale });
    if (std::isfinite(scaledMinY) && (scaledMinY > 0.08 || scaledMinY < -0.45))
      postShiftY = -scaledMinY - 0.03;
  }

  if (static_cast<int>(finalP.tris.size()) > finalP.triBudget)
    out.warnings.push_back("Triangle count (" + std::to_string(finalP.tris.size()) + ") exceeds tri_budget (" + std::to_string(finalP.triBudget) + ").");

  const size_t nTris = finalP.tris.size();
  out.triCount = static_cast<int>(nTris);
  out.roughness = finalP.roughness;
  out.positions.reserve(nTris * 9);
  out.normals.reserve(nTris * 9);
  out.colors.reserve(nTris * 9);
  out.uvs.reserve(nTris * 6);

  double minY = std::numeric_limits<double>::infinity();
  double maxY = -std::numeric_limits<double>::infinity();
  for (const auto& t : finalP.tris)
  {
    minY = std::min({ minY, t.a.y() * matScale + postShiftY, t.b.y() * matScale + postShiftY, t.c.y() * matScale + postShiftY });
    maxY = std::max({ maxY, t.a.y() * matScale + postShiftY, t.b.y() * matScale + postShiftY, t.c.y() * matScale + postShiftY });
  }
  if (!std::isfinite(minY))
    minY = 0.0;
  if (!std::isfinite(maxY))
    maxY = 0.0;
  const double hSpan = std::max(0.1, maxY - minY);
  const double midY = 0.5 * (minY + maxY);
  double maxRadSq = 0.0;

  for (const auto& t : finalP.tris)
  {
    const Vec3 shift(0.0, postShiftY, 0.0);
    const Vec3 a = t.a * matScale + shift;
    const Vec3 b = t.b * matScale + shift;
    const Vec3 c = t.c * matScale + shift;
    Vec3 fn = (c - a).cross(b - a);
    const double len = fn.norm();
    fn = (len > 1.0e-10) ? (fn / len) : Vec3(0.0, 1.0, 0.0);

    const std::array<Vec3, 3> vs = { a, b, c };
    for (int k = 0; k < 3; ++k)
    {
      const Vec3& v = vs[k];
      if (!std::isfinite(v.x()) || !std::isfinite(v.y()) || !std::isfinite(v.z()) || !std::isfinite(fn.x()) || !std::isfinite(fn.y()) || !std::isfinite(fn.z()))
        out.allFinite = false;
      const double rSq = v.x() * v.x() + (v.y() - midY) * (v.y() - midY) + v.z() * v.z();
      maxRadSq = std::max(maxRadSq, rSq);

      out.positions.push_back(static_cast<float>(v.x()));
      out.positions.push_back(static_cast<float>(v.y()));
      out.positions.push_back(static_cast<float>(v.z()));
      out.normals.push_back(static_cast<float>(fn.x()));
      out.normals.push_back(static_cast<float>(fn.y()));
      out.normals.push_back(static_cast<float>(fn.z()));
      out.colors.push_back(t.color.r);
      out.colors.push_back(t.color.g);
      out.colors.push_back(t.color.b);
      out.uvs.push_back(k == 1 ? 1.0f : 0.0f);
      out.uvs.push_back(static_cast<float>(std::clamp((v.y() - minY) / hSpan, 0.0, 1.0)));
    }
  }

  out.minY = static_cast<float>(minY);
  out.maxY = static_cast<float>(maxY);
  out.boundingRadiusM = static_cast<float>(std::sqrt(maxRadSq));
  out.isGrounded = (nTris > 0 && out.minY <= 0.12f && out.minY >= -0.60f && out.maxY > 0.08f);
  out.evalMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  out.ok = out.allFinite && (nTris > 0);
  if (nTris == 0)
    out.warnings.push_back("Evaluated flora graph produced 0 triangles.");
  return out;
}

namespace
{
std::string RgbToHex(const std::array<float, 3>& c)
{
  char buf[8];
  auto ch = [](float v) { return static_cast<int>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
  std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", ch(c[0]), ch(c[1]), ch(c[2]));
  return buf;
}

bool HasAny(const std::vector<std::string>& v, std::initializer_list<const char*> keys)
{
  for (const auto* k : keys)
    if (std::find(v.begin(), v.end(), k) != v.end())
      return true;
  return false;
}

bool IdHasAny(const std::string& id, std::initializer_list<const char*> keys)
{
  for (const auto* k : keys)
    if (id.find(k) != std::string::npos)
      return true;
  return false;
}
} // namespace

std::string FloraMorphologyEngine::BuildFallbackGraphJson(const FloraFallbackSpec& spec)
{
  const double h = std::clamp(spec.heightM, 0.20, 42.0);
  const std::string bark = RgbToHex(spec.trunkRgb);
  const std::string leaf = RgbToHex(spec.foliageRgb);
  const std::string tip = RgbToHex(spec.accentRgb);
  const std::string& id = spec.id;
  const std::string& g = spec.grammar;
  const bool marine = HasAny(spec.tags, { "marine", "ocean" });
  const bool flowering = HasAny(spec.functionalGroups, { "ornamental_flower", "nectar_honey" });
  const bool fruiting = HasAny(spec.functionalGroups, { "fruit", "nut_crop" });
  const std::uint64_t seedBase = HashStr64(spec.id) % 90000ULL;
  auto seedOf = [&](int salt) { return static_cast<int>((seedBase + static_cast<std::uint64_t>(salt) * 97ULL) % 99999ULL); };
  // Per-species subtle variation in [0, 1] so sibling species within the same archetype still vary organically
  auto spU = [&](int salt) { return static_cast<double>((HashStr64(spec.id + "#" + std::to_string(salt)) % 1000ULL)) / 1000.0; };

  Json nodes = Json::array();
  Json edges = Json::array();
  auto addNode = [&](const std::string& nid, const std::string& type, Json params)
  { nodes.push_back({ { "id", nid }, { "type", type }, { "x", 40 + 280 * static_cast<int>(nodes.size()) }, { "y", 80 }, { "params", std::move(params) } }); };
  auto link = [&](const std::string& a, const std::string& ap, const std::string& b, const std::string& bp)
  { edges.push_back({ { "from_node", a }, { "from_pin", ap }, { "to_node", b }, { "to_pin", bp } }); };

  std::string skel = "skel";
  std::string foliageShape = "leaf_cluster";
  std::string attach = "tips";
  double foliageSize = std::max(0.25, 0.22 * h);
  double aspect = 0.72;
  double density = 1.0;
  std::string accentShape;
  double accentSize = std::clamp(0.05 * h, 0.08, 0.36);
  int accentCount = 1;
  std::string accentCol = tip;
  std::string secondFoliageShape;
  std::string secondFoliageAttach = "tips";
  double secondFoliageSize = 0.5;
  double secondFoliageAspect = 1.0;
  bool noFoliage = false;

  // =========================================================================
  // 1. MARINE SPECIES (Coral, Kelp, Seagrass)
  // =========================================================================
  if (marine && IdHasAny(id, { "red_coral" }))
  {
    addNode(skel,
            "LSystemTurtle",
            { { "axiom", "FA" },
              { "rule_1", "A(0.65)->F[+&A][-&A]/>A; A(0.35)->F[+A][-A]" },
              { "iterations", 3 },
              { "step_length", std::max(0.25, h * 0.35) },
              { "length_decay", 0.76 },
              { "base_radius", std::max(0.05, h * 0.09) },
              { "radius_decay", 0.72 },
              { "angle_deg", 36.0 },
              { "roll_deg", 128.0 },
              { "tropism", 0.20 },
              { "gnarl", 0.14 },
              { "segments", 5 },
              { "seed", seedOf(1) },
              { "bark_color", leaf },
              { "tip_bark_color", tip } });
    foliageShape = "coral_fan";
    attach = "tips";
    foliageSize = std::max(0.25, 0.32 * h);
    aspect = 0.95;
    density = 0.75;
  }
  else if (marine && (g == "fungi_cluster" || IdHasAny(id, { "coral" })))
  {
    addNode(skel,
            "TrunkSpline",
            { { "height_m", 0.8 },
              { "base_radius", 0.16 },
              { "top_radius", 0.09 },
              { "buttress_flare", 1.45 },
              { "steps", 3 },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "coral_fan";
    attach = "apex";
    foliageSize = std::max(0.45, 0.95 * h);
    aspect = 1.15;
  }
  else if (marine && IdHasAny(id, { "seagrass" }))
  {
    addNode(skel,
            "ClumpArray",
            { { "stem_count", 11 },
              { "clump_radius_m", 0.45 },
              { "height_m", std::max(0.5, h) },
              { "height_variance", 0.30 },
              { "base_radius", 0.025 },
              { "top_radius", 0.01 },
              { "splay_angle_deg", 24.0 },
              { "arch_droop", 0.32 },
              { "steps", 4 },
              { "segments", 4 },
              { "seed", seedOf(1) },
              { "bark_color", leaf },
              { "tip_bark_color", tip } });
    foliageShape = "kelp_ribbon";
    attach = "tips";
    foliageSize = std::max(0.25, 0.35 * h);
    aspect = 1.25;
  }
  else if (marine)
  {
    addNode(skel,
            "ClumpArray",
            { { "stem_count", 4 },
              { "clump_radius_m", 0.45 },
              { "height_m", std::max(1.2, h) },
              { "height_variance", 0.22 },
              { "base_radius", 0.08 },
              { "top_radius", 0.03 },
              { "splay_angle_deg", 12.0 },
              { "arch_droop", 0.08 },
              { "steps", 6 },
              { "segments", 5 },
              { "seed", seedOf(1) },
              { "bark_color", bark },
              { "tip_bark_color", leaf } });
    foliageShape = "kelp_ribbon";
    attach = "nodes";
    foliageSize = std::max(0.35, 0.18 * h);
    aspect = 1.35;
    accentShape = "glow_pod";
    accentSize = std::clamp(0.025 * h, 0.08, 0.22);
    accentCount = 1;
  }
  // =========================================================================
  // 2. DEADWOOD / SNAGS (No Foliage -- Gnarled Weathered Skeletons)
  // =========================================================================
  else if (g == "vine_deadwood" || HasAny(spec.tags, { "deadwood" }))
  {
    addNode(skel,
            "LSystemTurtle",
            { { "axiom", "FA" },
              { "rule_1", "A(0.6)->F[+&A][-&A]; A(0.4)->F[+A]" },
              { "iterations", 2 },
              { "step_length", std::max(0.4, h * 0.42) },
              { "length_decay", 0.72 },
              { "base_radius", std::max(0.10, 0.07 * h) },
              { "radius_decay", 0.66 },
              { "angle_deg", 42.0 },
              { "roll_deg", 112.0 },
              { "tropism", -0.18 },
              { "gnarl", 0.34 },
              { "segments", 5 },
              { "seed", seedOf(1) },
              { "bark_color", bark },
              { "tip_bark_color", tip } });
    noFoliage = true;
    if (IdHasAny(id, { "mossy", "ivy", "liana" }))
    {
      noFoliage = false;
      foliageShape = "hanging_vine";
      attach = "tips";
      foliageSize = std::max(0.4, 0.35 * h);
      aspect = 1.1;
    }
    else if (IdHasAny(id, { "lichen" }))
    {
      accentShape = "spore_cap";
      accentSize = std::clamp(0.08 * h, 0.12, 0.35);
      accentCount = 2;
    }
  }
  // =========================================================================
  // 3. CONIFERS -- 6 DISTINCT SILHOUETTES (Spruce/Fir, Gnarled Pine, Pagoda Cedar,
  //    Araucaria Candelabra, Giant Fluted Redwood, Swamp Buttress Cypress)
  // =========================================================================
  else if (IdHasAny(id, { "araucaria" }))
  {
    addNode("tr",
            "TrunkSpline",
            { { "height_m", std::max(2.0, h) },
              { "base_radius", 0.08 + 0.025 * h },
              { "top_radius", 0.08 + 0.008 * h },
              { "buttress_flare", 1.32 },
              { "profile_mode", "fluted_column" },
              { "bend_amp", 0.04 },
              { "steps", 8 },
              { "segments", 7 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    addNode(skel,
            "BranchWhorl",
            { { "tiers", 6 },
              { "branches_per_tier", 5 },
              { "start_frac", 0.48 },
              { "end_frac", 0.96 },
              { "length_m", std::max(1.2, 0.24 * h) },
              { "pitch_deg", 68.0 },
              { "droop", -0.22 },
              { "radius_scale", 0.42 },
              { "twig_split", false },
              { "seed", seedOf(2) },
              { "bark_color", bark } });
    link("tr", "skeleton", skel, "skeleton");
    foliageShape = "needle_plume";
    attach = "tips";
    foliageSize = std::max(0.6, 0.11 * h);
    aspect = 0.65;
  }
  else if (IdHasAny(id, { "scots_pine", "bristlecone", "korean_pine" }))
  {
    addNode("tr",
            "TrunkSpline",
            { { "height_m", std::max(1.5, h * 0.62) },
              { "base_radius", 0.08 + 0.032 * h },
              { "top_radius", 0.05 + 0.016 * h },
              { "buttress_flare", 1.38 },
              { "profile_mode", "gnarled_twist" },
              { "bend_amp", 0.34 + 0.16 * spU(2) },
              { "spiral_turns", 0.28 },
              { "steps", 7 },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark },
              { "tip_bark_color", tip } });
    addNode("cr",
            "LSystemTurtle",
            { { "axiom", "FA" },
              { "rule_1", "A(0.65)->F[+A]/>[-&A]; A(0.35)->F[+&A]/>A" },
              { "iterations", 2 },
              { "step_length", std::max(0.6, h * 0.20) },
              { "length_decay", 0.78 },
              { "base_radius", 0.06 + 0.014 * h },
              { "radius_decay", 0.72 },
              { "angle_deg", 46.0 },
              { "roll_deg", 126.0 },
              { "tropism", 0.06 },
              { "gnarl", 0.28 },
              { "envelope_shape", "umbrella" },
              { "envelope_radius_m", std::max(1.8, 0.38 * h) },
              { "segments", 5 },
              { "seed", seedOf(2) },
              { "bark_color", bark } });
    addNode(skel, "SkeletonMerge", { { "offset_y_m", h * 0.56 }, { "scale_b", 1.0 } });
    link("tr", "skeleton", skel, "a");
    link("cr", "skeleton", skel, "b");
    foliageShape = "needle_plume";
    attach = "tips";
    foliageSize = std::max(0.65, 0.18 * h);
    aspect = 0.58;
    accentShape = "cone_fruit";
    accentSize = std::clamp(0.02 * h, 0.12, 0.28);
  }
  else if (IdHasAny(id, { "atlas_cedar", "hinoki", "kauri" }))
  {
    addNode("tr",
            "TrunkSpline",
            { { "height_m", std::max(2.0, h) },
              { "base_radius", 0.08 + 0.030 * h },
              { "top_radius", 0.05 + 0.008 * h },
              { "buttress_flare", 1.42 },
              { "profile_mode", "fluted_column" },
              { "bend_amp", 0.08 + 0.06 * spU(3) },
              { "steps", 8 },
              { "segments", 7 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    addNode(skel,
            "BranchWhorl",
            { { "tiers", 5 },
              { "branches_per_tier", 5 },
              { "start_frac", 0.42 },
              { "end_frac", 0.96 },
              { "length_m", std::max(1.2, 0.28 * h) },
              { "pitch_deg", 74.0 },
              { "droop", 0.04 },
              { "radius_scale", 0.44 },
              { "twig_split", true },
              { "seed", seedOf(2) },
              { "bark_color", bark } });
    link("tr", "skeleton", skel, "skeleton");
    foliageShape = "pagoda_tier";
    attach = "tips";
    foliageSize = std::max(0.7, 0.16 * h);
    aspect = 0.46;
  }
  else if (g == "giant_redwood_spire" || IdHasAny(id, { "redwood", "sequoia", "sugi", "taiwania", "sitka", "redcedar", "noble_fir" }))
  {
    addNode("tr",
            "TrunkSpline",
            { { "height_m", std::max(3.0, h) },
              { "base_radius", 0.14 + 0.032 * h },
              { "top_radius", 0.05 + 0.006 * h },
              { "buttress_flare", 1.65 },
              { "profile_mode", "fluted_column" },
              { "bend_amp", 0.04 },
              { "steps", 9 },
              { "segments", 8 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    addNode("br",
            "BranchWhorl",
            { { "tiers", 6 },
              { "branches_per_tier", 6 },
              { "start_frac", 0.44 + 0.14 * spU(1) },
              { "end_frac", 0.97 },
              { "length_m", std::max(1.2, 0.19 * h) },
              { "pitch_deg", 64.0 },
              { "droop", 0.16 },
              { "radius_scale", 0.36 },
              { "twig_split", false },
              { "seed", seedOf(2) },
              { "bark_color", bark } });
    addNode(skel,
            "AerialRoots",
            { { "style", "buttress_fin" },
              { "count", 6 },
              { "start_height_frac", 0.22 },
              { "spread_m", std::clamp(0.10 * h, 1.0, 3.8) },
              { "radius_m", std::clamp(0.018 * h, 0.12, 0.42) },
              { "seed", seedOf(3) },
              { "bark_color", bark } });
    link("tr", "skeleton", "br", "skeleton");
    link("br", "skeleton", skel, "skeleton");
    foliageShape = "layered_bough";
    attach = "branches";
    foliageSize = std::max(0.8, 0.21 * h);
    aspect = 0.64;
  }
  else if (g == "dawn_redwood_buttress")
  {
    const bool broadleafSwamp = IdHasAny(id, { "alder", "tupelo", "gum" });
    addNode("tr",
            "TrunkSpline",
            { { "height_m", std::max(2.0, h) },
              { "base_radius", 0.12 + 0.032 * h },
              { "top_radius", 0.05 + 0.008 * h },
              { "buttress_flare", 1.75 },
              { "profile_mode", "fluted_column" },
              { "bend_amp", 0.08 },
              { "steps", 8 },
              { "segments", 7 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    addNode("br",
            "BranchWhorl",
            { { "tiers", 5 },
              { "branches_per_tier", 5 },
              { "start_frac", 0.38 },
              { "end_frac", 0.95 },
              { "length_m", std::max(1.0, 0.24 * h) },
              { "pitch_deg", broadleafSwamp ? 52.0 : 62.0 },
              { "droop", 0.14 },
              { "radius_scale", 0.42 },
              { "twig_split", true },
              { "seed", seedOf(2) },
              { "bark_color", bark } });
    addNode(skel,
            "AerialRoots",
            { { "style", "buttress_fin" },
              { "count", 7 },
              { "start_height_frac", 0.28 },
              { "spread_m", std::clamp(0.14 * h, 1.0, 3.4) },
              { "radius_m", std::clamp(0.016 * h, 0.10, 0.34) },
              { "seed", seedOf(3) },
              { "bark_color", bark } });
    link("tr", "skeleton", "br", "skeleton");
    link("br", "skeleton", skel, "skeleton");
    foliageShape = broadleafSwamp ? "leaf_cluster" : "layered_bough";
    attach = broadleafSwamp ? "tips" : "branches";
    foliageSize = std::max(0.7, (broadleafSwamp ? 0.17 : 0.23) * h);
    aspect = 0.68;
    if (IdHasAny(id, { "bald_cypress", "pond_cypress", "swamp_cypress" }))
    {
      secondFoliageShape = "hanging_vine";
      secondFoliageAttach = "tips";
      secondFoliageSize = std::clamp(0.16 * h, 0.8, 2.8);
      secondFoliageAspect = 1.2;
    }
  }
  else if (g == "conifer_weber_penn")
  {
    const bool drooping = IdHasAny(id, { "norway_spruce", "larch", "hemlock" });
    addNode("tr",
            "TrunkSpline",
            { { "height_m", std::max(1.5, h) },
              { "base_radius", 0.06 + 0.025 * h },
              { "top_radius", 0.03 },
              { "buttress_flare", 1.28 },
              { "profile_mode", "taper" },
              { "bend_amp", 0.05 + 0.04 * spU(1) },
              { "steps", 8 },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    addNode(skel,
            "BranchWhorl",
            { { "tiers", 6 },
              { "branches_per_tier", 5 },
              { "start_frac", 0.24 },
              { "end_frac", 0.94 },
              { "length_m", std::max(0.8, 0.23 * h) },
              { "pitch_deg", drooping ? 72.0 : 58.0 },
              { "droop", drooping ? 0.36 : 0.14 },
              { "radius_scale", 0.40 },
              { "twig_split", false },
              { "seed", seedOf(2) },
              { "bark_color", bark } });
    link("tr", "skeleton", skel, "skeleton");
    foliageShape = drooping ? "drooping_bough" : "layered_bough";
    attach = "branches";
    foliageSize = std::max(0.6, 0.24 * h);
    aspect = drooping ? 0.82 : 0.74;
    accentShape = "cone_fruit";
    accentSize = std::clamp(0.018 * h, 0.10, 0.24);
  }
  // =========================================================================
  // 4. PALMS, BANANA & MONOCOT TREES (4 Distinct Silhouettes)
  // =========================================================================
  else if (IdHasAny(id, { "banana", "travelers_palm" }))
  {
    const bool banana = IdHasAny(id, { "banana" });
    addNode(skel,
            "ClumpArray",
            { { "stem_count", banana ? 3 : 2 },
              { "clump_radius_m", 0.42 },
              { "height_m", std::max(1.5, h * 0.68) },
              { "height_variance", 0.18 },
              { "base_radius", std::clamp(0.05 * h, 0.14, 0.34) },
              { "top_radius", std::clamp(0.03 * h, 0.09, 0.22) },
              { "splay_angle_deg", 12.0 },
              { "arch_droop", 0.06 },
              { "internode_rings", true },
              { "steps", 5 },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark },
              { "tip_bark_color", leaf } });
    foliageShape = "banana_paddle";
    attach = "tips";
    foliageSize = std::max(0.9, 0.42 * h);
    aspect = 0.85;
    if (banana)
    {
      accentShape = "hanging_fruit";
      accentSize = std::clamp(0.06 * h, 0.18, 0.36);
      accentCount = 2;
    }
  }
  else if (g == "palm_frond" && IdHasAny(id, { "fan_palm", "carnauba" }))
  {
    addNode(skel,
            "TrunkSpline",
            { { "height_m", std::max(1.8, h * 0.86) },
              { "base_radius", 0.08 + 0.018 * h },
              { "top_radius", 0.06 + 0.012 * h },
              { "buttress_flare", 1.32 },
              { "profile_mode", "ringed_culm" },
              { "bend_amp", 0.16 + 0.14 * spU(1) },
              { "steps", 8 },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "fan_palm_frond";
    attach = "apex";
    foliageSize = std::max(0.8, 0.30 * h);
    aspect = 0.95;
  }
  else if (g == "palm_frond" && IdHasAny(id, { "sago" }))
  {
    addNode(skel,
            "TrunkSpline",
            { { "height_m", std::max(0.8, h * 0.55) },
              { "base_radius", 0.16 + 0.04 * h },
              { "top_radius", 0.14 + 0.03 * h },
              { "buttress_flare", 1.25 },
              { "profile_mode", "ringed_culm" },
              { "bend_amp", 0.06 },
              { "steps", 5 },
              { "segments", 7 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "fern_frond";
    attach = "apex";
    foliageSize = std::max(0.7, 0.48 * h);
    aspect = 0.78;
  }
  else if (g == "palm_frond")
  {
    addNode(skel,
            "TrunkSpline",
            { { "height_m", std::max(1.8, h * 0.88) },
              { "base_radius", 0.08 + 0.018 * h },
              { "top_radius", 0.05 + 0.010 * h },
              { "buttress_flare", 1.34 },
              { "profile_mode", "ringed_culm" },
              { "bend_amp", IdHasAny(id, { "royal_palm" }) ? 0.05 : (0.24 + 0.16 * spU(1)) },
              { "steps", 8 },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "palm_frond";
    attach = "apex";
    foliageSize = std::max(0.8, 0.34 * h);
    aspect = 1.05;
    if (fruiting || IdHasAny(id, { "coconut", "date", "oil_palm", "sugar_palm" }))
    {
      accentShape = "hanging_fruit";
      accentSize = std::clamp(0.035 * h, 0.16, 0.34);
      accentCount = 3;
    }
  }
  // =========================================================================
  // 5. BAMBOO GROVES, SUGARCANE & MAIZE (Multi-Stem Ringed Culms!)
  // =========================================================================
  else if (g == "bamboo_culm" && IdHasAny(id, { "maize", "sugarcane" }))
  {
    const bool maize = IdHasAny(id, { "maize" });
    addNode(skel,
            "ClumpArray",
            { { "stem_count", maize ? 5 : 9 },
              { "clump_radius_m", std::clamp(0.18 * h, 0.25, 0.75) },
              { "height_m", std::max(0.8, h) },
              { "height_variance", 0.14 },
              { "base_radius", maize ? 0.045 : 0.038 },
              { "top_radius", maize ? 0.022 : 0.020 },
              { "splay_angle_deg", maize ? 8.0 : 14.0 },
              { "arch_droop", 0.08 },
              { "internode_rings", true },
              { "steps", 6 },
              { "segments", 5 },
              { "seed", seedOf(1) },
              { "bark_color", bark },
              { "tip_bark_color", leaf } });
    foliageShape = "broad_blade";
    attach = "nodes";
    foliageSize = std::max(0.35, 0.30 * h);
    aspect = 0.78;
    accentShape = maize ? "grain_tassel" : "grain_tassel";
    accentSize = std::clamp(0.08 * h, 0.14, 0.34);
    accentCount = 1;
  }
  else if (g == "bamboo_culm")
  {
    const bool tallGrove = (h >= 4.0);
    addNode(skel,
            "ClumpArray",
            { { "stem_count", tallGrove ? (12 + static_cast<int>(spU(1) * 4.0)) : (8 + static_cast<int>(spU(1) * 4.0)) },
              { "clump_radius_m", tallGrove ? std::clamp(0.22 * h, 1.45, 2.75) : std::clamp(0.18 * h, 0.45, 1.25) },
              { "height_m", std::max(1.2, h) },
              { "height_variance", 0.22 },
              { "base_radius", std::clamp(0.0085 * h, 0.032, 0.105) },
              { "top_radius", std::clamp(0.0030 * h, 0.012, 0.036) },
              { "splay_angle_deg", tallGrove ? (6.5 + 3.5 * spU(2)) : (11.0 + 6.0 * spU(2)) },
              { "arch_droop", tallGrove ? (0.10 + 0.06 * spU(3)) : (0.14 + 0.08 * spU(3)) },
              { "internode_rings", true },
              { "steps", 6 },
              { "segments", 5 },
              { "seed", seedOf(1) },
              { "bark_color", bark },
              { "tip_bark_color", leaf } });
    foliageShape = "bamboo_tuft";
    attach = "nodes";
    foliageSize = tallGrove ? std::max(1.55, 0.24 * h) : std::max(0.55, 0.22 * h);
    aspect = 0.72;
  }
  // =========================================================================
  // 6. CACTI, AGAVES, YUCCAS & SUCCULENTS (4 Distinct Silhouettes)
  // =========================================================================
  else if (IdHasAny(id, { "joshua_tree" }))
  {
    addNode(skel,
            "LSystemTurtle",
            { { "axiom", "FFA" },
              { "rule_1", "A->F[+A][-A]/>[&A]" },
              { "iterations", 2 },
              { "step_length", std::max(0.6, h * 0.30) },
              { "length_decay", 0.80 },
              { "base_radius", std::clamp(0.055 * h, 0.14, 0.36) },
              { "radius_decay", 0.78 },
              { "angle_deg", 46.0 },
              { "roll_deg", 125.0 },
              { "tropism", 0.16 },
              { "gnarl", 0.20 },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "agave_sword";
    attach = "apex";
    foliageSize = std::max(0.45, 0.18 * h);
    aspect = 1.05;
    // Also put spiky rosettes on all tips
    attach = "tips";
    foliageShape = "agave_sword";
    secondFoliageShape = "crystal_shard";
    secondFoliageAttach = "tips";
    secondFoliageSize = std::max(0.35, 0.14 * h);
    secondFoliageAspect = 1.1;
  }
  else if (IdHasAny(id, { "agave", "aloe", "yucca" }))
  {
    addNode(skel,
            "PhyllotaxisRosette",
            { { "leaf_count", 16 },
              { "layers", 3 },
              { "divergence_deg", 137.5 },
              { "radius_m", std::clamp(0.45 * h, 0.25, 1.4) },
              { "height_m", std::clamp(0.28 * h, 0.12, 0.75) },
              { "pitch_inner_deg", 72.0 },
              { "pitch_outer_deg", 18.0 },
              { "stem_radius", std::clamp(0.08 * h, 0.05, 0.22) },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "agave_sword";
    attach = "tips";
    foliageSize = std::max(0.32, 0.65 * h);
    aspect = 1.35;
    if (IdHasAny(id, { "yucca" }))
    {
      accentShape = "flower_spike";
      accentSize = std::clamp(0.14 * h, 0.12, 0.35);
      accentCount = 1;
    }
  }
  else if (IdHasAny(id, { "golden_barrel" }))
  {
    addNode(skel,
            "PhyllotaxisRosette",
            { { "leaf_count", 6 },
              { "layers", 1 },
              { "divergence_deg", 137.5 },
              { "radius_m", std::max(0.18, 0.38 * h) },
              { "height_m", std::max(0.12, 0.22 * h) },
              { "pitch_inner_deg", 82.0 },
              { "pitch_outer_deg", 60.0 },
              { "stem_radius", std::max(0.14, 0.34 * h) },
              { "seed", seedOf(1) },
              { "bark_color", leaf } });
    foliageShape = "cushion_dome";
    attach = "apex";
    foliageSize = std::max(0.35, 0.62 * h);
    aspect = 1.15;
    accentShape = "blossom";
    accentSize = std::clamp(0.14 * h, 0.08, 0.24);
    accentCount = 3;
  }
  else if (g == "cactus_columnar" && IdHasAny(id, { "organ_pipe", "senita", "blue_torch", "trichocereus", "candelabra" }))
  {
    addNode(skel,
            "ClumpArray",
            { { "stem_count", 5 + static_cast<int>(spU(1) * 4.0) },
              { "clump_radius_m", std::clamp(0.16 * h, 0.28, 0.95) },
              { "height_m", std::max(1.0, h) },
              { "height_variance", 0.28 },
              { "base_radius", std::clamp(0.055 * h, 0.09, 0.26) },
              { "top_radius", std::clamp(0.048 * h, 0.08, 0.22) },
              { "splay_angle_deg", 15.0 },
              { "arch_droop", -0.10 },
              { "steps", 5 },
              { "segments", 7 },
              { "seed", seedOf(1) },
              { "bark_color", leaf },
              { "tip_bark_color", tip } });
    foliageShape = "succulent_pad";
    attach = "tips";
    foliageSize = std::max(0.24, 0.14 * h);
    aspect = 1.45;
    density = 0.65;
    accentShape = "blossom";
    accentSize = std::clamp(0.045 * h, 0.10, 0.24);
  }
  else if (g == "cactus_columnar")
  {
    addNode(skel,
            "TrunkSpline",
            { { "height_m", std::max(1.2, h) },
              { "base_radius", 0.08 + 0.048 * h },
              { "top_radius", 0.07 + 0.038 * h },
              { "buttress_flare", 1.15 },
              { "profile_mode", "fluted_column" },
              { "bend_amp", 0.04 },
              { "steps", 6 },
              { "segments", 8 },
              { "seed", seedOf(1) },
              { "bark_color", leaf },
              { "tip_bark_color", tip } });
    foliageShape = "succulent_pad";
    attach = "branches";
    foliageSize = std::max(0.32, 0.24 * h);
    aspect = 1.65;
    density = 0.72;
    accentShape = "blossom";
    accentSize = std::clamp(0.045 * h, 0.10, 0.25);
    accentCount = 2;
  }
  // =========================================================================
  // 7. CEREALS, REEDS, CATTAILS, PAPYRUS & GRASSES (5 Distinct Silhouettes)
  // =========================================================================
  else if (g == "wetland_reed" && (HasAny(spec.functionalGroups, { "cereal_grain" }) || IdHasAny(id, { "wheat", "rice", "barley", "oat", "millet" })))
  {
    addNode(skel,
            "ClumpArray",
            { { "stem_count", 13 },
              { "clump_radius_m", std::clamp(0.30 * h, 0.18, 0.55) },
              { "height_m", std::max(0.4, h * 0.85) },
              { "height_variance", 0.18 },
              { "base_radius", 0.016 },
              { "top_radius", 0.008 },
              { "splay_angle_deg", 18.0 },
              { "arch_droop", 0.26 },
              { "steps", 4 },
              { "segments", 4 },
              { "seed", seedOf(1) },
              { "bark_color", leaf },
              { "tip_bark_color", tip } });
    foliageShape = "cereal_ear";
    attach = "tips";
    foliageSize = std::max(0.20, 0.26 * h);
    aspect = 1.25;
  }
  else if (g == "wetland_reed" && IdHasAny(id, { "cattail", "bulrush", "papyrus", "horsetail" }))
  {
    addNode(skel,
            "ClumpArray",
            { { "stem_count", 10 },
              { "clump_radius_m", std::clamp(0.24 * h, 0.20, 0.65) },
              { "height_m", std::max(0.5, h * 0.90) },
              { "height_variance", 0.22 },
              { "base_radius", 0.022 },
              { "top_radius", 0.012 },
              { "splay_angle_deg", 12.0 },
              { "arch_droop", 0.06 },
              { "internode_rings", IdHasAny(id, { "horsetail" }) },
              { "steps", 5 },
              { "segments", 4 },
              { "seed", seedOf(1) },
              { "bark_color", leaf },
              { "tip_bark_color", leaf } });
    foliageShape = IdHasAny(id, { "papyrus" }) ? "fan_palm_frond" : "cattail_spike";
    attach = "tips";
    foliageSize = std::max(0.22, 0.24 * h);
    aspect = 1.15;
  }
  else if (g == "wetland_reed" && IdHasAny(id, { "iris", "leek", "arrowroot", "spinach" }))
  {
    addNode(skel,
            "ClumpArray",
            { { "stem_count", 9 },
              { "clump_radius_m", 0.28 },
              { "height_m", std::max(0.35, h * 0.82) },
              { "height_variance", 0.20 },
              { "base_radius", 0.020 },
              { "top_radius", 0.010 },
              { "splay_angle_deg", 22.0 },
              { "arch_droop", 0.16 },
              { "steps", 3 },
              { "segments", 4 },
              { "seed", seedOf(1) },
              { "bark_color", leaf } });
    foliageShape = IdHasAny(id, { "arrowroot" }) ? "banana_paddle" : "agave_sword";
    attach = "tips";
    foliageSize = std::max(0.24, 0.42 * h);
    aspect = 1.15;
    if (IdHasAny(id, { "iris", "leek" }))
    {
      accentShape = IdHasAny(id, { "iris" }) ? "blossom" : "flower_spike";
      accentSize = std::clamp(0.14 * h, 0.10, 0.26);
      accentCount = 1;
    }
  }
  else if (g == "wetland_reed")
  {
    // Reeds, pampas plume, cottongrass, pasture grasses
    addNode(skel,
            "ClumpArray",
            { { "stem_count", 14 },
              { "clump_radius_m", std::clamp(0.28 * h, 0.20, 0.70) },
              { "height_m", std::max(0.35, h * 0.85) },
              { "height_variance", 0.26 },
              { "base_radius", 0.016 },
              { "top_radius", 0.008 },
              { "splay_angle_deg", 24.0 },
              { "arch_droop", 0.24 },
              { "steps", 4 },
              { "segments", 4 },
              { "seed", seedOf(1) },
              { "bark_color", leaf },
              { "tip_bark_color", tip } });
    foliageShape = "broad_blade";
    attach = "nodes";
    foliageSize = std::max(0.22, 0.34 * h);
    aspect = 0.85;
    accentShape = IdHasAny(id, { "cotton", "pampas", "reed" }) ? "grain_tassel" : "cereal_ear";
    if (accentShape == "cereal_ear")
      accentShape = "grain_tassel";
    accentSize = std::clamp(0.10 * h, 0.10, 0.28);
    accentCount = 1;
  }
  // =========================================================================
  // 8. AQUATIC LOTUS/WATERLILY, GIANT PADDLE LEAVES, CABBAGES & FERNS
  // =========================================================================
  else if (IdHasAny(id, { "lotus", "waterlily", "water_hyacinth" }))
  {
    addNode(skel,
            "PhyllotaxisRosette",
            { { "leaf_count", 7 },
              { "layers", 1 },
              { "divergence_deg", 137.5 },
              { "radius_m", std::clamp(0.75 * h, 0.45, 1.8) },
              { "height_m", 0.10 },
              { "pitch_inner_deg", 12.0 },
              { "pitch_outer_deg", 5.0 },
              { "stem_radius", 0.06 },
              { "seed", seedOf(1) },
              { "bark_color", leaf } });
    foliageShape = "lily_pad";
    attach = "tips";
    foliageSize = std::max(0.35, 0.58 * h);
    aspect = 0.25;
    accentShape = "blossom";
    accentSize = std::clamp(0.24 * h, 0.14, 0.40);
    accentCount = 1;
  }
  else if (IdHasAny(id, { "taro", "elephant_ear", "alocasia", "monstera" }))
  {
    addNode(skel,
            "PhyllotaxisRosette",
            { { "leaf_count", 8 },
              { "layers", 2 },
              { "divergence_deg", 137.5 },
              { "radius_m", std::clamp(0.45 * h, 0.30, 1.4) },
              { "height_m", std::clamp(0.42 * h, 0.20, 1.0) },
              { "pitch_inner_deg", 62.0 },
              { "pitch_outer_deg", 26.0 },
              { "stem_radius", 0.06 },
              { "seed", seedOf(1) },
              { "bark_color", leaf } });
    foliageShape = "banana_paddle";
    attach = "tips";
    foliageSize = std::max(0.40, 0.72 * h);
    aspect = 0.85;
  }
  else if (IdHasAny(id, { "cabbage", "sugar_beet" }))
  {
    addNode(skel,
            "PhyllotaxisRosette",
            { { "leaf_count", 10 },
              { "layers", 2 },
              { "divergence_deg", 137.5 },
              { "radius_m", std::max(0.22, 0.45 * h) },
              { "height_m", std::max(0.14, 0.30 * h) },
              { "pitch_inner_deg", 74.0 },
              { "pitch_outer_deg", 24.0 },
              { "stem_radius", 0.08 },
              { "seed", seedOf(1) },
              { "bark_color", leaf } });
    foliageShape = "cushion_dome";
    attach = "apex";
    foliageSize = std::max(0.30, 0.65 * h);
    aspect = 0.75;
    secondFoliageShape = "leaf_cluster";
    secondFoliageAttach = "tips";
    secondFoliageSize = std::max(0.22, 0.42 * h);
    secondFoliageAspect = 0.65;
  }
  else if (IdHasAny(id, { "pitcher_plant" }))
  {
    addNode(skel,
            "PhyllotaxisRosette",
            { { "leaf_count", 8 },
              { "layers", 2 },
              { "divergence_deg", 137.5 },
              { "radius_m", std::max(0.25, 0.40 * h) },
              { "height_m", std::max(0.30, 0.55 * h) },
              { "pitch_inner_deg", 60.0 },
              { "pitch_outer_deg", 28.0 },
              { "stem_radius", 0.06 },
              { "seed", seedOf(1) },
              { "bark_color", leaf } });
    foliageShape = "pitcher_trap";
    attach = "tips";
    foliageSize = std::max(0.26, 0.42 * h);
    aspect = 1.25;
  }
  else if (g == "fern_rosette")
  {
    const bool treeFern = (h >= 2.2) || IdHasAny(id, { "tree_fern" });
    if (treeFern)
    {
      addNode(skel,
              "TrunkSpline",
              { { "height_m", std::max(1.2, h * 0.78) },
                { "base_radius", 0.14 + 0.025 * h },
                { "top_radius", 0.09 + 0.015 * h },
                { "buttress_flare", 1.25 },
                { "bend_amp", 0.22 },
                { "steps", 6 },
                { "segments", 6 },
                { "seed", seedOf(1) },
                { "bark_color", bark } });
      foliageShape = "fern_frond";
      attach = "apex";
      foliageSize = std::max(0.7, 0.55 * h);
      aspect = 0.90;
    }
    else
    {
      addNode(skel,
              "PhyllotaxisRosette",
              { { "leaf_count", 9 },
                { "layers", 2 },
                { "divergence_deg", 137.5 },
                { "radius_m", std::max(0.20, 0.45 * h) },
                { "height_m", std::max(0.12, 0.28 * h) },
                { "pitch_inner_deg", 65.0 },
                { "pitch_outer_deg", 22.0 },
                { "stem_radius", 0.05 },
                { "seed", seedOf(1) },
                { "bark_color", bark } });
      foliageShape = IdHasAny(id, { "orchid" }) ? "flower_rosette" : "fern_frond";
      attach = IdHasAny(id, { "orchid" }) ? "tips" : "apex";
      foliageSize = std::max(0.32, 0.85 * h);
      aspect = 0.88;
    }
  }
  // =========================================================================
  // 9. ALPINE CUSHIONS & MOSS HUMMOCKS
  // =========================================================================
  else if (g == "alpine_cushion")
  {
    addNode(skel,
            "PhyllotaxisRosette",
            { { "leaf_count", 6 },
              { "layers", 1 },
              { "divergence_deg", 137.5 },
              { "radius_m", std::max(0.18, 0.55 * h) },
              { "height_m", std::max(0.08, 0.28 * h) },
              { "pitch_inner_deg", 45.0 },
              { "pitch_outer_deg", 15.0 },
              { "stem_radius", 0.06 },
              { "seed", seedOf(1) },
              { "bark_color", leaf } });
    foliageShape = "cushion_dome";
    attach = "apex";
    foliageSize = std::max(0.32, 0.82 * h);
    aspect = 0.52;
    if (flowering || IdHasAny(id, { "campion", "edelweiss", "gentian", "saxifrage", "thrift", "strawberry", "clover", "heather", "crocus", "avens", "pennycress" }))
    {
      accentShape = "blossom";
      accentSize = std::clamp(0.14 * h, 0.07, 0.18);
      accentCount = 2;
    }
  }
  // =========================================================================
  // 10. FUNGI CLUSTERS & RAFFLESIA (Multi-Stem Fairy-Ring Caps!)
  // =========================================================================
  else if (IdHasAny(id, { "rafflesia" }))
  {
    addNode(skel,
            "PhyllotaxisRosette",
            { { "leaf_count", 5 },
              { "layers", 1 },
              { "divergence_deg", 72.0 },
              { "radius_m", 0.30 },
              { "height_m", 0.14 },
              { "pitch_inner_deg", 30.0 },
              { "pitch_outer_deg", 10.0 },
              { "stem_radius", 0.12 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "flower_rosette";
    attach = "apex";
    foliageSize = std::max(0.55, 1.15 * h);
    aspect = 0.38;
    accentShape = "sunflower_disc";
    accentSize = std::max(0.22, 0.42 * h);
    accentCount = 1;
  }
  else if (g == "fungi_cluster")
  {
    const bool coralFungus = IdHasAny(id, { "coral_fungus" });
    addNode(skel,
            "ClumpArray",
            { { "stem_count", 5 + static_cast<int>(spU(1) * 3.0) },
              { "clump_radius_m", std::clamp(0.45 * h, 0.16, 0.65) },
              { "height_m", std::max(0.25, h * 0.78) },
              { "height_variance", 0.34 },
              { "base_radius", std::clamp(0.11 * h, 0.03, 0.18) },
              { "top_radius", std::clamp(0.06 * h, 0.02, 0.11) },
              { "splay_angle_deg", 18.0 },
              { "arch_droop", 0.10 },
              { "steps", 4 },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark },
              { "tip_bark_color", bark } });
    foliageShape = coralFungus ? "coral_fan" : "mushroom_cap";
    attach = "tips";
    foliageSize = std::max(0.16, 0.42 * h);
    aspect = IdHasAny(id, { "morel", "ink_cap" }) ? 1.15 : 0.56;
    if (IdHasAny(id, { "glowcap" }))
    {
      accentShape = "glow_pod";
      accentSize = std::clamp(0.10 * h, 0.06, 0.18);
      accentCount = 2;
    }
  }
  // =========================================================================
  // 11. ICONIC SPECIALTY TREES (Baobab, Umbrella Acacia, Banyan, Mangrove,
  //     Weeping Willow, Multi-Stem Birch/Aspen, Sakura/Maple/Jacaranda,
  //     Emergent Buttressed Rainforest, Gnarled Olive/Cork, Orchards)
  // =========================================================================
  else if (IdHasAny(id, { "baobab" }))
  {
    addNode("tr",
            "TrunkSpline",
            { { "height_m", std::max(3.0, h * 0.72) },
              { "base_radius", 0.16 * h },
              { "top_radius", 0.11 * h },
              { "buttress_flare", 1.35 },
              { "profile_mode", "bottle_swollen" },
              { "bend_amp", 0.05 },
              { "steps", 7 },
              { "segments", 9 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    addNode("cr",
            "BranchWhorl",
            { { "tiers", 2 },
              { "branches_per_tier", 7 },
              { "start_frac", 0.84 },
              { "end_frac", 0.99 },
              { "length_m", std::max(1.5, 0.24 * h) },
              { "pitch_deg", 42.0 },
              { "droop", -0.10 },
              { "radius_scale", 0.26 },
              { "twig_split", true },
              { "seed", seedOf(2) },
              { "bark_color", bark } });
    link("tr", "skeleton", "cr", "skeleton");
    skel = "cr";
    foliageShape = "leaf_cluster";
    attach = "tips";
    foliageSize = std::max(0.7, 0.16 * h);
    aspect = 0.55;
    density = 0.85;
  }
  else if (IdHasAny(id, { "umbrella_acacia", "wattle_acacia", "dragons_blood", "frankincense" }))
  {
    addNode(skel,
            "LSystemTurtle",
            { { "axiom", "FFA" },
              { "rule_1", "A->F[+A][-A]/>[&A]" },
              { "iterations", 3 },
              { "step_length", std::max(0.6, h * 0.25) },
              { "length_decay", 0.78 },
              { "base_radius", std::clamp(0.042 * h, 0.10, 0.52) },
              { "radius_decay", 0.70 },
              { "angle_deg", 44.0 },
              { "roll_deg", 122.0 },
              { "tropism", 0.08 },
              { "gnarl", 0.18 },
              { "envelope_shape", "umbrella" },
              { "envelope_radius_m", std::max(2.2, 0.62 * h) },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "canopy_umbrella";
    attach = "tips";
    foliageSize = std::max(0.7, 0.24 * h);
    aspect = 0.42;
  }
  else if (IdHasAny(id, { "banyan" }))
  {
    addNode("tr",
            "TrunkSpline",
            { { "height_m", std::max(2.5, h * 0.70) },
              { "base_radius", 0.075 * h },
              { "top_radius", 0.036 * h },
              { "buttress_flare", 1.68 },
              { "profile_mode", "fluted_column" },
              { "bend_amp", 0.12 },
              { "steps", 6 },
              { "segments", 7 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    addNode("wh",
            "BranchWhorl",
            { { "tiers", 3 },
              { "branches_per_tier", 6 },
              { "start_frac", 0.55 },
              { "end_frac", 0.96 },
              { "length_m", std::max(1.6, 0.36 * h) },
              { "pitch_deg", 58.0 },
              { "droop", 0.14 },
              { "radius_scale", 0.48 },
              { "twig_split", true },
              { "seed", seedOf(2) },
              { "bark_color", bark } });
    addNode(skel,
            "AerialRoots",
            { { "style", "banyan_drop" },
              { "count", 12 },
              { "start_height_frac", 0.62 },
              { "spread_m", std::clamp(0.30 * h, 1.5, 4.5) },
              { "radius_m", std::clamp(0.009 * h, 0.06, 0.15) },
              { "seed", seedOf(3) },
              { "bark_color", bark } });
    link("tr", "skeleton", "wh", "skeleton");
    link("wh", "skeleton", skel, "skeleton");
    foliageShape = "leaf_cluster";
    attach = "tips";
    foliageSize = std::max(0.8, 0.22 * h);
    aspect = 0.60;
    secondFoliageShape = "hanging_vine";
    secondFoliageAttach = "tips";
    secondFoliageSize = std::clamp(0.22 * h, 1.2, 3.2);
    secondFoliageAspect = 1.2;
  }
  else if (IdHasAny(id, { "mangrove" }))
  {
    addNode("ls",
            "LSystemTurtle",
            { { "axiom", "FA" },
              { "rule_1", "A->F[+&A][-&A]/>A" },
              { "iterations", 3 },
              { "step_length", std::max(0.5, h * 0.28) },
              { "length_decay", 0.76 },
              { "base_radius", std::clamp(0.045 * h, 0.10, 0.38) },
              { "radius_decay", 0.70 },
              { "angle_deg", 38.0 },
              { "roll_deg", 116.0 },
              { "tropism", 0.12 },
              { "gnarl", 0.22 },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    addNode(skel,
            "AerialRoots",
            { { "style", "mangrove_prop" },
              { "count", 11 },
              { "start_height_frac", 0.42 },
              { "spread_m", std::clamp(0.32 * h, 1.2, 3.2) },
              { "radius_m", std::clamp(0.012 * h, 0.05, 0.12) },
              { "seed", seedOf(2) },
              { "bark_color", bark } });
    link("ls", "skeleton", skel, "skeleton");
    foliageShape = "leaf_cluster";
    attach = "tips";
    foliageSize = std::max(0.6, 0.24 * h);
    aspect = 0.65;
  }
  else if (IdHasAny(id, { "willow" }))
  {
    addNode(skel,
            "LSystemTurtle",
            { { "axiom", "FA" },
              { "rule_1", "A->F[+&A][-&A]/>A" },
              { "iterations", 3 },
              { "step_length", std::max(0.6, h * 0.27) },
              { "length_decay", 0.78 },
              { "base_radius", std::clamp(0.048 * h, 0.12, 0.50) },
              { "radius_decay", 0.68 },
              { "angle_deg", 42.0 },
              { "roll_deg", 112.0 },
              { "tropism", -0.22 },
              { "gnarl", 0.16 },
              { "envelope_shape", "weeping" },
              { "envelope_radius_m", std::max(2.0, 0.50 * h) },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "hanging_vine";
    attach = "tips";
    foliageSize = std::max(1.0, 0.34 * h);
    aspect = 1.35;
    secondFoliageShape = "leaf_cluster";
    secondFoliageAttach = "tips";
    secondFoliageSize = std::max(0.6, 0.18 * h);
    secondFoliageAspect = 0.58;
  }
  else if (IdHasAny(id, { "birch", "aspen" }))
  {
    addNode("cl",
            "ClumpArray",
            { { "stem_count", 3 },
              { "clump_radius_m", std::clamp(0.05 * h, 0.22, 0.65) },
              { "height_m", std::max(2.5, h * 0.88) },
              { "height_variance", 0.16 },
              { "base_radius", std::clamp(0.022 * h, 0.08, 0.24) },
              { "top_radius", std::clamp(0.006 * h, 0.02, 0.07) },
              { "splay_angle_deg", 11.0 },
              { "arch_droop", 0.06 },
              { "internode_rings", true },
              { "steps", 7 },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark },
              { "tip_bark_color", bark } });
    addNode(skel,
            "BranchWhorl",
            { { "tiers", 5 },
              { "branches_per_tier", 4 },
              { "start_frac", 0.36 },
              { "end_frac", 0.96 },
              { "length_m", std::max(0.8, 0.20 * h) },
              { "pitch_deg", 46.0 },
              { "droop", 0.16 },
              { "radius_scale", 0.38 },
              { "twig_split", true },
              { "seed", seedOf(2) },
              { "bark_color", bark } });
    link("cl", "skeleton", skel, "skeleton");
    foliageShape = "leaf_cluster";
    attach = "tips";
    foliageSize = std::max(0.55, 0.18 * h);
    aspect = 0.72;
  }
  else if (IdHasAny(id, { "sakura", "japanese_maple", "japanese_red_maple", "jacaranda" }))
  {
    addNode(skel,
            "LSystemTurtle",
            { { "axiom", "FA" },
              { "rule_1", "A(0.65)->F[+A]/>[-&A]A; A(0.35)->F[+&A][-A]/>A" },
              { "iterations", 3 },
              { "step_length", std::max(0.55, h * 0.26) },
              { "length_decay", 0.76 },
              { "base_radius", std::clamp(0.042 * h, 0.10, 0.44) },
              { "radius_decay", 0.68 },
              { "angle_deg", 40.0 },
              { "roll_deg", 124.0 },
              { "tropism", 0.06 },
              { "gnarl", 0.22 },
              { "envelope_shape", "vase" },
              { "envelope_radius_m", std::max(1.8, 0.54 * h) },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = IdHasAny(id, { "maple" }) ? "pagoda_tier" : "leaf_cluster";
    attach = "tips";
    foliageSize = std::max(0.6, 0.22 * h);
    aspect = 0.56;
    if (flowering || IdHasAny(id, { "sakura", "jacaranda" }))
    {
      accentShape = "blossom";
      accentSize = std::clamp(0.045 * h, 0.14, 0.38);
      accentCount = 2;
    }
  }
  else if (IdHasAny(id, { "kapok", "brazil_nut", "teak", "mahogany", "ebony", "hevea", "gutta_percha" }))
  {
    addNode("tr",
            "TrunkSpline",
            { { "height_m", std::max(4.0, h * 0.76) },
              { "base_radius", 0.036 * h },
              { "top_radius", 0.018 * h },
              { "buttress_flare", 1.72 },
              { "profile_mode", "fluted_column" },
              { "bend_amp", 0.06 },
              { "steps", 8 },
              { "segments", 7 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    addNode("cr",
            "BranchWhorl",
            { { "tiers", 3 },
              { "branches_per_tier", 6 },
              { "start_frac", 0.68 },
              { "end_frac", 0.98 },
              { "length_m", std::max(1.5, 0.30 * h) },
              { "pitch_deg", 56.0 },
              { "droop", 0.06 },
              { "radius_scale", 0.46 },
              { "twig_split", true },
              { "seed", seedOf(2) },
              { "bark_color", bark } });
    addNode(skel,
            "AerialRoots",
            { { "style", "buttress_fin" },
              { "count", 6 },
              { "start_height_frac", 0.24 },
              { "spread_m", std::clamp(0.14 * h, 1.0, 3.6) },
              { "radius_m", std::clamp(0.016 * h, 0.10, 0.34) },
              { "seed", seedOf(3) },
              { "bark_color", bark } });
    link("tr", "skeleton", "cr", "skeleton");
    link("cr", "skeleton", skel, "skeleton");
    foliageShape = "canopy_umbrella";
    attach = "tips";
    foliageSize = std::max(0.9, 0.20 * h);
    aspect = 0.52;
    secondFoliageShape = "leaf_cluster";
    secondFoliageAttach = "tips";
    secondFoliageSize = std::max(0.7, 0.18 * h);
    secondFoliageAspect = 0.65;
  }
  else if (IdHasAny(id, { "olive", "cork_oak", "sandalwood", "myrrh" }))
  {
    addNode("tr",
            "TrunkSpline",
            { { "height_m", std::max(1.0, h * 0.42) },
              { "base_radius", std::clamp(0.075 * h, 0.12, 0.65) },
              { "top_radius", std::clamp(0.050 * h, 0.08, 0.42) },
              { "buttress_flare", 1.48 },
              { "profile_mode", "gnarled_twist" },
              { "bend_amp", 0.36 },
              { "spiral_turns", 0.35 },
              { "steps", 6 },
              { "segments", 7 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    addNode("cr",
            "LSystemTurtle",
            { { "axiom", "FA" },
              { "rule_1", "A->F[+A][-A]/>[&A]" },
              { "iterations", 2 },
              { "step_length", std::max(0.45, h * 0.22) },
              { "length_decay", 0.78 },
              { "base_radius", std::clamp(0.042 * h, 0.08, 0.32) },
              { "radius_decay", 0.70 },
              { "angle_deg", 46.0 },
              { "roll_deg", 124.0 },
              { "tropism", 0.06 },
              { "gnarl", 0.30 },
              { "envelope_shape", "sphere" },
              { "envelope_radius_m", std::max(1.2, 0.48 * h) },
              { "segments", 5 },
              { "seed", seedOf(2) },
              { "bark_color", bark } });
    addNode(skel, "SkeletonMerge", { { "offset_y_m", h * 0.38 }, { "scale_b", 1.0 } });
    link("tr", "skeleton", skel, "a");
    link("cr", "skeleton", skel, "b");
    foliageShape = "leaf_cluster";
    attach = "tips";
    foliageSize = std::max(0.45, 0.24 * h);
    aspect = 0.65;
    if (fruiting || IdHasAny(id, { "olive" }))
    {
      accentShape = "hanging_fruit";
      accentSize = std::clamp(0.032 * h, 0.09, 0.22);
      accentCount = 2;
    }
  }
  else if (g == "fruit_orchard_tree")
  {
    addNode(skel,
            "LSystemTurtle",
            { { "axiom", "FA" },
              { "rule_1", "A(0.65)->F[+&A][-&A]/>A; A(0.35)->F[+A][-A]/>A" },
              { "iterations", 3 },
              { "step_length", std::max(0.45, h * 0.27) },
              { "length_decay", 0.76 },
              { "base_radius", std::clamp(0.046 * h, 0.09, 0.42) },
              { "radius_decay", 0.68 },
              { "angle_deg", 38.0 + 8.0 * spU(1) },
              { "roll_deg", 122.0 },
              { "tropism", 0.08 },
              { "gnarl", 0.18 },
              { "envelope_shape", "vase" },
              { "envelope_radius_m", std::max(1.4, 0.50 * h) },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "leaf_cluster";
    attach = "tips";
    foliageSize = std::max(0.55, 0.24 * h);
    aspect = 0.66;
    accentShape = IdHasAny(id, { "cherry" }) ? "blossom" : "hanging_fruit";
    accentSize = std::clamp(0.045 * h, 0.12, 0.30);
    accentCount = 2;
  }
  // =========================================================================
  // 12. VINES, CREEPERS, ARCHING BRAMBLES, FLOWER SPIKES, SUNFLOWERS & SHRUBS
  // =========================================================================
  else if (IdHasAny(id, { "sweet_potato", "yam", "squash", "pumpkin", "pepper_vine", "grapevine" }))
  {
    const bool climber = IdHasAny(id, { "pepper_vine", "grapevine", "yam" });
    addNode(skel,
            "VineClimber",
            { { "style", climber ? "helical_vine" : "ground_stolon" },
              { "strand_count", climber ? 4 : 6 },
              { "length_m", std::max(0.9, 1.45 * h) },
              { "height_m", std::max(0.35, h) },
              { "coil_turns", climber ? 2.2 : 0.0 },
              { "radius_m", std::clamp(0.025 * h, 0.018, 0.06) },
              { "steps", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "leaf_cluster";
    attach = "nodes";
    foliageSize = std::max(0.24, 0.34 * h);
    aspect = 0.58;
    accentShape = IdHasAny(id, { "grape", "pepper" }) ? "berry_cluster" : "hanging_fruit";
    accentSize = std::clamp(0.12 * h, 0.09, 0.32);
    accentCount = 2;
  }
  else if (g == "berry_bush_cluster" && IdHasAny(id, { "blackberry", "raspberry", "rosehip", "briar" }))
  {
    addNode(skel,
            "VineClimber",
            { { "style", "arching_cane" },
              { "strand_count", 7 },
              { "length_m", std::max(0.9, 1.25 * h) },
              { "height_m", std::max(0.5, h) },
              { "radius_m", std::clamp(0.022 * h, 0.018, 0.05) },
              { "steps", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "leaf_cluster";
    attach = "nodes";
    foliageSize = std::max(0.22, 0.30 * h);
    aspect = 0.65;
    accentShape = "berry_cluster";
    accentSize = std::clamp(0.08 * h, 0.08, 0.22);
    accentCount = 2;
  }
  else if (IdHasAny(id, { "sunflower", "chamomile", "peony", "hibiscus", "rose_bush", "copper_flower" }))
  {
    const bool tallSun = IdHasAny(id, { "sunflower" });
    if (tallSun)
    {
      addNode(skel,
              "ClumpArray",
              { { "stem_count", 3 },
                { "clump_radius_m", 0.26 },
                { "height_m", std::max(0.8, h) },
                { "height_variance", 0.16 },
                { "base_radius", 0.045 },
                { "top_radius", 0.025 },
                { "splay_angle_deg", 8.0 },
                { "arch_droop", 0.08 },
                { "steps", 5 },
                { "segments", 5 },
                { "seed", seedOf(1) },
                { "bark_color", leaf } });
      foliageShape = "leaf_cluster";
      attach = "nodes";
      foliageSize = std::max(0.28, 0.24 * h);
      aspect = 0.70;
      accentShape = "sunflower_disc";
      accentSize = std::clamp(0.18 * h, 0.20, 0.45);
      accentCount = 1;
    }
    else
    {
      addNode(skel,
              "ClumpArray",
              { { "stem_count", 8 },
                { "clump_radius_m", std::clamp(0.32 * h, 0.18, 0.65) },
                { "height_m", std::max(0.35, h * 0.85) },
                { "height_variance", 0.22 },
                { "base_radius", std::clamp(0.024 * h, 0.015, 0.05) },
                { "top_radius", 0.010 },
                { "splay_angle_deg", 26.0 },
                { "arch_droop", 0.14 },
                { "steps", 4 },
                { "segments", 4 },
                { "seed", seedOf(1) },
                { "bark_color", bark } });
      foliageShape = "leaf_cluster";
      attach = "nodes";
      foliageSize = std::max(0.22, 0.34 * h);
      aspect = 0.68;
      accentShape = IdHasAny(id, { "chamomile" }) ? "sunflower_disc" : "blossom";
      accentSize = std::clamp(0.16 * h, 0.10, 0.32);
      accentCount = 2;
    }
  }
  else if (IdHasAny(id, { "lavender", "rosemary", "heather", "lupin", "mint", "flax", "alfalfa", "rapeseed", "canola", "sesame", "indigo", "sagebrush", "artemisia", "soapwort" }))
  {
    addNode(skel,
            "ClumpArray",
            { { "stem_count", 11 },
              { "clump_radius_m", std::clamp(0.30 * h, 0.16, 0.60) },
              { "height_m", std::max(0.35, h * 0.82) },
              { "height_variance", 0.20 },
              { "base_radius", 0.018 },
              { "top_radius", 0.008 },
              { "splay_angle_deg", 24.0 },
              { "arch_droop", 0.12 },
              { "steps", 4 },
              { "segments", 4 },
              { "seed", seedOf(1) },
              { "bark_color", bark },
              { "tip_bark_color", leaf } });
    foliageShape = "leaf_cluster";
    attach = "nodes";
    foliageSize = std::max(0.20, 0.30 * h);
    aspect = 0.65;
    accentShape = "flower_spike";
    accentSize = std::clamp(0.11 * h, 0.07, 0.22);
    accentCount = 1;
  }
  else if (IdHasAny(id, { "cotton", "hemp", "ramie", "nettle" }))
  {
    addNode(skel,
            "ClumpArray",
            { { "stem_count", 7 },
              { "clump_radius_m", std::clamp(0.26 * h, 0.20, 0.65) },
              { "height_m", std::max(0.5, h * 0.90) },
              { "height_variance", 0.18 },
              { "base_radius", std::clamp(0.022 * h, 0.018, 0.05) },
              { "top_radius", 0.010 },
              { "splay_angle_deg", 16.0 },
              { "arch_droop", 0.06 },
              { "steps", 5 },
              { "segments", 4 },
              { "seed", seedOf(1) },
              { "bark_color", bark },
              { "tip_bark_color", leaf } });
    foliageShape = "leaf_cluster";
    attach = "all";
    foliageSize = std::max(0.24, 0.28 * h);
    aspect = 0.68;
    if (IdHasAny(id, { "cotton" }))
    {
      accentShape = "berry_cluster";
      accentSize = std::clamp(0.10 * h, 0.09, 0.20);
      accentCount = 2;
    }
  }
  else if (g == "shrub_lsystem" && (h < 1.6 || HasAny(spec.functionalGroups, { "tuber_starch", "protein_legume", "vegetable", "forage_fodder" })))
  {
    // Compact herbaceous/legume/tuber/vegetable multi-stem bush
    addNode(skel,
            "ClumpArray",
            { { "stem_count", 8 },
              { "clump_radius_m", std::clamp(0.32 * h, 0.16, 0.62) },
              { "height_m", std::max(0.30, h * 0.80) },
              { "height_variance", 0.20 },
              { "base_radius", std::clamp(0.022 * h, 0.014, 0.05) },
              { "top_radius", 0.010 },
              { "splay_angle_deg", 28.0 },
              { "arch_droop", 0.18 },
              { "steps", 4 },
              { "segments", 4 },
              { "seed", seedOf(1) },
              { "bark_color", bark },
              { "tip_bark_color", leaf } });
    foliageShape = "leaf_cluster";
    attach = "tips";
    foliageSize = std::max(0.22, 0.40 * h);
    aspect = 0.68;
    if (IdHasAny(id, { "tomato" }) || fruiting)
    {
      accentShape = "hanging_fruit";
      accentSize = std::clamp(0.11 * h, 0.08, 0.20);
      accentCount = 2;
    }
    else if (flowering || IdHasAny(id, { "potato", "bean", "pea", "buckwheat", "ginseng", "stevia" }))
    {
      accentShape = "blossom";
      accentSize = std::clamp(0.10 * h, 0.06, 0.18);
      accentCount = 1;
    }
  }
  else if (g == "shrub_lsystem" || g == "berry_bush_cluster")
  {
    const bool coniferShrub = IdHasAny(id, { "juniper", "ephedra" });
    addNode(skel,
            "LSystemTurtle",
            { { "axiom", "FA" },
              { "rule_1", "A(0.6)->F[+&A][-&A]/>A; A(0.4)->F[+A]/>[-A]" },
              { "iterations", 2 },
              { "step_length", std::max(0.28, h / 2.6) },
              { "length_decay", 0.78 },
              { "base_radius", std::max(0.035, 0.035 * h) },
              { "radius_decay", 0.70 },
              { "angle_deg", 40.0 + 10.0 * spU(1) },
              { "roll_deg", 120.0 },
              { "tropism", 0.08 },
              { "gnarl", 0.20 },
              { "segments", 5 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = coniferShrub ? "needle_plume" : "leaf_cluster";
    attach = "tips";
    foliageSize = std::max(0.26, 0.34 * h);
    aspect = 0.70;
    if (g == "berry_bush_cluster" || fruiting || IdHasAny(id, { "coffee", "blueberry", "cranberry", "cloudberry", "elderberry", "buckthorn", "goji", "pomegranate", "bayberry" }))
    {
      accentShape = "berry_cluster";
      accentSize = std::clamp(0.06 * h, 0.08, 0.22);
      accentCount = 2;
    }
    else if (flowering || IdHasAny(id, { "rhododendron", "azalea", "bougainvillea", "gorse", "camellia", "manuka" }))
    {
      accentShape = "blossom";
      accentSize = std::clamp(0.07 * h, 0.10, 0.28);
      accentCount = 2;
    }
  }
  // =========================================================================
  // 13. BROADLEAF & DECIDUOUS TREES -- Varied Crown Envelopes + Airy Leaf Sprays
  // =========================================================================
  else
  {
    const bool tallVase = IdHasAny(id, { "ginkgo", "maple", "ash", "locust", "laurel", "clove", "cinchona", "tallow", "soapberry", "soap_pod", "paper_mulberry" });
    const bool wideOak = IdHasAny(id, { "oak", "beech", "walnut", "chestnut", "linden", "shea", "cashew", "tung", "lacquer" });
    const std::string env = tallVase ? "vase" : (wideOak ? "sphere" : "umbrella");
    addNode(skel,
            "LSystemTurtle",
            { { "axiom", tallVase ? "FFA" : "FA" },
              { "rule_1", "A(0.65)->F[+&A][-&A]/>A; A(0.35)->F[+A]/>[-&A]A" },
              { "iterations", 3 },
              { "step_length", std::max(0.45, h / (tallVase ? 3.8 : 3.3)) },
              { "length_decay", 0.74 },
              { "base_radius", std::max(0.06, 0.040 * h) },
              { "radius_decay", 0.68 },
              { "angle_deg", (wideOak ? 38.0 : 32.0) + 6.0 * spU(1) },
              { "roll_deg", 118.0 + 14.0 * spU(2) },
              { "tropism", tallVase ? 0.18 : 0.10 },
              { "gnarl", 0.14 + 0.08 * spU(3) },
              { "envelope_shape", env },
              { "envelope_radius_m", std::max(1.2, (wideOak ? 0.46 : 0.38) * h) },
              { "segments", 6 },
              { "seed", seedOf(1) },
              { "bark_color", bark } });
    foliageShape = "leaf_cluster";
    attach = "tips";
    foliageSize = std::max(0.45, 0.23 * h);
    aspect = wideOak ? 0.68 : 0.76;
    if (flowering)
    {
      accentShape = IdHasAny(id, { "locust", "linden" }) ? "flower_spike" : "blossom";
      accentSize = std::clamp(0.04 * h, 0.12, 0.32);
      accentCount = 1;
    }
    else if (fruiting)
    {
      accentShape = "hanging_fruit";
      accentSize = std::clamp(0.035 * h, 0.12, 0.28);
      accentCount = 1;
    }
  }

  link(skel, "skeleton", "out", "skeleton");

  if (!noFoliage)
  {
    addNode("fol",
            "FoliagePrimitive",
            { { "shape", foliageShape },
              { "attach_mode", attach },
              { "size_m", std::min(foliageSize, 10.0) },
              { "aspect_y", aspect },
              { "density", density },
              { "jitter", 0.18 },
              { "seed", seedOf(3) },
              { "color", leaf },
              { "tip_color", tip } });
    link(skel, "skeleton", "fol", "skeleton");

    if (!secondFoliageShape.empty())
    {
      addNode("fol2",
              "FoliagePrimitive",
              { { "shape", secondFoliageShape },
                { "attach_mode", secondFoliageAttach },
                { "size_m", std::min(secondFoliageSize, 10.0) },
                { "aspect_y", secondFoliageAspect },
                { "density", 0.85 },
                { "jitter", 0.20 },
                { "seed", seedOf(5) },
                { "color", leaf },
                { "tip_color", tip } });
      addNode("fmerge", "GeometryMerge", {});
      link(skel, "skeleton", "fol2", "skeleton");
      link("fol", "geometry", "fmerge", "a");
      link("fol2", "geometry", "fmerge", "b");
      link("fmerge", "geometry", "out", "foliage");
    }
    else
    {
      link("fol", "geometry", "out", "foliage");
    }
  }

  if (!accentShape.empty())
  {
    addNode("acc", "FruitFlowerAccent", { { "shape", accentShape }, { "size_m", accentSize }, { "count_per_anchor", accentCount }, { "seed", seedOf(4) }, { "color", accentCol } });
    link(skel, "skeleton", "acc", "skeleton");
    link("acc", "geometry", "out", "accent");
  }

  addNode("out", "OutputFlora", { { "roughness", marine ? 0.56 : 0.84 }, { "tri_budget", 3400 }, { "snap_to_ground", true }, { "target_height_m", h } });

  Json doc = { { "id", spec.id }, { "name", spec.id }, { "generated_fallback", true }, { "nodes", nodes }, { "edges", edges } };
  return doc.dump();
}

std::vector<std::string> FloraMorphologyEngine::GetPresetIds()
{
  return {
    "deciduous_oak_lsystem", "tiered_alpine_conifer", "banyan_aerial_roots",  "mangrove_prop_canopy", "savanna_umbrella_acacia", "saguaro_ribbed_cactus",
    "tropical_tree_fern",    "giant_glow_mushroom",   "crystal_spiral_lotus", "weeping_willow_liana", "marine_kelp_forest",      "marine_coral_fan",
  };
}

std::string FloraMorphologyEngine::GetPresetGraphJson(const std::string& presetId)
{
  if (presetId == "deciduous_oak_lsystem")
  {
    return R"({
  "id": "deciduous_oak_lsystem",
  "name": "Stochastic Broadleaf Oak",
  "nodes": [
    {"id": "lsys", "type": "LSystemTurtle", "x": 40, "y": 80, "params": {
      "axiom": "FA", "rule_1": "A(0.68)->F[+&A][-&A]/>A; A(0.32)->F[+A]/>[-&A]A",
      "iterations": 3, "step_length": 2.45, "length_decay": 0.74, "base_radius": 0.44,
      "radius_decay": 0.68, "angle_deg": 33.0, "roll_deg": 122.0, "tropism": 0.14, "gnarl": 0.14,
      "envelope_shape": "sphere", "envelope_radius_m": 5.2, "segments": 6, "seed": 42,
      "bark_color": "#5c3f2b", "tip_bark_color": "#73533b"
    }},
    {"id": "fol", "type": "FoliagePrimitive", "x": 360, "y": 40, "params": {
      "shape": "icosa_puff", "attach_mode": "tips", "size_m": 1.85, "aspect_y": 0.72,
      "density": 1.0, "jitter": 0.22, "seed": 43, "color": "#387e45", "tip_color": "#64ad54"
    }},
    {"id": "out", "type": "OutputFlora", "x": 680, "y": 100, "params": {"roughness": 0.86, "tri_budget": 3200}}
  ],
  "edges": [
    {"from_node": "lsys", "from_pin": "skeleton", "to_node": "fol", "to_pin": "skeleton"},
    {"from_node": "lsys", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
    {"from_node": "fol", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"}
  ]
})";
  }
  if (presetId == "tiered_alpine_conifer")
  {
    return R"({
  "id": "tiered_alpine_conifer",
  "name": "Tiered Alpine Conifer",
  "nodes": [
    {"id": "trunk", "type": "TrunkSpline", "x": 40, "y": 80, "params": {
      "height_m": 14.5, "base_radius": 0.44, "top_radius": 0.06, "buttress_flare": 1.28,
      "bend_amp": 0.07, "spiral_turns": 0.0, "steps": 8, "segments": 7, "seed": 15, "bark_color": "#4f3524"
    }},
    {"id": "cones", "type": "FoliagePrimitive", "x": 360, "y": 50, "params": {
      "shape": "tiered_cone", "attach_mode": "nodes", "size_m": 3.4, "aspect_y": 0.82,
      "density": 1.0, "jitter": 0.08, "seed": 15, "color": "#23583c", "tip_color": "#3c7c54"
    }},
    {"id": "pinecones", "type": "FruitFlowerAccent", "x": 360, "y": 270, "params": {
      "shape": "cone_fruit", "size_m": 0.22, "count_per_anchor": 1, "seed": 16, "color": "#7d4f2a"
    }},
    {"id": "out", "type": "OutputFlora", "x": 680, "y": 110, "params": {"roughness": 0.88}}
  ],
  "edges": [
    {"from_node": "trunk", "from_pin": "skeleton", "to_node": "cones", "to_pin": "skeleton"},
    {"from_node": "trunk", "from_pin": "skeleton", "to_node": "pinecones", "to_pin": "skeleton"},
    {"from_node": "trunk", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
    {"from_node": "cones", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"},
    {"from_node": "pinecones", "from_pin": "geometry", "to_node": "out", "to_pin": "accent"}
  ]
})";
  }
  if (presetId == "banyan_aerial_roots")
  {
    return R"({
  "id": "banyan_aerial_roots",
  "name": "Banyan with Aerial Roots",
  "nodes": [
    {"id": "trunk", "type": "TrunkSpline", "x": 40, "y": 80, "params": {
      "height_m": 9.8, "base_radius": 0.78, "top_radius": 0.34, "buttress_flare": 1.65,
      "bend_amp": 0.14, "spiral_turns": 0.12, "steps": 6, "segments": 7, "seed": 101, "bark_color": "#59402e"
    }},
    {"id": "whorl", "type": "BranchWhorl", "x": 280, "y": 60, "params": {
      "tiers": 3, "branches_per_tier": 6, "start_frac": 0.56, "end_frac": 0.96,
      "length_m": 4.2, "pitch_deg": 56.0, "droop": 0.16, "radius_scale": 0.50, "twig_split": true, "seed": 102
    }},
    {"id": "roots", "type": "AerialRoots", "x": 520, "y": 60, "params": {
      "style": "banyan_drop", "count": 12, "start_height_frac": 0.62, "spread_m": 3.4, "radius_m": 0.10, "seed": 103, "bark_color": "#523a29"
    }},
    {"id": "fol", "type": "FoliagePrimitive", "x": 760, "y": 30, "params": {
      "shape": "icosa_puff", "attach_mode": "tips", "size_m": 2.15, "aspect_y": 0.58,
      "density": 1.15, "jitter": 0.20, "seed": 104, "color": "#2b703d", "tip_color": "#4f9b53"
    }},
    {"id": "vines", "type": "FoliagePrimitive", "x": 760, "y": 240, "params": {
      "shape": "hanging_vine", "attach_mode": "tips", "size_m": 2.8, "aspect_y": 1.2,
      "density": 0.75, "jitter": 0.25, "seed": 105, "color": "#418c48"
    }},
    {"id": "out", "type": "OutputFlora", "x": 1020, "y": 100, "params": {"roughness": 0.86}}
  ],
  "edges": [
    {"from_node": "trunk", "from_pin": "skeleton", "to_node": "whorl", "to_pin": "skeleton"},
    {"from_node": "whorl", "from_pin": "skeleton", "to_node": "roots", "to_pin": "skeleton"},
    {"from_node": "roots", "from_pin": "skeleton", "to_node": "fol", "to_pin": "skeleton"},
    {"from_node": "roots", "from_pin": "skeleton", "to_node": "vines", "to_pin": "skeleton"},
    {"from_node": "roots", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
    {"from_node": "fol", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"},
    {"from_node": "vines", "from_pin": "geometry", "to_node": "out", "to_pin": "accent"}
  ]
})";
  }
  if (presetId == "mangrove_prop_canopy")
  {
    return R"({
  "id": "mangrove_prop_canopy",
  "name": "Coastal Prop-Root Mangrove",
  "nodes": [
    {"id": "lsys", "type": "LSystemTurtle", "x": 40, "y": 80, "params": {
      "axiom": "FA", "rule_1": "A->F[+&A][-&A]/>A",
      "iterations": 3, "step_length": 1.75, "length_decay": 0.76, "base_radius": 0.30,
      "radius_decay": 0.70, "angle_deg": 38.0, "roll_deg": 116.0, "tropism": 0.12, "gnarl": 0.18,
      "segments": 6, "seed": 211, "bark_color": "#584435"
    }},
    {"id": "roots", "type": "AerialRoots", "x": 320, "y": 80, "params": {
      "style": "mangrove_prop", "count": 10, "start_height_frac": 0.42, "spread_m": 2.4, "radius_m": 0.08, "seed": 212, "bark_color": "#4f3c2d"
    }},
    {"id": "fol", "type": "FoliagePrimitive", "x": 600, "y": 60, "params": {
      "shape": "icosa_puff", "attach_mode": "tips", "size_m": 1.45, "aspect_y": 0.62,
      "density": 1.1, "jitter": 0.20, "seed": 213, "color": "#2f7848", "tip_color": "#4ea058"
    }},
    {"id": "out", "type": "OutputFlora", "x": 860, "y": 90, "params": {"roughness": 0.84}}
  ],
  "edges": [
    {"from_node": "lsys", "from_pin": "skeleton", "to_node": "roots", "to_pin": "skeleton"},
    {"from_node": "roots", "from_pin": "skeleton", "to_node": "fol", "to_pin": "skeleton"},
    {"from_node": "roots", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
    {"from_node": "fol", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"}
  ]
})";
  }
  if (presetId == "savanna_umbrella_acacia")
  {
    return R"({
  "id": "savanna_umbrella_acacia",
  "name": "Savanna Umbrella Acacia",
  "nodes": [
    {"id": "lsys", "type": "LSystemTurtle", "x": 40, "y": 80, "params": {
      "axiom": "FFA", "rule_1": "A->F[+A][-A]/>[&A]",
      "iterations": 3, "step_length": 2.1, "length_decay": 0.78, "base_radius": 0.38,
      "radius_decay": 0.68, "angle_deg": 42.0, "roll_deg": 120.0, "tropism": 0.08, "gnarl": 0.16,
      "envelope_shape": "umbrella", "envelope_radius_m": 6.4, "segments": 6, "seed": 311, "bark_color": "#5e4a38"
    }},
    {"id": "fol", "type": "FoliagePrimitive", "x": 360, "y": 60, "params": {
      "shape": "canopy_umbrella", "attach_mode": "tips", "size_m": 2.15, "aspect_y": 0.45,
      "density": 1.0, "jitter": 0.16, "seed": 312, "color": "#5d7d34", "tip_color": "#88a446"
    }},
    {"id": "out", "type": "OutputFlora", "x": 680, "y": 100, "params": {"roughness": 0.88}}
  ],
  "edges": [
    {"from_node": "lsys", "from_pin": "skeleton", "to_node": "fol", "to_pin": "skeleton"},
    {"from_node": "lsys", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
    {"from_node": "fol", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"}
  ]
})";
  }
  if (presetId == "saguaro_ribbed_cactus")
  {
    return R"({
  "id": "saguaro_ribbed_cactus",
  "name": "Giant Ribbed Saguaro Cactus",
  "nodes": [
    {"id": "trunk", "type": "TrunkSpline", "x": 40, "y": 80, "params": {
      "height_m": 5.8, "base_radius": 0.34, "top_radius": 0.26, "buttress_flare": 1.15,
      "bend_amp": 0.06, "spiral_turns": 0.0, "steps": 6, "segments": 7, "seed": 401,
      "bark_color": "#3d7a42", "tip_bark_color": "#4f944d"
    }},
    {"id": "arms", "type": "FoliagePrimitive", "x": 360, "y": 50, "params": {
      "shape": "succulent_pad", "attach_mode": "branches", "size_m": 1.35, "aspect_y": 1.65,
      "density": 0.72, "jitter": 0.20, "seed": 402, "color": "#428546", "tip_color": "#5ca356"
    }},
    {"id": "blooms", "type": "FruitFlowerAccent", "x": 360, "y": 260, "params": {
      "shape": "blossom", "size_m": 0.24, "count_per_anchor": 2, "seed": 403, "color": "#f2d65c"
    }},
    {"id": "out", "type": "OutputFlora", "x": 680, "y": 110, "params": {"roughness": 0.78}}
  ],
  "edges": [
    {"from_node": "trunk", "from_pin": "skeleton", "to_node": "arms", "to_pin": "skeleton"},
    {"from_node": "trunk", "from_pin": "skeleton", "to_node": "blooms", "to_pin": "skeleton"},
    {"from_node": "trunk", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
    {"from_node": "arms", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"},
    {"from_node": "blooms", "from_pin": "geometry", "to_node": "out", "to_pin": "accent"}
  ]
})";
  }
  if (presetId == "tropical_tree_fern")
  {
    return R"({
  "id": "tropical_tree_fern",
  "name": "Tropical Tree Fern",
  "nodes": [
    {"id": "trunk", "type": "TrunkSpline", "x": 40, "y": 80, "params": {
      "height_m": 4.2, "base_radius": 0.24, "top_radius": 0.14, "buttress_flare": 1.25,
      "bend_amp": 0.18, "spiral_turns": 0.10, "steps": 6, "segments": 6, "seed": 501, "bark_color": "#4a3324"
    }},
    {"id": "fronds", "type": "FoliagePrimitive", "x": 360, "y": 60, "params": {
      "shape": "fern_frond", "attach_mode": "apex", "size_m": 2.45, "aspect_y": 0.95,
      "density": 1.0, "jitter": 0.10, "seed": 502, "color": "#348a41", "tip_color": "#6ac258"
    }},
    {"id": "out", "type": "OutputFlora", "x": 680, "y": 100, "params": {"roughness": 0.82}}
  ],
  "edges": [
    {"from_node": "trunk", "from_pin": "skeleton", "to_node": "fronds", "to_pin": "skeleton"},
    {"from_node": "trunk", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
    {"from_node": "fronds", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"}
  ]
})";
  }
  if (presetId == "giant_glow_mushroom")
  {
    return R"({
  "id": "giant_glow_mushroom",
  "name": "Bioluminescent Giant Mushroom",
  "nodes": [
    {"id": "stem", "type": "TrunkSpline", "x": 40, "y": 80, "params": {
      "height_m": 6.4, "base_radius": 0.62, "top_radius": 0.30, "buttress_flare": 1.42,
      "bend_amp": 0.26, "spiral_turns": 0.22, "steps": 7, "segments": 8, "seed": 71,
      "bark_color": "#d6ccb8", "tip_bark_color": "#ede3cf"
    }},
    {"id": "cap", "type": "FoliagePrimitive", "x": 360, "y": 40, "params": {
      "shape": "mushroom_cap", "attach_mode": "apex", "size_m": 3.4, "aspect_y": 0.56,
      "density": 1.0, "jitter": 0.06, "seed": 72, "color": "#3996b8", "tip_color": "#6ce4e0"
    }},
    {"id": "spores", "type": "FruitFlowerAccent", "x": 360, "y": 260, "params": {
      "shape": "glow_pod", "size_m": 0.26, "count_per_anchor": 3, "seed": 73, "color": "#78f5e0"
    }},
    {"id": "out", "type": "OutputFlora", "x": 680, "y": 110, "params": {"roughness": 0.45}}
  ],
  "edges": [
    {"from_node": "stem", "from_pin": "skeleton", "to_node": "cap", "to_pin": "skeleton"},
    {"from_node": "stem", "from_pin": "skeleton", "to_node": "spores", "to_pin": "skeleton"},
    {"from_node": "stem", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
    {"from_node": "cap", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"},
    {"from_node": "spores", "from_pin": "geometry", "to_node": "out", "to_pin": "accent"}
  ]
})";
  }
  if (presetId == "crystal_spiral_lotus")
  {
    return R"({
  "id": "crystal_spiral_lotus",
  "name": "Spiral Crystal Lotus",
  "nodes": [
    {"id": "lsys", "type": "LSystemTurtle", "x": 40, "y": 80, "params": {
      "axiom": "FA", "rule_1": "A->F/>[+A][-A]",
      "iterations": 3, "step_length": 1.65, "length_decay": 0.80, "base_radius": 0.26,
      "radius_decay": 0.72, "angle_deg": 42.0, "roll_deg": 137.5, "tropism": 0.22, "gnarl": 0.06,
      "segments": 6, "seed": 99, "bark_color": "#3f4663", "tip_bark_color": "#647299"
    }},
    {"id": "shards", "type": "FoliagePrimitive", "x": 320, "y": 40, "params": {
      "shape": "crystal_shard", "attach_mode": "tips", "size_m": 1.35, "aspect_y": 1.45,
      "density": 1.0, "jitter": 0.16, "seed": 100, "color": "#5ce0d6", "tip_color": "#c8fff9"
    }},
    {"id": "deform", "type": "DeformModifier", "x": 580, "y": 40, "params": {
      "maturity_scale": 1.0, "twist_deg": 32.0
    }},
    {"id": "blooms", "type": "FruitFlowerAccent", "x": 320, "y": 260, "params": {
      "shape": "blossom", "size_m": 0.34, "count_per_anchor": 1, "seed": 101, "color": "#f59ce0"
    }},
    {"id": "out", "type": "OutputFlora", "x": 840, "y": 110, "params": {"roughness": 0.28}}
  ],
  "edges": [
    {"from_node": "lsys", "from_pin": "skeleton", "to_node": "shards", "to_pin": "skeleton"},
    {"from_node": "lsys", "from_pin": "skeleton", "to_node": "blooms", "to_pin": "skeleton"},
    {"from_node": "shards", "from_pin": "geometry", "to_node": "deform", "to_pin": "geometry"},
    {"from_node": "lsys", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
    {"from_node": "deform", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"},
    {"from_node": "blooms", "from_pin": "geometry", "to_node": "out", "to_pin": "accent"}
  ]
})";
  }
  if (presetId == "weeping_willow_liana")
  {
    return R"({
  "id": "weeping_willow_liana",
  "name": "Weeping Willow & Curtain Vines",
  "nodes": [
    {"id": "lsys", "type": "LSystemTurtle", "x": 40, "y": 80, "params": {
      "axiom": "FA", "rule_1": "A->F[+&A][-&A]/>A",
      "iterations": 3, "step_length": 2.1, "length_decay": 0.78, "base_radius": 0.46,
      "radius_decay": 0.68, "angle_deg": 42.0, "roll_deg": 110.0, "tropism": -0.20, "gnarl": 0.16,
      "segments": 6, "seed": 303, "bark_color": "#544132"
    }},
    {"id": "curtain", "type": "FoliagePrimitive", "x": 360, "y": 40, "params": {
      "shape": "hanging_vine", "attach_mode": "tips", "size_m": 3.2, "aspect_y": 1.35,
      "density": 1.15, "jitter": 0.22, "seed": 304, "color": "#5aa854", "tip_color": "#88d16e"
    }},
    {"id": "crown", "type": "FoliagePrimitive", "x": 360, "y": 260, "params": {
      "shape": "icosa_puff", "attach_mode": "tips", "size_m": 1.35, "aspect_y": 0.55,
      "density": 0.85, "jitter": 0.18, "seed": 305, "color": "#4e9649", "tip_color": "#74bf62"
    }},
    {"id": "out", "type": "OutputFlora", "x": 680, "y": 110, "params": {"roughness": 0.86}}
  ],
  "edges": [
    {"from_node": "lsys", "from_pin": "skeleton", "to_node": "curtain", "to_pin": "skeleton"},
    {"from_node": "lsys", "from_pin": "skeleton", "to_node": "crown", "to_pin": "skeleton"},
    {"from_node": "lsys", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
    {"from_node": "curtain", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"},
    {"from_node": "crown", "from_pin": "geometry", "to_node": "out", "to_pin": "accent"}
  ]
})";
  }
  if (presetId == "marine_kelp_forest")
  {
    return R"({
  "id": "marine_kelp_forest",
  "name": "Buoyant Giant Marine Kelp",
  "nodes": [
    {"id": "stipe", "type": "TrunkSpline", "x": 40, "y": 80, "params": {
      "height_m": 8.5, "base_radius": 0.14, "top_radius": 0.05, "buttress_flare": 1.5,
      "bend_amp": 0.42, "spiral_turns": 0.45, "steps": 8, "segments": 5, "seed": 601,
      "bark_color": "#5c5924", "tip_bark_color": "#7c7a2e"
    }},
    {"id": "blades", "type": "FoliagePrimitive", "x": 360, "y": 50, "params": {
      "shape": "kelp_ribbon", "attach_mode": "nodes", "size_m": 1.65, "aspect_y": 1.35,
      "density": 1.0, "jitter": 0.18, "seed": 602, "color": "#4f6e26", "tip_color": "#8ea83c"
    }},
    {"id": "floats", "type": "FruitFlowerAccent", "x": 360, "y": 260, "params": {
      "shape": "glow_pod", "size_m": 0.16, "count_per_anchor": 1, "seed": 603, "color": "#b8a83b"
    }},
    {"id": "out", "type": "OutputFlora", "x": 680, "y": 110, "params": {"roughness": 0.52}}
  ],
  "edges": [
    {"from_node": "stipe", "from_pin": "skeleton", "to_node": "blades", "to_pin": "skeleton"},
    {"from_node": "stipe", "from_pin": "skeleton", "to_node": "floats", "to_pin": "skeleton"},
    {"from_node": "stipe", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
    {"from_node": "blades", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"},
    {"from_node": "floats", "from_pin": "geometry", "to_node": "out", "to_pin": "accent"}
  ]
})";
  }
  if (presetId == "marine_coral_fan")
  {
    return R"({
  "id": "marine_coral_fan",
  "name": "Gorgonian Sea Coral Fan",
  "nodes": [
    {"id": "base", "type": "TrunkSpline", "x": 40, "y": 80, "params": {
      "height_m": 0.85, "base_radius": 0.22, "top_radius": 0.14, "buttress_flare": 1.45,
      "bend_amp": 0.08, "spiral_turns": 0.0, "steps": 3, "segments": 6, "seed": 701, "bark_color": "#b54858"
    }},
    {"id": "fan", "type": "FoliagePrimitive", "x": 360, "y": 60, "params": {
      "shape": "coral_fan", "attach_mode": "apex", "size_m": 1.85, "aspect_y": 1.15,
      "density": 1.0, "jitter": 0.12, "seed": 702, "color": "#d65268", "tip_color": "#ff9e78"
    }},
    {"id": "out", "type": "OutputFlora", "x": 680, "y": 100, "params": {"roughness": 0.62}}
  ],
  "edges": [
    {"from_node": "base", "from_pin": "skeleton", "to_node": "fan", "to_pin": "skeleton"},
    {"from_node": "base", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
    {"from_node": "fan", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"}
  ]
})";
  }
  return "";
}
} // namespace Derivia::WorldGen
