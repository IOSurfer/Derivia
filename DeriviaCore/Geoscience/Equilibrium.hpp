#pragma once
#include "Civilization.hpp"
#include "Mechanism.hpp"
#include <memory>
#include <string>
#include <unordered_map>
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
  double meanLandSoilMoisture = 0.0;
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

/// High-resolution monthly snapshot during the final equilibrium year for seasonal & orbital playback.
struct SeasonalMonthFrame
{
  int monthOfYear = 0; ///< 0..11 (Jan..Dec)
  double solarDeclinationDeg = 0.0;
  double orbitalRadiusAU = 1.0;
  double orbitalAngleRad = 0.0;
  double moonPhaseRad = 0.0;
  double tidalFactor = 1.0;
  double itczShiftDeg = 0.0;
  double meanTempC = 0.0;
  double meanPrecipMYr = 0.0;
  double meanSoilMoisture = 0.0;
  double meanLandSoilMoisture = 0.0;
  double globalRunoffM3S = 0.0;
  double globalNpp = 0.0;
  double economicBalance = 0.0;
  std::vector<double> tempC;
  std::vector<double> precipMYr;
  std::vector<double> soilMoisture;
  std::vector<double> runoffM3S;
  std::vector<double> verticalWindMS;
  std::vector<double> windScale;
  std::vector<double> oceanCurrentScale;
  std::vector<double> windEastMS;
  std::vector<double> windNorthMS;
  std::vector<double> oceanEastMS;
  std::vector<double> oceanNorthMS;
  std::vector<double> harvest;
  std::vector<double> surfacePressureHPa;
  std::vector<double> snowDepthM;
  std::vector<double> snowlineElevM;
  std::vector<double> groundwaterM;
  std::vector<double> baseflowM3S;
  std::vector<double> lakeDepthM;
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
  std::vector<FiredEvent> customEvents;
  std::vector<SeasonalMonthFrame> finalYear;
};

struct CirculationCache;

/// Mutable monthly state stepped by MechanismGraph<EquilibriumState>.
struct EquilibriumState
{
  int month = 0;
  int seasonSlice = 0;
  int monthsTotal = 120;
  double radiusMeters = 6371200.0;
  double totalArea = 0.0;
  double landAreaSum = 0.0;
  double tideFactor = 1.0;
  OrbitalState orbit;
  const Math::SurfaceGrid* grid = nullptr;
  const PlanetarySurface* surface = nullptr;
  const BiosphereResult* biosphere = nullptr;
  const CivState* civilization = nullptr;

  std::vector<double> area;
  std::vector<double> lat;
  std::vector<double> lon;
  std::vector<double> temp;
  std::vector<double> minT;
  std::vector<double> maxT;
  std::vector<double> moisture;
  std::vector<double> precip;
  std::vector<double> runoff;
  std::vector<double> peakMoist;
  std::vector<double> peakRunoff;
  std::vector<double> harvest;
  std::vector<double> harvestSum;
  std::vector<double> lapseRateCM;
  std::vector<double> surfacePressure;
  std::vector<double> seaLevelPressure;
  std::vector<double> snowDepth;
  std::vector<double> glacierDepth;
  std::vector<double> snowlineElev;
  std::vector<double> groundwater;
  std::vector<double> baseflow;
  std::vector<double> lakeDepth;
  std::vector<double> etFlux;
  std::vector<Vec> windMS;
  std::vector<Vec> oceanMS;
  std::vector<int> drainageOrder;
  std::shared_ptr<CirculationCache> circulation;

  double tempArea = 0.0;
  double precipArea = 0.0;
  double moistArea = 0.0;
  double landMoistArea = 0.0;
  double nppTotal = 0.0;
  double supplyTotal = 0.0;
  double demandTotal = 0.0;
  double prevMonthMeanT = 0.0;
  double econSum = 0.0;
  double year9TempSum = 0.0;
  double year10TempSum = 0.0;
  int year9Months = 0;
  int year10Months = 0;

  std::vector<CouplingMonthlyRecord> monthly;
  std::vector<EquilibriumEvent> events;
  std::unordered_map<std::string, double> customMetrics;
  const EventCatalog* eventCatalog = nullptr;
  std::unordered_map<std::string, int> ruleCooldowns;
  std::vector<FiredEvent> customEvents;
  std::vector<SeasonalMonthFrame> finalYear;
};

/// Construct the decoupled monthly equilibrium DAG: orbital_insolation -> thermal_hydrology -> biome_harvest -> economic_balance -> event_rules.
MechanismGraph<EquilibriumState> DefaultEquilibriumPipeline();

/// Simulate a high-precision coupled 10-year window using a custom MechanismGraph<EquilibriumState> and optional EventCatalog.
CouplingTable RunEquilibriumWindow(const Math::SurfaceGrid& grid,
                                   const PlanetarySurface& surface,
                                   const BiosphereResult& biosphere,
                                   const CivState& civilization,
                                   OrbitalState orbit0,
                                   double radiusMeters,
                                   int months,
                                   const MechanismGraph<EquilibriumState>& pipeline,
                                   const EventCatalog* eventCatalog = nullptr);

/// Simulate a high-precision coupled 10-year (120-month) atmosphere-ocean-hydrology-biome-economy window.
CouplingTable RunEquilibriumWindow(const Math::SurfaceGrid& grid,
                                   const PlanetarySurface& surface,
                                   const BiosphereResult& biosphere,
                                   const CivState& civilization,
                                   OrbitalState orbit0,
                                   double radiusMeters,
                                   int months = 120);
} // namespace Derivia::Geo
