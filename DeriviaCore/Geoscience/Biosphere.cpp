#include "Biosphere.hpp"
#include "DeriviaCore/Math/Noise.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>
#include <stdexcept>
#include <unordered_set>

namespace Derivia::Geo
{
namespace
{
double BoxDistanceSq(double x, double lo, double hi, double scale)
{
  if (x < lo)
  {
    const double d = (lo - x) / scale;
    return d * d;
  }
  if (x > hi)
  {
    const double d = (x - hi) / scale;
    return d * d;
  }
  return 0.0;
}
} // namespace

BiomeClass ParseBiomeClassKey(std::string_view key)
{
  if (key == "ice_sheet")
    return BiomeClass::IceSheet;
  if (key == "polar_tundra")
    return BiomeClass::PolarTundra;
  if (key == "boreal_taiga")
    return BiomeClass::BorealTaiga;
  if (key == "temperate_rainforest")
    return BiomeClass::TemperateRainforest;
  if (key == "temperate_forest")
    return BiomeClass::TemperateForest;
  if (key == "temperate_steppe")
    return BiomeClass::TemperateSteppe;
  if (key == "mediterranean_scrub")
    return BiomeClass::MediterraneanScrub;
  if (key == "subtropical_desert")
    return BiomeClass::SubtropicalDesert;
  if (key == "tropical_savanna")
    return BiomeClass::TropicalSavanna;
  if (key == "tropical_rainforest")
    return BiomeClass::TropicalRainforest;
  if (key == "coastal_shelf")
    return BiomeClass::CoastalShelf;
  if (key == "deep_ocean")
    return BiomeClass::DeepOcean;
  throw std::invalid_argument("Unknown biome_class key: " + std::string(key));
}

std::string_view BiomeClassKey(BiomeClass b)
{
  switch (b)
  {
    case BiomeClass::IceSheet: return "ice_sheet";
    case BiomeClass::PolarTundra: return "polar_tundra";
    case BiomeClass::BorealTaiga: return "boreal_taiga";
    case BiomeClass::TemperateRainforest: return "temperate_rainforest";
    case BiomeClass::TemperateForest: return "temperate_forest";
    case BiomeClass::TemperateSteppe: return "temperate_steppe";
    case BiomeClass::MediterraneanScrub: return "mediterranean_scrub";
    case BiomeClass::SubtropicalDesert: return "subtropical_desert";
    case BiomeClass::TropicalSavanna: return "tropical_savanna";
    case BiomeClass::TropicalRainforest: return "tropical_rainforest";
    case BiomeClass::CoastalShelf: return "coastal_shelf";
    case BiomeClass::DeepOcean: return "deep_ocean";
  }
  return "temperate_forest";
}

void BiomeCatalog::Validate() const
{
  if (biomes.empty())
    throw std::invalid_argument("BiomeCatalog must contain at least one BiomeRule");
  std::unordered_set<std::string> seenIds;
  for (const auto& b : biomes)
  {
    if (b.id.empty() || b.name.empty())
      throw std::invalid_argument("BiomeRule id and name must not be empty");
    if (!seenIds.insert(b.id).second)
      throw std::invalid_argument("Duplicate BiomeRule id: " + b.id);
    if (!std::isfinite(b.minTempC) || !std::isfinite(b.maxTempC) || b.minTempC > b.maxTempC)
      throw std::invalid_argument("Invalid temperature bounds for biome: " + b.id);
    if (!std::isfinite(b.minPrecipMYr) || !std::isfinite(b.maxPrecipMYr) || b.minPrecipMYr > b.maxPrecipMYr)
      throw std::invalid_argument("Invalid precipitation bounds for biome: " + b.id);
    if (!std::isfinite(b.minElevM) || !std::isfinite(b.maxElevM) || b.minElevM > b.maxElevM)
      throw std::invalid_argument("Invalid elevation bounds for biome: " + b.id);
    if (!std::isfinite(b.maxSlopeRad) || b.maxSlopeRad <= 0.0)
      throw std::invalid_argument("Invalid maxSlopeRad for biome: " + b.id);
    if (!std::isfinite(b.soilDepthM) || b.soilDepthM < 0.0 || !std::isfinite(b.nppScale) || b.nppScale < 0.0)
      throw std::invalid_argument("Invalid soil or NPP parameter for biome: " + b.id);
    for (int ch : b.rgb)
      if (ch < 0 || ch > 255)
        throw std::invalid_argument("Biome RGB channel out of [0, 255] for: " + b.id);
    b.extraConditions.Validate();
  }
  if (!succession.states.empty())
    succession.Validate();
}

const BiomeRule* BiomeCatalog::Find(std::string_view id) const
{
  for (const auto& b : biomes)
    if (b.id == id)
      return &b;
  return nullptr;
}

const BiomeRule* BiomeCatalog::Classify(double tempC, double precipMYr, double elevationM, double slopeRad, const ConditionContext* extraCtx) const
{
  if (biomes.empty())
    return nullptr;

  ConditionContext ctx;
  ctx.lookupMetric = [&](std::string_view key, double& out) -> bool
  {
    if (extraCtx && extraCtx->lookupMetric && extraCtx->lookupMetric(key, out))
      return true;
    if (key == "temp_c")
    {
      out = tempC;
      return true;
    }
    if (key == "precip_m_yr")
    {
      out = precipMYr;
      return true;
    }
    if (key == "elevation_m")
    {
      out = elevationM;
      return true;
    }
    if (key == "slope_rad")
    {
      out = slopeRad;
      return true;
    }
    return false;
  };
  ctx.hasTag = [&](std::string_view tag) -> bool
  {
    if (extraCtx && extraCtx->hasTag && extraCtx->hasTag(tag))
      return true;
    if (tag == "marine")
      return elevationM < 0.0;
    if (tag == "land")
      return elevationM >= 0.0;
    return false;
  };

  std::vector<size_t> order(biomes.size());
  std::iota(order.begin(), order.end(), 0);
  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return biomes[a].priority > biomes[b].priority; });

  for (size_t idx : order)
  {
    const auto& b = biomes[idx];
    if (tempC < b.minTempC || tempC > b.maxTempC)
      continue;
    if (precipMYr < b.minPrecipMYr || precipMYr > b.maxPrecipMYr)
      continue;
    if (elevationM < b.minElevM || elevationM > b.maxElevM)
      continue;
    if (slopeRad > b.maxSlopeRad)
      continue;
    if (!EvaluateCondition(b.extraConditions, ctx))
      continue;
    return &b;
  }

  // Fallback to closest matching domain (marine vs terrestrial) if an extreme point sits outside envelopes.
  const bool wantMarine = elevationM < 0.0;
  const BiomeRule* best = nullptr;
  double bestDist = std::numeric_limits<double>::infinity();
  for (size_t idx : order)
  {
    const auto& b = biomes[idx];
    const bool ruleMarine = b.maxElevM <= 0.0;
    const double domainPenalty = (wantMarine != ruleMarine) ? 1000.0 : 0.0;
    const double d2 = domainPenalty + BoxDistanceSq(tempC, b.minTempC, b.maxTempC, 10.0) + BoxDistanceSq(precipMYr, b.minPrecipMYr, b.maxPrecipMYr, 0.5)
                      + BoxDistanceSq(elevationM, b.minElevM, b.maxElevM, 1000.0) + BoxDistanceSq(slopeRad, 0.0, b.maxSlopeRad, 0.5);
    if (d2 < bestDist)
    {
      bestDist = d2;
      best = &b;
    }
  }
  return best ? best : &biomes.front();
}

