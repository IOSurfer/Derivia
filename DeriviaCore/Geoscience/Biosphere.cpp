#include "Biosphere.hpp"
#include "DeriviaCore/Math/Noise.hpp"
#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

namespace Derivia::Geo
{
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

BiosphereOperator SeasonalOrbitalClimateOp(double volcanicCoolingC)
{
  return [volcanicCoolingC](BiosphereState& st, double dtKyr)
  {
    st.orbit = IntegrateOrbit(st.orbit, dtKyr * 1000.0, 24);
    const int n = st.grid->Size();
    const double stepNorm = std::max(0.0, dtKyr);
    const double pulseCooling = volcanicCoolingC * std::max(0.0, Math::Simplex2D(st.elapsedKyr * 0.08, 0.5, st.seed));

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
      const double obliqAnomaly = (meanI - 340.0) * 0.015;
      const double vegAlbedoFeedback = base.waterDepthMeters == 0.0 ? 1.2 * st.cells[i].vegetationCover : 0.0;
      const double targetT = base.temperatureC + obliqAnomaly + vegAlbedoFeedback - pulseCooling;

      st.cells[i].meanTempC = 0.65 * st.cells[i].meanTempC + 0.35 * targetT;
      st.cells[i].seasonalTempAmpC = std::clamp((maxI - minI) * 0.035 * (base.waterDepthMeters > 0.0 ? 0.35 : 1.0), 0.5, 28.0);

      const double monsoonBoost = 1.0 + 0.15 * std::sin(2.0 * std::numbers::pi * st.elapsedKyr / 23.0);
      const double targetP = std::max(0.01, base.precipitationMetersYr * std::clamp(monsoonBoost, 0.75, 1.35));
      st.cells[i].meanPrecipMYr = 0.70 * st.cells[i].meanPrecipMYr + 0.30 * targetP;
      (void)stepNorm;
    }
  };
}

BiosphereOperator BiomeSuccessionOp()
{
  return [](BiosphereState& st, double dtKyr)
  {
    const int n = st.grid->Size();
    const double relax = 1.0 - std::exp(-0.25 * std::max(0.1, dtKyr));
    for (int i = 0; i < n; ++i)
    {
      const auto& base = st.baseSurface->cells[i];
      auto& c = st.cells[i];
      const BiomeClass prev = c.biome;
      c.biome = ClassifyBiome(c.meanTempC, c.meanPrecipMYr, base.elevationMeters);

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

      // Miami-model style temperature & rainfall bounded Net Primary Productivity (kg C / m^2 / yr).
      const double nppT = 1.5 / (1.0 + std::exp(1.315 - 0.119 * c.meanTempC));
      const double nppP = 1.5 * (1.0 - std::exp(-0.664 * c.meanPrecipMYr));
      c.nppKgCM2Yr = c.biome == BiomeClass::IceSheet ? 0.0 : std::min(nppT, nppP);
      const double eqBiomass = c.nppKgCM2Yr * 14.0;
      c.biomassKgCM2 += relax * (eqBiomass - c.biomassKgCM2);
      c.vegetationCover = std::clamp(c.biomassKgCM2 / 14.0, 0.0, 0.98);
      const double eqSoil = std::clamp(0.15 + 1.35 * c.vegetationCover + 0.15 * std::min(2.0, c.meanPrecipMYr), 0.02, 3.0);
      c.soilDepthMeters += 0.35 * relax * (eqSoil - c.soilDepthMeters);

      if (prev != c.biome && st.events.size() < 256)
      {
        const EraEventType et = (c.biome == BiomeClass::IceSheet) ? EraEventType::GlaciationOnset : EraEventType::BiomeShift;
        st.events.push_back({ st.elapsedKyr, i, et, c.biome == BiomeClass::IceSheet ? "Continental ice sheet advance" : "Ecological biome transition" });
      }
    }
  };
}

BiosphereOperator GeologicalPulseOp(double intervalKyr, double volcanicDropC)
{
  return [intervalKyr, volcanicDropC](BiosphereState& st, double dtKyr)
  {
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
      st.events.push_back({ st.elapsedKyr, hotCell, EraEventType::VolcanicWinter, "Regional flood-volcanic aerosol pulse" });
    }
  };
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
  if (static_cast<int>(surface.cells.size()) != grid.Size())
    throw std::invalid_argument("Surface cell count mismatch in RunBiosphereEra");
  if (steps < 1 || !std::isfinite(dtKyr) || dtKyr <= 0.0)
    throw std::invalid_argument("Invalid biosphere evolution steps");

  BiosphereState st{};
  st.radiusMeters = radiusMeters;
  st.seed = seed;
  st.orbit = orbit0;
  st.grid = &grid;
  st.baseSurface = &surface;
  st.cells.resize(grid.Size());
  for (int i = 0; i < grid.Size(); ++i)
  {
    const auto& cs = surface.cells[i];
    st.cells[i].meanTempC = cs.temperatureC;
    st.cells[i].meanPrecipMYr = cs.precipitationMetersYr;
    st.cells[i].biome = ClassifyBiome(cs.temperatureC, cs.precipitationMetersYr, cs.elevationMeters);
  }

  std::vector<BiosphereOperator> ops{ SeasonalOrbitalClimateOp(0.8), BiomeSuccessionOp(), GeologicalPulseOp(25.0, 2.2) };
  ops.insert(ops.end(), extraOps.begin(), extraOps.end());

  for (int step = 0; step < steps; ++step)
  {
    st.elapsedKyr += dtKyr;
    for (const auto& op : ops)
      op(st, dtKyr);
  }
  return { st.elapsedKyr, st.orbit, std::move(st.cells), std::move(st.events) };
}
} // namespace Derivia::Geo
