#include "Equilibrium.hpp"
#include "DeriviaCore/Math/Calculus.hpp"
#include "DeriviaCore/Math/Noise.hpp"
#include <Eigen/IterativeLinearSolvers>
#include <Eigen/Sparse>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>
#include <stdexcept>

namespace Derivia::Geo
{
struct CirculationCache
{
  Eigen::SparseMatrix<double> pMat;
  Eigen::SparseMatrix<double> oMat;
  Eigen::ConjugateGradient<Eigen::SparseMatrix<double>, Eigen::Lower | Eigen::Upper> pressureSolver;
  Eigen::BiCGSTAB<Eigen::SparseMatrix<double>> oceanSolver;
  Eigen::VectorXd pGuess;
  Eigen::VectorXd psiGuess;
  bool oceanReady = false;
  int oceanCount = 0;
  std::vector<double> westWt;
  std::vector<double> eastWt;

  struct AdjLink
  {
    int cell;
    double width;
    double distance;
  };
  std::vector<std::vector<AdjLink>> adj;
};

namespace
{
constexpr double kOmegaRadS = 7.292115e-5;
constexpr double kAirDensityKgM3 = 1.225;
constexpr double kWindDragCoeff = 1.5e-3;
constexpr double kGyreDepthMeters = 400.0;
constexpr double kEkmanFriction = 3.2e-5;
constexpr double kSecondsPerMonth = 2629800.0;
constexpr double kGravityMS2 = 9.80665;
constexpr double kDryAirMolarMass = 0.0289644;
constexpr double kGasConstant = 8.31446;

double MonthlySynopticNoise(Vec c, double phase, int month, std::uint64_t seed)
{
  Math::FractalParameters fp{};
  fp.octaves = 3;
  fp.frequency = 2.6;
  fp.lacunarity = 2.0;
  fp.gain = 0.5;
  fp.basis = Math::NoiseBasis::Simplex;
  const Vec seasonalPos(c.x() + 0.35 * std::cos(phase), c.y() + 0.35 * std::sin(phase), c.z());
  const double harmonic = Math::Fbm3D(seasonalPos, seed, fp);
  const double interAnnual = 0.18 * Math::Fbm3D(c + Vec(0.0, 0.0, 0.04 * (month % 24)), seed ^ 0x4b1d3u, fp);
  return std::clamp(harmonic + interAnnual, -1.0, 1.0);
}

std::shared_ptr<CirculationCache> BuildCirculationCache(const EquilibriumState& st)
{
  auto cache = std::make_shared<CirculationCache>();
  const int n = st.grid->Size();
  cache->adj.resize(n);
  for (const auto& edge : st.grid->Edges())
  {
    cache->adj[edge.a].push_back({ edge.b, edge.width, edge.distance });
    cache->adj[edge.b].push_back({ edge.a, edge.width, edge.distance });
  }

  constexpr double lpSq = 0.24 * 0.24;
  std::vector<Eigen::Triplet<double>> pTriplets;
  pTriplets.reserve(static_cast<size_t>(n) * 7);
  for (int i = 0; i < n; ++i)
  {
    const double solidAngle = st.grid->SolidAngle(i);
    double diag = solidAngle;
    for (const auto& nb : cache->adj[i])
    {
      const double coeff = lpSq * nb.width / nb.distance;
      diag += coeff;
      pTriplets.emplace_back(i, nb.cell, -coeff);
    }
    pTriplets.emplace_back(i, i, diag);
  }
  cache->pMat.resize(n, n);
  cache->pMat.setFromTriplets(pTriplets.begin(), pTriplets.end());
  cache->pressureSolver.setTolerance(1.0e-7);
  cache->pressureSolver.setMaxIterations(120);
  cache->pressureSolver.compute(cache->pMat);
  cache->pGuess = Eigen::VectorXd::Constant(n, 1013.25);

  int oceanCount = 0;
  for (int i = 0; i < n; ++i)
    if (st.surface->cells[i].waterDepthMeters > 0.0)
      ++oceanCount;
  cache->oceanCount = oceanCount;
  cache->westWt.assign(n, 0.0);
  cache->eastWt.assign(n, 0.0);
  if (oceanCount > 0)
  {
    constexpr double kDeltaS = 0.10;
    std::vector<Eigen::Triplet<double>> oTriplets;
    oTriplets.reserve(static_cast<size_t>(n) * 8);
    for (int i = 0; i < n; ++i)
    {
      if (st.surface->cells[i].waterDepthMeters <= 0.0)
      {
        oTriplets.emplace_back(i, i, 1.0);
        continue;
      }
      const Vec cI = st.grid->Center(i);
      const Math::TangentFrame frame = Math::LocalFrame(cI);
      const double solidAngle = st.grid->SolidAngle(i);
      const double cosLat = std::max(0.05, std::hypot(cI.x(), cI.y()));
      double diag = oceanCount == n ? 0.05 : 1.0e-4;

      double denomX = 0.0;
      std::vector<std::pair<int, double>> eastTerms;
      eastTerms.reserve(cache->adj[i].size());
      for (const auto& nb : cache->adj[i])
      {
        const Vec dc = st.grid->Center(nb.cell) - cI;
        const double dx = dc.dot(frame.east);
        const Vec dir = dc - dc.dot(cI) * cI;
        const double dNorm = dir.norm();
        const double eComp = dNorm > 0.0 ? dir.dot(frame.east) / dNorm : 0.0;
        if (eComp > 0.0 && dx > 0.0)
        {
          const double w = eComp * nb.width;
          eastTerms.emplace_back(nb.cell, w);
          denomX += w * dx;
        }
        const double diffCoeff = 0.18 * kDeltaS * nb.width / (solidAngle * nb.distance);
        diag += diffCoeff;
        if (st.surface->cells[nb.cell].waterDepthMeters > 0.0)
          oTriplets.emplace_back(i, nb.cell, -diffCoeff);
        else
        {
          if (dx < 0.0)
            cache->westWt[i] = 1.0;
          else if (dx > 0.0)
            cache->eastWt[i] = 1.0;
        }
      }
      if (denomX > 0.0)
      {
        for (const auto& et : eastTerms)
        {
          const double betaCoeff = cosLat * (et.second / denomX);
          diag += betaCoeff;
          if (st.surface->cells[et.first].waterDepthMeters > 0.0)
            oTriplets.emplace_back(i, et.first, -betaCoeff);
        }
      }
      oTriplets.emplace_back(i, i, diag);
    }
    for (int hop = 0; hop < 3; ++hop)
    {
      std::vector<double> nw = cache->westWt, ne = cache->eastWt;
      for (int i = 0; i < n; ++i)
      {
        if (st.surface->cells[i].waterDepthMeters <= 0.0)
          continue;
        for (const auto& nb : cache->adj[i])
        {
          if (st.surface->cells[nb.cell].waterDepthMeters > 0.0)
          {
            nw[i] = std::max(nw[i], 0.62 * cache->westWt[nb.cell]);
            ne[i] = std::max(ne[i], 0.62 * cache->eastWt[nb.cell]);
          }
        }
      }
      cache->westWt.swap(nw);
      cache->eastWt.swap(ne);
    }
    cache->oMat.resize(n, n);
    cache->oMat.setFromTriplets(oTriplets.begin(), oTriplets.end());
    cache->oceanSolver.setTolerance(1.0e-6);
    cache->oceanSolver.setMaxIterations(200);
    cache->oceanSolver.compute(cache->oMat);
    cache->oceanReady = (cache->oceanSolver.info() == Eigen::Success);
    cache->psiGuess = Eigen::VectorXd::Zero(n);
  }
  return cache;
}

void UpdateMonthlyCirculation(EquilibriumState& st, double phase, double itczRad, bool solveOcean)
{
  if (!st.circulation)
    st.circulation = BuildCirculationCache(st);
  auto& cache = *st.circulation;
  const int n = st.grid->Size();
  constexpr double deg30 = std::numbers::pi / 6.0;
  constexpr double deg60 = std::numbers::pi / 3.0;

  std::array<double, 18> binArea{}, binTemp{};
  for (int i = 0; i < n; ++i)
  {
    const int bin = std::clamp(static_cast<int>((st.lat[i] + 0.5 * std::numbers::pi) / std::numbers::pi * 18.0), 0, 17);
    binArea[bin] += st.area[i];
    binTemp[bin] += st.area[i] * st.temp[i];
  }

  Eigen::VectorXd pRhs = Eigen::VectorXd::Zero(n);
  for (int i = 0; i < n; ++i)
  {
    const int bin = std::clamp(static_cast<int>((st.lat[i] + 0.5 * std::numbers::pi) / std::numbers::pi * 18.0), 0, 17);
    const double zMean = binArea[bin] > 0.0 ? binTemp[bin] / binArea[bin] : 14.0;
    const double latEff = std::clamp(st.lat[i] - itczRad, -0.5 * std::numbers::pi, 0.5 * std::numbers::pi);
    const double absEff = std::abs(latEff);
    const double pZonal = 1013.25 - 7.5 * std::cos(6.0 * absEff) - 3.5 * std::cos(2.0 * absEff) + 2.0 * std::sin(absEff) * std::sin(absEff);

    const double subtropBand = std::exp(-std::pow((absEff - deg30) / (18.0 * std::numbers::pi / 180.0), 2));
    const double subpolBand = std::exp(-std::pow((absEff - deg60) / (16.0 * std::numbers::pi / 180.0), 2));
    const double tropBand = std::exp(-std::pow(st.lat[i] / (24.0 * std::numbers::pi / 180.0), 2));
    const double tAnom = st.temp[i] - zMean;
    const double pSyn = 7.5 * MonthlySynopticNoise(st.grid->Center(i), phase, st.month, 0x9931u);

    double pForcing = pSyn;
    if (st.surface->cells[i].waterDepthMeters > 0.0)
    {
      pForcing += 10.5 * subtropBand * (1.0 + 0.35 * std::sin(2.0 * st.lon[i] + 0.6));
      pForcing -= 6.0 * subpolBand * (1.0 + 0.25 * std::cos(2.0 * st.lon[i]));
      pForcing -= 0.45 * tAnom;
      pForcing += 11.5 * tropBand * std::sin(phase) * std::sin(st.lon[i] - 0.8);
    }
    else
    {
      // Winter cold continental highs (+), summer monsoonal thermal lows (-), and orographic troughs.
      pForcing -= 1.85 * tAnom;
      if (st.surface->cells[i].elevationMeters > 1200.0)
        pForcing -= 4.0 * std::clamp((st.surface->cells[i].elevationMeters - 1200.0) / 2500.0, 0.0, 1.0);
    }
    pRhs[i] = st.grid->SolidAngle(i) * (pZonal + pForcing);
  }

  if (cache.pressureSolver.info() == Eigen::Success)
  {
    const Eigen::VectorXd pSol = cache.pressureSolver.solveWithGuess(pRhs, cache.pGuess);
    if (cache.pressureSolver.info() == Eigen::Success)
    {
      cache.pGuess = pSol;
      for (int i = 0; i < n; ++i)
        st.seaLevelPressure[i] = pSol[i];
    }
  }

  for (int i = 0; i < n; ++i)
  {
    const Vec cI = st.grid->Center(i);
    const Math::TangentFrame frame = Math::LocalFrame(cI);
    double xx = 0.0, xy = 0.0, yy = 0.0, bx = 0.0, by = 0.0;
    for (const auto& nb : cache.adj[i])
    {
      const Vec dc = (st.grid->Center(nb.cell) - cI) * st.radiusMeters;
      const double dx = dc.dot(frame.east);
      const double dy = dc.dot(frame.north);
      const double dist2 = dx * dx + dy * dy;
      if (!(dist2 > 0.0))
        continue;
      const double w = 1.0 / dist2;
      const double dP = (st.seaLevelPressure[nb.cell] - st.seaLevelPressure[i]) * 100.0;
      xx += w * dx * dx;
      xy += w * dx * dy;
      yy += w * dy * dy;
      bx += w * dx * dP;
      by += w * dy * dP;
    }
    double gx = 0.0, gy = 0.0;
    const double det = xx * yy - xy * xy;
    if (det > 1e-24 * (xx + yy + 1.0))
    {
      gx = (yy * bx - xy * by) / det;
      gy = (xx * by - xy * bx) / det;
    }
    const double f = 2.0 * kOmegaRadS * std::sin(st.lat[i]);
    const double denom = kAirDensityKgM3 * (f * f + kEkmanFriction * kEkmanFriction);
    double uEk = (-kEkmanFriction * gx - f * gy) / denom;
    double vEk = (f * gx - kEkmanFriction * gy) / denom;
    const double spd = std::hypot(uEk, vEk);
    if (spd > 22.0)
    {
      uEk *= 22.0 / spd;
      vEk *= 22.0 / spd;
    }

    const auto& cs = st.surface->cells[i];
    const double baseE = cs.surfaceWindMS.dot(frame.east);
    const double baseN = cs.surfaceWindMS.dot(frame.north);
    const double uE = 0.82 * uEk + 0.18 * baseE;
    const double vN = 0.82 * vEk + 0.18 * baseN;
    st.windMS[i] = uE * frame.east + vN * frame.north;

    const double elev = std::max(0.0, cs.elevationMeters);
    const double tK = std::max(200.0, st.temp[i] + 273.15);
    st.surfacePressure[i] = st.seaLevelPressure[i] * std::exp(-(kGravityMS2 * kDryAirMolarMass * elev) / (kGasConstant * tK));
  }

  if (solveOcean && cache.oceanReady)
  {
    std::vector<double> windCurl(n, 0.0);
    for (const auto& edge : st.grid->Edges())
    {
      const Vec cA = st.grid->Center(edge.a);
      const Vec cB = st.grid->Center(edge.b);
      const Vec uMid = 0.5 * (st.windMS[edge.a] + st.windMS[edge.b]);
      const Vec tau = (kAirDensityKgM3 * kWindDragCoeff * uMid.norm()) * uMid;
      const Vec dVec = edge.end - edge.start;
      const double orientA = (edge.start - cA).cross(edge.end - cA).dot(cA) >= 0.0 ? 1.0 : -1.0;
      const double circ = orientA * tau.dot(dVec) * st.radiusMeters;
      windCurl[edge.a] += circ;
      windCurl[edge.b] -= circ;
    }
    const double rhsScale = -(1.0e-6 * st.radiusMeters * st.radiusMeters) / (2.0 * kOmegaRadS * 1025.0);
    Eigen::VectorXd oRhs = Eigen::VectorXd::Zero(n);
    for (int i = 0; i < n; ++i)
    {
      if (st.surface->cells[i].waterDepthMeters > 0.0 && st.area[i] > 0.0)
        oRhs[i] = rhsScale * (windCurl[i] / st.area[i]);
    }
    const Eigen::VectorXd psiSol = cache.oceanSolver.solveWithGuess(oRhs, cache.psiGuess);
    if (cache.oceanSolver.info() == Eigen::Success)
    {
      cache.psiGuess = psiSol;
      for (int i = 0; i < n; ++i)
      {
        if (st.surface->cells[i].waterDepthMeters <= 0.0)
        {
          st.oceanMS[i] = Vec::Zero();
          continue;
        }
        const Vec cI = st.grid->Center(i);
        const Math::TangentFrame frame = Math::LocalFrame(cI);
        double xx = 0.0, xy = 0.0, yy = 0.0, bx = 0.0, by = 0.0;
        for (const auto& nb : cache.adj[i])
        {
          const Vec dc = (st.grid->Center(nb.cell) - cI) * st.radiusMeters;
          const double dx = dc.dot(frame.east);
          const double dy = dc.dot(frame.north);
          const double dist2 = dx * dx + dy * dy;
          if (!(dist2 > 0.0))
            continue;
          const double w = 1.0 / dist2;
          const double pNb = st.surface->cells[nb.cell].waterDepthMeters > 0.0 ? psiSol[nb.cell] : 0.0;
          const double dPsi = (pNb - psiSol[i]) * 1.0e6;
          xx += w * dx * dx;
          xy += w * dx * dy;
          yy += w * dy * dy;
          bx += w * dx * dPsi;
          by += w * dy * dPsi;
        }
        Vec u = Vec::Zero();
        const double det = xx * yy - xy * xy;
        if (det > 1e-24 * (xx + yy + 1.0))
        {
          const double gx = (yy * bx - xy * by) / det;
          const double gy = (xx * by - xy * bx) / det;
          u = (-gy * frame.east + gx * frame.north) / kGyreDepthMeters;
        }
        // Thermohaline overturning (THC) component.
        const double absLat = std::abs(st.lat[i]);
        const double signLat = st.lat[i] >= 0.0 ? 1.0 : -1.0;
        const double thcEnv = std::sin(std::clamp(2.2 * absLat, 0.0, std::numbers::pi));
        u += signLat * ((0.18 * cache.westWt[i] + 0.03) - 0.14 * cache.eastWt[i]) * thcEnv * frame.north;
        // Seasonal Ekman wind-drift & tropical monsoon/equatorial countercurrent reversal.
        const double tropW = std::exp(-std::pow(absLat / (34.0 * std::numbers::pi / 180.0), 2));
        const double driftScale = 0.008 + 0.038 * tropW;
        const Vec uWind = st.windMS[i];
        const Vec uPerp = cI.cross(uWind);
        u += driftScale * (0.78 * uWind + 0.22 * std::sin(st.lat[i]) * uPerp);
        const double monsoonJet = 0.28 * tropW * std::sin(phase - 0.25 * std::numbers::pi) * std::cos(st.lon[i] - 0.6);
        u += monsoonJet * frame.east + 0.14 * tropW * std::sin(phase) * std::sin(st.lon[i]) * frame.north;

        const double maxSpeed = 2.2;
        if (u.norm() > maxSpeed)
          u *= maxSpeed / u.norm();
        st.oceanMS[i] = u * st.tideFactor;
      }
    }
  }
}
} // namespace

MechanismGraph<EquilibriumState> DefaultEquilibriumPipeline()
{
  MechanismGraph<EquilibriumState> graph;

  graph.Register({
    "orbital_insolation",
    {},
    { "orbit" },
    { "orbit", "tide" },
    true,
    {},
    [](EquilibriumState& st, double dtYears)
    {
      st.orbit = IntegrateOrbit(st.orbit, dtYears, 2);
      st.tideFactor = TidalForcingFactor(st.orbit);
      st.tempArea = 0.0;
      st.precipArea = 0.0;
      st.moistArea = 0.0;
      st.landMoistArea = 0.0;
      st.nppTotal = 0.0;
      st.supplyTotal = 0.0;
      st.demandTotal = 0.0;
    },
  });

  graph.Register({
    "thermal_hydrology",
    { "orbital_insolation" },
    { "orbit", "tide", "surface", "biosphere" },
    { "temp", "precip", "moisture", "runoff", "snow", "groundwater", "lakes", "pressure", "events" },
    true,
    {},
    [](EquilibriumState& st, double)
    {
      const int n = st.grid->Size();
      const double phase = (2.0 * std::numbers::pi * static_cast<double>(st.seasonSlice)) / 12.0;
      const double declRad = InstantaneousObliquityRad(st.orbit) * std::sin(phase);
      const double itczRad = 0.55 * declRad;

      // Step 1: Lapse-rate & synoptic temperature curve + barometric pressure & snowline.
      for (int i = 0; i < n; ++i)
      {
        const auto& cs = st.surface->cells[i];
        const auto& bio = st.biosphere->cells[i];
        const bool isOcean = cs.waterDepthMeters > 0.0;
        const double ins = SeasonalInsolation(st.lat[i], st.seasonSlice, 12, st.orbit);
        const double eqShift = (ins - 275.0) * (isOcean ? 0.012 : 0.048);
        const double moistLapse = (5.2 + 3.8 * (1.0 - std::clamp(st.moisture[i], 0.0, 1.0))) * 1.0e-3;
        st.lapseRateCM[i] = moistLapse;
        const double lapseAdj = -((moistLapse - 0.0065) * std::max(0.0, cs.elevationMeters));
        const double dTSyn = (isOcean ? 0.7 : 1.7) * MonthlySynopticNoise(st.grid->Center(i), phase, st.month, 0x2a71u);
        const double targetT = bio.meanTempC + eqShift + lapseAdj + dTSyn;
        const double relaxT = isOcean ? 0.14 : 0.42;
        st.temp[i] += relaxT * (targetT - st.temp[i]);
        st.minT[i] = std::min(st.minT[i], st.temp[i]);
        st.maxT[i] = std::max(st.maxT[i], st.temp[i]);

        const double elev = std::max(0.0, cs.elevationMeters);
        st.snowlineElev[i] = std::max(0.0, elev + st.temp[i] / std::max(0.004, moistLapse));
      }

      // Step 2: Continent-coupled Ekman-geostrophic winds (all months) + monthly Stommel ocean gyres (Year 10).
      const bool inFinalYear = (st.month >= st.monthsTotal - 12);
      UpdateMonthlyCirculation(st, phase, itczRad, inFinalYear);

      // Step 3: Eltahir & Bras (1996) downwind continental evapotranspiration recycling.
      std::vector<double> etRecycled(n, 0.0);
      if (!st.circulation)
        st.circulation = BuildCirculationCache(st);
      const auto& adj = st.circulation->adj;
      std::vector<double> qVapor(n, 0.0);
      for (int i = 0; i < n; ++i)
      {
        const double lakeFrac = st.surface->cells[i].lakeDepthMeters > 0.0 ? 0.35 : (st.lakeDepth[i] > 0.05 ? 0.08 : 0.0);
        const double etFactor = st.surface->cells[i].waterDepthMeters > 0.0 ? 1.15 : (0.15 + 0.85 * st.biosphere->cells[i].vegetationCover) * st.moisture[i] + lakeFrac;
        const double potEvapMYr = 0.42 * std::exp(0.042 * std::clamp(st.temp[i], -20.0, 40.0));
        st.etFlux[i] = st.surface->cells[i].waterDepthMeters > 0.0 ? potEvapMYr : std::clamp(potEvapMYr * etFactor, 0.0, 2.2);
        qVapor[i] = st.surface->cells[i].waterDepthMeters > 0.0 ? 0.85 : st.etFlux[i];
      }
      for (int pass = 0; pass < 2; ++pass)
      {
        std::vector<double> nextQ(n, 0.0);
        for (int i = 0; i < n; ++i)
        {
          double num = qVapor[i], den = 1.0;
          const Vec cI = st.grid->Center(i);
          for (const auto& nb : adj[i])
          {
            const Vec dir = (cI - st.grid->Center(nb.cell)).normalized();
            const double inflow = std::max(0.0, st.windMS[nb.cell].dot(dir));
            num += 0.25 * inflow * qVapor[nb.cell];
            den += 0.25 * inflow;
          }
          nextQ[i] = num / den;
        }
        qVapor.swap(nextQ);
      }
      for (int i = 0; i < n; ++i)
        etRecycled[i] = std::clamp(0.85 + 0.30 * qVapor[i], 0.80, 1.35);

      // Step 4: Precipitation partitioning, Hock (2003) snow/glacier degree-day melt, soil & groundwater baseflow.
      std::vector<double> qLocal(n, 0.0);
      for (int i = 0; i < n; ++i)
      {
        const auto& cs = st.surface->cells[i];
        const auto& bio = st.biosphere->cells[i];
        const bool isOcean = cs.waterDepthMeters > 0.0;
        const double hemi = st.lat[i] >= 0.0 ? 1.0 : -1.0;
        const double seasonMonsoon = 1.0 + 0.28 * std::sin(phase - 1.2 * hemi);
        const double pStorm = 1.0 + 0.14 * MonthlySynopticNoise(st.grid->Center(i), phase, st.month, 0x6c07u);
        const double tempHumidityScale = std::clamp(0.85 + 0.015 * (st.temp[i] - bio.meanTempC), 0.72, 1.35);
        const double precipRate =
          std::max(0.0, bio.meanPrecipMYr * std::clamp(seasonMonsoon, 0.50, 1.50) * (isOcean ? st.tideFactor * 0.95 : etRecycled[i] * pStorm * tempHumidityScale));
        st.precip[i] = precipRate;

        if (isOcean)
        {
          st.moisture[i] = 1.0;
          st.snowDepth[i] = 0.0;
          st.glacierDepth[i] = 0.0;
          st.groundwater[i] = 0.0;
          st.baseflow[i] = 0.0;
          st.lakeDepth[i] = 0.0;
          st.runoff[i] = 0.0;
          st.peakMoist[i] = 1.0;
          continue;
        }

        const double pMonth = precipRate / 12.0;
        const double hemiSign = st.lat[i] >= 0.0 ? 1.0 : -1.0;
        const double drySeason = std::max(0.0, -std::sin(phase - 1.2 * hemiSign));
        const double fSnow = std::clamp((2.0 - st.temp[i]) / 3.5, 0.0, 1.0);
        const double snowIn = pMonth * fSnow;
        const double rainIn = pMonth - snowIn;
        st.snowDepth[i] += snowIn;

        double meltSnow = 0.0, meltGlacier = 0.0;
        if (st.temp[i] > 0.0)
        {
          constexpr double daysPerMonth = 30.4375;
          const double ddfSnow = 0.0040 * st.temp[i] * daysPerMonth;
          meltSnow = std::min(st.snowDepth[i], ddfSnow);
          st.snowDepth[i] -= meltSnow;
          const double leftoverFrac = ddfSnow > 0.0 ? std::clamp(1.0 - meltSnow / ddfSnow, 0.0, 1.0) : 1.0;
          if (leftoverFrac > 0.0 && st.glacierDepth[i] > 0.0)
          {
            const double ddfIce = 0.0065 * st.temp[i] * daysPerMonth * leftoverFrac;
            meltGlacier = std::min(st.glacierDepth[i], ddfIce);
            st.glacierDepth[i] -= meltGlacier;
          }
        }
        if (st.snowDepth[i] > 1.8)
        {
          const double compact = (st.snowDepth[i] - 1.8) * 0.30;
          st.snowDepth[i] -= compact;
          st.glacierDepth[i] = std::min(25.0, st.glacierDepth[i] + compact);
        }

        const double liquidIn = rainIn + meltSnow + meltGlacier;
        const double evapM = std::min(st.moisture[i] * 0.38, st.etFlux[i] / 12.0);
        const double sat = std::clamp(st.moisture[i], 0.0, 1.0);
        const double runoffRatio = std::clamp(0.06 + 0.68 * std::pow(sat, 1.6), 0.04, 0.85);
        const double fastRunoffM = liquidIn * runoffRatio;
        const double infilM = liquidIn - fastRunoffM;

        const double rawMoist = st.moisture[i] + (infilM - evapM) * 2.2;
        const double excessSoilM = std::max(0.0, rawMoist - 1.0) / 2.2;
        st.moisture[i] = std::clamp(rawMoist, 0.02, 1.0);

        const double deepRecharge = (0.18 + 0.20 * sat) * infilM + excessSoilM;
        const double gwEvapLoss = (st.moisture[i] < 0.35 && st.temp[i] > 12.0) ? (0.04 + 0.06 * drySeason) * st.groundwater[i] : 0.0;
        st.groundwater[i] = std::clamp(st.groundwater[i] + deepRecharge - gwEvapLoss, 0.0, 6.0);
        constexpr double kBaseflowPerMonth = 0.14;
        double baseflowM = kBaseflowPerMonth * st.groundwater[i];
        if (st.moisture[i] < 0.22 && st.temp[i] > 14.0)
          baseflowM *= 0.20;
        st.groundwater[i] = std::max(0.0, st.groundwater[i] - baseflowM);

        const double baseflowM3S = baseflowM * st.area[i] / kSecondsPerMonth;
        st.baseflow[i] = baseflowM3S;
        qLocal[i] = (fastRunoffM + baseflowM) * st.area[i] / kSecondsPerMonth;
        st.peakMoist[i] = std::max(st.peakMoist[i], st.moisture[i]);
      }

      // Step 5: Acyclic upstream-to-downstream drainage routing with ephemeral channel losses and dynamic lakes.
      std::vector<double> qRouted = qLocal;
      for (int i : st.drainageOrder)
      {
        const auto& cs = st.surface->cells[i];
        if (cs.waterDepthMeters > 0.0)
          continue;

        double flow = qRouted[i];
        // Dry-channel alluvial infiltration produces intermittent/ephemeral streams in semi-arid warm months.
        if (st.moisture[i] < 0.50 && st.temp[i] > 12.0 && flow > 0.0)
        {
          const double aridity = (0.50 - st.moisture[i]) / 0.50;
          const double txCapM3S = (0.04 + 0.12 * aridity) * st.area[i] / kSecondsPerMonth;
          const double lossM3S = std::min(flow, txCapM3S);
          flow -= lossM3S;
          st.groundwater[i] = std::min(6.0, st.groundwater[i] + 0.5 * lossM3S * kSecondsPerMonth / std::max(1.0, st.area[i]));
        }

        // Dynamic depression & seasonal playa/floodplain lake storage buffer.
        const bool isPlaya = cs.elevationMeters < 550.0 && st.biosphere->cells[i].meanPrecipMYr < 1.35 && st.peakMoist[i] > 0.35;
        const bool hasDepression = cs.lakeDepthMeters > 0.0 || cs.downstreamCell < 0 || isPlaya;
        if (hasDepression || st.lakeDepth[i] > 0.005)
        {
          const double lakeArea = st.area[i] * (cs.lakeDepthMeters > 0.0 ? 0.24 : 0.08);
          const double openEvapMYr = std::max(0.25, 0.85 * std::exp(0.052 * std::clamp(st.temp[i], -10.0, 42.0)));
          const double inflowM = (cs.lakeDepthMeters > 0.0 ? flow : 0.18 * flow) * kSecondsPerMonth / std::max(1.0, lakeArea);
          st.lakeDepth[i] = std::max(0.0, st.lakeDepth[i] + inflowM + st.precip[i] / 12.0 - openEvapMYr / 12.0);
          const double sillCap = cs.lakeDepthMeters > 0.0 ? cs.lakeDepthMeters : 1.0;
          if (st.lakeDepth[i] > sillCap)
          {
            const double spillM = st.lakeDepth[i] - sillCap;
            st.lakeDepth[i] = sillCap;
            flow = (cs.lakeDepthMeters > 0.0 ? 0.0 : 0.82 * flow) + spillM * lakeArea / kSecondsPerMonth;
          }
          else if (cs.lakeDepthMeters > 0.0 || cs.downstreamCell < 0)
          {
            flow = 0.0;
          }
          else
          {
            flow *= 0.82;
          }
        }

        st.runoff[i] = flow;
        st.peakRunoff[i] = std::max(st.peakRunoff[i], flow);
        if (cs.downstreamCell >= 0)
          qRouted[cs.downstreamCell] += flow;

        if (st.month == st.monthsTotal - 1 && (qLocal[i] > 5.0e3 || (cs.lakeDepthMeters > 0.0 && st.lakeDepth[i] > cs.lakeDepthMeters * 0.9)) && st.events.size() < 64)
          st.events.push_back({ st.month, i, EquilibriumEventType::FloodPeak, "Peak snowmelt & monsoon catchment runoff" });
      }
    },
  });

  graph.Register({
    "biome_harvest",
    { "thermal_hydrology" },
    { "temp", "moisture", "surface", "biosphere" },
    { "harvest", "npp" },
    true,
    {},
    [](EquilibriumState& st, double)
    {
      const int n = st.grid->Size();
      for (int i = 0; i < n; ++i)
      {
        if (st.surface->cells[i].waterDepthMeters > 0.0)
        {
          st.harvest[i] = 0.0;
          continue;
        }
        const auto& bio = st.biosphere->cells[i];
        const double h = std::max(0.0, bio.nppKgCM2Yr * st.moisture[i] * (st.temp[i] > 2.0 ? 1.0 : 0.05));
        st.harvest[i] = h;
        st.harvestSum[i] += h;
        st.nppTotal += st.area[i] * h;
      }
    },
  });

  graph.Register({
    "economic_balance",
    { "biome_harvest" },
    { "temp", "precip", "moisture", "harvest", "civilization" },
    { "monthly", "economy" },
    true,
    {},
    [](EquilibriumState& st, double)
    {
      const int n = st.grid->Size();
      for (int i = 0; i < n; ++i)
      {
        st.tempArea += st.area[i] * st.temp[i];
        st.precipArea += st.area[i] * st.precip[i];
        st.moistArea += st.area[i] * st.moisture[i];
        if (st.surface->cells[i].waterDepthMeters == 0.0)
        {
          st.landMoistArea += st.area[i] * st.moisture[i];
          if (st.civilization->ownerFaction[i] >= 0)
          {
            st.supplyTotal += st.harvest[i] * 1.4 + 0.15 * st.civilization->mineralRichness[i];
            st.demandTotal += 0.38;
          }
        }
      }

      const double meanT = st.tempArea / st.totalArea;
      const double meanP = st.precipArea / st.totalArea;
      const double meanM = st.moistArea / st.totalArea;
      const double meanLandM = st.landAreaSum > 0.0 ? st.landMoistArea / st.landAreaSum : meanM;
      const double econBal = st.supplyTotal / std::max(1.0, st.demandTotal);
      const double drift = st.month == 0 ? 0.0 : meanT - st.prevMonthMeanT;
      st.prevMonthMeanT = meanT;
      st.econSum += econBal;
      st.monthly.push_back({ st.month, meanT, meanP, meanM, st.nppTotal, econBal, drift, meanLandM });

      if (st.month >= st.monthsTotal - 24 && st.month < st.monthsTotal - 12)
      {
        st.year9TempSum += meanT;
        ++st.year9Months;
      }
      else if (st.month >= st.monthsTotal - 12)
      {
        st.year10TempSum += meanT;
        ++st.year10Months;
      }

      if (st.month >= st.monthsTotal - 12)
      {
        const double phase = (2.0 * std::numbers::pi * static_cast<double>(st.seasonSlice)) / 12.0;
        const double obliqRad = InstantaneousObliquityRad(st.orbit);
        const double declRad = obliqRad * std::sin(phase);
        const double declDeg = declRad * (180.0 / std::numbers::pi);
        const double itczDeg = 0.55 * declDeg;
        const double itczRad = itczDeg * (std::numbers::pi / 180.0);

        SeasonalMonthFrame mf{};
        mf.monthOfYear = st.seasonSlice;
        mf.solarDeclinationDeg = declDeg;
        mf.orbitalRadiusAU = st.orbit.positionAU.norm();
        mf.orbitalAngleRad = std::atan2(st.orbit.positionAU.y(), st.orbit.positionAU.x());
        mf.moonPhaseRad = st.orbit.moonPhaseRad;
        mf.tidalFactor = st.tideFactor;
        mf.itczShiftDeg = itczDeg;
        mf.meanTempC = meanT;
        mf.meanPrecipMYr = meanP;
        mf.meanSoilMoisture = meanM;
        mf.meanLandSoilMoisture = meanLandM;
        mf.globalNpp = st.nppTotal;
        mf.economicBalance = econBal;
        mf.tempC = st.temp;
        mf.precipMYr = st.precip;
        mf.soilMoisture = st.moisture;
        mf.runoffM3S = st.runoff;
        mf.harvest = st.harvest;
        mf.surfacePressureHPa = st.surfacePressure;
        mf.snowDepthM = st.snowDepth;
        mf.snowlineElevM = st.snowlineElev;
        mf.groundwaterM = st.groundwater;
        mf.baseflowM3S = st.baseflow;
        mf.lakeDepthM = st.lakeDepth;
        mf.verticalWindMS.resize(n);
        mf.windScale.resize(n);
        mf.oceanCurrentScale.resize(n);
        mf.windEastMS.resize(n, 0.0);
        mf.windNorthMS.resize(n, 0.0);
        mf.oceanEastMS.resize(n, 0.0);
        mf.oceanNorthMS.resize(n, 0.0);

        double wArea = 0.0;
        for (int i = 0; i < n; ++i)
        {
          const auto& cs = st.surface->cells[i];
          if (cs.waterDepthMeters == 0.0)
            mf.globalRunoffM3S += st.runoff[i];
          const double latEff = std::clamp(st.lat[i] - itczRad, -0.5 * std::numbers::pi, 0.5 * std::numbers::pi);
          const double omega = 0.014 * std::cos(3.0 * latEff) * std::cos(latEff);
          mf.verticalWindMS[i] = omega;
          wArea += st.area[i] * omega;

          const Math::TangentFrame frame = Math::LocalFrame(st.grid->Center(i));
          mf.windEastMS[i] = st.windMS[i].dot(frame.east);
          mf.windNorthMS[i] = st.windMS[i].dot(frame.north);
          const double baseSpd = std::max(0.5, cs.surfaceWindMS.norm());
          mf.windScale[i] = std::clamp(st.windMS[i].norm() / baseSpd, 0.25, 2.5);

          if (cs.waterDepthMeters > 0.0)
          {
            mf.oceanEastMS[i] = st.oceanMS[i].dot(frame.east);
            mf.oceanNorthMS[i] = st.oceanMS[i].dot(frame.north);
            const double ocBase = std::max(0.05, cs.oceanCurrentMS.norm());
            mf.oceanCurrentScale[i] = std::clamp(st.oceanMS[i].norm() / ocBase, 0.25, 2.5);
          }
          else
          {
            mf.oceanCurrentScale[i] = 1.0;
          }
        }
        const double wBias = st.totalArea > 0.0 ? wArea / st.totalArea : 0.0;
        for (int i = 0; i < n; ++i)
          mf.verticalWindMS[i] -= wBias;
        st.finalYear.push_back(std::move(mf));
      }
    },
  });

  graph.Register({
    "event_rules",
    { "economic_balance" },
    { "monthly", "moisture", "custom_metrics" },
    { "temp", "custom_events", "custom_metrics" },
    true,
    {},
    [](EquilibriumState& st, double)
    {
      if (!st.eventCatalog || st.monthly.empty() || st.temp.empty())
        return;
      const auto& cur = st.monthly.back();
      MapConditionContext ctx;
      ctx.metrics = st.customMetrics;
      ctx.metrics["mean_temp_c"] = cur.meanTempC;
      ctx.metrics["mean_precip_m_yr"] = cur.meanPrecipMYr;
      ctx.metrics["mean_soil_moisture"] = cur.meanSoilMoisture;
      ctx.metrics["mean_land_soil_moisture"] = cur.meanLandSoilMoisture;
      ctx.metrics["economic_balance"] = cur.economicBalance;
      ctx.metrics["month"] = static_cast<double>(st.month);

      const int targetCell = (st.month * 37) % static_cast<int>(st.temp.size());
      const double roll = 0.5 * (1.0 + std::sin(static_cast<double>(st.month) * 1.7 + st.tideFactor));
      for (auto& fe : EvaluateEventRules(*st.eventCatalog, "equilibrium", static_cast<double>(st.month), st.month, targetCell, -1, ctx.View(), st.ruleCooldowns, roll))
      {
        for (const auto& r : st.eventCatalog->rules)
        {
          if (r.id == fe.ruleId)
          {
            if (r.effect.tempDeltaC != 0.0)
              st.temp[static_cast<size_t>(targetCell)] += r.effect.tempDeltaC;
            if (!r.effect.customMetricKey.empty())
              st.customMetrics[r.effect.customMetricKey] += r.effect.customMetricDelta;
            break;
          }
        }
        st.customEvents.push_back(std::move(fe));
      }
    },
  });

  graph.Validate();
  return graph;
}

CouplingTable RunEquilibriumWindow(const Math::SurfaceGrid& grid,
                                   const PlanetarySurface& surface,
                                   const BiosphereResult& biosphere,
                                   const CivState& civilization,
                                   OrbitalState orbit0,
                                   double radiusMeters,
                                   int months,
                                   const MechanismGraph<EquilibriumState>& pipeline,
                                   const EventCatalog* eventCatalog)
{
  const int n = grid.Size();
  if (static_cast<int>(surface.cells.size()) != n || static_cast<int>(biosphere.cells.size()) != n || static_cast<int>(civilization.ownerFaction.size()) != n)
    throw std::invalid_argument("Cell count mismatch in RunEquilibriumWindow");
  if (months < 12)
    throw std::invalid_argument("Equilibrium window requires at least 12 months");
  orbit0.Validate();
  pipeline.Validate();
  if (eventCatalog)
    eventCatalog->Validate();

  EquilibriumState st{};
  st.monthsTotal = months;
  st.radiusMeters = radiusMeters;
  st.orbit = orbit0;
  st.grid = &grid;
  st.surface = &surface;
  st.biosphere = &biosphere;
  st.civilization = &civilization;
  st.eventCatalog = eventCatalog;
  st.area.resize(n);
  st.lat.resize(n);
  st.lon.resize(n);
  st.temp.resize(n);
  st.minT.assign(n, 1e9);
  st.maxT.assign(n, -1e9);
  st.moisture.assign(n, 0.0);
  st.precip.assign(n, 0.0);
  st.runoff.assign(n, 0.0);
  st.peakMoist.assign(n, 0.0);
  st.peakRunoff.assign(n, 0.0);
  st.harvest.assign(n, 0.0);
  st.harvestSum.assign(n, 0.0);
  st.lapseRateCM.assign(n, 0.0065);
  st.surfacePressure.assign(n, 1013.25);
  st.seaLevelPressure.assign(n, 1013.25);
  st.snowDepth.assign(n, 0.0);
  st.glacierDepth.assign(n, 0.0);
  st.snowlineElev.assign(n, 0.0);
  st.groundwater.assign(n, 0.0);
  st.baseflow.assign(n, 0.0);
  st.lakeDepth.assign(n, 0.0);
  st.etFlux.assign(n, 0.0);
  st.windMS.resize(n, Vec::Zero());
  st.oceanMS.resize(n, Vec::Zero());
  st.monthly.reserve(months);

  for (int i = 0; i < n; ++i)
  {
    const Vec c = grid.Center(i);
    st.area[i] = grid.CellArea(i, radiusMeters);
    st.totalArea += st.area[i];
    if (surface.cells[i].waterDepthMeters == 0.0)
    {
      st.landAreaSum += st.area[i];
      st.glacierDepth[i] = std::min(15.0, 0.08 * surface.cells[i].iceThicknessMeters);
      st.groundwater[i] = std::clamp(0.45 * biosphere.cells[i].meanPrecipMYr, 0.05, 2.0);
      st.lakeDepth[i] = surface.cells[i].lakeDepthMeters;
    }
    st.lat[i] = std::asin(std::clamp(c.z(), -1.0, 1.0));
    st.lon[i] = std::atan2(c.y(), c.x());
    st.temp[i] = biosphere.cells[i].meanTempC;
    st.moisture[i] = surface.cells[i].waterDepthMeters > 0.0 ? 1.0 : std::clamp(0.45 * biosphere.cells[i].meanPrecipMYr, 0.05, 0.95);
    st.surfacePressure[i] = surface.cells[i].surfacePressureHPa;
    st.windMS[i] = surface.cells[i].surfaceWindMS;
    st.oceanMS[i] = surface.cells[i].oceanCurrentMS;
  }

  // Topological sort of acyclic drainage network from headwaters to ocean outlets.
  {
    std::vector<int> inDeg(n, 0);
    for (int i = 0; i < n; ++i)
    {
      const int ds = surface.cells[i].downstreamCell;
      if (ds >= 0 && ds < n && surface.cells[i].waterDepthMeters == 0.0)
        ++inDeg[ds];
    }
    std::vector<int> q;
    q.reserve(n);
    for (int i = 0; i < n; ++i)
      if (inDeg[i] == 0)
        q.push_back(i);
    st.drainageOrder.reserve(n);
    for (size_t head = 0; head < q.size(); ++head)
    {
      const int u = q[head];
      st.drainageOrder.push_back(u);
      const int ds = surface.cells[u].downstreamCell;
      if (ds >= 0 && ds < n && surface.cells[u].waterDepthMeters == 0.0 && --inDeg[ds] == 0)
        q.push_back(ds);
    }
    if (static_cast<int>(st.drainageOrder.size()) < n)
    {
      std::vector<bool> seen(n, false);
      for (int u : st.drainageOrder)
        seen[u] = true;
      for (int i = 0; i < n; ++i)
        if (!seen[i])
          st.drainageOrder.push_back(i);
    }
  }

  st.circulation = BuildCirculationCache(st);

  for (int m = 0; m < months; ++m)
  {
    st.month = m;
    st.seasonSlice = m % 12;
    pipeline.Execute(st, 1.0 / 12.0);
  }

  CouplingTable table{};
  table.monthsSimulated = months;
  table.monthly = std::move(st.monthly);
  table.events = std::move(st.events);
  table.customEvents = std::move(st.customEvents);
  table.finalYear = std::move(st.finalYear);
  table.meanEconomicBalance = st.econSum / static_cast<double>(months);
  if (st.year9Months > 0 && st.year10Months > 0)
    table.maxYearToYearTempDriftC = std::abs(st.year10TempSum / st.year10Months - st.year9TempSum / st.year9Months);
  table.isBoundedStable = std::isfinite(table.maxYearToYearTempDriftC) && table.maxYearToYearTempDriftC < 0.75 && std::isfinite(table.meanEconomicBalance);

  table.cells.reserve(n);
  for (int i = 0; i < n; ++i)
    table.cells.push_back({ i, biosphere.cells[i].meanTempC, std::max(0.0, st.maxT[i] - st.minT[i]), st.peakMoist[i], st.peakRunoff[i], st.harvestSum[i] / (months / 12.0) });
  return table;
}

CouplingTable RunEquilibriumWindow(const Math::SurfaceGrid& grid,
                                   const PlanetarySurface& surface,
                                   const BiosphereResult& biosphere,
                                   const CivState& civilization,
                                   OrbitalState orbit0,
                                   double radiusMeters,
                                   int months)
{
  return RunEquilibriumWindow(grid, surface, biosphere, civilization, orbit0, radiusMeters, months, DefaultEquilibriumPipeline());
}
} // namespace Derivia::Geo
