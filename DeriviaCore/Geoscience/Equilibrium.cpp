#include "Equilibrium.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace Derivia::Geo
{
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
    { "temp", "precip", "moisture", "runoff", "events" },
    true,
    {},
    [](EquilibriumState& st, double)
    {
      const int n = st.grid->Size();
      for (int i = 0; i < n; ++i)
      {
        const auto& cs = st.surface->cells[i];
        const auto& bio = st.biosphere->cells[i];
        const bool isOcean = cs.waterDepthMeters > 0.0;
        const double ins = SeasonalInsolation(st.lat[i], st.seasonSlice, 12, st.orbit);
        const double eqShift = (ins - 340.0) * (isOcean ? 0.012 : 0.032);
        const double targetT = bio.meanTempC + eqShift;
        // High oceanic thermal inertia damps seasonal swings relative to continents.
        const double relaxT = isOcean ? 0.14 : 0.42;
        st.temp[i] += relaxT * (targetT - st.temp[i]);
        st.minT[i] = std::min(st.minT[i], st.temp[i]);
        st.maxT[i] = std::max(st.maxT[i], st.temp[i]);

        const double seasonMonsoon = 1.0 + 0.25 * std::sin((2.0 * std::numbers::pi * st.seasonSlice) / 12.0 + (st.lat[i] >= 0.0 ? -1.2 : 1.9));
        const double precipRate = std::max(0.0, bio.meanPrecipMYr * std::clamp(seasonMonsoon, 0.55, 1.45) * (isOcean ? st.tideFactor * 0.95 : 1.0));
        st.precip[i] = precipRate;
        const double evapRate = 0.35 * std::max(0.1, std::exp(0.04 * std::clamp(st.temp[i], -20.0, 40.0)) * 0.5);

        if (!isOcean)
        {
          const double rawMoist = st.moisture[i] + (precipRate - evapRate * st.moisture[i]) / 12.0;
          const double excessRunoff = std::max(0.0, rawMoist - 1.0);
          st.moisture[i] = std::clamp(rawMoist, 0.02, 1.0);
          const double monthlyRunoff = cs.dischargeM3S * seasonMonsoon + excessRunoff * st.area[i] / 2.6e6;
          st.runoff[i] = monthlyRunoff;
          st.peakMoist[i] = std::max(st.peakMoist[i], st.moisture[i]);
          st.peakRunoff[i] = std::max(st.peakRunoff[i], monthlyRunoff);
          if (st.month == st.monthsTotal - 1 && excessRunoff > 0.08 && st.events.size() < 64)
            st.events.push_back({ st.month, i, EquilibriumEventType::FloodPeak, "Peak monsoon catchment runoff" });
        }
        else
        {
          st.moisture[i] = 1.0;
          st.runoff[i] = 0.0;
          st.peakMoist[i] = 1.0;
        }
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
        mf.verticalWindMS.resize(n);
        mf.windScale.resize(n);
        mf.oceanCurrentScale.resize(n);
        mf.windEastMS.resize(n, 0.0);
        mf.windNorthMS.resize(n, 0.0);
        mf.oceanEastMS.resize(n, 0.0);
        mf.oceanNorthMS.resize(n, 0.0);

        // Compute zonal-mean temperatures and land-sea thermal pressure anomaly for Matsuno-Gill monsoons.
        std::array<double, 18> binArea{}, binTemp{};
        for (int i = 0; i < n; ++i)
        {
          const int bin = std::clamp(static_cast<int>((st.lat[i] + 0.5 * std::numbers::pi) / std::numbers::pi * 18.0), 0, 17);
          binArea[bin] += st.area[i];
          binTemp[bin] += st.area[i] * st.temp[i];
        }
        std::vector<double> pAnom(n, 0.0);
        for (int i = 0; i < n; ++i)
        {
          const int bin = std::clamp(static_cast<int>((st.lat[i] + 0.5 * std::numbers::pi) / std::numbers::pi * 18.0), 0, 17);
          const double zMean = binArea[bin] > 0.0 ? binTemp[bin] / binArea[bin] : meanT;
          const double amp = st.surface->cells[i].waterDepthMeters == 0.0 ? 1.8 : 0.45;
          pAnom[i] = -amp * (st.temp[i] - zMean);
        }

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

          const Math::Vec cI = st.grid->Center(i);
          const Math::TangentFrame frame = Math::LocalFrame(cI);
          double xx = 0.0, xy = 0.0, yy = 0.0, bx = 0.0, by = 0.0;
          for (int nb : st.grid->Neighbors(i))
          {
            const Math::Vec dc = st.grid->Center(nb) - cI;
            const double dx = dc.dot(frame.east);
            const double dy = dc.dot(frame.north);
            const double d2 = dx * dx + dy * dy;
            if (!(d2 > 0.0))
              continue;
            const double w = 1.0 / d2;
            const double dP = pAnom[nb] - pAnom[i];
            xx += w * dx * dx;
            xy += w * dx * dy;
            yy += w * dy * dy;
            bx += w * dx * dP;
            by += w * dy * dP;
          }
          double gPx = 0.0, gPy = 0.0;
          const double det = xx * yy - xy * xy;
          if (det > 1e-18 * (xx + yy + 1.0))
          {
            gPx = (yy * bx - xy * by) / det;
            gPy = (xx * by - xy * bx) / det;
          }
          const double fSign = std::sin(st.lat[i]);
          const double mE = std::clamp(-0.55 * gPx + 0.35 * fSign * gPy, -6.5, 6.5);
          const double mN = std::clamp(-0.55 * gPy - 0.35 * fSign * gPx, -6.5, 6.5);

          const double baseE = cs.surfaceWindMS.dot(frame.east);
          const double baseN = cs.surfaceWindMS.dot(frame.north);
          const double uZonalShift = -8.0 * std::cos(3.0 * latEff) * std::cos(latEff);
          mf.windEastMS[i] = 0.65 * baseE + 0.35 * uZonalShift + mE;
          mf.windNorthMS[i] = 0.85 * baseN + mN;

          const double hemi = st.lat[i] >= 0.0 ? 1.0 : -1.0;
          const bool monsoonLand = cs.waterDepthMeters == 0.0 && std::abs(st.lat[i]) < 0.45;
          mf.windScale[i] =
            monsoonLand ? (1.0 + 0.55 * std::sin(phase) * hemi) * (std::sin(phase) * hemi < -0.5 ? -1.0 : 1.0) : std::clamp(1.0 + 0.25 * std::sin(phase) * hemi, 0.65, 1.45);

          const double ocScale = std::clamp(st.tideFactor * (1.0 + 0.22 * std::cos(phase - (hemi > 0.0 ? 0.0 : std::numbers::pi))), 0.65, 1.5);
          mf.oceanCurrentScale[i] = ocScale;
          if (cs.waterDepthMeters > 0.0)
          {
            const double obE = cs.oceanCurrentMS.dot(frame.east);
            const double obN = cs.oceanCurrentMS.dot(frame.north);
            const bool tropical = std::abs(st.lat[i]) < 0.42;
            const double tropRev = tropical ? std::cos(phase - 0.25 * std::numbers::pi) : 1.0;
            mf.oceanEastMS[i] = obE * ocScale * (tropical ? (0.45 + 0.55 * tropRev) : 1.0) + 0.03 * mE;
            mf.oceanNorthMS[i] = obN * ocScale * (tropical ? (0.45 + 0.55 * tropRev) : 1.0) + 0.03 * mN;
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
  st.monthly.reserve(months);

  for (int i = 0; i < n; ++i)
  {
    st.area[i] = grid.CellArea(i, radiusMeters);
    st.totalArea += st.area[i];
    if (surface.cells[i].waterDepthMeters == 0.0)
      st.landAreaSum += st.area[i];
    st.lat[i] = std::asin(std::clamp(grid.Center(i).z(), -1.0, 1.0));
    st.temp[i] = biosphere.cells[i].meanTempC;
    st.moisture[i] = surface.cells[i].waterDepthMeters > 0.0 ? 1.0 : std::clamp(0.45 * biosphere.cells[i].meanPrecipMYr, 0.05, 0.95);
  }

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
