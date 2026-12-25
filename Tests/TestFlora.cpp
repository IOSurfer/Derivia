#include "DeriviaCore/WorldGen/FloraDistribution.hpp"
#include "DeriviaCore/WorldGen/FloraMorphology.hpp"
#include "DeriviaCore/WorldGen/RuleGraph.hpp"
#include "DeriviaCore/WorldGen/WorldCatalog.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace Derivia::WorldGen;

TEST_CASE("FloraMorphology DAG validation catches cycles, missing outputs, and bad wires", "[worldgen][flora][morph]")
{
  const std::string validJson = FloraMorphologyEngine::GetPresetGraphJson("deciduous_oak_lsystem");
  const auto okRep = FloraMorphologyEngine::ValidateGraph(validJson);
  REQUIRE(okRep.ok);
  REQUIRE(okRep.errors.empty());
  REQUIRE(okRep.nodeCount == 3);
  REQUIRE(okRep.edgeCount == 3);
  REQUIRE(okRep.topoOrder.size() == 3);

  SECTION("Cycle is rejected")
  {
    const std::string cyclic = R"({
      "nodes": [
        {"id": "a", "type": "BranchWhorl", "params": {}},
        {"id": "b", "type": "AerialRoots", "params": {}},
        {"id": "out", "type": "OutputFlora", "params": {}}
      ],
      "edges": [
        {"from_node": "a", "from_pin": "skeleton", "to_node": "b", "to_pin": "skeleton"},
        {"from_node": "b", "from_pin": "skeleton", "to_node": "a", "to_pin": "skeleton"},
        {"from_node": "b", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"}
      ]
    })";
    const auto rep = FloraMorphologyEngine::ValidateGraph(cyclic);
    REQUIRE_FALSE(rep.ok);
    REQUIRE_FALSE(rep.errors.empty());
  }

  SECTION("Missing OutputFlora is rejected")
  {
    const std::string noOut = R"({
      "nodes": [{"id": "t", "type": "TrunkSpline", "params": {}}],
      "edges": []
    })";
    const auto rep = FloraMorphologyEngine::ValidateGraph(noOut);
    REQUIRE_FALSE(rep.ok);
  }

  SECTION("Geometry to Skeleton pin mismatch is rejected")
  {
    const std::string badWire = R"({
      "nodes": [
        {"id": "t", "type": "TrunkSpline", "params": {}},
        {"id": "f", "type": "FoliagePrimitive", "params": {}},
        {"id": "w", "type": "BranchWhorl", "params": {}},
        {"id": "out", "type": "OutputFlora", "params": {}}
      ],
      "edges": [
        {"from_node": "t", "from_pin": "skeleton", "to_node": "f", "to_pin": "skeleton"},
        {"from_node": "f", "from_pin": "geometry", "to_node": "w", "to_pin": "skeleton"},
        {"from_node": "w", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"}
      ]
    })";
    const auto rep = FloraMorphologyEngine::ValidateGraph(badWire);
    REQUIRE_FALSE(rep.ok);
  }

  SECTION("Unknown node type and malformed JSON are rejected")
  {
    REQUIRE_FALSE(FloraMorphologyEngine::ValidateGraph("{bad json").ok);
    const std::string unk = R"({
      "nodes": [{"id": "x", "type": "BogusNode"}, {"id": "out", "type": "OutputFlora"}],
      "edges": []
    })";
    REQUIRE_FALSE(FloraMorphologyEngine::ValidateGraph(unk).ok);
  }
}

TEST_CASE("FloraMorphology evaluates all 12 built-in presets deterministically with LOD reduction", "[worldgen][flora][morph]")
{
  const auto defs = FloraMorphologyEngine::GetNodeDefs();
  REQUIRE(defs.size() == 13);

  const auto presetIds = FloraMorphologyEngine::GetPresetIds();
  REQUIRE(presetIds.size() == 12);

  for (const auto& pid : presetIds)
  {
    const std::string gJson = FloraMorphologyEngine::GetPresetGraphJson(pid);
    REQUIRE_FALSE(gJson.empty());

    const auto lod0A = FloraMorphologyEngine::EvaluateGraph(gJson, 12345ULL, 0);
    const auto lod0B = FloraMorphologyEngine::EvaluateGraph(gJson, 12345ULL, 0);
    REQUIRE(lod0A.ok);
    REQUIRE(lod0A.allFinite);
    REQUIRE(lod0A.isGrounded);
    REQUIRE(lod0A.triCount > 24);
    REQUIRE(lod0A.positions.size() == static_cast<size_t>(lod0A.triCount) * 9);
    REQUIRE(lod0A.normals.size() == static_cast<size_t>(lod0A.triCount) * 9);
    REQUIRE(lod0A.colors.size() == static_cast<size_t>(lod0A.triCount) * 9);
    REQUIRE(lod0A.uvs.size() == static_cast<size_t>(lod0A.triCount) * 6);
    REQUIRE(lod0A.triCount == lod0B.triCount);
    REQUIRE(lod0A.positions == lod0B.positions);

    // Check unit normals
    for (int i = 0; i < std::min(lod0A.triCount, 64); ++i)
    {
      const float nx = lod0A.normals[static_cast<size_t>(i) * 9 + 0];
      const float ny = lod0A.normals[static_cast<size_t>(i) * 9 + 1];
      const float nz = lod0A.normals[static_cast<size_t>(i) * 9 + 2];
      const float nLen = std::sqrt(nx * nx + ny * ny + nz * nz);
      REQUIRE(nLen == Catch::Approx(1.0f).margin(0.02f));
    }

    // Verify LOD1 reduces triangle count cleanly while staying valid and grounded
    const auto lod1 = FloraMorphologyEngine::EvaluateGraph(gJson, 12345ULL, 1);
    REQUIRE(lod1.ok);
    REQUIRE(lod1.allFinite);
    REQUIRE(lod1.isGrounded);
    REQUIRE(lod1.triCount < lod0A.triCount);
  }
}

