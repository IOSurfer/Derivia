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

} // namespace Derivia::Runtime