BiomeCatalog DefaultBiomeCatalog()
{
  BiomeCatalog cat;
  cat.biomes = {
    { "deep_ocean", "Pelagic & Abyssal Ocean", BiomeClass::DeepOcean, 100, -5.0, 40.0, 0.0, 10.0, -15000.0, -200.0, 1.6, {}, 0.2, 0.0, 0.0, 0.0, 0.2, { 18, 66, 118 } },
    { "coastal_shelf", "Coastal Neritic & Reef Shelf", BiomeClass::CoastalShelf, 95, -5.0, 40.0, 0.0, 10.0, -200.0, -0.0001, 1.6, {}, 0.5, 0.0, 0.0, 0.0, 0.45, { 46, 148, 178 } },
    { "ice_sheet", "Glacial Ice Sheet", BiomeClass::IceSheet, 90, -80.0, -2.0, 0.0, 10.0, 0.0, 15000.0, 1.6, {}, 0.02, 0.0, 0.0, 0.0, 0.0, { 230, 245, 255 } },
    { "polar_tundra", "Alpine & Polar Tundra", BiomeClass::PolarTundra, 80, -12.0, 4.0, 0.05, 10.0, 0.0, 15000.0, 1.6, {}, 0.25, 0.02, 0.25, 0.55, 0.55, { 146, 162, 134 } },
    { "boreal_taiga", "Boreal Taiga", BiomeClass::BorealTaiga, 70, -3.0, 8.5, 0.32, 10.0, 0.0, 3200.0, 0.9, {}, 0.7, 0.72, 0.3, 0.2, 0.85, { 56, 98, 76 } },
    { "temperate_rainforest",
      "Temperate Rainforest",
      BiomeClass::TemperateRainforest,
      65,
      6.0,
      19.0,
      1.55,
      10.0,
      0.0,
      2500.0,
      0.85,
      {},
      1.8,
      0.92,
      0.5,
      0.25,
      1.15,
      { 42, 118, 72 } },
    { "temperate_forest", "Temperate Deciduous Forest", BiomeClass::TemperateForest, 60, 6.0, 19.0, 0.72, 1.6, 0.0, 2600.0, 0.85, {}, 1.4, 0.78, 0.42, 0.35, 1.0, { 82, 146, 82 } },
    { "tropical_rainforest",
      "Tropical Rainforest",
      BiomeClass::TropicalRainforest,
      65,
      19.0,
      45.0,
      1.55,
      10.0,
      0.0,
      2000.0,
      0.85,
      {},
      2.2,
      0.98,
      0.6,
      0.18,
      1.25,
      { 32, 126, 58 } },
    { "mediterranean_scrub",
      "Mediterranean Chaparral",
      BiomeClass::MediterraneanScrub,
      55,
      12.0,
      22.0,
      0.35,
      0.85,
      0.0,
      2000.0,
      0.9,
      {},
      0.65,
      0.28,
      0.7,
      0.4,
      0.85,
      { 146, 152, 84 } },
    { "tropical_savanna", "Tropical Savanna", BiomeClass::TropicalSavanna, 55, 19.0, 45.0, 0.42, 1.55, 0.0, 2400.0, 0.9, {}, 1.2, 0.26, 0.35, 0.82, 0.95, { 182, 174, 78 } },
    { "temperate_steppe",
      "Temperate Steppe & Grassland",
      BiomeClass::TemperateSteppe,
      50,
      2.0,
      19.0,
      0.25,
      0.75,
      0.0,
      3200.0,
      1.0,
      {},
      1.1,
      0.08,
      0.28,
      0.85,
      0.85,
      { 168, 178, 98 } },
    { "subtropical_desert",
      "Subtropical Arid Desert",
      BiomeClass::SubtropicalDesert,
      40,
      12.0,
      50.0,
      0.0,
      0.42,
      0.0,
      4000.0,
      1.2,
      {},
      0.15,
      0.01,
      0.08,
      0.06,
      0.25,
      { 216, 186, 122 } },
  };
  cat.Validate();
  return cat;
}