TEST_CASE("FloraMorphology covers all 28 foliage primitives, 10 accents, 3 new skeleton nodes, SkeletonMerge, GeometryMerge, and DeformModifier", "[worldgen][flora][morph]")
{
  const std::vector<std::string> shapes = {
    "icosa_puff",     "tiered_cone", "palm_frond",    "fern_frond",     "canopy_umbrella", "succulent_pad", "mushroom_cap",  "crystal_shard",  "hanging_vine", "broad_blade",
    "flower_rosette", "bamboo_tuft", "coral_fan",     "kelp_ribbon",    "pitcher_trap",    "spiral_cone",   "layered_bough", "drooping_bough", "needle_plume", "leaf_cluster",
    "pagoda_tier",    "cereal_ear",  "banana_paddle", "fan_palm_frond", "agave_sword",     "lily_pad",      "cattail_spike", "cushion_dome",
  };

  for (const auto& shp : shapes)
  {
    const std::string g = std::string(R"({
      "nodes": [
        {"id": "t1", "type": "TrunkSpline", "params": {"height_m": 5.0, "base_radius": 0.25, "top_radius": 0.10, "steps": 5, "segments": 5}},
        {"id": "t2", "type": "TrunkSpline", "params": {"height_m": 3.5, "base_radius": 0.18, "top_radius": 0.08, "bend_amp": 0.35, "steps": 4, "segments": 5}},
        {"id": "sm", "type": "SkeletonMerge", "params": {"offset_y_m": 0.0, "scale_b": 0.85}},
        {"id": "f1", "type": "FoliagePrimitive", "params": {"shape": ")")
                          + shp + R"(", "attach_mode": "tips", "size_m": 1.4, "aspect_y": 0.9, "density": 1.0}},
        {"id": "f2", "type": "FruitFlowerAccent", "params": {"shape": "crystal_bud", "size_m": 0.22, "count_per_anchor": 1}},
        {"id": "gm", "type": "GeometryMerge", "params": {}},
        {"id": "df", "type": "DeformModifier", "params": {"maturity_scale": 1.1, "wind_lean_x": 0.15, "twist_deg": 18.0, "snap_to_ground": false}},
        {"id": "out", "type": "OutputFlora", "params": {"roughness": 0.78, "snap_to_ground": true}}
      ],
      "edges": [
        {"from_node": "t1", "from_pin": "skeleton", "to_node": "sm", "to_pin": "a"},
        {"from_node": "t2", "from_pin": "skeleton", "to_node": "sm", "to_pin": "b"},
        {"from_node": "sm", "from_pin": "skeleton", "to_node": "f1", "to_pin": "skeleton"},
        {"from_node": "sm", "from_pin": "skeleton", "to_node": "f2", "to_pin": "skeleton"},
        {"from_node": "f1", "from_pin": "geometry", "to_node": "gm", "to_pin": "a"},
        {"from_node": "f2", "from_pin": "geometry", "to_node": "gm", "to_pin": "b"},
        {"from_node": "gm", "from_pin": "geometry", "to_node": "df", "to_pin": "geometry"},
        {"from_node": "sm", "from_pin": "skeleton", "to_node": "out", "to_pin": "skeleton"},
        {"from_node": "df", "from_pin": "geometry", "to_node": "out", "to_pin": "foliage"}
      ]
    })";
    const auto res = FloraMorphologyEngine::EvaluateGraph(g, 777ULL, 0);
    REQUIRE(res.ok);
    REQUIRE(res.allFinite);
    REQUIRE(res.isGrounded);
    REQUIRE(res.foliageTriCount > 0);
    REQUIRE(res.skeletonTriCount > 0);
  }
}

