#include "DeriviaCore/WorldGen/WeatherSystem.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace Derivia::WorldGen;

TEST_CASE("WeatherCatalog enforces strict regional climate and biome constraints", "[weather]")
{
  WeatherCatalog cat;
  REQUIRE(cat.Profiles().size() >= 12);

  // 1. Hot Desert: NEVER snows, NEVER rains, allows sandstorm & heat_haze
  WeatherSiteContext desert{};
  desert.tempC = 31.0;
  desert.precipM = 0.08;
  desert.elevM = 220.0;
  desert.biomeId = "hot_desert";
  desert.landformId = "erg_sand_sea";

  const auto desertEval = cat.EvaluateSite(desert);
  auto findCand = [&](const WeatherEvaluationResult& ev, const std::string& id) -> WeatherCandidate
  {
    for (const auto& c : ev.candidates)
      if (c.id == id)
        return c;
    return {};
  };
  CHECK(findCand(desertEval, "clear").eligible);
  CHECK(findCand(desertEval, "sandstorm").eligible);
  CHECK(findCand(desertEval, "heat_haze").eligible);
  CHECK_FALSE(findCand(desertEval, "light_rain").eligible);
  CHECK_FALSE(findCand(desertEval, "heavy_rain").eligible);
  CHECK_FALSE(findCand(desertEval, "thunderstorm").eligible);
  CHECK_FALSE(findCand(desertEval, "light_snow").eligible);
  CHECK_FALSE(findCand(desertEval, "blizzard").eligible);
  CHECK_FALSE(findCand(desertEval, "volcanic_ash").eligible);

  // 2. Polar Ice Sheet: NEVER rains or sandstorms, allows snow & blizzard
  WeatherSiteContext polar{};
  polar.tempC = -18.0;
  polar.precipM = 0.35;
  polar.elevM = 600.0;
  polar.biomeId = "ice_sheet";
  polar.landformId = "glacial_arete_trough";

  const auto polarEval = cat.EvaluateSite(polar);
  CHECK(findCand(polarEval, "clear").eligible);
  CHECK(findCand(polarEval, "light_snow").eligible);
  CHECK(findCand(polarEval, "blizzard").eligible);
  CHECK_FALSE(findCand(polarEval, "light_rain").eligible);
  CHECK_FALSE(findCand(polarEval, "heavy_rain").eligible);
  CHECK_FALSE(findCand(polarEval, "thunderstorm").eligible);
  CHECK_FALSE(findCand(polarEval, "sandstorm").eligible);
  CHECK_FALSE(findCand(polarEval, "heat_haze").eligible);

  // 3. Tropical Rainforest: allows rain & thunderstorm, NEVER snows or sandstorms
  WeatherSiteContext rainforest{};
  rainforest.tempC = 26.5;
  rainforest.precipM = 2.45;
  rainforest.elevM = 85.0;
  rainforest.biomeId = "tropical_rainforest";
  rainforest.landformId = "alluvial_river_plain";

  const auto rfEval = cat.EvaluateSite(rainforest);
  CHECK(findCand(rfEval, "light_rain").eligible);
  CHECK(findCand(rfEval, "heavy_rain").eligible);
  CHECK(findCand(rfEval, "thunderstorm").eligible);
  CHECK(findCand(rfEval, "mist_fog").eligible);
  CHECK_FALSE(findCand(rfEval, "light_snow").eligible);
  CHECK_FALSE(findCand(rfEval, "blizzard").eligible);
  CHECK_FALSE(findCand(rfEval, "sandstorm").eligible);

  // 4. Volcanic Caldera: unlocks volcanic_ash
  WeatherSiteContext volcano{};
  volcano.tempC = 14.0;
  volcano.precipM = 0.80;
  volcano.elevM = 1100.0;
  volcano.biomeId = "temperate_forest";
  volcano.landformId = "stratovolcano";
  CHECK(findCand(cat.EvaluateSite(volcano), "volcanic_ash").eligible);

  // 5. Deterministic weather pick across 40 days NEVER violates region constraints
  for (int d = 0; d < 40; ++d)
  {
    const std::string wd = cat.PickDeterministicWeather(desert, 42ULL, d, d % 4);
    CHECK(findCand(desertEval, wd).eligible);
    const std::string wp = cat.PickDeterministicWeather(polar, 42ULL, d, d % 4);
    CHECK(findCand(polarEval, wp).eligible);
  }

  // 6. Mod JSON overlay extensibility
  const std::string modJson = R"({
    "profiles": [
      {
        "id": "aurora_snow",
        "display_name": "Aurora Snow",
        "display_name_zh": "Aurora Snow",
        "category": "snow",
        "base_weight": 1.2,
        "constraints": { "max_temp_c": -5.0, "allowed_biomes": ["ice_sheet", "polar_tundra"] },
        "visuals": { "precip_type": "snow", "precip_intensity": 0.4, "wind_strength": 0.7 }
      }
    ]
  })";
  std::string err;
  REQUIRE(cat.LoadOverlayJson(modJson, &err));
  REQUIRE(cat.FindProfile("aurora_snow") != nullptr);
  CHECK(findCand(cat.EvaluateSite(polar), "aurora_snow").eligible);
  CHECK_FALSE(findCand(cat.EvaluateSite(desert), "aurora_snow").eligible);
}