void EcologyCatalog::Validate() const
{
  if (!std::isfinite(orbitalSubstepsPerKyr) || orbitalSubstepsPerKyr <= 0.0)
    throw std::invalid_argument("orbitalSubstepsPerKyr must be positive");
  if (!std::isfinite(tempRelaxation) || tempRelaxation <= 0.0 || tempRelaxation > 1.0)
    throw std::invalid_argument("tempRelaxation must be in (0, 1]");
  if (!std::isfinite(precipRelaxation) || precipRelaxation <= 0.0 || precipRelaxation > 1.0)
    throw std::invalid_argument("precipRelaxation must be in (0, 1]");
  if (!std::isfinite(monsoonPeriodKyr) || monsoonPeriodKyr <= 0.0)
    throw std::invalid_argument("monsoonPeriodKyr must be positive");
  if (!std::isfinite(nppMaxKgCM2Yr) || nppMaxKgCM2Yr <= 0.0 || !std::isfinite(biomassTurnoverYr) || biomassTurnoverYr <= 0.0)
    throw std::invalid_argument("Ecology NPP parameters must be positive");
  if (!std::isfinite(successionRatePerKyr) || successionRatePerKyr < 0.0)
    throw std::invalid_argument("successionRatePerKyr must be non-negative");
  if (!regimeMachine.states.empty())
    regimeMachine.Validate();
}