TEST_CASE("FloraDistribution planetary DAG evaluates climate, BiomeMask, and Ocean domain cleanly", "[worldgen][flora][dist]")
{
  // Build a compact 6-cell synthetic planet spanning 6 distinct ecological zones:
  // 0: Boreal taiga, 1: Temperate river valley, 2: Tropical rainforest, 3: Hot desert, 4: Shallow coral shelf, 5: Abyssal ocean
  PlanetCellInputs pi{};
  pi.nCells = 6;
  pi.neighbors = { { 1 }, { 0, 2 }, { 1, 3 }, { 2, 4 }, { 3, 5 }, { 4 } };
  pi.dirX = { 0.0, 0.2, 0.4, 0.6, 0.8, 1.0 };
  pi.dirY = { 0.0, 0.0, 0.0, 0.0, 0.0, 0.0 };
  pi.dirZ = { 1.0, 0.9, 0.2, 0.5, 0.3, 0.0 };
  pi.isLand = { 1, 1, 1, 1, 0, 0 };
  pi.elevM = { 380.0, 140.0, 220.0, 320.0, -35.0, -3800.0 };
  pi.tempC = { -4.0, 13.0, 26.0, 29.0, 24.0, 2.0 };
  pi.precipM = { 0.65, 1.15, 2.60, 0.14, 1.40, 0.80 };
  pi.weathering01 = { 0.3, 0.6, 0.9, 0.15, 0.5, 0.2 };
  pi.tectonicStrain = { 0.3, 0.2, 0.3, 0.2, 0.2, 0.4 };
  pi.crustAgeNorm = { 0.7, 0.5, 0.5, 0.8, 0.4, 0.2 };
  pi.coastalDistNorm = { 0.4, 0.3, 0.2, 0.8, 0.0, 0.0 };
  pi.lithology = { "Granitic", "Sedimentary", "Basaltic", "Sedimentary", "Limestone", "Basaltic" };
  pi.tpi1Ring.assign(6, 0.0);
  pi.tpi3Ring.assign(6, 0.0);
  pi.relief1Ring.assign(6, 120.0);
  pi.basinEnclosure.assign(6, 0.2);
  pi.riverOrder = { 1.0, 4.0, 3.0, 0.0, 0.0, 0.0 };
  pi.riverDischarge = { 20.0, 450.0, 320.0, 0.0, 0.0, 0.0 };
  pi.latitudeAbs = { 62.0, 44.0, 6.0, 26.0, 18.0, 50.0 };
  pi.rainShadow.assign(6, 0.1);
  pi.sedimentIndex = { 0.3, 0.7, 0.6, 0.2, 0.5, 0.4 };
  pi.snowlineM = { 900.0, 2400.0, 4800.0, 5200.0, 4000.0, 1200.0 };
  pi.snowlineExcessM = { -520.0, -2260.0, -4580.0, -4880.0, -4000.0, -1200.0 };
  pi.iceThicknessM.assign(6, 0.0);
  pi.windSpeedMS.assign(6, 6.0);
  pi.subsidenceMS = { 0.0, 0.0, 0.0, 0.8, 0.1, 0.0 };
  pi.aridityIndex = { 1.6, 1.4, 2.8, 0.12, 1.5, 1.0 };
  pi.continentality = { 0.5, 0.3, 0.2, 0.8, 0.0, 0.0 };
  pi.oceanDepthM = { 0.0, 0.0, 0.0, 0.0, 35.0, 3800.0 };
  pi.divergentStrength.assign(6, 0.0);
  pi.trenchStrength.assign(6, 0.0);
  pi.convergentStrength.assign(6, 0.0);
  pi.passiveMargin = { 0.0, 0.2, 0.2, 0.0, 0.9, 0.0 };
  pi.landformId = { "rolling_moraine_hills", "alluvial_river_plain", "karst_tower_peaks", "barchan_dune_field", "coral_atoll_reef", "abyssal_plain_hills" };
  pi.landformTags = { { "glacial" }, { "fluvial" }, { "karst" }, { "aeolian" }, { "reef" }, { "abyssal" } };
  pi.biomeId = { "boreal_taiga", "temperate_forest", "tropical_rainforest", "hot_desert", "coral_reef_shelf", "abyssal_ocean" };
  pi.biomeTags = { { "cold", "conifer" }, { "temperate", "forest" }, { "tropical", "wet" }, { "arid", "desert" }, { "marine", "reef" }, { "marine", "deep" } };

  WorldGenCatalogs wg{};
  FloraBindingRule rBoreal{};
  rBoreal.id = "boreal_taiga_guild";
  rBoreal.domain = "land";
  rBoreal.densityPerChunk = 50.0;
  rBoreal.distGraphJson = R"JSON({
    "nodes": [
      {"id": "c", "type": "InputPlanetCell", "params": {}},
      {"id": "bm", "type": "InputBiomeMask", "params": {"biome_id": "boreal_taiga", "fallback_floor": 0.1}},
      {"id": "ex", "type": "CustomExpr", "params": {"expr": "clamp((1.0 - smoothstep(4.0, 10.0, a)) * smoothstep(0.25, 0.6, b) * c, 0.0, 1.0)"}},
      {"id": "out", "type": "OutputSuitability", "params": {"domain": "land"}}
    ],
    "edges": [
      {"from_node": "c", "from_pin": "temp_c", "to_node": "ex", "to_pin": "a"},
      {"from_node": "c", "from_pin": "precip_m", "to_node": "ex", "to_pin": "b"},
      {"from_node": "bm", "from_pin": "match", "to_node": "ex", "to_pin": "c"},
      {"from_node": "ex", "from_pin": "out", "to_node": "out", "to_pin": "suitability"}
    ]
  })JSON";

  FloraBindingRule rDesert{};
  rDesert.id = "desert_cactus_guild";
  rDesert.domain = "land";
  rDesert.densityPerChunk = 14.0;
  rDesert.distGraphJson = R"JSON({
    "nodes": [
      {"id": "c", "type": "InputPlanetCell", "params": {}},
      {"id": "ex", "type": "CustomExpr", "params": {"expr": "clamp(smoothstep(12.0, 22.0, a) * (1.0 - smoothstep(0.25, 0.6, b)), 0.0, 1.0)"}},
      {"id": "out", "type": "OutputSuitability", "params": {"domain": "land"}}
    ],
    "edges": [
      {"from_node": "c", "from_pin": "temp_c", "to_node": "ex", "to_pin": "a"},
      {"from_node": "c", "from_pin": "precip_m", "to_node": "ex", "to_pin": "b"},
      {"from_node": "ex", "from_pin": "out", "to_node": "out", "to_pin": "suitability"}
    ]
  })JSON";

  FloraBindingRule rMarine{};
  rMarine.id = "marine_reef_guild";
  rMarine.domain = "ocean";
  rMarine.densityPerChunk = 24.0;
  rMarine.distGraphJson = R"JSON({
    "nodes": [
      {"id": "c", "type": "InputPlanetCell", "params": {}},
      {"id": "ex", "type": "CustomExpr", "params": {"expr": "clamp(smoothstep(10.0, 20.0, a) * smoothstep(5.0, 25.0, b) * (1.0 - smoothstep(150.0, 400.0, b)), 0.0, 1.0)"}},
      {"id": "out", "type": "OutputSuitability", "params": {"domain": "ocean"}}
    ],
    "edges": [
      {"from_node": "c", "from_pin": "temp_c", "to_node": "ex", "to_pin": "a"},
      {"from_node": "c", "from_pin": "ocean_depth_m", "to_node": "ex", "to_pin": "b"},
      {"from_node": "ex", "from_pin": "out", "to_node": "out", "to_pin": "suitability"}
    ]
  })JSON";

  wg.floraRules = { rBoreal, rDesert, rMarine };

  const auto evBoreal = EvaluatePlanetFloraDistGraph(wg, pi, 42ULL, "boreal_taiga_guild");
  REQUIRE(evBoreal.ok);
  REQUIRE(evBoreal.suitability[0] > 0.85);
  REQUIRE(evBoreal.suitability[3] < 0.05);
  REQUIRE(evBoreal.suitability[4] == Catch::Approx(0.0));
  REQUIRE(evBoreal.bestSampleCell == 0);

  const auto evDesert = EvaluatePlanetFloraDistGraph(wg, pi, 42ULL, "desert_cactus_guild");
  REQUIRE(evDesert.ok);
  REQUIRE(evDesert.suitability[3] > 0.85);
  REQUIRE(evDesert.suitability[2] < 0.05);
  REQUIRE(evDesert.bestSampleCell == 3);

  const auto evMarine = EvaluatePlanetFloraDistGraph(wg, pi, 42ULL, "marine_reef_guild");
  REQUIRE(evMarine.ok);
  REQUIRE(evMarine.domain == "ocean");
  REQUIRE(evMarine.suitability[0] == Catch::Approx(0.0));
  REQUIRE(evMarine.suitability[4] > 0.85);
  REQUIRE(evMarine.suitability[5] < 0.05);
  REQUIRE(evMarine.bestSampleCell == 4);

  const auto explain3 = ExplainPlanetFloraCell(wg, pi, 42ULL, "desert_cactus_guild", "", 3);
  REQUIRE(explain3.ok);
  REQUIRE_FALSE(explain3.rankings.empty());
  REQUIRE(explain3.rankings.front().ruleId == "desert_cactus_guild");
}

