#include "DeriviaCore/Geoscience/Equilibrium.hpp"
#include "DeriviaCore/Math/Sphere/Remap.hpp"
#include "DeriviaCore/Runtime/Persistence.hpp"
#include "DeriviaCore/Runtime/Registry.hpp"
#include "DeriviaCore/Runtime/Session.hpp"
#include <CLI/CLI.hpp>
#include <nlohmann/json.hpp>
#include <spdlog/logger.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/sinks/stdout_sinks.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <numbers>
#include <numeric>

namespace
{
using Json = nlohmann::json;
namespace fs = std::filesystem;
const char* Name(Derivia::Geo::Reservoir r)
{
  constexpr const char* names[] = { "crust", "mantle", "melt", "fluid" };
  return names[static_cast<int>(r)];
}
const char* Name(Derivia::Geo::Process p)
{
  constexpr const char* names[] = {
    "erosion", "subduction", "collision", "rifting", "transform", "melting", "emplacement", "leaching", "precipitation", "relocation", "diffusion"
  };
  return names[static_cast<int>(p)];
}
std::string Load(const fs::path& path)
{
  std::ifstream stream(path);
  if (!stream)
    throw std::runtime_error("Cannot read " + path.string());
  return { std::istreambuf_iterator<char>(stream), {} };
}
std::string LoadOptional(const fs::path& path)
{
  if (!fs::exists(path))
    return {};
  return Load(path);
}
const char* EraEventName(Derivia::Geo::EraEventType t)
{
  switch (t)
  {
    case Derivia::Geo::EraEventType::GlaciationOnset: return "GlaciationOnset";
    case Derivia::Geo::EraEventType::BiomeShift: return "BiomeShift";
    case Derivia::Geo::EraEventType::MonsoonShift: return "MonsoonShift";
    case Derivia::Geo::EraEventType::VolcanicWinter: return "VolcanicWinter";
    case Derivia::Geo::EraEventType::MegaFlood: return "MegaFlood";
    case Derivia::Geo::EraEventType::ReefExpansion: return "ReefExpansion";
  }
  return "BiomeShift";
}
const char* CivEventName(Derivia::Geo::CivEventType t)
{
  switch (t)
  {
    case Derivia::Geo::CivEventType::Founding: return "Founding";
    case Derivia::Geo::CivEventType::TechAdvance: return "TechAdvance";
    case Derivia::Geo::CivEventType::TradeRoute: return "TradeRoute";
    case Derivia::Geo::CivEventType::Migration: return "Migration";
    case Derivia::Geo::CivEventType::WarDeclared: return "WarDeclared";
    case Derivia::Geo::CivEventType::PeaceTreaty: return "PeaceTreaty";
    case Derivia::Geo::CivEventType::Industrialization: return "Industrialization";
    case Derivia::Geo::CivEventType::ClimateFamine: return "ClimateFamine";
  }
  return "Founding";
}
const char* EqEventName(Derivia::Geo::EquilibriumEventType t)
{
  switch (t)
  {
    case Derivia::Geo::EquilibriumEventType::Drought: return "Drought";
    case Derivia::Geo::EquilibriumEventType::FloodPeak: return "FloodPeak";
    case Derivia::Geo::EquilibriumEventType::Heatwave: return "Heatwave";
    case Derivia::Geo::EquilibriumEventType::HarvestBoom: return "HarvestBoom";
    case Derivia::Geo::EquilibriumEventType::TradeShock: return "TradeShock";
  }
  return "HarvestBoom";
}
Json FiredEventsJson(const std::vector<Derivia::Geo::FiredEvent>& items)
{
  Json arr = Json::array();
  for (const auto& fe : items)
    arr.push_back({ { "rule_id", fe.ruleId },
                    { "era", fe.era },
                    { "category", fe.category },
                    { "time", fe.timeValue },
                    { "cell", fe.cell },
                    { "faction_id", fe.factionId },
                    { "summary", fe.summary } });
  return arr;
}
Json Vector(Derivia::Math::Vec v)
{
  return { v.x(), v.y(), v.z() };
}
} // namespace