EcologyCatalog DefaultEcologyCatalog()
{
  EcologyCatalog eco{};
  eco.regimeMachine.id = "climate_regime";
  eco.regimeMachine.initialState = "Interglacial";
  eco.regimeMachine.states = { "Interglacial", "Glacial", "Pluvial" };
  eco.regimeMachine.transitions = {
    { "enter_glacial",
      "*",
      "Glacial",
      20,
      1.0,
      { { { "mean_temp_c", CompareOp::Less, 8.0 }, { "ice_fraction", CompareOp::GreaterEqual, 0.18 } }, {}, {}, false },
      "GlaciationOnset" },
    { "enter_pluvial", "*", "Pluvial", 10, 1.0, { { { "mean_precip_m_yr", CompareOp::GreaterEqual, 1.15 } }, {}, {}, true }, "MonsoonShift" },
    { "return_interglacial",
      "*",
      "Interglacial",
      5,
      1.0,
      { { { "mean_temp_c", CompareOp::GreaterEqual, 9.0 }, { "mean_precip_m_yr", CompareOp::Less, 1.15 } }, {}, {}, true },
      "BiomeShift" },
  };
  eco.Validate();
  return eco;
}

BiomeClass ClassifyBiome(double tempC, double precipMYr, double elevationM, double slopeRad)
{
  if (elevationM < -200.0)
    return BiomeClass::DeepOcean;
  if (elevationM < 0.0)
    return BiomeClass::CoastalShelf;
  if (tempC < -2.0 || (elevationM > 4200.0 && tempC < 2.0))
    return BiomeClass::IceSheet;
  if (tempC < 3.5 || slopeRad > 0.65)
    return BiomeClass::PolarTundra;
  if (tempC < 8.5)
    return precipMYr >= 0.32 ? BiomeClass::BorealTaiga : BiomeClass::TemperateSteppe;
  if (tempC < 19.0)
  {
    if (precipMYr >= 1.55)
      return BiomeClass::TemperateRainforest;
    if (precipMYr >= 0.72)
      return BiomeClass::TemperateForest;
    if (tempC >= 12.0 && precipMYr >= 0.35)
      return BiomeClass::MediterraneanScrub;
    return precipMYr >= 0.25 ? BiomeClass::TemperateSteppe : BiomeClass::SubtropicalDesert;
  }
  if (precipMYr >= 1.55)
    return BiomeClass::TropicalRainforest;
  if (precipMYr >= 0.42)
    return BiomeClass::TropicalSavanna;
  return BiomeClass::SubtropicalDesert;
}