TEST_CASE("FloraDistribution micro-site filtering enforces water, cliff, snowline, riparian, and contentHash invariants", "[worldgen][flora][dist]")
{
  FloraBindingRule rip{};
  rip.id = "riparian_test";
  rip.domain = "land";
  rip.hasMicroSite = true;
  rip.microSite.domain = "land";
  rip.microSite.maxSlopeDeg = 22.0;
  rip.microSite.minHeightAboveWaterM = 0.6;
  rip.microSite.minSnowlineMarginM = 8.0;
  rip.microSite.riverAffinity = 0.9;
  rip.microSite.patchThreshold = 0.0;

  FloraMicroSiteInput good{};
  good.wx = 128.0;
  good.wz = 64.0;
  good.heightM = 12.0;
  good.waterSurfaceM = 0.0;
  good.waterDepthM = 0.0;
  good.slopeDeg = 6.0;
  good.snowlineY = 220.0;
  good.nearWaterMask = 0.85;
  good.groundWetness = 0.72;
  good.soilDepthM = 0.9;
  good.macroSuitability = 0.85;
  REQUIRE(EvaluateMicroFloraSite(rip, good).pass);

  // Submerged site rejected
  auto sub = good;
  sub.waterDepthM = 0.4;
  REQUIRE_FALSE(EvaluateMicroFloraSite(rip, sub).pass);

  // Steep cliff rejected
  auto cliff = good;
  cliff.slopeDeg = 38.0;
  REQUIRE_FALSE(EvaluateMicroFloraSite(rip, cliff).pass);

  // Above snowline rejected
  auto snow = good;
  snow.heightM = 216.0;
  REQUIRE_FALSE(EvaluateMicroFloraSite(rip, snow).pass);

  // Frozen ice rejected
  auto icy = good;
  icy.iceMask = 0.6;
  REQUIRE_FALSE(EvaluateMicroFloraSite(rip, icy).pass);

  // Marine kelp rule requires ocean water depth and rejects dry land
  FloraBindingRule kelp{};
  kelp.id = "marine_kelp_test";
  kelp.domain = "ocean";
  kelp.hasMicroSite = true;
  kelp.microSite.domain = "ocean";
  kelp.microSite.minWaterDepthM = 2.0;
  kelp.microSite.maxWaterDepthM = 35.0;
  kelp.microSite.patchThreshold = 0.0;

  FloraMicroSiteInput dryLand = good;
  dryLand.waterDepthM = 0.0;
  REQUIRE_FALSE(EvaluateMicroFloraSite(kelp, dryLand).pass);

  FloraMicroSiteInput shallowSea = good;
  shallowSea.heightM = -14.0;
  shallowSea.waterDepthM = 14.0;
  REQUIRE(EvaluateMicroFloraSite(kelp, shallowSea).pass);

  // Content hash reacts to morphGraphJson and distGraphJson edits
  WorldGenCatalogs wg{};
  FloraDef fd{};
  fd.id = "test_oak";
  wg.flora.push_back(fd);
  wg.floraRules.push_back(rip);
  const std::string h0 = ComputeWorldGenContentHash(wg);
  wg.flora[0].morphGraphJson = "{\"nodes\":[]}";
  const std::string h1 = ComputeWorldGenContentHash(wg);
  wg.floraRules[0].distGraphJson = "{\"nodes\":[]}";
  const std::string h2 = ComputeWorldGenContentHash(wg);
  REQUIRE(h0 != h1);
  REQUIRE(h1 != h2);
}

