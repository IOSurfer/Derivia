#pragma once
#include "Chunks.hpp"
#include <span>

namespace Derivia::Geo
{
/// Physical parameters for Airy isostasy, GDH1 thermal subsidence, glacio-eustatic sea level and climate.
struct SurfaceParameters
{
  double mantleDensityKgM3 = 3330.0;          ///< Asthenospheric mantle reference density (kg / m^3).
  double waterDensityKgM3 = 1030.0;           ///< Seawater density (kg / m^3).
  double iceDensityKgM3 = 917.0;              ///< Glacial ice density (kg / m^3).
  double ridgeCrustMeters = 7000.0;           ///< Reference mid-ocean ridge crustal thickness (m).
  double ridgeDepthMeters = 2500.0;           ///< GDH1 mid-ocean ridge depth below zero datum (m).
  double plateThicknessMeters = 95000.0;      ///< GDH1 thermal plate thickness L (m).
  double thermalDiffusivityM2S = 1.0e-6;      ///< GDH1 thermal diffusivity kappa (m^2 / s).
  double asymptoticSubsidenceMeters = 3151.0; ///< GDH1 asymptotic water-loaded subsidence d_inf - d_0 (m).
  double initialOceanAgeMyr = 45.0;           ///< Baseline lithospheric age assigned to initial t = 0 oceanic crust (Myr).
  double meanOceanDepthMeters = 2686.0;       ///< Total planetary H2O volume divided by planetary surface area (m).
  double equatorTempC = 28.0;                 ///< Mean equatorial sea-level air temperature (deg C).
  double poleTempDropC = 46.0;                ///< Equator-to-pole sea-level temperature contrast (deg C).
  double lapseRateCM = 0.0065;                ///< Tropospheric temperature lapse rate (deg C / m).
  double basePrecipitationMYr = 1.1;          ///< Convective precipitation scale at saturated 15 deg C air (m / yr).
  double orographicScale = 1.8;               ///< Dimensionless orographic condensation efficiency.
  double glacierTempThresholdC = -2.0;        ///< Mean annual surface temperature threshold for ice accumulation (deg C).
  double glacierMaxMeters = 3000.0;           ///< Equilibrium shallow-ice thickness cap (m).
  int climateIterations = 28;                 ///< Upwind moisture and thermal advection relaxation sweeps.
  double oceanHeatTransport = 0.55;           ///< Oceanic thermal advection-diffusion strength (0 disables ocean heat transport).
  double atmosphereHeatTransport = 0.45;      ///< Atmospheric wind thermal advection-diffusion strength (0 disables).
  double subsidenceDryness = 0.72;            ///< Fractional precipitation suppression under subtropical subsidence.
  double subsidenceWarmingC = 4.5;            ///< Adiabatic warming amplitude in descending branches (deg C).
  double rainShadowDryness = 0.65;            ///< Leeward Foehn precipitation suppression strength in [0, 0.95].
  double continentalityDecay = 0.22;          ///< Inland moisture depletion & soil-coupled recycling control in [0, 0.90].
  double tectonicReliefScale = 1.0;           ///< Plate-boundary orogeny, trench, ridge and passive-shelf relief scale in [0, 3.0].
  double stommelBoundaryFraction = 0.08;      ///< Stommel western boundary width fraction delta_S / R in [0.02, 0.40].
  void Validate() const;