namespace
{
void StepOrbitalClimate(BiosphereState& st, double dtKyr, double volcanicCoolingOverride)
{
  const EcologyCatalog defaultEco = DefaultEcologyCatalog();
  const EcologyCatalog& eco = st.ecologyCatalog ? *st.ecologyCatalog : defaultEco;

  const int substeps = std::max(1, static_cast<int>(std::llround(dtKyr * eco.orbitalSubstepsPerKyr)));
  st.orbit = IntegrateOrbit(st.orbit, dtKyr * 1000.0, substeps);
  const int n = st.grid->Size();
  const double coolScale = volcanicCoolingOverride >= 0.0 ? volcanicCoolingOverride : eco.volcanicCoolingC;
  const double pulseCooling = coolScale * std::max(0.0, Math::Simplex2D(st.elapsedKyr * 0.08, 0.5, st.seed));

  for (int i = 0; i < n; ++i)
  {
    const auto& base = st.baseSurface->cells[i];
    const double lat = std::asin(std::clamp(st.grid->Center(i).z(), -1.0, 1.0));
    double minI = 1e9, maxI = 0.0;
    for (int s = 0; s < 4; ++s)
    {
      const double ins = SeasonalInsolation(lat, s, 4, st.orbit);
      minI = std::min(minI, ins);
      maxI = std::max(maxI, ins);
    }
    const double meanI = 0.5 * (minI + maxI);
    const double obliqAnomaly = (meanI - 275.0) * 0.015;
    const double vegAlbedoFeedback = base.waterDepthMeters == 0.0 ? eco.vegAlbedoFeedbackC * st.cells[i].vegetationCover : 0.0;
    const double targetT = base.temperatureC + obliqAnomaly + vegAlbedoFeedback - pulseCooling;

    st.cells[i].meanTempC = (1.0 - eco.tempRelaxation) * st.cells[i].meanTempC + eco.tempRelaxation * targetT;
    st.cells[i].seasonalTempAmpC = std::clamp((maxI - minI) * 0.035 * (base.waterDepthMeters > 0.0 ? 0.35 : 1.0), 0.5, 28.0);

    const double monsoonBoost = 1.0 + eco.monsoonAmplitude * std::sin(2.0 * std::numbers::pi * st.elapsedKyr / eco.monsoonPeriodKyr);
    const double targetP = std::max(0.01, base.precipitationMetersYr * std::clamp(monsoonBoost, 0.75, 1.35));
    st.cells[i].meanPrecipMYr = (1.0 - eco.precipRelaxation) * st.cells[i].meanPrecipMYr + eco.precipRelaxation * targetP;
  }
}

void StepBiomeSuccession(BiosphereState& st, double dtKyr)
{
  const BiomeCatalog defaultBio = DefaultBiomeCatalog();
  const EcologyCatalog defaultEco = DefaultEcologyCatalog();
  const BiomeCatalog& bioCat = st.biomeCatalog ? *st.biomeCatalog : defaultBio;
  const EcologyCatalog& eco = st.ecologyCatalog ? *st.ecologyCatalog : defaultEco;

  const int n = st.grid->Size();
  const double relax = 1.0 - std::exp(-eco.successionRatePerKyr * std::max(0.1, dtKyr));
  for (int i = 0; i < n; ++i)
  {
    const auto& base = st.baseSurface->cells[i];
    auto& c = st.cells[i];
    const BiomeClass prev = c.biome;
    const std::string prevId = c.biomeId;

    MapConditionContext extra;
    extra.metrics = st.customMetrics;
    extra.metrics["biomass_kg_c_m2"] = c.biomassKgCM2;
    extra.metrics["soil_depth_m"] = c.soilDepthMeters;
    extra.metrics["vegetation_cover"] = c.vegetationCover;
    extra.metrics["ocean_fraction"] = base.oceanFraction;
    extra.metrics["discharge_m3_s"] = base.dischargeM3S;
    extra.tags.insert(st.regimeState);

    const ConditionContext extraView = extra.View();
    const BiomeRule* rule = bioCat.Classify(c.meanTempC, c.meanPrecipMYr, base.elevationMeters, 0.0, &extraView);
    if (rule != nullptr)
    {
      c.biome = rule->legacyClass;
      c.biomeId = rule->id;
    }
    else
    {
      c.biome = ClassifyBiome(c.meanTempC, c.meanPrecipMYr, base.elevationMeters);
      c.biomeId = std::string(BiomeClassKey(c.biome));
    }

    if (!bioCat.succession.states.empty() && !c.biomeId.empty())
    {
      const double roll = Math::Hash01(Math::Hash2D(i, static_cast<int>(st.elapsedKyr * 10.0), st.seed));
      extra.metrics["temp_c"] = c.meanTempC;
      extra.metrics["precip_m_yr"] = c.meanPrecipMYr;
      extra.metrics["elevation_m"] = base.elevationMeters;
      const auto res = StepStateMachine(bioCat.succession, c.biomeId, extra.View(), roll);
      if (res.transitioned)
      {
        if (const BiomeRule* target = bioCat.Find(res.nextState))
        {
          c.biome = target->legacyClass;
          c.biomeId = target->id;
          rule = target;
        }
      }
    }

    if (base.waterDepthMeters > 0.0)
    {
      c.nppKgCM2Yr = (base.waterDepthMeters < 200.0 && c.meanTempC > 18.0) ? 0.35 : 0.12;
      c.biomassKgCM2 = 0.02;
      c.vegetationCover = 0.0;
      c.soilDepthMeters = base.waterDepthMeters < 200.0 ? 0.45 : 0.20;
      if (prev != BiomeClass::CoastalShelf && c.biome == BiomeClass::CoastalShelf && st.events.size() < 256)
        st.events.push_back({ st.elapsedKyr, i, EraEventType::ReefExpansion, "Neritic carbonate reef shelf established" });
      continue;
    }

    const double nppScale = rule ? rule->nppScale : 1.0;
    const double nppT = eco.nppMaxKgCM2Yr / (1.0 + std::exp(1.315 - 0.119 * c.meanTempC));
    const double nppP = eco.nppMaxKgCM2Yr * (1.0 - std::exp(-0.664 * c.meanPrecipMYr));
    c.nppKgCM2Yr = c.biome == BiomeClass::IceSheet ? 0.0 : std::min(nppT, nppP) * nppScale;
    const double eqBiomass = c.nppKgCM2Yr * eco.biomassTurnoverYr;
    c.biomassKgCM2 += relax * (eqBiomass - c.biomassKgCM2);
    c.vegetationCover = std::clamp(c.biomassKgCM2 / std::max(1.0, eco.biomassTurnoverYr), 0.0, 0.98);
    const double soilBase = rule ? std::max(0.05, rule->soilDepthM * 0.45) : 0.25;
    const double alluvialBonus = base.elevationMeters < 900.0 ? std::min(1.6, 0.28 * std::log10(1.0 + base.dischargeM3S)) : 0.0;
    const double eqSoil = std::clamp(soilBase + 1.55 * c.vegetationCover + 0.35 * std::min(2.5, c.meanPrecipMYr) + alluvialBonus, 0.05, 4.5);
    c.soilDepthMeters += eco.soilRelaxationScale * relax * (eqSoil - c.soilDepthMeters);

    if ((prev != c.biome || prevId != c.biomeId) && st.events.size() < 256)
    {
      const EraEventType et = (c.biome == BiomeClass::IceSheet) ? EraEventType::GlaciationOnset : EraEventType::BiomeShift;
      st.events.push_back({ st.elapsedKyr, i, et, c.biome == BiomeClass::IceSheet ? "Continental ice sheet advance" : "Ecological biome transition" });
    }
  }
}

void StepGeologicalPulse(BiosphereState& st, double dtKyr, double intervalOverride, double dropOverride)
{
  const EcologyCatalog defaultEco = DefaultEcologyCatalog();
  const EcologyCatalog& eco = st.ecologyCatalog ? *st.ecologyCatalog : defaultEco;
  const double intervalKyr = intervalOverride > 0.0 ? intervalOverride : eco.pulseIntervalKyr;
  const double volcanicDropC = dropOverride >= 0.0 ? dropOverride : eco.pulseVolcanicDropC;

  if (!(intervalKyr > 0.0))
    return;
  const int prevTick = static_cast<int>(std::floor(std::max(0.0, st.elapsedKyr - dtKyr) / intervalKyr));
  const int curTick = static_cast<int>(std::floor(st.elapsedKyr / intervalKyr));
  if (curTick > prevTick && !st.cells.empty())
  {
    const int n = static_cast<int>(st.cells.size());
    const int hotCell = static_cast<int>(Math::Hash2D(curTick, 17, st.seed) % static_cast<std::uint64_t>(n));
    st.cells[hotCell].meanTempC -= volcanicDropC;
    st.cells[hotCell].meanPrecipMYr *= 1.15;
    if (st.events.size() < 256)
      st.events.push_back({ st.elapsedKyr, hotCell, EraEventType::VolcanicWinter, "Regional flood-volcanic aerosol pulse" });
  }
}
} // namespace

