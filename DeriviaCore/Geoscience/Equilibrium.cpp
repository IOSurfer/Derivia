#include "Equilibrium.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace Derivia::Geo
{
CouplingTable RunEquilibriumWindow(const Math::SurfaceGrid& grid,
                                   const PlanetarySurface& surface,
                                   const BiosphereResult& biosphere,
                                   const CivState& civilization,
                                   OrbitalState orbit0,
                                   double radiusMeters,
                                   int months)
{
  const int n = grid.Size();
  if (static_cast<int>(surface.cells.size()) != n || static_cast<int>(biosphere.cells.size()) != n || static_cast<int>(civilization.ownerFaction.size()) != n)
    throw std::invalid_argument("Cell count mismatch in RunEquilibriumWindow");
  if (months < 12)
    throw std::invalid_argument("Equilibrium window requires at least 12 months");
  orbit0.Validate();

  std::vector<double> area(n), lat(n), temp(n), minT(n, 1e9), maxT(n, -1e9), moisture(n, 0.0), peakMoist(n, 0.0), peakRunoff(n, 0.0), harvestSum(n, 0.0);
  double totalArea = 0.0;
  for (int i = 0; i < n; ++i)
  {
    area[i] = grid.CellArea(i, radiusMeters);
    totalArea += area[i];
    lat[i] = std::asin(std::clamp(grid.Center(i).z(), -1.0, 1.0));
    temp[i] = biosphere.cells[i].meanTempC;
    moisture[i] = surface.cells[i].waterDepthMeters > 0.0 ? 1.0 : std::clamp(0.45 * biosphere.cells[i].meanPrecipMYr, 0.05, 0.95);
  }

  CouplingTable table{};
  table.monthsSimulated = months;
  table.monthly.reserve(months);

  OrbitalState orb = orbit0;
  double prevMonthMeanT = 0.0;
  double year9TempSum = 0.0, year10TempSum = 0.0;
  int year9Months = 0, year10Months = 0;
  double econSum = 0.0;

  for (int m = 0; m < months; ++m)
  {
    const int seasonSlice = m % 12;
    orb = IntegrateOrbit(orb, 1.0 / 12.0, 2);
    const double tide = TidalForcingFactor(orb);

    double tempArea = 0.0, precipArea = 0.0, moistArea = 0.0, nppTotal = 0.0;
    double supplyTotal = 0.0, demandTotal = 0.0;

    for (int i = 0; i < n; ++i)
    {
      const auto& cs = surface.cells[i];
      const auto& bio = biosphere.cells[i];
      const bool isOcean = cs.waterDepthMeters > 0.0;
      const double ins = SeasonalInsolation(lat[i], seasonSlice, 12, orb);
      const double eqShift = (ins - 340.0) * (isOcean ? 0.012 : 0.032);
      const double targetT = bio.meanTempC + eqShift;
      // High oceanic thermal inertia damps seasonal swings relative to continents.
      const double relaxT = isOcean ? 0.14 : 0.42;
      temp[i] += relaxT * (targetT - temp[i]);

      minT[i] = std::min(minT[i], temp[i]);
      maxT[i] = std::max(maxT[i], temp[i]);

      const double seasonMonsoon = 1.0 + 0.25 * std::sin((2.0 * std::numbers::pi * seasonSlice) / 12.0 + (lat[i] >= 0.0 ? -1.2 : 1.9));
      const double precipRate = std::max(0.0, bio.meanPrecipMYr * std::clamp(seasonMonsoon, 0.55, 1.45) * (isOcean ? tide * 0.95 : 1.0));
      const double evapRate = 0.35 * std::max(0.1, std::exp(0.04 * std::clamp(temp[i], -20.0, 40.0)) * 0.5);

      if (!isOcean)
      {
        const double rawMoist = moisture[i] + (precipRate - evapRate * moisture[i]) / 12.0;
        const double excessRunoff = std::max(0.0, rawMoist - 1.0);
        moisture[i] = std::clamp(rawMoist, 0.02, 1.0);
        const double monthlyRunoff = cs.dischargeM3S * seasonMonsoon + excessRunoff * area[i] / 2.6e6;
        peakMoist[i] = std::max(peakMoist[i], moisture[i]);
        peakRunoff[i] = std::max(peakRunoff[i], monthlyRunoff);

        const double harvest = std::max(0.0, bio.nppKgCM2Yr * moisture[i] * (temp[i] > 2.0 ? 1.0 : 0.05));
        harvestSum[i] += harvest;
        nppTotal += area[i] * harvest;
        if (civilization.ownerFaction[i] >= 0)
        {
          supplyTotal += harvest * 1.4 + 0.15 * civilization.mineralRichness[i];
          demandTotal += 0.38;
        }
        if (m == months - 1 && excessRunoff > 0.08 && table.events.size() < 64)
          table.events.push_back({ m, i, EquilibriumEventType::FloodPeak, "Peak monsoon catchment runoff" });
      }
      else
      {
        moisture[i] = 1.0;
        peakMoist[i] = 1.0;
      }

      tempArea += area[i] * temp[i];
      precipArea += area[i] * precipRate;
      moistArea += area[i] * moisture[i];
    }

    const double meanT = tempArea / totalArea;
    const double meanP = precipArea / totalArea;
    const double meanM = moistArea / totalArea;
    const double econBal = supplyTotal / std::max(1.0, demandTotal);
    const double drift = m == 0 ? 0.0 : meanT - prevMonthMeanT;
    prevMonthMeanT = meanT;
    econSum += econBal;

    table.monthly.push_back({ m, meanT, meanP, meanM, nppTotal, econBal, drift });

    if (m >= months - 24 && m < months - 12)
    {
      year9TempSum += meanT;
      ++year9Months;
    }
    else if (m >= months - 12)
    {
      year10TempSum += meanT;
      ++year10Months;
    }
  }

  table.meanEconomicBalance = econSum / static_cast<double>(months);
  if (year9Months > 0 && year10Months > 0)
    table.maxYearToYearTempDriftC = std::abs(year10TempSum / year10Months - year9TempSum / year9Months);
  table.isBoundedStable = std::isfinite(table.maxYearToYearTempDriftC) && table.maxYearToYearTempDriftC < 0.75 && std::isfinite(table.meanEconomicBalance);

  table.cells.reserve(n);
  for (int i = 0; i < n; ++i)
  {
    table.cells.push_back({ i, biosphere.cells[i].meanTempC, std::max(0.0, maxT[i] - minT[i]), peakMoist[i], peakRunoff[i], harvestSum[i] / (months / 12.0) });
  }
  return table;
}
} // namespace Derivia::Geo
