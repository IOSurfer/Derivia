#include "DeriviaCore/WorldGen/WeatherSystem.hpp"

#include <algorithm>
#include <cmath>
#include <nlohmann/json.hpp>
#include <sstream>

namespace Derivia::WorldGen
{
namespace
{

bool VecContains(const std::vector<std::string>& vec, const std::string& val)
{
  if (val.empty())
    return false;
  return std::find(vec.begin(), vec.end(), val) != vec.end();
}

std::uint64_t SplitMix64(std::uint64_t x)
{
  x += 0x9E3779B97F4A7C15ULL;
  x = (x ^ (x >> 30)) * 0xBF58476D1CE4E5B9ULL;
  x = (x ^ (x >> 27)) * 0x94D049BB133111EBULL;
  return x ^ (x >> 31);
}

std::uint64_t HashStr64(const std::string& s)
{
  std::uint64_t h = 14695981039346656037ULL;
  for (unsigned char c : s)
  {
    h ^= static_cast<std::uint64_t>(c);
    h *= 1099511628211ULL;
  }
  return h;
}

} // namespace

WeatherCatalog::WeatherCatalog()
{
  LoadDefaults();
}

void WeatherCatalog::LoadDefaults()
{
  profiles_.clear();

  // 1. Clear Skies (universally eligible)
  {
    WeatherProfile p{};
    p.id = "clear";
    p.displayName = "Clear";
    p.displayNameZh = "Clear";
    p.category = "clear";
    p.baseWeight = 2.6;
    p.visuals = { 0.85, 0.15, 0.18, 0.04, 1.0, { 0.56, 0.72, 0.88 }, 1.04, 1.0, 0.0, "none", 0.0, 0.0, 0.0, 0.0 };
    profiles_.push_back(std::move(p));
  }

  // 2. Partly Cloudy
  {
    WeatherProfile p{};
    p.id = "partly_cloudy";
    p.displayName = "Partly Cloudy";
    p.displayNameZh = "Partly Cloudy";
    p.category = "cloudy";
    p.baseWeight = 2.2;
    p.visuals = { 1.05, 0.22, 0.46, 0.12, 1.12, { 0.58, 0.70, 0.82 }, 0.92, 1.04, 0.08, "none", 0.0, 0.0, 0.0, 0.0 };
    profiles_.push_back(std::move(p));
  }

  // 3. Overcast (needs at least light moisture; arid deserts stay crisp/hazy instead of damp overcast)
  {
    WeatherProfile p{};
    p.id = "overcast";
    p.displayName = "Overcast";
    p.displayNameZh = "Overcast";
    p.category = "cloudy";
    p.baseWeight = 1.4;
    p.constraint.minPrecipM = 0.22;
    p.constraint.forbiddenBiomes = { "hot_desert", "salt_flat_desert" };
    p.visuals = { 1.25, 0.28, 0.82, 0.36, 1.45, { 0.52, 0.58, 0.65 }, 0.62, 0.96, 0.35, "none", 0.0, 0.08, 0.0, 0.0 };
    profiles_.push_back(std::move(p));
  }

  // 4. Mist / Valley Fog (humid or coastal temperate/tropical/alpine zones; forbidden in hot/salt deserts)
  {
    WeatherProfile p{};
    p.id = "mist_fog";
    p.displayName = "Mist & Fog";
    p.displayNameZh = "Mist & Fog";
    p.category = "fog";
    p.baseWeight = 0.95;
    p.constraint.minTempC = -6.0;
    p.constraint.maxTempC = 30.0;
    p.constraint.minPrecipM = 0.45;
    p.constraint.forbiddenBiomes = { "hot_desert", "cold_desert", "salt_flat_desert" };
    p.visuals = { 0.45, 0.10, 0.64, 0.22, 4.6, { 0.72, 0.78, 0.84 }, 0.68, 1.08, 0.30, "none", 0.0, 0.18, 0.0, 0.0 };
    profiles_.push_back(std::move(p));
  }

  // 5. Light Rain (strictly above freezing & non-arid!)
  {
    WeatherProfile p{};
    p.id = "light_rain";
    p.displayName = "Light Rain";
    p.displayNameZh = "Light Rain";
    p.category = "rain";
    p.baseWeight = 1.45;
    p.constraint.minTempC = 1.5;
    p.constraint.maxTempC = 42.0;
    p.constraint.minPrecipM = 0.35;
    p.constraint.forbiddenBiomes = { "hot_desert", "cold_desert", "salt_flat_desert", "ice_sheet", "alpine_ice_cap", "polar_pack_ice_sea" };
    p.visuals = { 1.40, 0.32, 0.84, 0.42, 2.25, { 0.46, 0.54, 0.63 }, 0.54, 0.88, 0.42, "rain", 0.45, 0.55, 0.0, 0.0 };
    profiles_.push_back(std::move(p));
  }

  // 6. Heavy Rain (humid belts only)
  {
    WeatherProfile p{};
    p.id = "heavy_rain";
    p.displayName = "Heavy Rain";
    p.displayNameZh = "Heavy Rain";
    p.category = "rain";
    p.baseWeight = 0.95;
    p.constraint.minTempC = 3.5;
    p.constraint.maxTempC = 42.0;
    p.constraint.minPrecipM = 0.75;
    p.constraint.forbiddenBiomes = { "hot_desert", "cold_desert",    "salt_flat_desert", "warm_semi_arid", "temperate_steppe",
                                     "ice_sheet",  "alpine_ice_cap", "polar_tundra",     "polar_fellfield" };
    p.visuals = { 1.95, 0.48, 0.94, 0.60, 3.40, { 0.38, 0.46, 0.56 }, 0.38, 0.76, 0.55, "rain", 0.85, 0.90, 0.0, 0.0 };
    profiles_.push_back(std::move(p));
  }

  // 7. Thunderstorm (warm humid / monsoon / tropical / summer temperate)
  {
    WeatherProfile p{};
    p.id = "thunderstorm";
    p.displayName = "Thunderstorm";
    p.displayNameZh = "Thunderstorm";
    p.category = "storm";
    p.baseWeight = 0.72;
    p.constraint.minTempC = 10.0;
    p.constraint.maxTempC = 44.0;
    p.constraint.minPrecipM = 0.85;
    p.constraint.forbiddenBiomes = { "hot_desert",     "cold_desert",  "salt_flat_desert", "warm_semi_arid", "ice_sheet",
                                     "alpine_ice_cap", "polar_tundra", "polar_fellfield",  "boreal_taiga" };
    p.visuals = { 2.55, 0.72, 0.98, 0.78, 3.85, { 0.28, 0.34, 0.44 }, 0.26, 0.64, 0.68, "rain", 1.0, 1.0, 0.85, 0.0 };
    profiles_.push_back(std::move(p));
  }

  // 8. Light Snow (strictly cold <= 2.5 C, requires some moisture, NEVER in deserts!)
  {
    WeatherProfile p{};
    p.id = "light_snow";
    p.displayName = "Snowfall";
    p.displayNameZh = "Snowfall";
    p.category = "snow";
    p.baseWeight = 1.55;
    p.constraint.minTempC = -65.0;
    p.constraint.maxTempC = 2.5;
    p.constraint.minPrecipM = 0.16;
    p.constraint.forbiddenBiomes = { "hot_desert", "salt_flat_desert", "tropical_rainforest", "tropical_monsoon", "tropical_savanna", "tropical_mangrove" };
    p.visuals = { 1.15, 0.25, 0.78, 0.24, 2.55, { 0.76, 0.82, 0.90 }, 0.64, 1.06, 0.32, "snow", 0.55, 0.12, 0.0, 0.0 };
    profiles_.push_back(std::move(p));
  }

  // 9. Blizzard (strictly sub-zero <= -2.0 C polar/alpine/taiga zones)
  {
    WeatherProfile p{};
    p.id = "blizzard";
    p.displayName = "Blizzard";
    p.displayNameZh = "Blizzard";
    p.category = "blizzard";
    p.baseWeight = 0.90;
    p.constraint.minTempC = -80.0;
    p.constraint.maxTempC = -2.0;
    p.constraint.minPrecipM = 0.18;
    p.constraint.forbiddenBiomes = { "hot_desert", "salt_flat_desert", "tropical_rainforest", "tropical_monsoon", "tropical_savanna", "tropical_mangrove" };
    p.visuals = { 2.75, 0.78, 0.96, 0.48, 6.20, { 0.74, 0.80, 0.89 }, 0.34, 0.92, 0.58, "snow", 1.0, 0.20, 0.0, 0.0 };
    profiles_.push_back(std::move(p));
  }

  // 10. Sandstorm (strictly arid deserts & dry steppes, NEVER in forests/wetlands/oceans/ice!)
  {
    WeatherProfile p{};
    p.id = "sandstorm";
    p.displayName = "Sandstorm";
    p.displayNameZh = "Sandstorm";
    p.category = "sandstorm";
    p.baseWeight = 1.35;
    p.constraint.minTempC = 4.0;
    p.constraint.maxTempC = 58.0;
    p.constraint.minPrecipM = 0.0;
    p.constraint.maxPrecipM = 0.32;
    p.constraint.minElevM = 0.0;
    p.constraint.allowedBiomes = { "hot_desert", "cold_desert", "salt_flat_desert", "warm_semi_arid" };
    p.visuals = { 2.65, 0.76, 0.62, 0.32, 6.80, { 0.82, 0.64, 0.42 }, 0.46, 0.86, 0.45, "sand", 0.95, 0.0, 0.0, 0.92 };
    profiles_.push_back(std::move(p));
  }

  // 11. Heat Haze (hot arid/savanna zones)
  {
    WeatherProfile p{};
    p.id = "heat_haze";
    p.displayName = "Heat Haze";
    p.displayNameZh = "Heat Haze";
    p.category = "heatwave";
    p.baseWeight = 1.60;
    p.constraint.minTempC = 22.0;
    p.constraint.maxTempC = 60.0;
    p.constraint.maxPrecipM = 0.55;
    p.constraint.allowedBiomes = { "hot_desert", "salt_flat_desert", "warm_semi_arid", "tropical_savanna", "mediterranean_scrub" };
    p.visuals = { 0.75, 0.18, 0.10, 0.02, 1.55, { 0.84, 0.76, 0.62 }, 1.16, 1.06, 0.04, "none", 0.0, 0.0, 0.0, 0.28 };
    profiles_.push_back(std::move(p));
  }

  // 12. Volcanic Ashfall (strictly active volcanic landforms!)
  {
    WeatherProfile p{};
    p.id = "volcanic_ash";
    p.displayName = "Volcanic Ashfall";
    p.displayNameZh = "Volcanic Ashfall";
    p.category = "ashfall";
    p.baseWeight = 1.15;
    p.constraint.minElevM = 0.0;
    p.constraint.allowedLandforms = { "stratovolcano", "volcanic_caldera_ring", "flood_basalt_step", "rift_valley" };
    p.visuals = { 1.45, 0.36, 0.88, 0.68, 4.80, { 0.42, 0.38, 0.36 }, 0.40, 0.72, 0.72, "ash", 0.72, 0.0, 0.18, 0.42 };
    profiles_.push_back(std::move(p));
  }
}

bool WeatherCatalog::RegisterProfile(const WeatherProfile& profile)
{
  if (profile.id.empty())
    return false;
  for (auto& existing : profiles_)
  {
    if (existing.id == profile.id)
    {
      existing = profile;
      return true;
    }
  }
  profiles_.push_back(profile);
  return true;
}

bool WeatherCatalog::LoadOverlayJson(const std::string& jsonStr, std::string* outError)
{
  try
  {
    const auto doc = nlohmann::json::parse(jsonStr);
    if (!doc.is_object() || !doc.contains("profiles") || !doc["profiles"].is_array())
    {
      if (outError)
        *outError = "Weather overlay JSON must contain a 'profiles' array.";
      return false;
    }

    auto readStrVec = [](const nlohmann::json& j, const char* key, std::vector<std::string>& dst)
    {
      if (j.contains(key) && j[key].is_array())
      {
        dst.clear();
        for (const auto& item : j[key])
          if (item.is_string())
            dst.push_back(item.get<std::string>());
      }
    };

    for (const auto& jp : doc["profiles"])
    {
      if (!jp.is_object() || !jp.contains("id") || !jp["id"].is_string())
        continue;
      const std::string id = jp["id"].get<std::string>();
      WeatherProfile p{};
      if (const auto* ex = FindProfile(id))
        p = *ex;
      p.id = id;
      p.displayName = jp.value("display_name", p.displayName.empty() ? id : p.displayName);
      p.displayNameZh = jp.value("display_name_zh", p.displayNameZh.empty() ? p.displayName : p.displayNameZh);
      p.category = jp.value("category", p.category);
      p.baseWeight = jp.value("base_weight", p.baseWeight);

      if (jp.contains("constraints") && jp["constraints"].is_object())
      {
        const auto& jc = jp["constraints"];
        p.constraint.minTempC = jc.value("min_temp_c", p.constraint.minTempC);
        p.constraint.maxTempC = jc.value("max_temp_c", p.constraint.maxTempC);
        p.constraint.minPrecipM = jc.value("min_precip_m", p.constraint.minPrecipM);
        p.constraint.maxPrecipM = jc.value("max_precip_m", p.constraint.maxPrecipM);
        p.constraint.minElevM = jc.value("min_elev_m", p.constraint.minElevM);
        p.constraint.maxElevM = jc.value("max_elev_m", p.constraint.maxElevM);
        p.constraint.maxCoastalDist = jc.value("max_coastal_dist", p.constraint.maxCoastalDist);
        readStrVec(jc, "allowed_biomes", p.constraint.allowedBiomes);
        readStrVec(jc, "forbidden_biomes", p.constraint.forbiddenBiomes);
        readStrVec(jc, "allowed_landforms", p.constraint.allowedLandforms);
        readStrVec(jc, "forbidden_landforms", p.constraint.forbiddenLandforms);
      }

      if (jp.contains("visuals") && jp["visuals"].is_object())
      {
        const auto& jv = jp["visuals"];
        p.visuals.windStrength = jv.value("wind_strength", p.visuals.windStrength);
        p.visuals.windGustiness = jv.value("wind_gustiness", p.visuals.windGustiness);
        p.visuals.cloudCoverage = jv.value("cloud_coverage", p.visuals.cloudCoverage);
        p.visuals.cloudDarkness = jv.value("cloud_darkness", p.visuals.cloudDarkness);
        p.visuals.fogDensityMul = jv.value("fog_density_mul", p.visuals.fogDensityMul);
        if (jv.contains("fog_tint") && jv["fog_tint"].is_array() && jv["fog_tint"].size() >= 3)
        {
          p.visuals.fogTint[0] = jv["fog_tint"][0].get<double>();
          p.visuals.fogTint[1] = jv["fog_tint"][1].get<double>();
          p.visuals.fogTint[2] = jv["fog_tint"][2].get<double>();
        }
        p.visuals.sunEnergyMul = jv.value("sun_energy_mul", p.visuals.sunEnergyMul);
        p.visuals.ambientEnergyMul = jv.value("ambient_energy_mul", p.visuals.ambientEnergyMul);
        p.visuals.skyDesaturate = jv.value("sky_desaturate", p.visuals.skyDesaturate);
        p.visuals.precipType = jv.value("precip_type", p.visuals.precipType);
        p.visuals.precipIntensity = jv.value("precip_intensity", p.visuals.precipIntensity);
        p.visuals.groundWetness = jv.value("ground_wetness", p.visuals.groundWetness);
        p.visuals.lightningRate = jv.value("lightning_rate", p.visuals.lightningRate);
        p.visuals.sandHaze = jv.value("sand_haze", p.visuals.sandHaze);
      }

      RegisterProfile(p);
    }
    return true;
  }
  catch (const std::exception& e)
  {
    if (outError)
      *outError = e.what();
    return false;
  }
}

const WeatherProfile* WeatherCatalog::FindProfile(const std::string& id) const
{
  for (const auto& p : profiles_)
  {
    if (p.id == id)
      return &p;
  }
  return nullptr;
}

WeatherCandidate WeatherCatalog::CheckEligibility(const WeatherProfile& p, const WeatherSiteContext& site) const
{
  WeatherCandidate out{};
  out.id = p.id;
  out.eligible = false;
  out.weight = 0.0;

  const auto& c = p.constraint;
  if (site.tempC < c.minTempC)
  {
    std::ostringstream oss;
    oss << "temp " << site.tempC << " C < min " << c.minTempC << " C";
    out.reason = oss.str();
    return out;
  }
  if (site.tempC > c.maxTempC)
  {
    std::ostringstream oss;
    oss << "temp " << site.tempC << " C > max " << c.maxTempC << " C";
    out.reason = oss.str();
    return out;
  }
  if (site.precipM < c.minPrecipM)
  {
    std::ostringstream oss;
    oss << "precip " << site.precipM << " m/yr < min " << c.minPrecipM << " m/yr";
    out.reason = oss.str();
    return out;
  }
  if (site.precipM > c.maxPrecipM)
  {
    std::ostringstream oss;
    oss << "precip " << site.precipM << " m/yr > max " << c.maxPrecipM << " m/yr";
    out.reason = oss.str();
    return out;
  }
  if (site.elevM < c.minElevM || site.elevM > c.maxElevM)
  {
    std::ostringstream oss;
    oss << "elev " << site.elevM << " m outside [" << c.minElevM << ", " << c.maxElevM << "]";
    out.reason = oss.str();
    return out;
  }
  if (c.maxCoastalDist <= 1.0 && site.coastalDist > c.maxCoastalDist)
  {
    out.reason = "too far inland for coastal weather";
    return out;
  }
  if (!c.forbiddenBiomes.empty() && VecContains(c.forbiddenBiomes, site.biomeId))
  {
    out.reason = "forbidden in biome '" + site.biomeId + "'";
    return out;
  }
  if (!c.allowedBiomes.empty() && !VecContains(c.allowedBiomes, site.biomeId))
  {
    out.reason = "restricted to specific biomes (not '" + site.biomeId + "')";
    return out;
  }
  if (!c.forbiddenLandforms.empty() && VecContains(c.forbiddenLandforms, site.landformId))
  {
    out.reason = "forbidden in landform '" + site.landformId + "'";
    return out;
  }
  if (!c.allowedLandforms.empty() && !VecContains(c.allowedLandforms, site.landformId))
  {
    out.reason = "restricted to specific landforms (not '" + site.landformId + "')";
    return out;
  }

  // Climate-proportional dynamic weighting inside valid range
  double w = std::max(0.05, p.baseWeight);
  if (p.category == "rain" || p.category == "storm")
    w *= std::clamp(0.45 + site.precipM * 0.72, 0.30, 2.20);
  else if (p.category == "snow" || p.category == "blizzard")
    w *= std::clamp(0.60 + (-site.tempC) * 0.04, 0.45, 2.10);
  else if (p.category == "sandstorm")
    w *= std::clamp(1.25 - site.precipM * 2.5, 0.35, 1.80);
  else if (p.category == "clear")
    w *= std::clamp(1.35 - site.precipM * 0.35, 0.55, 1.85);

  out.eligible = true;
  out.weight = w;
  out.reason = "eligible";
  return out;
}

WeatherEvaluationResult WeatherCatalog::EvaluateSite(const WeatherSiteContext& site) const
{
  WeatherEvaluationResult res{};
  res.candidates.reserve(profiles_.size());
  for (const auto& p : profiles_)
  {
    auto cand = CheckEligibility(p, site);
    if (cand.eligible)
      res.totalWeight += cand.weight;
    res.candidates.push_back(std::move(cand));
  }
  std::sort(res.candidates.begin(),
            res.candidates.end(),
            [](const WeatherCandidate& a, const WeatherCandidate& b)
            {
              if (a.eligible != b.eligible)
                return a.eligible > b.eligible;
              return a.weight > b.weight;
            });
  if (!res.candidates.empty() && res.candidates.front().eligible)
    res.chosenId = res.candidates.front().id;
  else
    res.chosenId = "clear";
  return res;
}

std::string WeatherCatalog::PickDeterministicWeather(const WeatherSiteContext& site, std::uint64_t worldSeed, int simDay, int timeBucket) const
{
  const auto eval = EvaluateSite(site);
  if (eval.totalWeight <= 1e-6)
    return "clear";
  std::uint64_t h =
    worldSeed ^ (static_cast<std::uint64_t>(simDay) * 0x9E3779B97F4A7C15ULL) ^ (static_cast<std::uint64_t>(timeBucket) * 0xBF58476D1CE4E5B9ULL) ^ HashStr64(site.biomeId);
  const double u = static_cast<double>(SplitMix64(h) & 0xFFFFFFULL) / static_cast<double>(0x1000000ULL);
  double target = u * eval.totalWeight;
  for (const auto& c : eval.candidates)
  {
    if (!c.eligible)
      continue;
    target -= c.weight;
    if (target <= 0.0)
      return c.id;
  }
  return eval.chosenId;
}

} // namespace Derivia::WorldGen