TEST_CASE("WorldCatalog marks cultivated_only crops as non-wild while keeping wild progenitors spawnable", "[worldgen][flora][catalog]")
{
  namespace fs = std::filesystem;
  const fs::path root = fs::temp_directory_path() / "derivia_flora_origin_test";
  fs::create_directories(root / "catalogs");
  {
    std::ofstream out(root / "catalogs" / "flora.json");
    out << R"JSON({"flora": [
      {"id": "bread_wheat", "tags": ["cereal_grain", "crop", "cultivated_only"], "wild_origin": "cultivated_only"},
      {"id": "wild_emmer_wheat", "tags": ["cereal_grain", "wild_progenitor"], "wild_origin": "wild_progenitor"},
      {"id": "valley_oak", "tags": ["broadleaf"]}
    ]})JSON";
  }
  const auto wg = LoadWorldGenDir(root.string());
  REQUIRE(wg.flora.size() == 3);
  REQUIRE_FALSE(wg.flora[0].wildSpawnEnabled);
  REQUIRE(wg.flora[0].wildOrigin == "cultivated_only");
  REQUIRE(wg.flora[1].wildSpawnEnabled);
  REQUIRE(wg.flora[1].wildOrigin == "wild_progenitor");
  REQUIRE(wg.flora[2].wildSpawnEnabled);
  REQUIRE(wg.flora[2].wildOrigin == "wild_native");
  REQUIRE_FALSE(wg.flora[0].morphGraphJson.empty());
  REQUIRE(wg.flora[0].morphGraphIsFallback);
  std::error_code ec;
  fs::remove_all(root, ec);
}