int main(int argc, char** argv)
{
  CLI::App app{ "Derivia crust evolution" };
  std::string config, data = "Data", output, overridePath, logPath;
  app.add_option("--config", config)->required();
  app.add_option("--data", data);
  app.add_option("--output", output)->required();
  app.add_option("--override", overridePath, "JSON configuration overrides");
  app.add_option("--log", logPath, "Append structured records to a JSON Lines file");
  bool skipRemap = false;
  app.add_flag("--no-remap", skipRemap, "Omit final fixed-cell overlaps");
  bool exportEras = false;
  app.add_flag("--eras", exportEras, "Run coupled planet, biosphere, civilization and equilibrium stages");
  std::string storeDir;
  app.add_option("--store", storeDir, "Write subdivided local chunks and manifest.json into directory");
  int chunkResolution = 4;
  app.add_option("--chunk-resolution", chunkResolution, "Subdivision resolution used with --store");
  int chunkLimit = 32;
  app.add_option("--chunk-limit", chunkLimit, "Maximum fixed cells written to --store (0 = all cells)");
  CLI11_PARSE(app, argc, argv);
  try
  {
    if (exportEras && skipRemap)
      throw std::invalid_argument("--eras requires fixed-cell overlaps and cannot be combined with --no-remap");
    if (chunkResolution < 1 || chunkResolution > 16)
      throw std::invalid_argument("--chunk-resolution must be in [1, 16]");
    if (chunkLimit < 0)
      throw std::invalid_argument("--chunk-limit must be >= 0");
    using namespace Derivia;
    using namespace Derivia::Runtime;
    auto input = Configure(Load(config), overridePath.empty() ? "{}" : Load(overridePath));
    if (exportEras && overridePath.empty() && fs::exists(fs::path(data) / "geochemistry.json"))
      input = Configure(input, Load(fs::path(data) / "geochemistry.json"));
    spdlog::sink_ptr sink;
    if (!logPath.empty())
    {
      if (fs::weakly_canonical(logPath) == fs::weakly_canonical(output))
        throw std::invalid_argument("Output and log paths must differ");
      sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(logPath);
    }
    else
      sink = std::make_shared<spdlog::sinks::stderr_sink_mt>();
    spdlog::logger log("derivia", sink);
    log.set_pattern("%v");
    log.flush_on(spdlog::level::info);
    auto reference = Json::parse(input).at("field_model") == "igrf14_2025" ? Load(fs::path(data) / "igrf14-2025.json") : "";
    auto scenario = Parse(input, Load(fs::path(data) / "compositions.json"), reference);
    int steps = scenario.steps;
    bool quiet = scenario.verbosity == Level::Quiet;
    log.set_level(quiet ? spdlog::level::off : scenario.verbosity == Level::Debug ? spdlog::level::debug : spdlog::level::info);
    auto seed = scenario.parameters.seed;
    const double radiusMeters = scenario.parameters.radiusKm * 1000.0;
    Session run(
      std::move(scenario),
      [&](LogRecord r)
      {
        log.log(r.level == Level::Debug ? spdlog::level::debug : spdlog::level::info,
                "{}",
                Json{ { "seed", seed }, { "level", r.level == Level::Debug ? "debug" : "info" }, { "event", r.code }, { "time_myr", r.timeMyr }, { "events", r.events } }.dump());
      },
      SessionOptions{ .climateCoupledErosion = exportEras });
    auto initial = run.Read().Elements(run.Catalog());
    for (int i = 0; i < steps; ++i)
      run.Tick();
    auto final = run.Read().Inventory();
    auto actual = run.Read().Elements(run.Catalog());
    int index = 0;
    Json header = { { "format", "derivia.crust.v3" }, { "configuration", Json::parse(input) }, { "elapsed_myr", run.Read().timeMyr }, { "channels", { "UCC", "LCC", "NMORB" } } };
    auto& mesh = header["mesh"];
    mesh["type"] = "icosphere-voronoi";
    for (int i = 0; i < run.Grid().Size(); ++i)
    {
      mesh["centers"].push_back(Vector(run.Grid().Center(i)));
      mesh["solid_angles"].push_back(run.Grid().SolidAngle(i));
    }
    for (const auto& edge : run.Grid().Edges())
      mesh["edges"].push_back({ edge.a, edge.b, Vector(edge.start), Vector(edge.end) });
    if (!skipRemap)
    {
      std::vector<Math::Vec> sites;
      for (auto& p : run.Read().parcels)
        sites.push_back(p.normal);
      auto rows = Math::ConservativeRemap(run.Grid(), sites);
      for (auto& row : rows)
      {
        Json entries = Json::array();
        for (auto& e : row)
          entries.push_back({ e.source, e.steradians, e.fraction });
        mesh["overlaps"].push_back(std::move(entries));
      }
    }
    for (auto& omega : run.Read().omega)
      header["omega_rad_myr"].push_back(Vector(omega));
    for (auto& [symbol, entry] : run.Catalog())
    {
      auto b = run.Query(final, symbol);
      header["element_order"].push_back(symbol);
      header["elements"][symbol] = { { "initial_kg", initial[index] },
                                     { "final_kg", actual[index] },
                                     { "coverage", b.coveredKg / b.totalKg },
                                     { "fractions", Vector(entry.fraction) },
                                     { "known", Vector(entry.known) } };
      ++index;
    }

    if (!skipRemap || exportEras || !storeDir.empty())
    {
      DataRegistry registry;
      Geo::SurfaceParameters surfParams = Geo::SurfaceParameters::GeologicalCoarse();
      if (exportEras || !storeDir.empty())
      {
        const fs::path dataDir(data);
        const auto petText = LoadOptional(dataDir / "petrology.json");
        const auto bioText = LoadOptional(dataDir / "biomes.json");
        const auto itemText = LoadOptional(dataDir / "items.json");
        if (!petText.empty() && !bioText.empty() && !itemText.empty())
        {
          registry.Load(input, Load(dataDir / "compositions.json"), reference, petText, bioText, itemText);
        }
        else
        {
          registry.biomeCatalog = Geo::DefaultBiomeCatalog();
          registry.biomes = registry.biomeCatalog.biomes;
        }
        registry.LoadEraCatalogs(
          LoadOptional(dataDir / "ecology.json"), LoadOptional(dataDir / "civilization.json"), LoadOptional(dataDir / "planet.json"), LoadOptional(dataDir / "events.json"));

        surfParams.equatorTempC = registry.planet.baseTempEquatorC;
        surfParams.poleTempDropC = std::max(0.0, registry.planet.baseTempEquatorC - registry.planet.baseTempPoleC);
        surfParams.basePrecipitationMYr = registry.planet.basePrecipMYr;
        surfParams.meanOceanDepthMeters = registry.planet.meanOceanDepthMeters;
      }

      const Geo::ChunkIndex chunks(run.Grid(), run.Read(), radiusMeters);
      const auto surface = Geo::ComputeSurface(run.Grid(), chunks, surfParams);

      if (!skipRemap)
      {
        const size_t nCells = surface.cells.size();
        auto roundAt = [](double v, double scale) { return std::round(v * scale) / scale; };
        Json airElev = Json::array(), elev = Json::array(), waterDepth = Json::array();
        Json thermalSub = Json::array(), crustalAge = Json::array(), oceanFrac = Json::array();
        Json radTemp = Json::array(), tempC = Json::array(), tempAnom = Json::array();
        Json precip = Json::array(), ice = Json::array(), filledElev = Json::array();
        Json lakeDepth = Json::array(), downstream = Json::array(), drainageArea = Json::array();
        Json discharge = Json::array(), verticalWind = Json::array(), oceanPsi = Json::array();
        Json pressureHPa = Json::array();
        Json windE = Json::array(), windN = Json::array();
        Json upperWindE = Json::array(), upperWindN = Json::array();
        Json oceanE = Json::array(), oceanN = Json::array();

        for (size_t i = 0; i < nCells; ++i)
        {
          const auto& c = surface.cells[i];
          const auto frame = Math::LocalFrame(run.Grid().Center(static_cast<int>(i)));
          airElev.push_back(c.airLoadedElevationMeters);
          elev.push_back(c.elevationMeters);
          waterDepth.push_back(c.waterDepthMeters);
          thermalSub.push_back(roundAt(c.thermalSubsidenceMeters, 100.0));
          crustalAge.push_back(roundAt(c.crustalAgeMyr, 100.0));
          oceanFrac.push_back(roundAt(c.oceanFraction, 10000.0));
          radTemp.push_back(c.radiativeTempC);
          tempC.push_back(c.temperatureC);
          tempAnom.push_back(c.temperatureAnomalyC);
          precip.push_back(c.precipitationMetersYr);
          ice.push_back(c.iceThicknessMeters);
          filledElev.push_back(c.filledElevationMeters);
          lakeDepth.push_back(c.lakeDepthMeters);
          downstream.push_back(c.downstreamCell);
          drainageArea.push_back(c.drainageAreaM2);
          discharge.push_back(c.dischargeM3S);
          verticalWind.push_back(c.verticalWindMS);
          oceanPsi.push_back(c.oceanStreamfunction);
          pressureHPa.push_back(roundAt(c.surfacePressureHPa, 10.0));
          windE.push_back(roundAt(c.surfaceWindMS.dot(frame.east), 100.0));
          windN.push_back(roundAt(c.surfaceWindMS.dot(frame.north), 100.0));
          upperWindE.push_back(roundAt(c.upperWindMS.dot(frame.east), 100.0));
          upperWindN.push_back(roundAt(c.upperWindMS.dot(frame.north), 100.0));
          oceanE.push_back(roundAt(c.oceanCurrentMS.dot(frame.east), 1000.0));
          oceanN.push_back(roundAt(c.oceanCurrentMS.dot(frame.north), 1000.0));
        }

        header["surface"] = { { "sea_level_m", surface.seaLevelMeters },
                              { "ocean_volume_m3", surface.oceanVolumeM3 },
                              { "ice_volume_m3", surface.iceVolumeM3 },
                              { "land_fraction", surface.landFraction },
                              { "mean_land_elevation_m", surface.meanLandElevationMeters },
                              { "mean_ocean_depth_m", surface.meanOceanDepthMeters },
                              { "mean_precip_m_yr", surface.meanPrecipitationMetersYr },
                              { "continental_mode_m", surface.hypsometry.continentalModeMeters },
                              { "oceanic_mode_m", surface.hypsometry.oceanicModeMeters },
                              { "bimodal_separation_m", surface.hypsometry.bimodalSeparationMeters },
                              { "air_elev_m", std::move(airElev) },
                              { "elevation_m", std::move(elev) },
                              { "water_depth_m", std::move(waterDepth) },
                              { "thermal_subsidence_m", std::move(thermalSub) },
                              { "crustal_age_myr", std::move(crustalAge) },
                              { "ocean_fraction", std::move(oceanFrac) },
                              { "rad_temp_c", std::move(radTemp) },
                              { "temp_c", std::move(tempC) },
                              { "temp_anomaly_c", std::move(tempAnom) },
                              { "precip_m_yr", std::move(precip) },
                              { "ice_m", std::move(ice) },
                              { "filled_elevation_m", std::move(filledElev) },
                              { "lake_depth_m", std::move(lakeDepth) },
                              { "downstream_cell", std::move(downstream) },
                              { "drainage_area_m2", std::move(drainageArea) },
                              { "discharge_m3_s", std::move(discharge) },
                              { "vertical_wind_m_s", std::move(verticalWind) },
                              { "ocean_psi_sv", std::move(oceanPsi) },
                              { "surface_pressure_hpa", std::move(pressureHPa) },
                              { "wind_east_m_s", std::move(windE) },
                              { "wind_north_m_s", std::move(windN) },
                              { "upper_wind_east_m_s", std::move(upperWindE) },
                              { "upper_wind_north_m_s", std::move(upperWindN) },
                              { "ocean_east_m_s", std::move(oceanE) },
                              { "ocean_north_m_s", std::move(oceanN) } };
      }

      Geo::BiosphereResult bio;
      Geo::CivState civ;
      if (exportEras)
      {
        const auto bioPipe = Geo::DefaultBiospherePipeline(registry.ecology);
        bio = Geo::RunBiosphereEra(run.Grid(),
                                   surface,
                                   radiusMeters,
                                   registry.planet.orbit,
                                   registry.planet.biosphereSteps,
                                   registry.planet.biosphereDtKyr,
                                   seed,
                                   bioPipe,
                                   &registry.biomeCatalog,
                                   &registry.ecology,
                                   &registry.events);

        const auto civPipe = Geo::DefaultCivilizationPipeline();
        civ = Geo::RunCivilizationEra(run.Grid(), chunks, surface, bio, registry.planet.civilizationSteps, seed, civPipe, &registry.civilization, &registry.events);

        const auto eqPipe = Geo::DefaultEquilibriumPipeline();
        const auto eq = Geo::RunEquilibriumWindow(run.Grid(), surface, bio, civ, bio.finalOrbit, radiusMeters, registry.planet.equilibriumMonths, eqPipe, &registry.events);

        Json erasJson;
        erasJson["planet"] = { { "obliquity_deg", Geo::InstantaneousObliquityRad(bio.finalOrbit) * 180.0 / std::numbers::pi },
                               { "solar_constant_w_m2", bio.finalOrbit.solarConstantWM2 },
                               { "moon_period_days", bio.finalOrbit.moonPeriodDays },
                               { "tidal_factor", Geo::TidalForcingFactor(bio.finalOrbit) },
                               { "regime_state", bio.finalRegimeState },
                               { "base_temp_equator_c", registry.planet.baseTempEquatorC },
                               { "base_temp_pole_c", registry.planet.baseTempPoleC },
                               { "base_precip_m_yr", registry.planet.basePrecipMYr } };

        Json bioCells = Json::array();
        for (const auto& bc : bio.cells)
        {
          const auto* bRule = registry.biomeCatalog.Find(bc.biomeId);
          bioCells.push_back({ { "biome_id", bc.biomeId },
                               { "biome_name", bRule ? bRule->name : bc.biomeId },
                               { "mean_temp_c", bc.meanTempC },
                               { "mean_precip_m_yr", bc.meanPrecipMYr },
                               { "npp", bc.nppKgCM2Yr },
                               { "biomass", bc.biomassKgCM2 },
                               { "soil_depth_m", bc.soilDepthMeters },
                               { "vegetation_cover", bc.vegetationCover } });
        }
        Json bioEvents = Json::array();
        for (const auto& ev : bio.events)
          bioEvents.push_back({ { "time_kyr", ev.timeKyr }, { "cell", ev.cell }, { "type", EraEventName(ev.type) }, { "summary", ev.summary } });
        erasJson["biosphere"] = { { "elapsed_kyr", bio.elapsedKyr },
                                  { "regime_state", bio.finalRegimeState },
                                  { "cells", std::move(bioCells) },
                                  { "events", std::move(bioEvents) },
                                  { "custom_events", FiredEventsJson(bio.customEvents) } };

        Json factionsJson = Json::array();
        for (const auto& f : civ.factions)
        {
          factionsJson.push_back({ { "id", f.id },
                                   { "name", f.name },
                                   { "archetype_id", f.archetypeId },
                                   { "era_id", f.eraId },
                                   { "scale_id", f.scaleId },
                                   { "capital_cell", f.capitalCell },
                                   { "population", f.totalPopulation },
                                   { "treasury", f.treasury },
                                   { "culture", f.cultureScore },
                                   { "explored_count", f.exploredCount },
                                   { "detailed_count", f.detailedCount },
                                   { "surveyed_count", f.surveyedCount },
                                   { "rumored_count", f.rumoredCount },
                                   { "discovered_techs", f.discoveredTechs } });
        }
        Json dipJson = Json::array();
        for (const auto& row : civ.diplomacy)
        {
          Json rArr = Json::array();
          for (auto rel : row)
            rArr.push_back(Geo::DiplomacyKey(rel));
          dipJson.push_back(std::move(rArr));
        }
        Json settlesJson = Json::array();
        for (const auto& s : civ.settlements)
        {
          settlesJson.push_back({ { "id", s.id },
                                  { "cell", s.cell },
                                  { "faction_id", s.factionId },
                                  { "tier", s.tier },
                                  { "name", s.name },
                                  { "archetype_id", s.archetypeId },
                                  { "population", s.population },
                                  { "wealth", s.wealth },
                                  { "coastal", s.coastal } });
        }
        Json roadsJson = Json::array();
        for (const auto& r : civ.roads)
          roadsJson.push_back({ { "from_cell", r.fromCell }, { "to_cell", r.toCell }, { "faction_id", r.factionId }, { "maritime", r.maritime }, { "traffic", r.traffic } });
        Json artifactsJson = Json::array();
        for (const auto& a : civ.artifactField)
          artifactsJson.push_back({ { "cell", a.cell },
                                    { "density", a.density },
                                    { "cultural_depth_years", a.culturalDepthYears },
                                    { "preservation_score", a.preservationScore },
                                    { "dominant_era", a.dominantEra } });
        Json civEvents = Json::array();
        for (const auto& ev : civ.events)
          civEvents.push_back({ { "year", ev.year }, { "faction_id", ev.factionId }, { "cell", ev.cell }, { "type", CivEventName(ev.type) }, { "summary", ev.summary } });
        Json civDiscoveries = Json::array();
        for (const auto& d : civ.discoveries)
          civDiscoveries.push_back({ { "year", d.year }, { "faction_id", d.factionId }, { "cell", d.cell }, { "category", d.category }, { "summary", d.summary } });
        Json civHistory = Json::array();
        for (const auto& h : civ.history)
        {
          civHistory.push_back({ { "year", h.year },
                                 { "step_index", h.stepIndex },
                                 { "settled_land_fraction", h.settledLandFraction },
                                 { "owner_faction", h.ownerFaction },
                                 { "faction_scales", h.factionScales },
                                 { "faction_eras", h.factionEras },
                                 { "faction_populations", h.factionPopulations },
                                 { "settlement_count", h.settlementCount },
                                 { "road_count", h.roadCount } });
        }
        Json maxTierJson = Json::array();
        for (const auto tier : civ.maxExplorationTier)
          maxTierJson.push_back(static_cast<int>(tier));
        erasJson["civilization"] = { { "elapsed_years", civ.elapsedYears },
                                     { "settled_land_fraction", civ.settledLandFraction },
                                     { "factions", std::move(factionsJson) },
                                     { "diplomacy", std::move(dipJson) },
                                     { "owner_faction", civ.ownerFaction },
                                     { "max_exploration_tier", std::move(maxTierJson) },
                                     { "wildness_index", civ.wildnessIndex },
                                     { "civilization_index", civ.civilizationIndex },
                                     { "settlements", std::move(settlesJson) },
                                     { "roads", std::move(roadsJson) },
                                     { "artifact_field", std::move(artifactsJson) },
                                     { "events", std::move(civEvents) },
                                     { "discoveries", std::move(civDiscoveries) },
                                     { "history", std::move(civHistory) },
                                     { "custom_events", FiredEventsJson(civ.customEvents) } };

        Json eqMonthly = Json::array();
        for (const auto& m : eq.monthly)
        {
          eqMonthly.push_back({ { "month", m.month },
                                { "mean_temp_c", m.meanTempC },
                                { "mean_precip_m_yr", m.meanPrecipMYr },
                                { "mean_soil_moisture", m.meanSoilMoisture },
                                { "mean_land_soil_moisture", m.meanLandSoilMoisture },
                                { "global_npp", m.globalNpp },
                                { "economic_balance", m.economicBalance },
                                { "temp_drift_c", m.temperatureDriftC } });
        }
        Json eqEvents = Json::array();
        for (const auto& ev : eq.events)
          eqEvents.push_back({ { "month", ev.month }, { "cell", ev.cell }, { "type", EqEventName(ev.type) }, { "summary", ev.summary } });

        auto roundScaled = [](const std::vector<double>& vals, double scale)
        {
          Json arr = Json::array();
          for (double v : vals)
            arr.push_back(std::round(v * scale) / scale);
          return arr;
        };
        Json finalYearJson = Json::array();
        for (const auto& mf : eq.finalYear)
        {
          finalYearJson.push_back({ { "month_of_year", mf.monthOfYear },
                                    { "solar_declination_deg", mf.solarDeclinationDeg },
                                    { "orbital_radius_au", mf.orbitalRadiusAU },
                                    { "orbital_angle_rad", mf.orbitalAngleRad },
                                    { "moon_phase_rad", mf.moonPhaseRad },
                                    { "tidal_factor", mf.tidalFactor },
                                    { "itcz_shift_deg", mf.itczShiftDeg },
                                    { "mean_temp_c", mf.meanTempC },
                                    { "mean_precip_m_yr", mf.meanPrecipMYr },
                                    { "mean_soil_moisture", mf.meanSoilMoisture },
                                    { "mean_land_soil_moisture", mf.meanLandSoilMoisture },
                                    { "global_runoff_m3_s", mf.globalRunoffM3S },
                                    { "global_npp", mf.globalNpp },
                                    { "economic_balance", mf.economicBalance },
                                    { "temp_c", roundScaled(mf.tempC, 100.0) },
                                    { "precip_m_yr", roundScaled(mf.precipMYr, 1000.0) },
                                    { "soil_moisture", roundScaled(mf.soilMoisture, 1000.0) },
                                    { "runoff_m3_s", roundScaled(mf.runoffM3S, 10.0) },
                                    { "vertical_wind_m_s", roundScaled(mf.verticalWindMS, 10000.0) },
                                    { "wind_scale", roundScaled(mf.windScale, 100.0) },
                                    { "ocean_current_scale", roundScaled(mf.oceanCurrentScale, 100.0) },
                                    { "wind_east_m_s", roundScaled(mf.windEastMS, 100.0) },
                                    { "wind_north_m_s", roundScaled(mf.windNorthMS, 100.0) },
                                    { "ocean_east_m_s", roundScaled(mf.oceanEastMS, 100.0) },
                                    { "ocean_north_m_s", roundScaled(mf.oceanNorthMS, 100.0) },
                                    { "harvest", roundScaled(mf.harvest, 1000.0) },
                                    { "surface_pressure_hpa", roundScaled(mf.surfacePressureHPa, 10.0) },
                                    { "snow_depth_m", roundScaled(mf.snowDepthM, 1000.0) },
                                    { "snowline_elev_m", roundScaled(mf.snowlineElevM, 1.0) },
                                    { "groundwater_m", roundScaled(mf.groundwaterM, 1000.0) },
                                    { "baseflow_m3_s", roundScaled(mf.baseflowM3S, 10.0) },
                                    { "lake_depth_m", roundScaled(mf.lakeDepthM, 1000.0) } });
        }
        erasJson["equilibrium"] = { { "months_simulated", eq.monthsSimulated },
                                    { "is_bounded_stable", eq.isBoundedStable },
                                    { "max_year_to_year_temp_drift_c", eq.maxYearToYearTempDriftC },
                                    { "mean_economic_balance", eq.meanEconomicBalance },
                                    { "monthly", std::move(eqMonthly) },
                                    { "events", std::move(eqEvents) },
                                    { "custom_events", FiredEventsJson(eq.customEvents) },
                                    { "final_year", std::move(finalYearJson) } };
        header["eras"] = std::move(erasJson);
      }

      if (!storeDir.empty())
      {
        WorldDatabase db(storeDir);
        const int nCells = run.Grid().Size();
        const int limit = chunkLimit == 0 ? nCells : std::min(nCells, chunkLimit);
        const std::uint64_t epochId = static_cast<std::uint64_t>(std::llround(run.Read().timeMyr * 1000.0));
        std::vector<int> cellOrder(static_cast<size_t>(nCells));
        std::iota(cellOrder.begin(), cellOrder.end(), 0);
        auto cellPriority = [&](int c)
        {
          double p = 0.0;
          const bool isLand = surface.cells[static_cast<size_t>(c)].elevationMeters >= 0.0;
          if (isLand)
            p += 2.0;
          if (exportEras)
          {
            if (static_cast<size_t>(c) < civ.ownerFaction.size() && civ.ownerFaction[static_cast<size_t>(c)] >= 0)
              p += 10.0;
            if (static_cast<size_t>(c) < civ.habitability.size())
              p += civ.habitability[static_cast<size_t>(c)];
            if (static_cast<size_t>(c) < civ.mineralRichness.size())
              p += civ.mineralRichness[static_cast<size_t>(c)];
          }
          else if (isLand)
          {
            p += std::clamp(surface.cells[static_cast<size_t>(c)].dischargeM3S / 5000.0, 0.0, 1.0);
          }
          return p;
        };
        std::stable_sort(cellOrder.begin(), cellOrder.end(), [&](int a, int b) { return cellPriority(a) > cellPriority(b); });
        for (int idx = 0; idx < limit; ++idx)
        {
          const int c = cellOrder[static_cast<size_t>(idx)];
          const auto local = chunks.Subdivide(c, chunkResolution);
          std::string biomeId;
          if (exportEras && static_cast<size_t>(c) < bio.cells.size())
          {
            biomeId = bio.cells[c].biomeId;
          }
          else if (const auto* r = registry.biomeCatalog.Classify(surface.cells[c].temperatureC, surface.cells[c].precipitationMetersYr, surface.cells[c].elevationMeters))
          {
            biomeId = r->id;
          }
          const int ownerFac = (exportEras && static_cast<size_t>(c) < civ.ownerFaction.size()) ? civ.ownerFaction[c] : -1;
          db.PutChunk(local, epochId, surface.cells[c].elevationMeters, std::move(biomeId), ownerFac);
        }
        db.Save();
        const auto sum = db.Summary();
        header["chunk_store"] = { { "directory", sum.directory },
                                  { "chunk_count", sum.chunkCount },
                                  { "total_bytes", sum.totalChunkBytes },
                                  { "delta_count", sum.deltaCount },
                                  { "resolution", sum.resolution } };
      }
    }
    std::ofstream out;
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out.open(output);
    auto prefix = header.dump();
    prefix.pop_back();
    out << prefix << ",\"parcels\":[";
    bool first = true;
    for (auto& parcel : run.Read().parcels)
    {
      Json row = { { "plate", parcel.plate }, { "normal", Vector(parcel.normal) }, { "field_nT", Vector(run.FieldNT(parcel.normal)) } };
      for (auto r : { Geo::Reservoir::Crust, Geo::Reservoir::Mantle, Geo::Reservoir::Melt, Geo::Reservoir::Fluid })
      {
        Json layers = Json::array();
        for (auto& layer : parcel.Stack(r))
        {
          Json record = { { "time_myr", layer.depositedMyr }, { "kg", Vector(layer.kg) }, { "origin", layer.origin } };
          if (layer.elements.size())
            record["elements_kg"] = std::vector<double>(layer.elements.data(), layer.elements.data() + layer.elements.size());
          layers.push_back(std::move(record));
        }
        row[Name(r)] = std::move(layers);
      }
      if (!first)
        out << ',';
      first = false;
      out << row.dump() << '\n';
    }
    out << "],\"events\":[";
    first = true;
    for (auto& e : run.Events())
    {
      if (!first)
        out << ',';
      first = false;
      Json record{ { "id", e.id },
                   { "parent", e.parent },
                   { "process", Name(e.process) },
                   { "source", Name(e.source) },
                   { "destination", Name(e.destination) },
                   { "speed_cm_yr", e.speedCmYr },
                   { "time_myr", e.timeMyr },
                   { "from", e.from },
                   { "to", e.to },
                   { "source_myr", e.sourceMyr },
                   { "kg", Vector(e.kg) } };
      if (e.targetCell >= 0)
        record["target_cell"] = e.targetCell;
      if (e.elements.size())
        record["elements_kg"] = std::vector<double>(e.elements.data(), e.elements.data() + e.elements.size());
      out << record.dump() << '\n';
    }
    out << "]}\n";
    out.close();
    if (!quiet)
      log.info("{}", Json{ { "level", "info" }, { "seed", seed }, { "event", "completed" }, { "events", run.Events().size() }, { "time_myr", run.Read().timeMyr } }.dump());
  }
  catch (const std::exception& e)
  {
    std::cerr << Json{ { "error", e.what() } }.dump() << '\n';
    return 1;
  }
}