  /// Coarse geological-epoch climate/ocean preset for global deep-time feedback.
  static SurfaceParameters GeologicalCoarse();
  /// Fine regional hydro-climatic preset with sharper western boundary currents.
  static SurfaceParameters RegionalFine();
};

struct CellSurface
{
  double airLoadedElevationMeters;                 ///< Unloaded Airy + thermal elevation relative to reference datum (m).
  double elevationMeters;                          ///< Water-loaded bedrock elevation relative to solved sea level (m; < 0 is ocean).
  double waterDepthMeters;                         ///< Ocean water column depth (m; 0 on land).
  double thermalSubsidenceMeters;                  ///< Water-loaded GDH1 oceanic thermal subsidence contribution (m).
  double crustalAgeMyr;                            ///< Mass-weighted crustal age (Myr).
  double oceanFraction;                            ///< NMORB mass fraction in [0, 1].
  double radiativeTempC;                           ///< Uncoupled radiative equilibrium surface temperature (deg C).
  double temperatureC;                             ///< Coupled surface air temperature (deg C).
  double temperatureAnomalyC;                      ///< Coupled thermal anomaly relative to radiative equilibrium (deg C).
  Math::Vec surfaceWindMS;                         ///< Horizontal surface wind velocity in 3D Cartesian coordinates (m / s).
  Math::Vec upperWindMS;                           ///< Horizontal upper-tropospheric wind velocity with jets in 3D Cartesian coordinates (m / s).
  double verticalWindMS;                           ///< 3-cell overturning vertical motion (> 0 ascent, < 0 subsidence, m / s).
  double oceanStreamfunction;                      ///< Stommel barotropic ocean transport streamfunction Psi (0 on land, Sv).
  Math::Vec oceanCurrentMS;                        ///< Near-surface ocean current velocity in 3D Cartesian coordinates (0 on land, m / s).
  double precipitationMetersYr;                    ///< Mean annual precipitation (m / yr).
  double iceThicknessMeters;                       ///< Equilibrium continental glacier thickness (m).
  double filledElevationMeters;                    ///< Priority-Flood hydrologically conditioned surface relative to sea level (m).
  double lakeDepthMeters;                          ///< Endorheic depression fill depth (m; >= 0).
  int downstreamCell;                              ///< Downstream neighbor cell index on SurfaceGrid, or -1 at ocean/global sink.
  double drainageAreaM2;                           ///< Upstream contributing land area routed through this cell (m^2).
  double dischargeM3S;                             ///< Mean river discharge routed through this cell (m^3 / s).
  double surfacePressureHPa = 1013.25;             ///< Barometric surface air pressure (hPa).
  int plateId = 0;                                 ///< Dominant tectonic plate index at this cell.
  double convergentStrength = 0.0;                 ///< Geodesic proximity & intensity of subduction/collision belt in [0, 1].
  double divergentStrength = 0.0;                  ///< Geodesic proximity & intensity of mid-ocean ridge or continental rift in [0, 1].
  double transformStrength = 0.0;                  ///< Geodesic proximity & intensity of transform fracture zone in [0, 1].
  double trenchStrength = 0.0;                     ///< Subduction trench intensity on oceanic side in [0, 1].
  double passiveMarginScore = 0.0;                 ///< Passive continental shelf proximity score in [0, 1].
  Math::Vec tectonicStrikeDir = Math::Vec::Zero(); ///< Unit tangent direction along nearest plate boundary (3D unit sphere).
  Math::Vec tectonicMotionDir = Math::Vec::Zero(); ///< Unit relative plate motion / spreading direction (3D unit sphere).
};

/// Earth-benchmark hypsometric summary computed in 500 m elevation bins.
struct HypsometryReport
{
  double landFraction;            ///< Area-weighted subaerial land fraction in [0, 1].
  double shelfFraction;           ///< Area fraction between -200 m and 0 m.
  double abyssalFraction;         ///< Area fraction between -6000 m and -3000 m.
  double continentalModeMeters;   ///< Modal elevation of land cells above sea level (m).
  double oceanicModeMeters;       ///< Modal elevation of ocean cells below sea level (m).
  double bimodalSeparationMeters; ///< continentalModeMeters - oceanicModeMeters (m).
  double minElevationMeters;      ///< Minimum planetary elevation relative to sea level (m).
  double maxElevationMeters;      ///< Maximum planetary elevation relative to sea level (m).
};

struct PlanetarySurface
{
  double timeMyr;
  double seaLevelMeters;            ///< Solved global sea-level datum in air-loaded reference coordinates (m).
  double oceanVolumeM3;             ///< Achieved global ocean volume (m^3).
  double iceVolumeM3;               ///< Achieved global land ice volume (m^3).
  double landFraction;              ///< Area-weighted subaerial land fraction in [0, 1].
  double meanLandElevationMeters;   ///< Area-weighted mean elevation of land cells above sea level (m).
  double meanOceanDepthMeters;      ///< Area-weighted mean water depth of ocean cells (m).
  double meanPrecipitationMetersYr; ///< Global area-weighted precipitation (m / yr).
  HypsometryReport hypsometry;
  std::vector<CellSurface> cells;
};

/// Water-loaded GDH1 plate-model thermal subsidence in meters for oceanic age in Myr (Stein & Stein, 1992).
double ThermalSubsidenceGDH1(double ageMyr, const SurfaceParameters& params = {});

/// Compute area-weighted hypsometric statistics from solved fixed-cell elevations.
HypsometryReport EvaluateHypsometry(const Math::SurfaceGrid& grid, std::span<const CellSurface> cells, double radiusMeters);

/// Compute planetary isostatic topography, glacio-eustatic sea level, orographic climate
/// and Barnes (2014) Priority-Flood hydrology on a fixed SurfaceGrid from a conservative ChunkIndex.
PlanetarySurface ComputeSurface(const Math::SurfaceGrid& grid, const ChunkIndex& chunks, const SurfaceParameters& params = {});

/// Convenience overload constructing a temporary ChunkIndex from state and radiusMeters.
PlanetarySurface ComputeSurface(const Math::SurfaceGrid& grid, const State& state, double radiusMeters, const SurfaceParameters& params = {});

/// Climate- and glacier-modulated deep-time erosion operator coupling Surface precipitation and ice sheets into Evolution.
Operator ClimateCoupledErosion(double baseMetersMyr, double streamPower = 0.0, double glacialBoost = 1.5, SurfaceParameters surfaceParams = SurfaceParameters::GeologicalCoarse());
} // namespace Derivia::Geo