TEST_CASE("FloraMorphology BuildFallbackGraphJson produces grounded finite meshes across grammar families", "[worldgen][flora][morph]")
{
  const std::vector<std::pair<std::string, double>> grammars = {
    { "conifer_weber_penn", 18.0 }, { "giant_redwood_spire", 42.0 }, { "palm_frond", 12.0 },        { "bamboo_culm", 9.0 },
    { "wetland_reed", 1.8 },        { "cactus_columnar", 5.5 },      { "fern_rosette", 1.2 },       { "alpine_cushion", 0.5 },
    { "fungi_cluster", 0.4 },       { "shrub_lsystem", 2.2 },        { "berry_bush_cluster", 1.6 }, { "broadleaf_lsystem", 14.0 },
  };
  for (const auto& [grammar, h] : grammars)
  {
    FloraFallbackSpec spec{};
    spec.id = "test_" + grammar;
    spec.grammar = grammar;
    spec.heightM = h;
    spec.trunkRgb = { 0.34, 0.25, 0.17 };
    spec.foliageRgb = { 0.28, 0.50, 0.24 };
    spec.accentRgb = { 0.85, 0.45, 0.25 };
    spec.tags = { "temperate" };

    const std::string gJson = FloraMorphologyEngine::BuildFallbackGraphJson(spec);
    REQUIRE_FALSE(gJson.empty());
    const auto rep = FloraMorphologyEngine::ValidateGraph(gJson);
    REQUIRE(rep.ok);
    const auto mesh = FloraMorphologyEngine::EvaluateGraph(gJson, 4242ULL, 0);
    REQUIRE(mesh.ok);
    REQUIRE(mesh.allFinite);
    REQUIRE(mesh.isGrounded);
    REQUIRE(mesh.triCount > 16);
    REQUIRE(mesh.maxY == Catch::Approx(static_cast<float>(h)).epsilon(0.15));
  }

  // Marine coral & kelp fallback
  FloraFallbackSpec kelp{};
  kelp.id = "giant_marine_kelp";
  kelp.grammar = "wetland_reed";
  kelp.heightM = 12.0;
  kelp.tags = { "marine", "ocean" };
  const auto kelpMesh = FloraMorphologyEngine::EvaluateGraph(FloraMorphologyEngine::BuildFallbackGraphJson(kelp), 99ULL, 0);
  REQUIRE(kelpMesh.ok);
  REQUIRE(kelpMesh.isGrounded);
  REQUIRE(kelpMesh.triCount > 16);

  FloraFallbackSpec coral{};
  coral.id = "precious_red_coral";
  coral.grammar = "shrub_lsystem";
  coral.heightM = 1.4;
  coral.tags = { "marine", "ocean" };
  const auto coralMesh = FloraMorphologyEngine::EvaluateGraph(FloraMorphologyEngine::BuildFallbackGraphJson(coral), 99ULL, 0);
  REQUIRE(coralMesh.ok);
  REQUIRE(coralMesh.isGrounded);
  REQUIRE(coralMesh.triCount > 16);

  // Verify the 3 new skeleton nodes (ClumpArray, PhyllotaxisRosette, VineClimber) + new accent shapes
  const std::vector<std::pair<std::string, std::string>> iconicIds = {
    { "baobab_giant", "broadleaf_space_colonization" },
    { "scots_pine", "conifer_weber_penn" },
    { "atlas_cedar", "conifer_weber_penn" },
    { "moso_bamboo", "bamboo_culm" },
    { "bread_wheat", "wetland_reed" },
    { "sacred_lotus", "fern_rosette" },
    { "sisal_agave", "cactus_columnar" },
    { "sweet_potato_vine", "shrub_lsystem" },
    { "sunflower_crop", "shrub_lsystem" },
    { "true_lavender", "shrub_lsystem" },
    { "wild_banana_musa", "palm_frond" },
    { "carnauba_wax_palm", "palm_frond" },
    { "scarlet_amanita", "fungi_cluster" },
    { "bleached_snag", "vine_deadwood" },
  };
  for (const auto& [spId, spGram] : iconicIds)
  {
    FloraFallbackSpec s{};
    s.id = spId;
    s.grammar = spGram;
    s.heightM = (spId == "baobab_giant" || spId == "scots_pine" || spId == "atlas_cedar") ? 14.0 : 2.2;
    const auto gJ = FloraMorphologyEngine::BuildFallbackGraphJson(s);
    const auto m0 = FloraMorphologyEngine::EvaluateGraph(gJ, 1234ULL, 0);
    const auto m1 = FloraMorphologyEngine::EvaluateGraph(gJ, 1234ULL, 1);
    REQUIRE(m0.ok);
    REQUIRE(m0.allFinite);
    REQUIRE(m0.isGrounded);
    REQUIRE(m0.triCount > 16);
    REQUIRE(m1.ok);
    REQUIRE(m1.triCount <= m0.triCount);
  }
}

