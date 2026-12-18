#pragma once
#include "Civilization.hpp"
#include <string>
#include <vector>

namespace Derivia::Geo
{
enum class EquilibriumEventType
{
  Drought,
  FloodPeak,
  Heatwave,
  HarvestBoom,
  TradeShock
};

struct EquilibriumEvent
{
  int month = 0;
  int cell = 0;
  EquilibriumEventType type = EquilibriumEventType::HarvestBoom;
  std::string summary;
};

/// Global coupled atmosphere-water-ecology-economy diagnostics for one monthly step.
struct CouplingMonthlyRecord
{
  int month = 0;
  double meanTempC = 0.0;
  double meanPrecipMYr = 0.0;
  double meanSoilMoisture = 0.0;
  double globalNpp = 0.0;
  double economicBalance = 0.0;
  double temperatureDriftC = 0.0;
};

/// Per-cell seasonal coupling amplitude summary across the multi-year simulation window.
struct CellCouplingSummary
{
  int cell = 0;
  double meanTempC = 0.0;
  double seasonalTempRangeC = 0.0;
  double peakSoilMoisture = 0.0;
  double peakRunoffM3S = 0.0;
  double harvestSupplyIndex = 0.0;
};

/// Spatiotemporal coupled table validating non-divergent stability across seasons and resource flows.
struct CouplingTable
{
  int monthsSimulated = 0;
  bool isBoundedStable = false;
  double maxYearToYearTempDriftC = 0.0;
  double meanEconomicBalance = 0.0;
  std::vector<CouplingMonthlyRecord> monthly;
  std::vector<CellCouplingSummary> cells;
  std::vector<EquilibriumEvent> events;
};

/// Simulate a high-precision coupled 10-year (120-month) atmosphere-ocean-hydrology-biome-economy window.
CouplingTable RunEquilibriumWindow(const Math::SurfaceGrid& grid,
                                   const PlanetarySurface& surface,
                                   const BiosphereResult& biosphere,
                                   const CivState& civilization,
                                   OrbitalState orbit0,
                                   double radiusMeters,
                                   int months = 120);
} // namespace Derivia::Geo
