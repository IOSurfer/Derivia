#include "Hydrogeology.hpp"
#include <Eigen/Sparse>
#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>
#include <random>
#include <stdexcept>

namespace Derivia::Geo
{
namespace
{
constexpr double kSecondsPerYr = 31557600.0;
constexpr double kWaterDensity = 1000.0;
constexpr double kGravity = 9.81;
constexpr double kWaterViscosity = 1.0e-3;
constexpr double kCalciteDensity = 2710.0;
constexpr double kAquiferThicknessM = 100.0;

double KozenyCarman(double porosity, double grainDiameter)
{
  const double denom = 1.0 - porosity;
  return (grainDiameter * grainDiameter / 180.0) * (porosity * porosity * porosity) / (denom * denom);
}

struct EdgeLink
{
  int a, b;
  double widthMeters, distMeters;
};
} // namespace

void HydrogeologyParameters::Validate() const
{
  if (steps < 0 || steps > 10000)
    throw std::invalid_argument("hydro_steps");
  if (!std::isfinite(dtYr) || dtYr <= 0.0 || dtYr > 1.0e6)
    throw std::invalid_argument("hydro_dt_yr");
  if (!std::isfinite(initialPorosity) || initialPorosity <= 0.005 || initialPorosity >= 0.65)
    throw std::invalid_argument("initial_porosity");
  if (!std::isfinite(grainDiameterMeters) || grainDiameterMeters <= 0.0 || grainDiameterMeters > 1.0)
    throw std::invalid_argument("grain_diameter_m");
  if (!std::isfinite(dissolutionRateS) || dissolutionRateS < 0.0 || dissolutionRateS > 1.0)
    throw std::invalid_argument("dissolution_rate_s");
  if (!std::isfinite(equilibriumConcKgM3) || equilibriumConcKgM3 <= 0.0 || equilibriumConcKgM3 > 100.0)
    throw std::invalid_argument("equilibrium_conc_kg_m3");
  if (!std::isfinite(rechargeMetersYr) || rechargeMetersYr < 0.0 || rechargeMetersYr > 100.0)
    throw std::invalid_argument("recharge_m_yr");
  if (!std::isfinite(carbonateFraction) || carbonateFraction < 0.0 || carbonateFraction > 1.0)
    throw std::invalid_argument("carbonate_fraction");
  if (!std::isfinite(perturbationAmplitude) || perturbationAmplitude < 0.0 || perturbationAmplitude >= 0.9)
    throw std::invalid_argument("perturbation_amplitude");
}

LocalAquifer EvolveAquifer(const LocalChunk& chunk, const HydrogeologyParameters& params)
{
  params.Validate();
  if (chunk.resolution < 1 || chunk.subcells.empty())
    throw std::invalid_argument("Invalid chunk for hydrogeology");

  const size_t n = chunk.subcells.size();
  const int res = chunk.resolution;
  std::vector<int> grid(static_cast<size_t>(res) * res, -1);
  for (size_t q = 0; q < n; ++q)
  {
    const auto& s = chunk.subcells[q];
    if (!std::isfinite(s.areaM2) || !(s.areaM2 > 0.0) || s.eastIndex < 0 || s.eastIndex >= res || s.northIndex < 0 || s.northIndex >= res)
      throw std::invalid_argument("Invalid subcell layout");
    grid[static_cast<size_t>(s.northIndex) * res + s.eastIndex] = static_cast<int>(q);
  }

  std::vector<EdgeLink> edges;
  std::vector<std::vector<int>> adj(n);
  for (size_t q = 0; q < n; ++q)
  {
    const auto& s = chunk.subcells[q];
    for (auto [de, dn] : { std::pair{ 1, 0 }, std::pair{ 0, 1 } })
    {
      const int ne = s.eastIndex + de;
      const int nn = s.northIndex + dn;
      if (ne < 0 || ne >= res || nn < 0 || nn >= res)
        continue;
      const int other = grid[static_cast<size_t>(nn) * res + ne];
      if (other < 0)
        continue;
      const double dist = std::hypot(s.eastMeters - chunk.subcells[other].eastMeters, s.northMeters - chunk.subcells[other].northMeters);
      if (!(dist > 0.0))
        continue;
      const double width = 0.5 * (std::sqrt(s.areaM2) + std::sqrt(chunk.subcells[other].areaM2));
      edges.push_back({ static_cast<int>(q), other, width, dist });
      adj[q].push_back(other);
      adj[other].push_back(static_cast<int>(q));
    }
  }

  // Pin lowest-elevation cell in every connected 4-neighbor component so SPD factorization stays well-posed.
  std::vector<bool> dirichlet(n, false);
  std::vector<bool> visited(n, false);
  for (size_t start = 0; start < n; ++start)
  {
    if (visited[start])
      continue;
    std::queue<size_t> bfs;
    bfs.push(start);
    visited[start] = true;
    size_t minIdx = start;
    while (!bfs.empty())
    {
      const size_t u = bfs.front();
      bfs.pop();
      if (chunk.subcells[u].surfaceMeters < chunk.subcells[minIdx].surfaceMeters)
        minIdx = u;
      for (int nb : adj[u])
      {
        if (!visited[nb])
        {
          visited[nb] = true;
          bfs.push(static_cast<size_t>(nb));
        }
      }
    }
    dirichlet[minIdx] = true;
  }

  std::mt19937 rng(params.seed ^ 0x3c6ef372u);
  std::vector<double> phi0(n), phi(n), perm0(n), perm(n), conc(n, 0.0), dissolvedKg(n, 0.0), travertine(n, 0.0);
  std::vector<double> head(n, 0.0), speed(n, 0.0);
  for (size_t q = 0; q < n; ++q)
  {
    head[q] = chunk.subcells[q].surfaceMeters;
    const double jitter = (rng() / 4294967296.0) * 2.0 - 1.0;
    phi0[q] = std::clamp(params.initialPorosity * (1.0 + params.perturbationAmplitude * jitter), 0.01, 0.65);
    phi[q] = phi0[q];
    perm0[q] = KozenyCarman(phi0[q], params.grainDiameterMeters);
    perm[q] = perm0[q];
  }

  const double dtS = params.dtYr * kSecondsPerYr;
  double totalDissolvedKg = 0.0;

  for (int step = 0; step < params.steps; ++step)
  {
    for (size_t q = 0; q < n; ++q)
      perm[q] = KozenyCarman(phi[q], params.grainDiameterMeters);

    std::vector<double> conductance(edges.size(), 0.0);
    std::vector<Eigen::Triplet<double>> triplets;
    triplets.reserve(n + 2 * edges.size());
    std::vector<double> diag(n, 0.0);
    Eigen::VectorXd rhs = Eigen::VectorXd::Zero(static_cast<Eigen::Index>(n));

    for (size_t q = 0; q < n; ++q)
    {
      if (dirichlet[q])
      {
        diag[q] = 1.0;
        rhs[static_cast<Eigen::Index>(q)] = chunk.subcells[q].surfaceMeters;
      }
      else
      {
        rhs[static_cast<Eigen::Index>(q)] = chunk.subcells[q].areaM2 * (params.rechargeMetersYr / kSecondsPerYr);
      }
    }

    for (size_t e = 0; e < edges.size(); ++e)
    {
      const auto& edge = edges[e];
      const double Ka = perm[edge.a] * kWaterDensity * kGravity / kWaterViscosity;
      const double Kb = perm[edge.b] * kWaterDensity * kGravity / kWaterViscosity;
      const double harmK = (Ka + Kb > 0.0) ? (2.0 * Ka * Kb / (Ka + Kb)) : 0.0;
      const double tEdge = harmK * kAquiferThicknessM * edge.widthMeters / edge.distMeters;
      conductance[e] = tEdge;

      if (!dirichlet[edge.a] && !dirichlet[edge.b])
      {
        diag[edge.a] += tEdge;
        diag[edge.b] += tEdge;
        triplets.emplace_back(edge.a, edge.b, -tEdge);
        triplets.emplace_back(edge.b, edge.a, -tEdge);
      }
      else if (!dirichlet[edge.a] && dirichlet[edge.b])
      {
        diag[edge.a] += tEdge;
        rhs[edge.a] += tEdge * chunk.subcells[edge.b].surfaceMeters;
      }
      else if (dirichlet[edge.a] && !dirichlet[edge.b])
      {
        diag[edge.b] += tEdge;
        rhs[edge.b] += tEdge * chunk.subcells[edge.a].surfaceMeters;
      }
    }
    for (size_t q = 0; q < n; ++q)
      triplets.emplace_back(static_cast<int>(q), static_cast<int>(q), diag[q]);

    Eigen::SparseMatrix<double> mat(static_cast<Eigen::Index>(n), static_cast<Eigen::Index>(n));
    mat.setFromTriplets(triplets.begin(), triplets.end());
    Eigen::SimplicialLDLT<Eigen::SparseMatrix<double>> solver(mat);
    if (solver.info() != Eigen::Success)
      throw std::runtime_error("Darcy matrix factorization failed");
    const Eigen::VectorXd solvedHead = solver.solve(rhs);
    if (solver.info() != Eigen::Success || !solvedHead.allFinite())
      throw std::runtime_error("Darcy linear solve failed");
    for (size_t q = 0; q < n; ++q)
      head[q] = solvedHead[static_cast<Eigen::Index>(q)];

    std::vector<double> inflowVol(n, 0.0), inflowMass(n, 0.0), throughputVol(n, 0.0);
    for (size_t q = 0; q < n; ++q)
      if (!dirichlet[q])
        inflowVol[q] = chunk.subcells[q].areaM2 * (params.rechargeMetersYr / kSecondsPerYr);

    for (size_t e = 0; e < edges.size(); ++e)
    {
      const auto& edge = edges[e];
      const double qEdge = conductance[e] * (head[edge.a] - head[edge.b]); // m^3 / s from a to b
      if (qEdge > 0.0)
      {
        inflowVol[edge.b] += qEdge;
        inflowMass[edge.b] += qEdge * conc[edge.a];
        throughputVol[edge.a] += qEdge;
        throughputVol[edge.b] += qEdge;
      }
      else if (qEdge < 0.0)
      {
        const double absQ = -qEdge;
        inflowVol[edge.a] += absQ;
        inflowMass[edge.a] += absQ * conc[edge.b];
        throughputVol[edge.a] += absQ;
        throughputVol[edge.b] += absQ;
      }
    }

    for (size_t q = 0; q < n; ++q)
    {
      const double crossSection = std::sqrt(chunk.subcells[q].areaM2) * kAquiferThicknessM;
      speed[q] = crossSection > 0.0 ? (0.5 * throughputVol[q] / crossSection) : 0.0;
      const double cIn = inflowVol[q] > 0.0 ? std::clamp(inflowMass[q] / inflowVol[q], 0.0, params.equilibriumConcKgM3) : 0.0;
      const double deficit = std::max(0.0, params.equilibriumConcKgM3 - cIn);
      const double flowRatio = (speed[q] > 0.0 || !dirichlet[q]) ? (1.0 + 1.0e5 * speed[q]) : 0.0;
      const double dPhiRaw = (params.dissolutionRateS / kCalciteDensity) * deficit * params.carbonateFraction * flowRatio * dtS;
      const double rockVol = chunk.subcells[q].areaM2 * kAquiferThicknessM;
      const double nextPhi = std::min(0.70, phi[q] + dPhiRaw);
      const double actualDPhi = std::max(0.0, nextPhi - phi[q]);
      phi[q] = nextPhi;

      const double dMass = actualDPhi * rockVol * kCalciteDensity;
      dissolvedKg[q] += dMass;
      totalDissolvedKg += dMass;
      conc[q] = std::min(params.equilibriumConcKgM3, cIn + (inflowVol[q] > 0.0 ? dMass / (inflowVol[q] * dtS + rockVol * phi[q]) : 0.0));
      if (dirichlet[q] && inflowVol[q] > 0.0 && conc[q] > 0.0)
      {
        const double precipMass = 0.25 * conc[q] * inflowVol[q] * dtS * params.carbonateFraction;
        travertine[q] += precipMass / (chunk.subcells[q].areaM2 * kCalciteDensity);
      }
    }
  }

  LocalAquifer result{ chunk.cell, chunk.resolution, params.steps * params.dtYr, totalDissolvedKg, 1.0, 0, std::vector<SubcellAquifer>(n) };
  for (size_t q = 0; q < n; ++q)
  {
    perm[q] = KozenyCarman(phi[q], params.grainDiameterMeters);
    const double gain = perm[q] / perm0[q];
    const bool breakthrough = gain >= 5.0;
    result.maxPermeabilityGain = std::max(result.maxPermeabilityGain, gain);
    if (breakthrough)
      ++result.breakthroughCount;
    result.subcells[q] = { head[q], phi[q], perm[q], speed[q], conc[q], dissolvedKg[q], travertine[q], breakthrough };
  }
  return result;
}
} // namespace Derivia::Geo
