#include "DeriviaCore/WorldGen/SkyAtmosphere.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cmath>

using namespace Derivia::WorldGen;

TEST_CASE("Hillaire 2020 Transmittance UV round-trip and optical extinction physics", "[Atmosphere]")
{
  const auto earth = MakeAtmospherePreset("earth");

  // 1. UV <-> (r, cosZenith) round-trip accuracy across altitudes & angles
  for (double alt : { 0.01, 2.5, 18.0, 65.0 })
  {
    const double r = earth.bottomRadiusKm + alt;
    for (double mu : { -0.05, 0.0, 0.25, 0.75, 1.0 })
    {
      double u = 0.0, v = 0.0;
      TransmittanceParamsToUv(earth, r, mu, u, v);
      REQUIRE(u >= 0.0);
      REQUIRE(u <= 1.0);
      REQUIRE(v >= 0.0);
      REQUIRE(v <= 1.0);
      double rOut = 0.0, muOut = 0.0;
      TransmittanceUvToParams(earth, u, v, rOut, muOut);
      REQUIRE(rOut == Catch::Approx(r).margin(1e-3));
      if (mu >= 0.0)
      {
        REQUIRE(muOut == Catch::Approx(mu).margin(1e-3));
      }
    }
  }

  // 2. Bake Transmittance & Multi-Scattering LUTs
  const auto luts = BakeAtmosphereLuts(earth, 256, 64, 32);
  REQUIRE(luts.transmittanceRgba.size() == 256 * 64 * 4);
  REQUIRE(luts.multiScatterRgba.size() == 32 * 32 * 4);

  // At zenith (sea level), transmittance is high and R > G > B due to lambda^-4 Rayleigh extinction
  const auto tZenith = SampleTransmittanceLut(luts, 0.01, 1.0);
  REQUIRE(tZenith[0] > 0.75);
  REQUIRE(tZenith[0] > tZenith[1]);
  REQUIRE(tZenith[1] > tZenith[2]);
  REQUIRE(tZenith[2] > 0.55);

  // At sunset horizon (cosZenith = 0.0), long atmospheric path reddens sunlight drastically (R >> G >> B)
  const auto tHorizon = SampleTransmittanceLut(luts, 0.01, 0.0);
  REQUIRE(tHorizon[0] < tZenith[0]);
  REQUIRE(tHorizon[0] > tHorizon[2] * 10.0);

  // Cloud layer at 3.5 km altitude still receives reddened twilight light when sun is slightly below horizon (-2 deg)
  const auto tCloudBelow = SampleTransmittanceLut(luts, 3.5, std::sin(-2.0 * 3.14159265 / 180.0));
  REQUIRE(tCloudBelow[0] > 0.02);
  REQUIRE(tCloudBelow[0] > tCloudBelow[2] * 8.0);

  // Multi-scattering LUT must be finite, non-negative, and brighter at noon than deep below horizon
  const auto msNoon = SampleMultiScatterLut(luts, 0.5, 0.9);
  const auto msNight = SampleMultiScatterLut(luts, 0.5, -0.4);
  REQUIRE(msNoon[2] > msNoon[0]); // Rayleigh blue multi-scattered sky fill at noon
  REQUIRE(msNoon[2] > msNight[2]);
  REQUIRE(msNight[0] >= 0.0);
}

TEST_CASE("Hillaire 2020 Sky-View LUT produces blue midday sky, fiery sunset horizon, and planetary diversity", "[Atmosphere]")
{
  const auto earthLuts = BakeAtmosphereLuts(MakeAtmospherePreset("earth"), 128, 32, 24);

  // Midday sky: zenith must be predominantly blue (B > R)
  const auto noonSky = BakeSkyViewLut(earthLuts, 0.2, { 0.3, 0.95, 0.0 }, 64, 36, 20);
  REQUIRE(noonSky.skyViewRgba.size() == 64 * 36 * 4);
  const size_t zenithIdx = static_cast<size_t>(((35) * 64 + 32) * 4);
  REQUIRE(noonSky.skyViewRgba[zenithIdx + 2] > noonSky.skyViewRgba[zenithIdx + 0] * 1.5f);

  // Below-horizon civil twilight (-2.5 deg): sunward horizon must be fiery red-orange (R > B)
  // while zenith stays deep ozone-indigo (B > R)!
  const double belowSin = std::sin(-2.5 * 3.14159265 / 180.0);
  const double belowCos = std::cos(-2.5 * 3.14159265 / 180.0);
  const auto duskSky = BakeSkyViewLut(earthLuts, 0.2, { belowCos, belowSin, 0.0 }, 64, 36, 24);
  // u = 0.5 -> az = 0 (directly toward sun), v = 0.55 -> just above horizon
  const size_t sunHorIdx = static_cast<size_t>((19 * 64 + 32) * 4);
  REQUIRE(duskSky.skyViewRgba[sunHorIdx + 0] > duskSky.skyViewRgba[sunHorIdx + 2]);
  REQUIRE(duskSky.skyViewRgba[zenithIdx + 2] > duskSky.skyViewRgba[zenithIdx + 0]);

  // Planetary diversity: Mars dusty atmosphere scatters warmer butterscotch/red at noon than Earth
  const auto marsParams = ParseAtmosphereParametersJson(R"({"preset":"mars"})");
  REQUIRE(marsParams.presetId == "mars");
  REQUIRE(marsParams.bottomRadiusKm == Catch::Approx(3389.5));
  const auto marsLuts = BakeAtmosphereLuts(marsParams, 128, 32, 24);
  const auto marsNoon = BakeSkyViewLut(marsLuts, 0.2, { 0.3, 0.95, 0.0 }, 64, 36, 20);
  REQUIRE(marsNoon.skyViewRgba[zenithIdx + 0] > marsNoon.skyViewRgba[zenithIdx + 2]);

  // Serialization round-trip
  const auto jsonStr = SerializeAtmosphereParametersJson(marsParams);
  const auto reparsed = ParseAtmosphereParametersJson(jsonStr);
  REQUIRE(reparsed.presetId == "mars");
  REQUIRE(reparsed.miePhaseG == Catch::Approx(marsParams.miePhaseG));
}