BiosphereOperator SeasonalOrbitalClimateOp(double volcanicCoolingC)
{
  return [volcanicCoolingC](BiosphereState& st, double dtKyr) { StepOrbitalClimate(st, dtKyr, volcanicCoolingC); };
}

BiosphereOperator BiomeSuccessionOp()
{
  return [](BiosphereState& st, double dtKyr) { StepBiomeSuccession(st, dtKyr); };
}

BiosphereOperator GeologicalPulseOp(double intervalKyr, double volcanicDropC)
{
  return [intervalKyr, volcanicDropC](BiosphereState& st, double dtKyr) { StepGeologicalPulse(st, dtKyr, intervalKyr, volcanicDropC); };
}

MechanismGraph<BiosphereState> DefaultBiospherePipeline(const EcologyCatalog& ecology)
{
  ecology.Validate();
  MechanismGraph<BiosphereState> graph;
  graph.Register({
    "orbital_climate",
    {},
    { "orbit", "vegetation" },
    { "climate", "orbit" },
    true,
    {},
    [cool = ecology.volcanicCoolingC](BiosphereState& st, double dtKyr) { StepOrbitalClimate(st, dtKyr, cool); },
  });
  graph.Register({
    "geological_pulse",
    { "orbital_climate" },
    { "climate" },
    { "climate", "events" },
    true,
    {},
    [interval = ecology.pulseIntervalKyr, drop = ecology.pulseVolcanicDropC](BiosphereState& st, double dtKyr) { StepGeologicalPulse(st, dtKyr, interval, drop); },
  });
  graph.Register({
    "biome_succession",
    { "orbital_climate", "geological_pulse" },
    { "climate", "regime" },
    { "biome", "biomass", "soil", "events" },
    true,
    {},
    [](BiosphereState& st, double dtKyr) { StepBiomeSuccession(st, dtKyr); },
  });
  graph.Register({
    "regime_state_machine",
    { "biome_succession" },
    { "climate", "biome" },
    { "regime", "events" },
    true,
    {},
    [defaultRegime = ecology.regimeMachine](BiosphereState& st, double)
    {
      const EcologyCatalog* ecoPtr = st.ecologyCatalog;
      const StateMachineSpec& sm = (ecoPtr && !ecoPtr->regimeMachine.states.empty()) ? ecoPtr->regimeMachine : defaultRegime;
      if (sm.states.empty() || st.cells.empty())
        return;

      double tSum = 0.0, pSum = 0.0, iceArea = 0.0, totalArea = 0.0;
      for (int i = 0; i < st.grid->Size(); ++i)
      {
        const double a = st.grid->CellArea(i, st.radiusMeters);
        totalArea += a;
        tSum += a * st.cells[i].meanTempC;
        pSum += a * st.cells[i].meanPrecipMYr;
        if (st.cells[i].biome == BiomeClass::IceSheet)
          iceArea += a;
      }
      MapConditionContext ctx;
      ctx.metrics = st.customMetrics;
      ctx.metrics["mean_temp_c"] = totalArea > 0.0 ? tSum / totalArea : 15.0;
      ctx.metrics["mean_precip_m_yr"] = totalArea > 0.0 ? pSum / totalArea : 1.0;
      ctx.metrics["ice_fraction"] = totalArea > 0.0 ? iceArea / totalArea : 0.0;
      ctx.tags.insert(st.regimeState);

      const double roll = Math::Hash01(Math::Hash2D(static_cast<int>(st.elapsedKyr * 100.0), 31, st.seed));
      const auto res = StepStateMachine(sm, st.regimeState, ctx.View(), roll);
      if (res.transitioned && res.nextState != st.regimeState)
      {
        st.regimeState = res.nextState;
        if (st.events.size() < 256)
        {
          EraEventType et = EraEventType::BiomeShift;
          if (res.eventTag == "GlaciationOnset")
            et = EraEventType::GlaciationOnset;
          else if (res.eventTag == "MonsoonShift")
            et = EraEventType::MonsoonShift;
          st.events.push_back({ st.elapsedKyr, 0, et, "Planetary regime shifted to " + st.regimeState });
        }
      }
    },
  });
  graph.Register({
    "event_rules",
    { "regime_state_machine" },
    { "climate", "regime", "custom_metrics" },
    { "climate", "custom_events", "custom_metrics" },
    true,
    {},
    [](BiosphereState& st, double)
    {
      if (!st.eventCatalog || st.cells.empty() || !st.grid)
        return;
      double tSum = 0.0, pSum = 0.0, totalArea = 0.0;
      for (int i = 0; i < st.grid->Size(); ++i)
      {
        const double a = st.grid->CellArea(i, st.radiusMeters);
        totalArea += a;
        tSum += a * st.cells[i].meanTempC;
        pSum += a * st.cells[i].meanPrecipMYr;
      }
      MapConditionContext ctx;
      ctx.metrics = st.customMetrics;
      ctx.metrics["mean_temp_c"] = totalArea > 0.0 ? tSum / totalArea : 15.0;
      ctx.metrics["mean_precip_m_yr"] = totalArea > 0.0 ? pSum / totalArea : 1.0;
      ctx.metrics["elapsed_kyr"] = st.elapsedKyr;
      ctx.tags.insert(st.regimeState);

      const int targetCell = static_cast<int>(Math::Hash2D(st.stepIndex, 97, st.seed) % static_cast<std::uint64_t>(st.cells.size()));
      const double roll = Math::Hash01(Math::Hash2D(st.stepIndex, 43, st.seed));
      for (auto& fe : EvaluateEventRules(*st.eventCatalog, "biosphere", st.elapsedKyr, st.stepIndex, targetCell, -1, ctx.View(), st.ruleCooldowns, roll))
      {
        for (const auto& r : st.eventCatalog->rules)
        {
          if (r.id == fe.ruleId)
          {
            if (r.effect.tempDeltaC != 0.0)
              st.cells[targetCell].meanTempC += r.effect.tempDeltaC;
            if (r.effect.precipScale != 1.0)
              st.cells[targetCell].meanPrecipMYr = std::max(0.0, st.cells[targetCell].meanPrecipMYr * r.effect.precipScale);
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

BiosphereResult RunBiosphereEra(const Math::SurfaceGrid& grid,
                                const PlanetarySurface& surface,
                                double radiusMeters,
                                const OrbitalState& orbit0,
                                int steps,
                                double dtKyr,
                                std::uint64_t seed,
                                const MechanismGraph<BiosphereState>& pipeline,
                                const BiomeCatalog* biomeCatalog,
                                const EcologyCatalog* ecologyCatalog,
                                const EventCatalog* eventCatalog)
{
  if (static_cast<int>(surface.cells.size()) != grid.Size())
    throw std::invalid_argument("Surface cell count mismatch in RunBiosphereEra");
  if (steps < 1 || !std::isfinite(dtKyr) || dtKyr <= 0.0)
    throw std::invalid_argument("Invalid biosphere evolution steps");
  pipeline.Validate();
  if (biomeCatalog)
    biomeCatalog->Validate();
  if (ecologyCatalog)
    ecologyCatalog->Validate();
  if (eventCatalog)
    eventCatalog->Validate();

  const BiomeCatalog defaultBio = DefaultBiomeCatalog();
  const EcologyCatalog defaultEco = DefaultEcologyCatalog();
  const BiomeCatalog& activeBio = biomeCatalog ? *biomeCatalog : defaultBio;
  const EcologyCatalog& activeEco = ecologyCatalog ? *ecologyCatalog : defaultEco;

  BiosphereState st{};
  st.radiusMeters = radiusMeters;
  st.seed = seed;
  st.orbit = orbit0;
  st.grid = &grid;
  st.baseSurface = &surface;
  st.biomeCatalog = &activeBio;
  st.ecologyCatalog = &activeEco;
  st.eventCatalog = eventCatalog;
  if (!activeEco.regimeMachine.initialState.empty())
    st.regimeState = activeEco.regimeMachine.initialState;

  st.cells.resize(grid.Size());
  for (int i = 0; i < grid.Size(); ++i)
  {
    const auto& cs = surface.cells[i];
    st.cells[i].meanTempC = cs.temperatureC;
    st.cells[i].meanPrecipMYr = cs.precipitationMetersYr;
    if (const BiomeRule* rule = activeBio.Classify(cs.temperatureC, cs.precipitationMetersYr, cs.elevationMeters))
    {
      st.cells[i].biome = rule->legacyClass;
      st.cells[i].biomeId = rule->id;
      st.cells[i].soilDepthMeters = rule->soilDepthM;
    }
    else
    {
      st.cells[i].biome = ClassifyBiome(cs.temperatureC, cs.precipitationMetersYr, cs.elevationMeters);
      st.cells[i].biomeId = std::string(BiomeClassKey(st.cells[i].biome));
      st.cells[i].soilDepthMeters = 0.4;
    }
  }

  for (int step = 0; step < steps; ++step)
  {
    st.stepIndex = step;
    st.elapsedKyr += dtKyr;
    pipeline.Execute(st, dtKyr);
  }
  return { st.elapsedKyr, st.orbit, std::move(st.cells), std::move(st.events), std::move(st.regimeState), std::move(st.customEvents) };
}

BiosphereResult RunBiosphereEra(const Math::SurfaceGrid& grid,
                                const PlanetarySurface& surface,
                                double radiusMeters,
                                const OrbitalState& orbit0,
                                int steps,
                                double dtKyr,
                                std::uint64_t seed,
                                std::span<const BiosphereOperator> extraOps)
{
  const EcologyCatalog defaultEco = DefaultEcologyCatalog();
  MechanismGraph<BiosphereState> graph = DefaultBiospherePipeline(defaultEco);
  std::string tailDep = "event_rules";
  for (size_t idx = 0; idx < extraOps.size(); ++idx)
  {
    const std::string nodeId = "custom_bio_op_" + std::to_string(idx);
    const BiosphereOperator op = extraOps[idx];
    graph.Register({ nodeId, { tailDep }, {}, {}, true, {}, op });
    tailDep = nodeId;
  }
  return RunBiosphereEra(grid, surface, radiusMeters, orbit0, steps, dtKyr, seed, graph, nullptr, &defaultEco);
}
} // namespace Derivia::Geo