TEST_CASE("FloraClimateCompatible enforces thermal belt and arid-vs-wetland guards", "[worldgen][flora][catalog]")
{
  FloraDef tropical{};
  tropical.id = "cacao_tree";
  tropical.tags = { "tropical", "understory" };
  REQUIRE(FloraClimateCompatible(tropical, 25.0, 2.2));
  REQUIRE_FALSE(FloraClimateCompatible(tropical, 2.0, 1.0));

  FloraDef tundra{};
  tundra.id = "arctic_willow";
  tundra.tags = { "tundra", "cold_hardy" };
  REQUIRE(FloraClimateCompatible(tundra, -4.0, 0.4));
  REQUIRE_FALSE(FloraClimateCompatible(tundra, 26.0, 1.5));

  FloraDef xerophyte{};
  xerophyte.id = "jojoba_shrub";
  xerophyte.tags = { "arid", "xerophyte" };
  REQUIRE(FloraClimateCompatible(xerophyte, 24.0, 0.2));
  REQUIRE_FALSE(FloraClimateCompatible(xerophyte, 24.0, 2.0));
}

TEST_CASE("Decoupled 3-registry architecture isolates species, distribution, and model generation", "[worldgen][flora][registry]")
{
  WorldGenCatalogs wg{};

  const auto presetIds = FloraMorphologyEngine::GetPresetIds();
  REQUIRE_FALSE(presetIds.empty());

  FloraDef bamboo{};
  bamboo.id = "moso_bamboo";
  bamboo.name = "Moso Bamboo";
  bamboo.grammar = "bamboo_culm";
  bamboo.heightM = 8.0;
  bamboo.tags = { "subtropical", "bamboo", "harvestable_wood" };
  bamboo.morphGraphJson = FloraMorphologyEngine::GetPresetGraphJson(presetIds.front());
  wg.flora.push_back(bamboo);

  FloraDef lotus{};
  lotus.id = "sacred_lotus";
  lotus.name = "Sacred Lotus";
  lotus.grammar = "fern_rosette";
  lotus.heightM = 1.2;
  lotus.tags = { "subtropical", "hydrophyte", "aquatic_ornamental", "floating_aquatic" };
  lotus.morphGraphJson = FloraMorphologyEngine::GetPresetGraphJson(presetIds.back());
  wg.flora.push_back(lotus);

  FloraDef crop{};
  crop.id = "bread_wheat";
  crop.name = "Bread Wheat";
  crop.wildOrigin = "cultivated_only";
  crop.wildSpawnEnabled = false;
  crop.tags = { "temperate", "cultivated_only" };
  wg.flora.push_back(crop);

  FloraBindingRule bambooRule{};
  bambooRule.id = "bamboo_monoculture_groves";
  bambooRule.domain = "land";
  bambooRule.stratum = "canopy";
  bambooRule.exclusiveGroup = "canopy_dominant";
  bambooRule.preferredBiomes = { "bamboo_highland" };
  bambooRule.targetTagsAll = { "bamboo" };
  bambooRule.dominantShare = 0.96;
  bambooRule.maxSpeciesPerChunk = 1;
  wg.floraRules.push_back(bambooRule);

  FloraBindingRule lotusRule{};
  lotusRule.id = "aquatic_ornamental_margins";
  lotusRule.domain = "freshwater";
  lotusRule.stratum = "aquatic";
  lotusRule.targetTagsAll = { "aquatic_ornamental" };
  wg.floraRules.push_back(lotusRule);

  RebuildFloraRegistries(wg);

  // 1. Species registry
  REQUIRE(wg.floraSpeciesRegistry.Count() == 3);
  REQUIRE(wg.floraSpeciesRegistry.IsWildSpawnable("moso_bamboo"));
  REQUIRE_FALSE(wg.floraSpeciesRegistry.IsWildSpawnable("bread_wheat"));
  REQUIRE(wg.floraSpeciesRegistry.IsFloatingAquatic("sacred_lotus"));
  REQUIRE_FALSE(wg.floraSpeciesRegistry.IsFloatingAquatic("moso_bamboo"));

  // 2. Distribution registry
  REQUIRE(wg.floraDistributionRegistry.RuleCount() == 2);
  REQUIRE(wg.floraDistributionRegistry.RulesInExclusiveGroup("canopy_dominant").size() == 1);
  REQUIRE(wg.floraDistributionRegistry.RulesInStratum("aquatic").size() == 1);
  const auto matchedBamboo = wg.floraDistributionRegistry.MatchSpeciesIdsForRule(wg.floraSpeciesRegistry, "bamboo_monoculture_groves", 18.0, 1.5, "bamboo_highland", true);
  REQUIRE(matchedBamboo.size() == 1);
  REQUIRE(matchedBamboo[0] == "moso_bamboo");
  const auto matchedLotus = wg.floraDistributionRegistry.MatchSpeciesIdsForRule(wg.floraSpeciesRegistry, "aquatic_ornamental_margins", 20.0, 1.3, "", true);
  REQUIRE(matchedLotus.size() == 1);
  REQUIRE(matchedLotus[0] == "sacred_lotus");

  // 3. Model registry (hot-override does not mutate species or distribution registries)
  REQUIRE(wg.floraModelRegistry.Count() == 3);
  REQUIRE_FALSE(wg.floraModelRegistry.ResolveGraphJson("moso_bamboo").empty());
  const std::string customGraph = FloraMorphologyEngine::GetPresetGraphJson("deciduous_oak_lsystem");
  wg.floraModelRegistry.RegisterOverride("moso_bamboo", customGraph, true);
  REQUIRE(wg.floraModelRegistry.ResolveGraphJson("moso_bamboo") == customGraph);
  REQUIRE(wg.floraSpeciesRegistry.Find("moso_bamboo")->name == "Moso Bamboo");
}

