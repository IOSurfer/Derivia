#include "Session.hpp"
#include <nlohmann/json.hpp>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace Derivia::Runtime
{
std::string Configure(std::string_view base, std::string_view overrides)
{
  auto config = nlohmann::json::parse(base);
  auto patch = nlohmann::json::parse(overrides);
  if (!config.is_object() || !patch.is_object())
    throw std::invalid_argument("Expected configuration objects");
  config.update(patch, true);
  return config.dump();
}
using Json = nlohmann::json;
Scenario Parse(std::string_view config, std::string_view compositions, std::string_view reference)
{
  auto j = Json::parse(config);
  if (!j.is_object() || j.size() != (j.contains("processes") ? 17 : 16) || j.at("version") != 2)
    throw std::invalid_argument("Expected configuration v2 with mesh_level instead of rings");
  auto integer = [&](const char* key, unsigned limit)
  {
    auto& value = j.at(key);
    if (!value.is_number_unsigned() || value > limit)
      throw std::invalid_argument(key);
    return value.get<unsigned>();
  };
  auto number = [&](const char* key)
  {
    if (!j.at(key).is_number())
      throw std::invalid_argument(key);
    return j.at(key).get<double>();
  };
  Scenario s{};
  auto& p = s.parameters;
  p.seed = integer("seed", UINT32_MAX);
  p.level = integer("mesh_level", 7);
  p.plateCount = integer("plate_count", 256);
  p.radiusKm = number("radius_km");
  p.plateSpeedCmYr = number("plate_speed_cm_yr");
  p.continentalFraction = number("continental_fraction");
  p.crustMixing = number("crust_mixing");
  p.erosionMetersMyr = number("erosion_m_myr");
  p.fieldMicroTesla = number("equatorial_field_uT");
  p.tiltDegrees = number("tilt_deg");
  p.multipoleFraction = number("multipole_fraction");
  if (j.contains("processes"))
  {
    const auto& object = j.at("processes");
    if (!object.is_object())
      throw std::invalid_argument("processes must be an object");
    auto& c = p.processes;
    std::map<std::string, double*> settings{ { "diffusion_km2_myr", &c.diffusion },
                                             { "gap_reach", &c.reach },
                                             { "stream_power_per_myr", &c.streamPower },
                                             { "mantle_km", &c.mantleKm },
                                             { "boundary_response", &c.boundaryRate },
                                             { "transform_ratio", &c.slipRatio },
                                             { "melt_per_myr", &c.meltRate },
                                             { "emplacement_per_myr", &c.eruptionRate },
                                             { "leaching_per_myr", &c.fluidRate },
                                             { "precipitation_per_myr", &c.precipitationRate } };
    for (auto& [name, value] : object.items())
    {
      if (name == "partition")
      {
        if (!value.is_object())
          throw std::invalid_argument(name);
        c.partition.clear();
        for (auto& [symbol, d] : value.items())
        {
          if (!d.is_number())
            throw std::invalid_argument(symbol);
          c.partition[symbol] = d.get<double>();
        }
      }
      else
      {
        if (!settings.contains(name) || !value.is_number())
          throw std::invalid_argument("Invalid process setting: " + name);
        *settings.at(name) = value.get<double>();
      }
    }
  }
  else
  {
    p.processes.streamPower = 0;
    p.processes.reach = 0;
    p.processes.mantleKm = 0;
    p.processes.boundaryRate = 0;
  }
  p.Validate();
  s.steps = integer("steps", 10000);
  s.dt = number("step_myr");
  if (!(s.dt > 0 && s.dt <= 100))
    throw std::invalid_argument("step_myr");
  auto level = j.at("log_level");
  if (level == "quiet")
    s.verbosity = Level::Quiet;
  else if (level == "info")
    s.verbosity = Level::Info;
  else if (level == "debug")
    s.verbosity = Level::Debug;
  else
    throw std::invalid_argument("log_level");
  if (j.at("field_model") == "procedural")
    s.field = Geo::MagneticModel(p);
  else if (j.at("field_model") == "igrf14_2025")
  {
    if (p.radiusKm != 6371.2)
      throw std::invalid_argument("IGRF requires the reference radius 6371.2 km");
    auto data = Json::parse(reference);
    if (!data.is_array() || data.size() != 104)
      throw std::invalid_argument("Incomplete IGRF");
    int index = 0;
    for (int n = 1; n <= 13; ++n)
      for (int m = 0; m <= n; ++m)
      {
        const auto& row = data.at(index++);
        if (row.size() != 4 || row.at(0) != n || row.at(1) != m || !row.at(2).is_number() || !row.at(3).is_number())
          throw std::invalid_argument("Invalid IGRF row");
        s.field.push_back({ n, m, row.at(2).get<double>(), row.at(3).get<double>() });
      }
  }
  else
    throw std::invalid_argument("field_model");

  auto catalog = Json::parse(compositions);
  int channel = 0;
  for (auto key : { "UCC_RudnickGao2014", "LCC_RudnickGao2014", "NMORB_Gale2013" })
  {
    const auto& model = catalog.at(key);
    if (!model.is_object())
      throw std::invalid_argument(key);
    double sum = 0;
    for (auto& [element, value] : model.items())
    {
      if (!value.is_number() || value < 0 || value > 1)
        throw std::invalid_argument(element);
      auto& entry = s.elements.try_emplace(element, Geo::Composition{ Geo::Mixture::Zero(), Geo::Mixture::Zero() }).first->second;
      entry.fraction[channel] = value.get<double>();
      entry.known[channel] = 1;
      sum += entry.fraction[channel];
    }
    if (std::abs(sum - 1) > 1e-10)
      throw std::invalid_argument("Composition must sum to one");
    ++channel;
  }
  for (auto& [symbol, d] : p.processes.partition)
    if (!s.elements.contains(symbol))
      throw std::invalid_argument("Unknown element: " + symbol);
  return s;
}

Geo::PetrologyCatalog ParsePetrologyCatalog(std::string_view petrologyJson)
{
  const auto j = Json::parse(petrologyJson);
  if (!j.is_object() || !j.contains("rocks") || !j.contains("deposits") || !j.at("rocks").is_array() || !j.at("deposits").is_array())
    throw std::invalid_argument("Expected petrology catalog with rocks and deposits arrays");

  auto parseProcess = [](const std::string& key)
  {
    if (key == "erosion")
      return Geo::Process::Erosion;
    if (key == "subduction")
      return Geo::Process::Subduction;
    if (key == "collision")
      return Geo::Process::Collision;
    if (key == "rifting")
      return Geo::Process::Rifting;
    if (key == "transform")
      return Geo::Process::Transform;
    if (key == "melting")
      return Geo::Process::Melting;
    if (key == "emplacement")
      return Geo::Process::Emplacement;
    if (key == "leaching")
      return Geo::Process::Leaching;
    if (key == "precipitation")
      return Geo::Process::Precipitation;
    if (key == "relocation")
      return Geo::Process::Relocation;
    if (key == "diffusion")
      return Geo::Process::Diffusion;
    throw std::invalid_argument("Unknown petrology process: " + key);
  };
  auto parseLithology = [](const std::string& key)
  {
    if (key == "sedimentary_felsic")
      return Geo::LithologyClass::SedimentaryFelsic;
    if (key == "granitic")
      return Geo::LithologyClass::Granitic;
    if (key == "metamorphic_gneiss")
      return Geo::LithologyClass::MetamorphicGneiss;
    if (key == "basaltic")
      return Geo::LithologyClass::Basaltic;
    if (key == "gabbroic")
      return Geo::LithologyClass::Gabbroic;
    if (key == "hydrothermal_vein")
      return Geo::LithologyClass::HydrothermalVeinRock;
    if (key == "carbonate")
      return Geo::LithologyClass::CarbonatePlatform;
    if (key == "impact_breccia")
      return Geo::LithologyClass::ImpactBreccia;
    throw std::invalid_argument("Unknown lithology class: " + key);
  };
  auto parseDeposit = [](const std::string& key)
  {
    if (key == "unenriched")
      return Geo::DepositClass::UnenrichedHost;
    if (key == "porphyry_cu")
      return Geo::DepositClass::PorphyryCu;
    if (key == "hydrothermal_vein")
      return Geo::DepositClass::HydrothermalVein;
    if (key == "magmatic_ni_cu")
      return Geo::DepositClass::MagmaticNiCu;
    if (key == "pegmatite_rare_metal")
      return Geo::DepositClass::PegmatiteRareMetal;
    if (key == "placer")
      return Geo::DepositClass::PlacerConcentration;
    throw std::invalid_argument("Unknown deposit class: " + key);
  };

  Geo::PetrologyCatalog out;
  for (const auto& item : j.at("rocks"))
  {
    if (!item.is_object())
      throw std::invalid_argument("Invalid rock rule");
    Geo::RockRule rule;
    rule.name = item.at("name").get<std::string>();
    rule.lithology = parseLithology(item.at("lithology").get<std::string>());
    rule.minerals = item.at("minerals").get<std::vector<std::string>>();
    if (item.contains("processes"))
      for (const auto& p : item.at("processes"))
        rule.processes.push_back(parseProcess(p.get<std::string>()));
    rule.minUcc = item.value("min_ucc", 0.0);
    rule.maxUcc = item.value("max_ucc", 1.0);
    rule.minLcc = item.value("min_lcc", 0.0);
    rule.maxLcc = item.value("max_lcc", 1.0);
    rule.minMorb = item.value("min_morb", 0.0);
    rule.maxMorb = item.value("max_morb", 1.0);
    rule.minTempC = item.value("min_temp_c", -200.0);
    rule.maxTempC = item.value("max_temp_c", 2000.0);
    rule.minPressureGPa = item.value("min_pressure_gpa", 0.0);
    rule.maxPressureGPa = item.value("max_pressure_gpa", 10.0);
    rule.priority = item.value("priority", 0);
    out.rocks.push_back(std::move(rule));
  }
  for (const auto& item : j.at("deposits"))
  {
    if (!item.is_object())
      throw std::invalid_argument("Invalid deposit rule");
    Geo::DepositRule rule;
    rule.name = item.at("name").get<std::string>();
    rule.deposit = parseDeposit(item.at("deposit").get<std::string>());
    rule.oreMinerals = item.at("ore_minerals").get<std::vector<std::string>>();
    if (item.contains("processes"))
      for (const auto& p : item.at("processes"))
        rule.processes.push_back(parseProcess(p.get<std::string>()));
    for (const auto& crit : item.at("elements"))
    {
      rule.elements.push_back({ crit.at("symbol").get<std::string>(), crit.value("min_enrichment", 1.0), crit.value("min_ppm", 0.0) });
    }
    rule.minTempC = item.value("min_temp_c", -200.0);
    rule.maxTempC = item.value("max_temp_c", 2000.0);
    rule.minPressureGPa = item.value("min_pressure_gpa", 0.0);
    rule.maxPressureGPa = item.value("max_pressure_gpa", 10.0);
    rule.priority = item.value("priority", 0);
    out.deposits.push_back(std::move(rule));
  }
  out.Validate();
  return out;
}

} // namespace Derivia::Runtime
