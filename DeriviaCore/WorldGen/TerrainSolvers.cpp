#include "DeriviaCore/WorldGen/TerrainSolvers.hpp"

#include "DeriviaCore/Math/Noise.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>
#include <queue>
#include <unordered_set>

namespace Derivia::WorldGen::Solvers
{
namespace
{
constexpr int kDx8[8] = { 1, 1, 0, -1, -1, -1, 0, 1 };
constexpr int kDz8[8] = { 0, 1, 1, 1, 0, -1, -1, -1 };
constexpr double kDist8[8] = { 1.0, 1.4142135623730951, 1.0, 1.4142135623730951, 1.0, 1.4142135623730951, 1.0, 1.4142135623730951 };
constexpr double kDegToRad = std::numbers::pi / 180.0;

inline double Smooth(double e0, double e1, double x)
{
  if (std::abs(e1 - e0) < 1e-9)
    return x >= e1 ? 1.0 : 0.0;
  const double t = std::clamp((x - e0) / (e1 - e0), 0.0, 1.0);
  return t * t * (3.0 - 2.0 * t);
}

inline std::uint64_t Mix64(std::uint64_t x)
{
  x ^= x >> 30;
  x *= 0xbf58476d1ce4e5b9ULL;
  x ^= x >> 27;
  x *= 0x94d049bb133111ebULL;
  return x ^ (x >> 31);
}

inline double Hash01(std::uint64_t h)
{
  return static_cast<double>(Mix64(h) >> 11) * (1.0 / 9007199254740992.0);
}

inline double CellHash(std::uint64_t seed, int cx, int cz, std::uint64_t salt)
{
  return Hash01(seed ^ salt ^ (static_cast<std::uint64_t>(static_cast<std::int64_t>(cx)) * 73856093ULL)
                ^ (static_cast<std::uint64_t>(static_cast<std::int64_t>(cz)) * 19349663ULL));
}

struct PriorityCell
{
  double elev = 0.0;
  int idx = 0;
  bool operator>(const PriorityCell& o) const { return elev > o.elev; }
};

/// Barnes et al. (2014) Priority-Flood depression filling with small epsilon gradient.
/// Populates `filled`, D8 `receiver` (-1 for outlets), and topological `order` (outlets first).
void BuildPriorityFloodD8(const std::vector<double>& h,
                          int stride,
                          double stepM,
                          double seaLevelM,
                          bool fillDepressions,
                          std::vector<double>& filled,
                          std::vector<int>& receiver,
                          std::vector<double>& receiverDist,
                          std::vector<int>& topoOrder)
{
  const int n = stride * stride;
  filled = h;
  receiver.assign(n, -1);
  receiverDist.assign(n, stepM);
  topoOrder.clear();
  topoOrder.reserve(n);

  if (fillDepressions)
  {
    std::vector<std::uint8_t> closed(n, 0);
    std::priority_queue<PriorityCell, std::vector<PriorityCell>, std::greater<PriorityCell>> pq;
    for (int iz = 0; iz < stride; ++iz)
    {
      for (int ix = 0; ix < stride; ++ix)
      {
        const int idx = iz * stride + ix;
        const bool isBorder = (ix == 0 || iz == 0 || ix == stride - 1 || iz == stride - 1);
        if (isBorder || h[idx] <= seaLevelM)
        {
          closed[idx] = 1;
          pq.push({ h[idx], idx });
        }
      }
    }
    constexpr double kEps = 1.0e-4;
    while (!pq.empty())
    {
      const PriorityCell cur = pq.top();
      pq.pop();
      const int ix = cur.idx % stride;
      const int iz = cur.idx / stride;
      for (int d = 0; d < 8; ++d)
      {
        const int nx = ix + kDx8[d];
        const int nz = iz + kDz8[d];
        if (nx < 0 || nz < 0 || nx >= stride || nz >= stride)
          continue;
        const int nIdx = nz * stride + nx;
        if (closed[nIdx])
          continue;
        closed[nIdx] = 1;
        const double minH = cur.elev + kEps * kDist8[d];
        if (filled[nIdx] < minH)
          filled[nIdx] = minH;
        pq.push({ filled[nIdx], nIdx });
      }
    }
  }

  // Steepest-descent D8 receiver from filled surface
  for (int iz = 1; iz < stride - 1; ++iz)
  {
    for (int ix = 1; ix < stride - 1; ++ix)
    {
      const int idx = iz * stride + ix;
      if (h[idx] <= seaLevelM)
        continue;
      double bestSlope = 0.0;
      int bestNbr = -1;
      double bestDist = stepM;
      for (int d = 0; d < 8; ++d)
      {
        const int nIdx = (iz + kDz8[d]) * stride + (ix + kDx8[d]);
        const double dist = stepM * kDist8[d];
        const double sl = (filled[idx] - filled[nIdx]) / dist;
        if (sl > bestSlope)
        {
          bestSlope = sl;
          bestNbr = nIdx;
          bestDist = dist;
        }
      }
      receiver[idx] = bestNbr;
      receiverDist[idx] = bestDist;
    }
  }

  // Build donor adjacency list and BFS/DFS topological order from outlets upward (receiver before donors)
  std::vector<int> donorCount(n, 0);
  for (int i = 0; i < n; ++i)
  {
    if (receiver[i] >= 0)
      ++donorCount[receiver[i]];
  }
  std::vector<int> donorOff(n + 1, 0);
  for (int i = 0; i < n; ++i)
    donorOff[i + 1] = donorOff[i] + donorCount[i];
  std::vector<int> donors(donorOff[n], 0);
  std::vector<int> cursor = donorOff;
  for (int i = 0; i < n; ++i)
  {
    if (receiver[i] >= 0)
      donors[cursor[receiver[i]]++] = i;
  }

  std::vector<int> stack;
  stack.reserve(n);
  for (int i = 0; i < n; ++i)
  {
    if (receiver[i] < 0)
      stack.push_back(i);
  }
  while (!stack.empty())
  {
    const int u = stack.back();
    stack.pop_back();
    topoOrder.push_back(u);
    for (int k = donorOff[u]; k < donorOff[u + 1]; ++k)
      stack.push_back(donors[k]);
  }
}

/// Compute exact upstream drainage area & Strahler stream order from topological order.
void ComputeAreaAndStrahler(int n,
                            double cellAreaM2,
                            const std::vector<int>& receiver,
                            const std::vector<int>& topoOrder,
                            std::vector<double>& areaM2,
                            std::vector<int>& strahler,
                            int& maxOrder)
{
  areaM2.assign(n, cellAreaM2);
  strahler.assign(n, 1);
  std::vector<int> maxChildOrder(n, 0);
  std::vector<int> maxChildCount(n, 0);

  // Reverse topological order: headwaters -> outlets
  for (int ti = static_cast<int>(topoOrder.size()) - 1; ti >= 0; --ti)
  {
    const int u = topoOrder[ti];
    if (maxChildOrder[u] > 0)
      strahler[u] = (maxChildCount[u] >= 2) ? (maxChildOrder[u] + 1) : maxChildOrder[u];
    const int r = receiver[u];
    if (r >= 0)
    {
      areaM2[r] += areaM2[u];
      if (strahler[u] > maxChildOrder[r])
      {
        maxChildOrder[r] = strahler[u];
        maxChildCount[r] = 1;
      }
      else if (strahler[u] == maxChildOrder[r])
      {
        ++maxChildCount[r];
      }
    }
  }
  maxOrder = 1;
  for (int o : strahler)
    maxOrder = std::max(maxOrder, o);
}

struct DisjointSet
{
  std::vector<int> parent;
  explicit DisjointSet(int n)
    : parent(n)
  {
    std::iota(parent.begin(), parent.end(), 0);
  }
  int Find(int x)
  {
    while (parent[x] != x)
    {
      parent[x] = parent[parent[x]];
      x = parent[x];
    }
    return x;
  }
  bool Unite(int a, int b)
  {
    a = Find(a);
    b = Find(b);
    if (a == b)
      return false;
    parent[a] = b;
    return true;
  }
};
} // namespace

// ---------------------------------------------------------------------------------------
// 1. Implicit O(N) Braun & Willett (2013) Fastscape Stream-Power + Diffusion PDE
StreamPowerResult SolveStreamPowerPDE(const std::vector<double>& initialH,
                                      int stride,
                                      double stepM,
                                      const StreamPowerParams& p,
                                      const std::vector<double>* upliftMod,
                                      const std::vector<double>* erodibilityMod)
{
  StreamPowerResult res;
  const int n = stride * stride;
  if (stride < 3 || static_cast<int>(initialH.size()) != n)
    return res;

  const double dx = std::max(0.5, stepM);
  const double cellArea = dx * dx;
  const int iters = std::clamp(p.iterations, 1, 160);
  const double dt = std::clamp(p.dt, 0.01, 4.0);
  const double mExp = std::clamp(p.areaExpM, 0.1, 1.2);
  const double nExp = std::clamp(p.slopeExpN, 0.5, 2.0);
  const double K0 = std::clamp(p.erodibilityK, 1e-5, 2.0);
  const double U0 = std::clamp(p.upliftRate, 0.0, 20.0);
  const double D0 = std::clamp(p.diffusionD, 0.0, 5.0);

  std::vector<double> h = initialH;
  std::vector<double> hTmp(n, 0.0);
  std::vector<double> filled;
  std::vector<int> receiver;
  std::vector<double> recDist;
  std::vector<int> topo;
  std::vector<double> areaM2;
  std::vector<int> strahler;
  int maxOrd = 1;

  // Normalize drainage area by cellArea so K is scale-invariant across 512 m and 24 km grids
  for (int it = 0; it < iters; ++it)
  {
    BuildPriorityFloodD8(h, stride, dx, p.seaLevelM, true, filled, receiver, recDist, topo);
    ComputeAreaAndStrahler(n, cellArea, receiver, topo, areaM2, strahler, maxOrd);

    // Apply tectonic uplift to interior non-sea cells
    for (int iz = 1; iz < stride - 1; ++iz)
    {
      for (int ix = 1; ix < stride - 1; ++ix)
      {
        const int idx = iz * stride + ix;
        if (h[idx] <= p.seaLevelM)
          continue;
        const double uMul = (upliftMod && static_cast<int>(upliftMod->size()) == n) ? std::clamp((*upliftMod)[idx], 0.0, 4.0) : 1.0;
        h[idx] += U0 * uMul * dt;
      }
    }

    // Braun & Willett implicit O(N) fluvial incision in topological order (outlets -> headwaters)
    for (int u : topo)
    {
      const int r = receiver[u];
      if (r < 0)
        continue;
      if (p.pinBoundary)
      {
        const int ix = u % stride;
        const int iz = u / stride;
        if (ix == 0 || iz == 0 || ix == stride - 1 || iz == stride - 1)
          continue;
      }
      if (h[u] <= h[r] + 1e-6)
        continue;
      const double kMul = (erodibilityMod && static_cast<int>(erodibilityMod->size()) == n) ? std::clamp((*erodibilityMod)[u], 0.05, 5.0) : 1.0;
      const double normA = std::max(1.0, areaM2[u] / cellArea);
      const double c = K0 * kMul * std::pow(normA, mExp) * dt / std::max(1.0, recDist[u] / dx);
      if (std::abs(nExp - 1.0) < 1e-3)
      {
        h[u] = (h[u] + c * h[r]) / (1.0 + c);
      }
      else
      {
        const double hOld = h[u];
        double hu = hOld;
        for (int nr = 0; nr < 4; ++nr)
        {
          const double dh = std::max(1e-6, hu - h[r]);
          const double f = hu - hOld + c * std::pow(dh, nExp);
          const double df = 1.0 + c * nExp * std::pow(dh, nExp - 1.0);
          hu = std::max(h[r] + 1e-6, hu - f / std::max(1e-6, df));
        }
        h[u] = hu;
      }
    }

    // Stability-clamped explicit hillslope diffusion D * laplacian(h)
    if (D0 > 1e-5)
    {
      const double alpha = std::min(0.20, D0 * dt);
      hTmp = h;
      for (int iz = 1; iz < stride - 1; ++iz)
      {
        for (int ix = 1; ix < stride - 1; ++ix)
        {
          const int idx = iz * stride + ix;
          const double lap = h[idx - 1] + h[idx + 1] + h[idx - stride] + h[idx + stride] - 4.0 * h[idx];
          hTmp[idx] = h[idx] + alpha * lap;
        }
      }
      h.swap(hTmp);
    }
  }

  // Final drainage & diagnostic fields
  BuildPriorityFloodD8(h, stride, dx, p.seaLevelM, true, filled, receiver, recDist, topo);
  ComputeAreaAndStrahler(n, cellArea, receiver, topo, areaM2, strahler, maxOrd);

  res.height = std::move(h);
  res.drainageArea.assign(n, 0.0);
  res.erosionMask.assign(n, 0.0);
  res.ridgeMask.assign(n, 0.0);
  res.streamOrder.assign(n, 0.0);
  res.maxStrahlerOrder = maxOrd;

  const double maxLogA = std::log10(1.0 + static_cast<double>(n));
  double sumErode = 0.0;
  for (int i = 0; i < n; ++i)
  {
    const double normA = std::max(1.0, areaM2[i] / cellArea);
    const double logA = std::clamp(std::log10(normA) / std::max(1.0, maxLogA), 0.0, 1.0);
    res.drainageArea[i] = logA;
    res.streamOrder[i] = static_cast<double>(strahler[i]);
    const double eroded = std::max(0.0, initialH[i] - res.height[i]);
    sumErode += eroded;
    res.erosionMask[i] = Smooth(0.4, 24.0, eroded);
    // Ridge divide mask: low upstream area + convex local relief
    const int ix = i % stride;
    const int iz = i / stride;
    double convex = 0.0;
    if (ix > 0 && iz > 0 && ix < stride - 1 && iz < stride - 1)
    {
      const double meanN = 0.25 * (res.height[i - 1] + res.height[i + 1] + res.height[i - stride] + res.height[i + stride]);
      convex = Smooth(0.0, 4.5, res.height[i] - meanN);
    }
    res.ridgeMask[i] = std::clamp((1.0 - Smooth(0.10, 0.42, logA)) * (0.45 + 0.55 * convex), 0.0, 1.0);
  }
  res.meanErosionM = sumErode / std::max(1, n);
  return res;
}

// ---------------------------------------------------------------------------------------
// 2. Nonlinear & Anisotropic Hillslope Diffusion PDE
DiffusionMode ParseDiffusionMode(const std::string& name)
{
  if (name == "linear")
    return DiffusionMode::Linear;
  if (name == "perona_malik")
    return DiffusionMode::PeronaMalik;
  if (name == "anisotropic")
    return DiffusionMode::Anisotropic;
  return DiffusionMode::Roering;
}

NonlinearDiffusionResult SolveNonlinearDiffusionPDE(const std::vector<double>& initialH,
                                                    int stride,
                                                    double stepM,
                                                    const NonlinearDiffusionParams& p,
                                                    const std::vector<double>* diffMod)
{
  NonlinearDiffusionResult res;
  const int n = stride * stride;
  if (stride < 3 || static_cast<int>(initialH.size()) != n)
    return res;

  const double dx = std::max(0.5, stepM);
  const int iters = std::clamp(p.iterations, 1, 160);
  const double baseD = std::clamp(p.diffusivity, 0.01, 4.0);
  const double dtEff = std::clamp(p.dt, 0.01, 1.0);
  const double sc = std::tan(std::clamp(p.criticalSlopeDeg, 6.0, 75.0) * kDegToRad);
  const double sc2 = std::max(1e-4, sc * sc);
  const double aniso = std::clamp(p.anisotropy, 0.0, 0.95);
  const double stRad = p.strikeDeg * kDegToRad;
  const double tx = std::cos(stRad), tz = std::sin(stRad);
  // Diffusion tensor K = dPar * t t^T + dPerp * n n^T
  const double dPar = 1.0;
  const double dPerp = 1.0 - aniso;
  const double kxx = dPar * tx * tx + dPerp * tz * tz;
  const double kzz = dPar * tz * tz + dPerp * tx * tx;
  const double kxz = (dPar - dPerp) * tx * tz;

  std::vector<double> h = initialH;
  std::vector<double> next = h;
  std::vector<double> flux(n, 0.0);

  auto faceConductivity = [&](double slopeSq) -> double
  {
    if (p.mode == DiffusionMode::Linear)
      return 1.0;
    if (p.mode == DiffusionMode::Roering)
    {
      const double ratio = std::min(0.86, slopeSq / sc2);
      return 1.0 / (1.0 - ratio);
    }
    if (p.mode == DiffusionMode::PeronaMalik)
    {
      return 1.0 / (1.0 + slopeSq / sc2);
    }
    return 1.0;
  };

  for (int it = 0; it < iters; ++it)
  {
    for (int iz = 1; iz < stride - 1; ++iz)
    {
      for (int ix = 1; ix < stride - 1; ++ix)
      {
        const int idx = iz * stride + ix;
        const double dMul = (diffMod && static_cast<int>(diffMod->size()) == n) ? std::clamp((*diffMod)[idx], 0.0, 3.0) : 1.0;
        const double hc = h[idx];
        const double gxP = (h[idx + 1] - hc) / dx;
        const double gxM = (hc - h[idx - 1]) / dx;
        const double gzP = (h[idx + stride] - hc) / dx;
        const double gzM = (hc - h[idx - stride]) / dx;

        double divFlux = 0.0;
        double fMag = 0.0;
        if (p.mode == DiffusionMode::Anisotropic)
        {
          const double hxx = (h[idx + 1] - 2.0 * hc + h[idx - 1]);
          const double hzz = (h[idx + stride] - 2.0 * hc + h[idx - stride]);
          const double hxz = 0.25 * (h[idx + stride + 1] - h[idx + stride - 1] - h[idx - stride + 1] + h[idx - stride - 1]);
          divFlux = kxx * hxx + kzz * hzz + 2.0 * kxz * hxz;
          fMag = std::hypot(0.5 * (gxP + gxM), 0.5 * (gzP + gzM));
        }
        else
        {
          const double cXp = faceConductivity(gxP * gxP);
          const double cXm = faceConductivity(gxM * gxM);
          const double cZp = faceConductivity(gzP * gzP);
          const double cZm = faceConductivity(gzM * gzM);
          const double normMax = std::max(1.0, 0.25 * (cXp + cXm + cZp + cZm));
          const double qXp = (cXp / normMax) * (h[idx + 1] - hc);
          const double qXm = (cXm / normMax) * (h[idx - 1] - hc);
          const double qZp = (cZp / normMax) * (h[idx + stride] - hc);
          const double qZm = (cZm / normMax) * (h[idx - stride] - hc);
          divFlux = qXp + qXm + qZp + qZm;
          fMag = (std::abs(qXp) + std::abs(qXm) + std::abs(qZp) + std::abs(qZm)) / (4.0 * dx);
        }
        const double alpha = std::min(0.20, baseD * dMul * dtEff * 0.25);
        next[idx] = hc + alpha * divFlux;
        flux[idx] = fMag;
      }
    }
    if (!p.pinBoundary)
    {
      for (int ix = 0; ix < stride; ++ix)
      {
        next[ix] = next[stride + ix];
        next[(stride - 1) * stride + ix] = next[(stride - 2) * stride + ix];
      }
      for (int iz = 0; iz < stride; ++iz)
      {
        next[iz * stride] = next[iz * stride + 1];
        next[iz * stride + (stride - 1)] = next[iz * stride + (stride - 2)];
      }
    }
    h.swap(next);
  }

  res.height = std::move(h);
  res.fluxMag.assign(n, 0.0);
  res.curvature.assign(n, 0.0);
  for (int i = 0; i < n; ++i)
  {
    res.fluxMag[i] = Smooth(0.0, 0.65, flux[i]);
    const int ix = i % stride;
    const int iz = i / stride;
    if (ix > 0 && iz > 0 && ix < stride - 1 && iz < stride - 1)
    {
      const double lap = res.height[i - 1] + res.height[i + 1] + res.height[i - stride] + res.height[i + stride] - 4.0 * res.height[i];
      res.curvature[i] = std::clamp(lap / std::max(1.0, dx * 0.15), -1.0, 1.0);
    }
  }
  return res;
}

// ---------------------------------------------------------------------------------------
// 3. 2D Shallow-Water Hydrodynamic Pipe-Model Erosion & Sediment Transport PDE
ShallowWaterResult SolveShallowWaterPDE(const std::vector<double>& initialH, int stride, double stepM, const ShallowWaterParams& p, const std::vector<double>* rainMod)
{
  ShallowWaterResult res;
  const int n = stride * stride;
  if (stride < 3 || static_cast<int>(initialH.size()) != n)
    return res;

  const double dx = std::max(1.0, stepM);
  const int iters = std::clamp(p.iterations, 1, 160);
  const double dt = std::clamp(p.dt, 0.02, 0.45);
  const double rain = std::clamp(p.rainRate, 0.001, 0.5);
  const double evap = std::clamp(p.evapRate, 0.0, 0.4);
  const double kc = std::clamp(p.sedimentCapacity, 0.05, 12.0);
  const double ks = std::clamp(p.dissolveRate, 0.0, 0.9);
  const double kd = std::clamp(p.depositRate, 0.0, 0.9);
  const double g = std::clamp(p.gravity, 1.0, 25.0);

  std::vector<double> h = initialH;
  std::vector<double> d(n, 0.0);
  std::vector<double> sed(n, 0.0);
  std::vector<double> sedNext(n, 0.0);
  std::vector<double> fL(n, 0.0), fR(n, 0.0), fT(n, 0.0), fB(n, 0.0);
  std::vector<double> vx(n, 0.0), vz(n, 0.0);

  for (int it = 0; it < iters; ++it)
  {
    // 1. Rainfall increment
    for (int i = 0; i < n; ++i)
    {
      const double rm = (rainMod && static_cast<int>(rainMod->size()) == n) ? std::clamp((*rainMod)[i], 0.0, 4.0) : 1.0;
      d[i] += rain * rm * dt;
    }

    // 2. Virtual pipe outflow flux update with strict non-negativity scaling
    const double pipeAccel = dt * g / std::max(1.0, dx * 0.25);
    for (int iz = 0; iz < stride; ++iz)
    {
      for (int ix = 0; ix < stride; ++ix)
      {
        const int idx = iz * stride + ix;
        const double surf = h[idx] + d[idx];
        fL[idx] = (ix > 0) ? std::max(0.0, fL[idx] + pipeAccel * (surf - (h[idx - 1] + d[idx - 1]))) : 0.0;
        fR[idx] = (ix + 1 < stride) ? std::max(0.0, fR[idx] + pipeAccel * (surf - (h[idx + 1] + d[idx + 1]))) : 0.0;
        fT[idx] = (iz > 0) ? std::max(0.0, fT[idx] + pipeAccel * (surf - (h[idx - stride] + d[idx - stride]))) : 0.0;
        fB[idx] = (iz + 1 < stride) ? std::max(0.0, fB[idx] + pipeAccel * (surf - (h[idx + stride] + d[idx + stride]))) : 0.0;

        const double outSum = (fL[idx] + fR[idx] + fT[idx] + fB[idx]) * dt;
        if (outSum > d[idx] && outSum > 1e-12)
        {
          const double kScale = d[idx] / outSum;
          fL[idx] *= kScale;
          fR[idx] *= kScale;
          fT[idx] *= kScale;
          fB[idx] *= kScale;
        }
      }
    }

    // 3. Water depth update & 2D velocity field
    for (int iz = 0; iz < stride; ++iz)
    {
      for (int ix = 0; ix < stride; ++ix)
      {
        const int idx = iz * stride + ix;
        const double inL = (ix > 0) ? fR[idx - 1] : 0.0;
        const double inR = (ix + 1 < stride) ? fL[idx + 1] : 0.0;
        const double inT = (iz > 0) ? fB[idx - stride] : 0.0;
        const double inB = (iz + 1 < stride) ? fT[idx + stride] : 0.0;
        const double inSum = inL + inR + inT + inB;
        const double outSum = fL[idx] + fR[idx] + fT[idx] + fB[idx];
        const double dOld = d[idx];
        const double dNew = std::max(0.0, dOld + dt * (inSum - outSum));
        const double dAvg = std::max(0.02, 0.5 * (dOld + dNew));
        vx[idx] = 0.5 * ((inL - fL[idx]) + (fR[idx] - inR)) / dAvg;
        vz[idx] = 0.5 * ((inT - fT[idx]) + (fB[idx] - inB)) / dAvg;
        d[idx] = dNew;
        if (ix == 0 || iz == 0 || ix == stride - 1 || iz == stride - 1)
          d[idx] *= 0.25; // Open-boundary outflow drain
      }
    }

    // 4. Erosion & alluvial deposition
    for (int iz = 1; iz < stride - 1; ++iz)
    {
      for (int ix = 1; ix < stride - 1; ++ix)
      {
        const int idx = iz * stride + ix;
        const double gx = (h[idx + 1] - h[idx - 1]) / (2.0 * dx);
        const double gz = (h[idx + stride] - h[idx - stride]) / (2.0 * dx);
        const double grad = std::hypot(gx, gz);
        const double sinTilt = std::max(0.04, grad / std::hypot(1.0, grad));
        const double speed = std::min(12.0, std::hypot(vx[idx], vz[idx]));
        const double cap = kc * sinTilt * speed * Smooth(0.002, 0.08, d[idx]);
        if (cap > sed[idx])
        {
          const double amt = std::min(1.8, ks * (cap - sed[idx]));
          h[idx] -= amt;
          sed[idx] += amt;
        }
        else
        {
          const double amt = std::min(sed[idx], kd * (sed[idx] - cap));
          h[idx] += amt;
          sed[idx] -= amt;
        }
      }
    }

    // 5. Semi-Lagrangian sediment advection & evaporation
    for (int iz = 0; iz < stride; ++iz)
    {
      for (int ix = 0; ix < stride; ++ix)
      {
        const int idx = iz * stride + ix;
        const double sx = std::clamp(static_cast<double>(ix) - vx[idx] * dt, 0.0, static_cast<double>(stride - 1) - 1e-6);
        const double sz = std::clamp(static_cast<double>(iz) - vz[idx] * dt, 0.0, static_cast<double>(stride - 1) - 1e-6);
        const int x0i = static_cast<int>(std::floor(sx));
        const int z0i = static_cast<int>(std::floor(sz));
        const double fx = sx - x0i;
        const double fz = sz - z0i;
        const double s00 = sed[z0i * stride + x0i];
        const double s10 = sed[z0i * stride + x0i + 1];
        const double s01 = sed[(z0i + 1) * stride + x0i];
        const double s11 = sed[(z0i + 1) * stride + x0i + 1];
        sedNext[idx] = (s00 * (1.0 - fx) + s10 * fx) * (1.0 - fz) + (s01 * (1.0 - fx) + s11 * fx) * fz;
        d[idx] *= std::max(0.0, 1.0 - evap * dt);
      }
    }
    sed.swap(sedNext);
  }

  res.height = std::move(h);
  res.waterDepth = std::move(d);
  res.flowSpeed.assign(n, 0.0);
  res.sedimentDeposit.assign(n, 0.0);
  res.erosionDepth.assign(n, 0.0);
  for (int i = 0; i < n; ++i)
  {
    res.flowSpeed[i] = std::hypot(vx[i], vz[i]);
    const double delta = res.height[i] - initialH[i];
    if (delta > 0.0)
      res.sedimentDeposit[i] = delta;
    else
      res.erosionDepth[i] = -delta;
  }
  return res;
}

// ---------------------------------------------------------------------------------------
// 4. Gray-Scott Reaction-Diffusion Turing Pattern PDE
ReactionDiffusionResult SolveReactionDiffusionPDE(int stride, double x0, double z0, double stepM, const ReactionDiffusionParams& p, const std::vector<double>* feedMod)
{
  ReactionDiffusionResult res;
  const int n = stride * stride;
  if (stride < 3)
    return res;

  const int iters = std::clamp(p.iterations, 1, 240);
  const double dt = std::clamp(p.dt, 0.1, 1.2);
  const double F0 = std::clamp(p.feedF, 0.005, 0.12);
  const double K0 = std::clamp(p.killK, 0.02, 0.09);
  const double dU = std::clamp(p.diffU, 0.02, 0.22);
  const double dV = std::clamp(p.diffV, 0.01, 0.16);
  const double freq = std::clamp(p.seedFreq, 0.0005, 0.1);

  std::vector<double> u(n, 1.0), v(n, 0.0), uNext(n, 1.0), vNext(n, 0.0);
  Math::FractalParameters fp{};
  fp.octaves = 3;
  fp.frequency = 1.0;

  // World-space deterministic initial chemical perturbation
  for (int iz = 0; iz < stride; ++iz)
  {
    const double wz = z0 + iz * stepM;
    for (int ix = 0; ix < stride; ++ix)
    {
      const double wx = x0 + ix * stepM;
      const int idx = iz * stride + ix;
      const double s = Math::Fbm2D(wx * freq, wz * freq, p.seed ^ 0x7021ULL, fp);
      if (s > 0.24)
      {
        u[idx] = 0.50;
        v[idx] = 0.25 + 0.12 * (s - 0.24);
      }
    }
  }

  for (int it = 0; it < iters; ++it)
  {
    for (int iz = 0; iz < stride; ++iz)
    {
      const int zm = std::max(0, iz - 1);
      const int zp = std::min(stride - 1, iz + 1);
      for (int ix = 0; ix < stride; ++ix)
      {
        const int xm = std::max(0, ix - 1);
        const int xp = std::min(stride - 1, ix + 1);
        const int idx = iz * stride + ix;
        const double uc = u[idx];
        const double vc = v[idx];
        const double lapU = 0.20 * (u[iz * stride + xm] + u[iz * stride + xp] + u[zm * stride + ix] + u[zp * stride + ix])
                            + 0.05 * (u[zm * stride + xm] + u[zm * stride + xp] + u[zp * stride + xm] + u[zp * stride + xp]) - uc;
        const double lapV = 0.20 * (v[iz * stride + xm] + v[iz * stride + xp] + v[zm * stride + ix] + v[zp * stride + ix])
                            + 0.05 * (v[zm * stride + xm] + v[zm * stride + xp] + v[zp * stride + xm] + v[zp * stride + xp]) - vc;
        const double fLoc = F0 * ((feedMod && static_cast<int>(feedMod->size()) == n) ? std::clamp((*feedMod)[idx], 0.4, 1.8) : 1.0);
        const double uvv = uc * vc * vc;
        uNext[idx] = std::clamp(uc + (dU * lapU - uvv + fLoc * (1.0 - uc)) * dt, 0.0, 1.0);
        vNext[idx] = std::clamp(vc + (dV * lapV + uvv - (fLoc + K0) * vc) * dt, 0.0, 1.0);
      }
    }
    u.swap(uNext);
    v.swap(vNext);
  }

  res.heightDelta.assign(n, 0.0);
  for (int i = 0; i < n; ++i)
    res.heightDelta[i] = p.ampM * v[i];
  res.fieldU = std::move(u);
  res.fieldV = std::move(v);
  return res;
}

// ---------------------------------------------------------------------------------------
// 5. Graph-Theory Hydrology: Priority-Flood + D8 DAG + Strahler Stream Order + Watersheds
DrainageGraphResult SolveDrainageGraph(const std::vector<double>& initialH, int stride, double x0, double z0, double stepM, const DrainageGraphParams& p)
{
  DrainageGraphResult res;
  const int n = stride * stride;
  if (stride < 3 || static_cast<int>(initialH.size()) != n)
    return res;

  const double dx = std::max(0.5, stepM);
  const double cellArea = dx * dx;
  std::vector<double> filled;
  std::vector<int> receiver;
  std::vector<double> recDist;
  std::vector<int> topo;
  BuildPriorityFloodD8(initialH, stride, dx, p.seaLevelM, p.fillDepressions, filled, receiver, recDist, topo);

  std::vector<double> areaM2;
  std::vector<int> strahler;
  int maxOrd = 1;
  ComputeAreaAndStrahler(n, cellArea, receiver, topo, areaM2, strahler, maxOrd);

  // Propagate watershed basin IDs upstream from each outlet node
  std::vector<int> basinId(n, -1);
  int nextBasin = 0;
  for (int u : topo)
  {
    const int r = receiver[u];
    if (r < 0)
      basinId[u] = nextBasin++;
    else
      basinId[u] = basinId[r];
  }

  const int effMinOrd = std::clamp(p.minOrder, 1, std::max(1, maxOrd));
  const double maxLogA = std::log10(1.0 + static_cast<double>(n));

  // Multi-source Dijkstra distance to nearest active river channel (Strahler >= effMinOrd)
  std::vector<double> distRiv(n, 1.0e9);
  std::vector<int> nearestOrd(n, 0);
  std::priority_queue<PriorityCell, std::vector<PriorityCell>, std::greater<PriorityCell>> pq;
  int lakeCount = 0;
  res.lakeMask.assign(n, 0.0);
  for (int i = 0; i < n; ++i)
  {
    const double fillD = filled[i] - initialH[i];
    if (p.fillDepressions && fillD > p.lakeThresholdM && initialH[i] > p.seaLevelM)
    {
      res.lakeMask[i] = Smooth(p.lakeThresholdM, p.lakeThresholdM + 3.0, fillD);
      ++lakeCount;
    }
    if (strahler[i] >= effMinOrd && initialH[i] > p.seaLevelM)
    {
      distRiv[i] = 0.0;
      nearestOrd[i] = strahler[i];
      pq.push({ 0.0, i });
    }
  }
  const double maxSpread = std::max(dx * 2.0, p.valleySpreadM * 2.5);
  while (!pq.empty())
  {
    const PriorityCell cur = pq.top();
    pq.pop();
    if (cur.elev > distRiv[cur.idx] + 1e-6 || cur.elev > maxSpread)
      continue;
    const int ix = cur.idx % stride;
    const int iz = cur.idx / stride;
    for (int d = 0; d < 8; ++d)
    {
      const int nx = ix + kDx8[d];
      const int nz = iz + kDz8[d];
      if (nx < 0 || nz < 0 || nx >= stride || nz >= stride)
        continue;
      const int nIdx = nz * stride + nx;
      const double nd = cur.elev + dx * kDist8[d];
      if (nd < distRiv[nIdx] && nd <= maxSpread)
      {
        distRiv[nIdx] = nd;
        nearestOrd[nIdx] = nearestOrd[cur.idx];
        pq.push({ nd, nIdx });
      }
    }
  }

  res.height = initialH;
  res.strahlerOrder.assign(n, 0.0);
  res.drainageArea.assign(n, 0.0);
  res.riverMask.assign(n, 0.0);
  res.watershedId.assign(n, 0.0);
  res.distToRiver = distRiv;
  res.maxStrahlerOrder = maxOrd;
  res.basinCount = nextBasin;
  res.lakeFraction = static_cast<double>(lakeCount) / std::max(1, n);

  for (int i = 0; i < n; ++i)
  {
    res.strahlerOrder[i] = static_cast<double>(strahler[i]);
    const double logA = std::clamp(std::log10(std::max(1.0, areaM2[i] / cellArea)) / std::max(1.0, maxLogA), 0.0, 1.0);
    res.drainageArea[i] = logA;
    res.watershedId[i] = (basinId[i] >= 0) ? Hash01(static_cast<std::uint64_t>(basinId[i] + 1) * 0x9E3779B97F4A7C15ULL) : 0.0;

    if (nearestOrd[i] >= effMinOrd && initialH[i] > p.seaLevelM)
    {
      const double ordT = std::clamp(static_cast<double>(nearestOrd[i] - effMinOrd + 1) / std::max(1.0, static_cast<double>(maxOrd - effMinOrd + 1)), 0.0, 1.0);
      const double chHalfW = dx * (0.45 + 0.85 * std::pow(ordT, std::clamp(p.carveWidthExp, 0.1, 1.5)));
      const double valHalfW = std::max(chHalfW * 2.0, p.valleySpreadM * (0.45 + 0.75 * ordT));
      const double chM = 1.0 - Smooth(chHalfW * 0.4, chHalfW * 1.4, distRiv[i]);
      const double valM = 1.0 - Smooth(0.0, valHalfW, distRiv[i]);
      res.riverMask[i] = std::max(chM, (strahler[i] >= effMinOrd ? 0.65 : 0.0));
      const double carve = p.carveDepthM * (0.35 + 0.65 * ordT) * (0.55 * chM + 0.45 * valM * valM);
      res.height[i] = std::max(p.seaLevelM - 1.5, res.height[i] - carve);
    }
  }

  // Extract clean vector river polylines by tracing active channels from headwaters down to confluences/outlets
  std::vector<int> activeDonors(n, 0);
  for (int i = 0; i < n; ++i)
  {
    if (strahler[i] >= effMinOrd && initialH[i] > p.seaLevelM && receiver[i] >= 0)
      ++activeDonors[receiver[i]];
  }
  std::vector<std::uint8_t> traced(n, 0);
  double totalLen = 0.0;
  for (int i = 0; i < n; ++i)
  {
    if (strahler[i] < effMinOrd || initialH[i] <= p.seaLevelM || activeDonors[i] > 0)
      continue;
    RiverPolyline pl;
    pl.order = strahler[i];
    int cur = i;
    while (cur >= 0 && pl.points.size() < static_cast<size_t>(stride * 4))
    {
      const int ix = cur % stride;
      const int iz = cur / stride;
      const double wx = x0 + ix * dx;
      const double wz = z0 + iz * dx;
      pl.points.push_back({ wx, wz, res.height[cur], strahler[cur], res.drainageArea[cur] });
      pl.order = std::max(pl.order, strahler[cur]);
      if (traced[cur])
        break;
      traced[cur] = 1;
      const int nxt = receiver[cur];
      if (nxt >= 0)
      {
        const int nix = nxt % stride;
        const int niz = nxt / stride;
        totalLen += std::hypot((nix - ix) * dx, (niz - iz) * dx);
      }
      cur = nxt;
    }
    if (pl.points.size() >= 2)
      res.polylines.push_back(std::move(pl));
  }
  res.totalRiverLengthM = totalLen;
  return res;
}

// ---------------------------------------------------------------------------------------
// 6. Graph-Theory Planar Ridge Skeleton (MST + Gabriel/RNG Loops -> Branching / Hair-Bundle Ridges)
RidgeSkeletonResult SolveRidgeSkeletonGraph(int stride, double x0, double z0, double stepM, const RidgeSkeletonParams& p, const std::vector<double>* ampMod)
{
  RidgeSkeletonResult res;
  const int n = stride * stride;
  if (stride < 3)
    return res;

  const double dx = std::max(0.5, stepM);
  const double span = dx * static_cast<double>(stride - 1);
  const double nodeSp = std::clamp(p.nodeSpacingM, 80.0, 4000.0);
  const double strikeRad = p.strikeDeg * kDegToRad;
  const double sx = std::cos(strikeRad), sz = std::sin(strikeRad);
  const double aniso = std::clamp(p.anisotropy, 0.0, 0.95);

  // Build deterministic world-space jittered control nodes covering domain + 2-cell halo
  const double pad = nodeSp * 2.2;
  const int gxMin = static_cast<int>(std::floor((x0 - pad) / nodeSp));
  const int gxMax = static_cast<int>(std::floor((x0 + span + pad) / nodeSp));
  const int gzMin = static_cast<int>(std::floor((z0 - pad) / nodeSp));
  const int gzMax = static_cast<int>(std::floor((z0 + span + pad) / nodeSp));

  struct SkNode
  {
    double x = 0.0, z = 0.0;
    double importance = 0.5;
    int degree = 0;
    int hopFromRoot = 999;
    double heightM = 0.0;
    double widthM = 0.0;
  };
  std::vector<SkNode> nodes;
  // Cap node count for fast evaluation even at extreme spans
  const int maxGridDim = 18;
  const int stepGx = std::max(1, (gxMax - gxMin + 1 + maxGridDim - 1) / maxGridDim);
  const int stepGz = std::max(1, (gzMax - gzMin + 1 + maxGridDim - 1) / maxGridDim);
  const double effSp = nodeSp * static_cast<double>(std::max(stepGx, stepGz));

  for (int cz = gzMin; cz <= gzMax; cz += stepGz)
  {
    for (int cx = gxMin; cx <= gxMax; cx += stepGx)
    {
      if (CellHash(p.seed, cx, cz, 0x7101ULL) > std::clamp(p.branchFactor, 0.15, 1.0))
        continue;
      const double px = (static_cast<double>(cx) + 0.5 + (CellHash(p.seed, cx, cz, 0x7102ULL) - 0.5) * 0.78) * nodeSp;
      const double pz = (static_cast<double>(cz) + 0.5 + (CellHash(p.seed, cx, cz, 0x7103ULL) - 0.5) * 0.78) * nodeSp;
      const double imp = CellHash(p.seed, cx, cz, 0x7104ULL);
      nodes.push_back({ px, pz, imp, 0, 999, 0.0, 0.0 });
    }
  }
  const int nv = static_cast<int>(nodes.size());
  res.height.assign(n, 0.0);
  res.ridgeMask.assign(n, 0.0);
  res.orderField.assign(n, 0.0);
  res.nodeMask.assign(n, 0.0);
  res.distToRidge.assign(n, 1.0e6);
  if (nv < 2)
    return res;

  // Candidate edges within 2.35 * effSp weighted by anisotropic strike alignment
  struct SkEdge
  {
    int a = 0, b = 0;
    double cost = 0.0;
    bool inGraph = false;
  };
  std::vector<SkEdge> cands;
  const double maxEdgeLen = effSp * 2.35;
  for (int i = 0; i < nv; ++i)
  {
    for (int j = i + 1; j < nv; ++j)
    {
      const double ex = nodes[j].x - nodes[i].x;
      const double ez = nodes[j].z - nodes[i].z;
      const double dist = std::hypot(ex, ez);
      if (dist > maxEdgeLen || dist < 1e-3)
        continue;
      const double cosA = std::abs((ex * sx + ez * sz) / dist);
      // Favor edges aligned with tectonic strike while permitting natural splaying branches
      const double anisoFactor = 1.0 - aniso * 0.55 * cosA;
      cands.push_back({ i, j, dist * anisoFactor, false });
    }
  }
  std::sort(cands.begin(), cands.end(), [](const SkEdge& a, const SkEdge& b) { return a.cost < b.cost; });

  // Kruskal MST + optional Gabriel/RNG loop edges
  DisjointSet dsu(nv);
  std::vector<std::vector<int>> adj(nv);
  std::vector<SkEdge> edges;
  for (auto& e : cands)
  {
    if (dsu.Unite(e.a, e.b))
    {
      e.inGraph = true;
      edges.push_back(e);
      adj[e.a].push_back(e.b);
      adj[e.b].push_back(e.a);
    }
  }
  // Optional extra Gabriel-like short loops when loopRatio > 0
  const int maxLoops = static_cast<int>(std::round(static_cast<double>(edges.size()) * std::clamp(p.loopRatio, 0.0, 0.8)));
  int addedLoops = 0;
  for (const auto& e : cands)
  {
    if (addedLoops >= maxLoops)
      break;
    if (e.inGraph)
      continue;
    const double mx = 0.5 * (nodes[e.a].x + nodes[e.b].x);
    const double mz = 0.5 * (nodes[e.a].z + nodes[e.b].z);
    const double r2 = 0.25 * ((nodes[e.a].x - nodes[e.b].x) * (nodes[e.a].x - nodes[e.b].x) + (nodes[e.a].z - nodes[e.b].z) * (nodes[e.a].z - nodes[e.b].z));
    bool gabriel = true;
    for (int k = 0; k < nv; ++k)
    {
      if (k == e.a || k == e.b)
        continue;
      const double d2 = (nodes[k].x - mx) * (nodes[k].x - mx) + (nodes[k].z - mz) * (nodes[k].z - mz);
      if (d2 < r2 * 0.92)
      {
        gabriel = false;
        break;
      }
    }
    if (gabriel)
    {
      edges.push_back(e);
      adj[e.a].push_back(e.b);
      adj[e.b].push_back(e.a);
      ++addedLoops;
    }
  }

  // BFS from top importance summit roots to assign hierarchical trunk-to-tip height & width taper
  std::queue<int> bfs;
  int rootCount = 0;
  for (int i = 0; i < nv; ++i)
  {
    nodes[i].degree = static_cast<int>(adj[i].size());
    if (nodes[i].importance > 0.78 && nodes[i].degree >= 2)
    {
      nodes[i].hopFromRoot = 0;
      bfs.push(i);
      ++rootCount;
    }
  }
  if (rootCount == 0)
  {
    int bestI = 0;
    for (int i = 1; i < nv; ++i)
      if (nodes[i].importance > nodes[bestI].importance)
        bestI = i;
    nodes[bestI].hopFromRoot = 0;
    bfs.push(bestI);
  }
  int maxHop = 1;
  while (!bfs.empty())
  {
    const int u = bfs.front();
    bfs.pop();
    for (int v : adj[u])
    {
      if (nodes[v].hopFromRoot > nodes[u].hopFromRoot + 1)
      {
        nodes[v].hopFromRoot = nodes[u].hopFromRoot + 1;
        maxHop = std::max(maxHop, nodes[v].hopFromRoot);
        bfs.push(v);
      }
    }
  }

  const double taper = std::clamp(p.taperExp, 0.2, 2.5);
  const double baseW = std::max(25.0, p.ridgeWidthM);
  for (int i = 0; i < nv; ++i)
  {
    const double hopT = std::clamp(static_cast<double>(nodes[i].hopFromRoot) / std::max(2.0, static_cast<double>(maxHop)), 0.0, 1.0);
    // Terminal leaf tips (degree == 1) plunge gently to 0 so ridges naturally disappear into surrounding terrain!
    const double tipFactor = (nodes[i].degree <= 1) ? 0.08 : (0.38 + 0.62 * std::pow(1.0 - hopT, taper));
    nodes[i].heightM = p.trunkHeightM * tipFactor * (0.75 + 0.35 * nodes[i].importance);
    nodes[i].widthM = baseW * (0.42 + 0.75 * std::pow(1.0 - hopT, 0.65));
  }

  // Rasterize smooth domain-warped distance-to-skeleton height field
  Math::FractalParameters fp{};
  fp.octaves = 3;
  fp.frequency = 1.0;
  const double wFreq = 1.0 / std::max(80.0, nodeSp * 0.9);
  const double sharp = std::clamp(p.profileSharpness, 0.6, 3.5);

  for (int iz = 0; iz < stride; ++iz)
  {
    const double wz = z0 + iz * dx;
    for (int ix = 0; ix < stride; ++ix)
    {
      const double wx = x0 + ix * dx;
      const int idx = iz * stride + ix;
      const double qx = wx + Math::Fbm2D(wx * wFreq, wz * wFreq, p.seed ^ 0x811ULL, fp) * p.warpM;
      const double qz = wz + Math::Fbm2D(wx * wFreq + 7.1, wz * wFreq - 4.3, p.seed ^ 0x812ULL, fp) * p.warpM;

      double bestH = 0.0;
      double bestOrd = 0.0;
      double minDist = 1.0e6;
      for (const auto& e : edges)
      {
        const auto& na = nodes[e.a];
        const auto& nb = nodes[e.b];
        const double abx = nb.x - na.x;
        const double abz = nb.z - na.z;
        const double ab2 = std::max(1e-6, abx * abx + abz * abz);
        const double t = std::clamp(((qx - na.x) * abx + (qz - na.z) * abz) / ab2, 0.0, 1.0);
        const double px = na.x + abx * t;
        const double pz = na.z + abz * t;
        const double d = std::hypot(qx - px, qz - pz);
        minDist = std::min(minDist, d);
        const double wSeg = na.widthM * (1.0 - t) + nb.widthM * t;
        if (d >= wSeg * 1.4)
          continue;
        // Slight concave saddle sag midway between summit nodes
        const double saddle = 1.0 - 0.14 * 4.0 * t * (1.0 - t);
        const double hSeg = (na.heightM * (1.0 - t) + nb.heightM * t) * saddle;
        const double rNorm = std::clamp(d / std::max(10.0, wSeg * 1.4), 0.0, 1.0);
        const double prof = std::pow(1.0 - Smooth(0.0, 1.0, rNorm), sharp);
        const double candH = hSeg * prof;
        if (candH > bestH)
        {
          bestH = candH;
          bestOrd = std::clamp(hSeg / std::max(1.0, p.trunkHeightM), 0.0, 1.0);
        }
      }

      double nodeM = 0.0;
      for (const auto& nd : nodes)
      {
        const double dn = std::hypot(qx - nd.x, qz - nd.z);
        if (dn < nd.widthM * 0.5)
          nodeM = std::max(nodeM, 1.0 - Smooth(0.0, nd.widthM * 0.5, dn));
      }

      const double aMul = (ampMod && static_cast<int>(ampMod->size()) == n) ? std::clamp((*ampMod)[idx], 0.0, 2.5) : 1.0;
      res.height[idx] = bestH * aMul;
      res.ridgeMask[idx] = Smooth(0.08, 0.65, bestH / std::max(1.0, p.trunkHeightM));
      res.orderField[idx] = bestOrd;
      res.nodeMask[idx] = nodeM;
      res.distToRidge[idx] = minDist;
    }
  }
  return res;
}

// ---------------------------------------------------------------------------------------
// 7. Graph-Theory Dijkstra Least-Cost Geodesic Paths
GeodesicPathResult SolveGeodesicPathGraph(const std::vector<double>& initialH, int stride, double x0, double z0, double stepM, const GeodesicPathParams& p)
{
  GeodesicPathResult res;
  const int n = stride * stride;
  if (stride < 3 || static_cast<int>(initialH.size()) != n)
    return res;

  const double dx = std::max(0.5, stepM);
  const int nPaths = std::clamp(p.pathCount, 1, 16);
  Math::FractalParameters fp{};
  fp.octaves = 3;
  fp.frequency = 1.0;

  // Compute terrain-aware traversal cost field (penalizes steep slopes + hard noise obstacles)
  std::vector<double> cost(n, 1.0);
  double minH = initialH[0], maxH = initialH[0];
  for (double v : initialH)
  {
    minH = std::min(minH, v);
    maxH = std::max(maxH, v);
  }
  const double hSpan = std::max(1.0, maxH - minH);
  for (int iz = 0; iz < stride; ++iz)
  {
    const double wz = z0 + iz * dx;
    for (int ix = 0; ix < stride; ++ix)
    {
      const double wx = x0 + ix * dx;
      const int idx = iz * stride + ix;
      const int xm = std::max(0, ix - 1), xp = std::min(stride - 1, ix + 1);
      const int zm = std::max(0, iz - 1), zp = std::min(stride - 1, iz + 1);
      const double gx = (initialH[iz * stride + xp] - initialH[iz * stride + xm]) / (2.0 * dx);
      const double gz = (initialH[zp * stride + ix] - initialH[zm * stride + ix]) / (2.0 * dx);
      const double slope = std::hypot(gx, gz);
      const double elevNorm = (initialH[idx] - minH) / hSpan;
      const double nVal = 0.5 + 0.5 * Math::Fbm2D(wx * p.meanderFreq, wz * p.meanderFreq, p.seed ^ 0xD11ULL, fp);
      cost[idx] = std::max(0.15, 1.0 + p.costSlopeWeight * slope + p.costNoiseWeight * nVal + 0.75 * elevNorm);
    }
  }

  // Deterministic multi-path Dijkstra between opposite boundary portals
  std::vector<std::uint8_t> onPath(n, 0);
  std::vector<double> penalty(n, 1.0);
  for (int k = 0; k < nPaths; ++k)
  {
    const double hA = Hash01(p.seed ^ static_cast<std::uint64_t>(k + 1) * 0x9E3779B97F4A7C15ULL);
    const double hB = Hash01(p.seed ^ static_cast<std::uint64_t>(k + 17) * 0xBF58476D1CE4E5B9ULL);
    int src = 0, dst = n - 1;
    if (k % 2 == 0)
    {
      const int sz = std::clamp(static_cast<int>(hA * (stride - 2)) + 1, 1, stride - 2);
      const int dz = std::clamp(static_cast<int>(hB * (stride - 2)) + 1, 1, stride - 2);
      src = sz * stride + 0;
      dst = dz * stride + (stride - 1);
    }
    else
    {
      const int sx = std::clamp(static_cast<int>(hA * (stride - 2)) + 1, 1, stride - 2);
      const int ex = std::clamp(static_cast<int>(hB * (stride - 2)) + 1, 1, stride - 2);
      src = 0 * stride + sx;
      dst = (stride - 1) * stride + ex;
    }

    std::vector<double> gCost(n, 1.0e18);
    std::vector<int> prev(n, -1);
    std::priority_queue<PriorityCell, std::vector<PriorityCell>, std::greater<PriorityCell>> pq;
    gCost[src] = 0.0;
    pq.push({ 0.0, src });
    while (!pq.empty())
    {
      const PriorityCell cur = pq.top();
      pq.pop();
      if (cur.idx == dst)
        break;
      if (cur.elev > gCost[cur.idx] + 1e-6)
        continue;
      const int ix = cur.idx % stride;
      const int iz = cur.idx / stride;
      for (int d = 0; d < 8; ++d)
      {
        const int nx = ix + kDx8[d];
        const int nz = iz + kDz8[d];
        if (nx < 0 || nz < 0 || nx >= stride || nz >= stride)
          continue;
        const int nIdx = nz * stride + nx;
        const double edgeC = kDist8[d] * 0.5 * (cost[cur.idx] + cost[nIdx]) * penalty[nIdx];
        if (cur.elev + edgeC < gCost[nIdx])
        {
          gCost[nIdx] = cur.elev + edgeC;
          prev[nIdx] = cur.idx;
          pq.push({ gCost[nIdx], nIdx });
        }
      }
    }

    // Trace path back & gently discourage exact overlap so paths organically braid/branch
    int cur = dst;
    int guard = 0;
    while (cur >= 0 && guard++ < n)
    {
      onPath[cur] = 1;
      penalty[cur] = std::min(3.5, penalty[cur] * 1.45);
      cur = prev[cur];
    }
  }

  // Multi-source distance transform from geodesic path cells
  std::vector<double> dist(n, 1.0e9);
  std::priority_queue<PriorityCell, std::vector<PriorityCell>, std::greater<PriorityCell>> dpq;
  for (int i = 0; i < n; ++i)
  {
    if (onPath[i])
    {
      dist[i] = 0.0;
      dpq.push({ 0.0, i });
    }
  }
  const double maxW = std::max(dx * 2.5, p.channelWidthM * 2.5);
  while (!dpq.empty())
  {
    const PriorityCell cur = dpq.top();
    dpq.pop();
    if (cur.elev > dist[cur.idx] + 1e-6 || cur.elev > maxW)
      continue;
    const int ix = cur.idx % stride;
    const int iz = cur.idx / stride;
    for (int d = 0; d < 8; ++d)
    {
      const int nx = ix + kDx8[d];
      const int nz = iz + kDz8[d];
      if (nx < 0 || nz < 0 || nx >= stride || nz >= stride)
        continue;
      const int nIdx = nz * stride + nx;
      const double nd = cur.elev + dx * kDist8[d];
      if (nd < dist[nIdx] && nd <= maxW)
      {
        dist[nIdx] = nd;
        dpq.push({ nd, nIdx });
      }
    }
  }

  res.height = initialH;
  res.pathMask.assign(n, 0.0);
  res.costField.assign(n, 0.0);
  res.distToPath = dist;
  double maxCost = 1.0;
  for (double c : cost)
    maxCost = std::max(maxCost, c);
  for (int i = 0; i < n; ++i)
  {
    res.costField[i] = std::clamp(cost[i] / maxCost, 0.0, 1.0);
    const double pm = 1.0 - Smooth(p.channelWidthM * 0.25, std::max(dx, p.channelWidthM * 1.35), dist[i]);
    res.pathMask[i] = pm;
    res.height[i] -= p.carveDepthM * pm * pm;
  }
  return res;
}
} // namespace Derivia::WorldGen::Solvers