TEST_CASE("EvaluateMicroFloraSite handles freshwater, shoreline, and ocean aquatic habitats", "[worldgen][flora][aquatic]")
{
  FloraBindingRule freshRule{};
  freshRule.id = "aquatic_ornamental_margins";
  freshRule.domain = "freshwater";
  freshRule.hasMicroSite = true;
  freshRule.microSite.domain = "freshwater";
  freshRule.microSite.minWaterDepthM = 0.08;
  freshRule.microSite.maxWaterDepthM = 3.2;
  freshRule.microSite.maxSlopeDeg = 22.0;
  freshRule.microSite.patchThreshold = 0.0;
  freshRule.microSite.allowFloating = true;

  FloraMicroSiteInput inWater{};
  inWater.wx = 120.0;
  inWater.wz = 80.0;
  inWater.heightM = 12.0;
  inWater.waterSurfaceM = 13.0;
  inWater.waterDepthM = 1.0;
  inWater.slopeDeg = 3.0;
  inWater.localTempC = 22.0;
  inWater.macroSuitability = 0.85;
  inWater.iceMask = 0.0;
  REQUIRE(EvaluateMicroFloraSite(freshRule, inWater).pass);

  // Dry ground rejected for freshwater rule
  FloraMicroSiteInput dryGround = inWater;
  dryGround.waterDepthM = 0.0;
  const auto dryRes = EvaluateMicroFloraSite(freshRule, dryGround);
  REQUIRE_FALSE(dryRes.pass);
  REQUIRE(dryRes.rejectReason == "freshwater_depth");

  // Frozen water rejected for freshwater rule
  FloraMicroSiteInput frozenWater = inWater;
  frozenWater.iceMask = 0.7;
  const auto iceRes = EvaluateMicroFloraSite(freshRule, frozenWater);
  REQUIRE_FALSE(iceRes.pass);
  REQUIRE(iceRes.rejectReason == "frozen_ice");

  // Shoreline rule accepts BOTH shallow water and damp bank without 4m dry clearance penalty
  FloraBindingRule shoreRule{};
  shoreRule.id = "wetland_reed_margins";
  shoreRule.domain = "shoreline";
  shoreRule.hasMicroSite = true;
  shoreRule.microSite.domain = "shoreline";
  shoreRule.microSite.minWaterDepthM = 0.0;
  shoreRule.microSite.maxWaterDepthM = 1.6;
  shoreRule.microSite.minHeightAboveWaterM = -2.0;
  shoreRule.microSite.maxHeightAboveWaterM = 10.0;
  shoreRule.microSite.maxSlopeDeg = 24.0;
  shoreRule.microSite.patchThreshold = 0.0;

  FloraMicroSiteInput shallowShore = inWater;
  shallowShore.waterDepthM = 0.45;
  shallowShore.nearWaterMask = 1.0;
  REQUIRE(EvaluateMicroFloraSite(shoreRule, shallowShore).pass);

  FloraMicroSiteInput dampBank = inWater;
  dampBank.waterDepthM = 0.0;
  dampBank.heightM = 1.5;
  dampBank.waterSurfaceM = 0.0;
  dampBank.nearWaterMask = 0.8;
  dampBank.groundWetness = 0.65;
  REQUIRE(EvaluateMicroFloraSite(shoreRule, dampBank).pass);

  // Dry terrestrial rule still strictly rejects submerged points
  FloraBindingRule landRule{};
  landRule.id = "temperate_broadleaf_woods";
  landRule.domain = "land";
  landRule.hasMicroSite = true;
  landRule.microSite.domain = "land";
  landRule.microSite.patchThreshold = 0.0;
  const auto subLand = EvaluateMicroFloraSite(landRule, inWater);
  REQUIRE_FALSE(subLand.pass);
  REQUIRE(subLand.rejectReason == "submerged_or_water_margin");
}
