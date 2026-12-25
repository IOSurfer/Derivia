#include "DeriviaCore/WorldGen/WorldCatalog.hpp"
#include "DeriviaCore/WorldGen/FloraDistribution.hpp"
#include "DeriviaCore/WorldGen/FloraMorphology.hpp"
#include "DeriviaCore/WorldGen/RuleGraph.hpp"
#include "DeriviaCore/WorldGen/WorldProjection.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace Derivia::WorldGen
{
namespace
{
std::string ReadFileText(const fs::path& p)
{
  std::ifstream ifs(p, std::ios::binary);
  if (!ifs)
    throw std::runtime_error("Cannot open file: " + p.string());
  std::ostringstream oss;
  oss << ifs.rdbuf();
  return oss.str();
}

void ParseEnvPred(const Json& j, EnvPredicate& p)
{
  if (!j.is_object())
    return;
  if (j.contains("min_temp_c"))
  {
    p.hasMinTemp = true;
    p.minTempC = j["min_temp_c"].get<double>();
  }
  if (j.contains("max_temp_c"))
  {
    p.hasMaxTemp = true;
    p.maxTempC = j["max_temp_c"].get<double>();
  }
  if (j.contains("min_precip_m"))
  {
    p.hasMinPrecip = true;
    p.minPrecipM = j["min_precip_m"].get<double>();
  }
  if (j.contains("max_precip_m"))
  {
    p.hasMaxPrecip = true;
    p.maxPrecipM = j["max_precip_m"].get<double>();
  }
  if (j.contains("min_elev_m"))
  {
    p.hasMinElev = true;
    p.minElevM = j["min_elev_m"].get<double>();
  }
  if (j.contains("max_elev_m"))
  {
    p.hasMaxElev = true;
    p.maxElevM = j["max_elev_m"].get<double>();
  }
  p.maxSlopeDeg = j.value("max_slope_deg", 90.0);
  p.minSoilM = j.value("min_soil_m", 0.0);
  if (j.contains("lithologies") && j["lithologies"].is_array())
    for (const auto& l : j["lithologies"])
      p.lithologies.push_back(l.get<std::string>());
}

void ReadRgb3(const Json& obj, const char* key, float& r, float& g, float& b, bool* hasFlag = nullptr)
{
  if (obj.contains(key) && obj[key].is_array() && obj[key].size() >= 3)
  {
    r = obj[key][0].get<float>();
    g = obj[key][1].get<float>();
    b = obj[key][2].get<float>();
    if (hasFlag)
      *hasFlag = true;
  }
}
} // namespace

std::vector<TerrainRule> LoadTerrainRulesFile(const std::string& rulesPath)
{
  const auto text = ReadFileText(fs::path(rulesPath));
  const auto doc = Json::parse(text);
  if (!doc.contains("rules") || !doc["rules"].is_array())
    throw std::runtime_error("terrain_rules.json missing 'rules' array");

  std::vector<TerrainRule> parsed;
  for (const auto& j : doc["rules"])
  {
    TerrainRule r{};
    r.id = j.value("id", r.id);
    r.name = j.value("name", r.id);
    r.priority = j.value("priority", 0);

    if (j.contains("conditions") && j["conditions"].is_object())
    {
      const auto& c = j["conditions"];
      if (c.contains("min_temp_c"))
      {
        r.hasMinTemp = true;
        r.minTempC = c["min_temp_c"].get<double>();
      }
      if (c.contains("max_temp_c"))
      {
        r.hasMaxTemp = true;
        r.maxTempC = c["max_temp_c"].get<double>();
      }
      if (c.contains("min_precip_m"))
      {
        r.hasMinPrecip = true;
        r.minPrecipM = c["min_precip_m"].get<double>();
      }
      if (c.contains("max_precip_m"))
      {
        r.hasMaxPrecip = true;
        r.maxPrecipM = c["max_precip_m"].get<double>();
      }
      if (c.contains("min_elev_m"))
      {
        r.hasMinElev = true;
        r.minElevM = c["min_elev_m"].get<double>();
      }
      if (c.contains("max_elev_m"))
      {
        r.hasMaxElev = true;
        r.maxElevM = c["max_elev_m"].get<double>();
      }
      if (c.contains("biome_ids") && c["biome_ids"].is_array())
        for (const auto& b : c["biome_ids"])
          r.biomeIds.push_back(b.get<std::string>());
      if (c.contains("lithologies") && c["lithologies"].is_array())
        for (const auto& l : c["lithologies"])
          r.lithologies.push_back(l.get<std::string>());
    }

    if (j.contains("geometry") && j["geometry"].is_object())
    {
      const auto& g = j["geometry"];
      r.ridgeWeight = g.value("ridge_weight", r.ridgeWeight);
      r.ridgePower = g.value("ridge_power", r.ridgePower);
      r.terraceStrength = g.value("terrace_strength", r.terraceStrength);
      r.terraceStepM = g.value("terrace_step_m", r.terraceStepM);
      r.mesaPower = g.value("mesa_power", r.mesaPower);
      r.canyonDepthM = g.value("canyon_depth_m", r.canyonDepthM);
      r.karstWeight = g.value("karst_weight", r.karstWeight);
      r.glacierCarve = g.value("glacier_carve", r.glacierCarve);
      r.valleyFlatness = g.value("valley_flatness", r.valleyFlatness);
      r.reliefAmpM = g.value("relief_amp_m", r.reliefAmpM);
      r.snowlineM = g.value("snowline_m", r.snowlineM);
    }

    if (j.contains("palette") && j["palette"].is_object())
    {
      const auto& p = j["palette"];
      ReadRgb3(p, "surface_color", r.surfaceR, r.surfaceG, r.surfaceB);
      ReadRgb3(p, "rock_color", r.rockR, r.rockG, r.rockB);
      ReadRgb3(p, "cliff_color", r.cliffR, r.cliffG, r.cliffB);
      ReadRgb3(p, "snow_color", r.snowR, r.snowG, r.snowB);
      ReadRgb3(p, "shore_color", r.shoreR, r.shoreG, r.shoreB);
    }

    if (j.contains("spawns") && j["spawns"].is_object())
    {
      const auto& s = j["spawns"];
      r.pineDensity = s.value("pine_density", r.pineDensity);
      r.broadleafDensity = s.value("broadleaf_density", r.broadleafDensity);
      r.boulderDensity = s.value("boulder_density", r.boulderDensity);
      r.crystalDensity = s.value("crystal_density", r.crystalDensity);
      r.crystalKind = s.value("crystal_kind", r.crystalKind);
    }
    parsed.push_back(std::move(r));
  }

  std::sort(parsed.begin(), parsed.end(), [](const TerrainRule& a, const TerrainRule& b) { return a.priority > b.priority; });
  return parsed;
}

WorldGenCatalogs LoadWorldGenDir(const std::string& worldgenDir)
{
  const fs::path root(worldgenDir);
  RuleGraphEngine::LoadMacroDir((root / "macros").string());
  const fs::path catDir = root / "catalogs";
  const fs::path bindDir = root / "bindings";
  WorldGenCatalogs wg{};
  wg.sourceDir = root.string();

  if (fs::exists(catDir / "lithologies.json"))
  {
    const auto doc = Json::parse(ReadFileText(catDir / "lithologies.json"));
    for (const auto& j : doc.value("lithologies", Json::array()))
    {
      LithologyDef l{};
      l.id = j.value("id", "");
      l.name = j.value("name", l.id);
      l.sourceLithology = j.value("source_lithology", "Granitic");
      l.shaderPattern = std::clamp(j.value("shader_pattern", 3), 0, 7);
      ReadRgb3(j, "base_rgb", l.baseR, l.baseG, l.baseB);
      ReadRgb3(j, "cliff_rgb", l.cliffR, l.cliffG, l.cliffB);
      l.weatheringSens = std::clamp(j.value("weathering_sensitivity", 0.5), 0.0, 1.0);
      if (j.contains("element_tint") && j["element_tint"].is_object())
      {
        const auto& et = j["element_tint"];
        ReadRgb3(et, "Fe", l.feR, l.feG, l.feB);
        ReadRgb3(et, "Cu", l.cuR, l.cuG, l.cuB);
        ReadRgb3(et, "S", l.sR, l.sG, l.sB);
        ReadRgb3(et, "Mn", l.mnR, l.mnG, l.mnB);
        ReadRgb3(et, "Au", l.auR, l.auG, l.auB);
      }
      if (j.contains("pattern_params") && j["pattern_params"].is_object())
        l.dipDeg = j["pattern_params"].value("dip_deg", l.dipDeg);
      if (j.contains("texture_operator") && j["texture_operator"].is_object())
      {
        const auto& tx = j["texture_operator"];
        l.grainScale = std::clamp(tx.value("grain_scale", l.grainScale), 0.1f, 2.0f);
        l.foldSusceptibility = std::clamp(tx.value("fold_susceptibility", l.foldSusceptibility), 0.0f, 1.0f);
        l.faultSusceptibility = std::clamp(tx.value("fault_susceptibility", l.faultSusceptibility), 0.0f, 1.0f);
        l.porosityDiffusivity = std::clamp(tx.value("porosity_diffusivity", l.porosityDiffusivity), 0.0f, 1.0f);
        l.bumpStrength = std::clamp(tx.value("bump_strength", l.bumpStrength), 0.0f, 1.0f);
      }
      l.outcropArchetype = j.value("outcrop_archetype", l.outcropArchetype);
      if (j.contains("tags") && j["tags"].is_array())
        for (const auto& t : j["tags"])
          l.tags.push_back(t.get<std::string>());
      if (j.contains("gameplay_roles") && j["gameplay_roles"].is_array())
        for (const auto& r : j["gameplay_roles"])
          l.roles.push_back(r.get<std::string>());
      wg.lithologies.push_back(std::move(l));
    }
  }
  if (fs::exists(catDir / "landforms.json"))
  {
    const auto doc = Json::parse(ReadFileText(catDir / "landforms.json"));
    for (const auto& j : doc.value("landforms", Json::array()))
    {
      LandformDef lf{};
      lf.id = j.value("id", "");
      lf.name = j.value("name", lf.id);
      const auto g = j.value("geometry", Json::object());
      lf.ridgeWeight = g.value("ridge_weight", lf.ridgeWeight);
      lf.ridgePower = g.value("ridge_power", lf.ridgePower);
      lf.terraceStrength = g.value("terrace_strength", lf.terraceStrength);
      lf.terraceStepM = g.value("terrace_step_m", lf.terraceStepM);
      lf.mesaPower = g.value("mesa_power", lf.mesaPower);
      lf.canyonDepthM = g.value("canyon_depth_m", lf.canyonDepthM);
      lf.karstWeight = g.value("karst_weight", lf.karstWeight);
      lf.glacierCarve = g.value("glacier_carve", lf.glacierCarve);
      lf.flatness = g.value("valley_flatness", lf.flatness);
      lf.reliefAmpM = g.value("relief_amp_m", lf.reliefAmpM);
      lf.terrainGraphFile = j.value("terrain_graph", "");
      if (!lf.terrainGraphFile.empty())
      {
        const fs::path gPath = root / "terrains" / lf.terrainGraphFile;
        if (fs::exists(gPath))
          lf.terrainGraphJson = ReadFileText(gPath);
      }
      lf.domain = j.value("domain", "land");
      for (const auto& t : j.value("tags", Json::array()))
      {
        if (t.is_string())
          lf.tags.push_back(t.get<std::string>());
      }
      wg.landforms.push_back(std::move(lf));
    }
  }
  if (fs::exists(catDir / "biomes.json"))
  {
    const auto doc = Json::parse(ReadFileText(catDir / "biomes.json"));
    for (const auto& j : doc.value("biomes", Json::array()))
    {
      BiomeDef b{};
      b.id = j.value("id", "");
      b.name = j.value("name", b.id);
      b.koppenCode = j.value("koppen_code", "");
      b.priority = j.value("priority", 0);
      if (j.contains("min_temp_c"))
      {
        b.hasMinTemp = true;
        b.minTempC = j["min_temp_c"].get<double>();
      }
      if (j.contains("max_temp_c"))
      {
        b.hasMaxTemp = true;
        b.maxTempC = j["max_temp_c"].get<double>();
      }
      if (j.contains("min_precip_m"))
      {
        b.hasMinPrecip = true;
        b.minPrecipM = j["min_precip_m"].get<double>();
      }
      if (j.contains("max_precip_m"))
      {
        b.hasMaxPrecip = true;
        b.maxPrecipM = j["max_precip_m"].get<double>();
      }
      if (j.contains("min_elev_m"))
      {
        b.hasMinElev = true;
        b.minElevM = j["min_elev_m"].get<double>();
      }
      if (j.contains("max_elev_m"))
      {
        b.hasMaxElev = true;
        b.maxElevM = j["max_elev_m"].get<double>();
      }
      b.soilDepthM = j.value("soil_depth_m", 0.8);
      ReadRgb3(j, "surface_rgb", b.surfaceR, b.surfaceG, b.surfaceB);
      ReadRgb3(j, "shore_rgb", b.shoreR, b.shoreG, b.shoreB);
      ReadRgb3(j, "snow_rgb", b.snowR, b.snowG, b.snowB);
      ReadRgb3(j, "water_tint_rgb", b.waterTintR, b.waterTintG, b.waterTintB, &b.hasWaterTint);
      b.groundFabricId = std::clamp(j.value("ground_fabric_id", 0), 0, 7);
      b.domain = j.value("domain", "land");
      const fs::path bioDistDir = root / "biomes_dist";
      const fs::path surfDir = root / "surfaces";
      if (j.contains("dist_graph_file") && j["dist_graph_file"].is_string())
      {
        b.distGraphFile = j["dist_graph_file"].get<std::string>();
        const fs::path gp = bioDistDir / b.distGraphFile;
        if (fs::exists(gp))
          b.distGraphJson = ReadFileText(gp);
      }
      else
      {
        const fs::path autoGp = bioDistDir / (b.id + ".biome.dist.json");
        if (fs::exists(autoGp))
        {
          b.distGraphFile = b.id + ".biome.dist.json";
          b.distGraphJson = ReadFileText(autoGp);
        }
      }
      if (j.contains("surface_graph_file") && j["surface_graph_file"].is_string())
      {
        b.surfaceGraphFile = j["surface_graph_file"].get<std::string>();
        const fs::path sp = surfDir / b.surfaceGraphFile;
        if (fs::exists(sp))
          b.surfaceGraphJson = ReadFileText(sp);
      }
      else
      {
        const fs::path autoSp = surfDir / (b.id + ".surface.json");
        if (fs::exists(autoSp))
        {
          b.surfaceGraphFile = b.id + ".surface.json";
          b.surfaceGraphJson = ReadFileText(autoSp);
        }
      }
      wg.biomes.push_back(std::move(b));
    }
  }
  if (fs::exists(catDir / "flora.json"))
  {
    const fs::path floraMorphDir = root / "flora_morphs";
    const auto doc = Json::parse(ReadFileText(catDir / "flora.json"));
    for (const auto& j : doc.value("flora", Json::array()))
    {
      FloraDef f{};
      f.id = j.value("id", "");
      f.name = j.value("name", f.id);
      f.grammar = j.value("grammar", "");
      f.heightM = j.value("height_m", 4.0);
      if (j.contains("tags") && j["tags"].is_array())
        for (const auto& t : j["tags"])
          f.tags.push_back(t.get<std::string>());
      if (j.contains("gameplay_roles") && j["gameplay_roles"].is_array())
        for (const auto& r : j["gameplay_roles"])
          f.roles.push_back(r.get<std::string>());
      if (j.contains("maturity_range") && j["maturity_range"].is_array() && j["maturity_range"].size() >= 2)
      {
        f.minMaturity = j["maturity_range"][0].get<double>();
        f.maxMaturity = j["maturity_range"][1].get<double>();
      }
      if (j.contains("interactable") && j["interactable"].is_object())
        f.tool = j["interactable"].value("tool", "axe");
      f.preferMorphGraph = j.value("prefer_morph_graph", true);
      f.wildOrigin = j.value("wild_origin", "wild_native");
      f.wildSpawnEnabled = j.value("wild_spawn_enabled", f.wildOrigin != "cultivated_only") && !HasTag(f.tags, "cultivated_only");
      auto readRgb = [&](const char* key, std::array<float, 3>& dst)
      {
        if (j.contains(key) && j[key].is_array() && j[key].size() >= 3)
          for (int k = 0; k < 3; ++k)
            dst[k] = j[key][k].get<float>();
      };
      readRgb("trunk_rgb", f.trunkRgb);
      readRgb("foliage_rgb", f.foliageRgb);
      readRgb("accent_rgb", f.accentRgb);
      for (const auto& fg : j.value("functional_groups", Json::array()))
        f.functionalGroups.push_back(fg.get<std::string>());
      if (j.contains("morphology_graph") && j["morphology_graph"].is_object())
      {
        f.morphGraphJson = j["morphology_graph"].dump();
      }
      if (j.contains("morph_graph_file") && j["morph_graph_file"].is_string())
      {
        f.morphGraphFile = j["morph_graph_file"].get<std::string>();
        const fs::path mp = floraMorphDir / f.morphGraphFile;
        if (fs::exists(mp))
          f.morphGraphJson = ReadFileText(mp);
      }
      else if (f.morphGraphJson.empty())
      {
        const fs::path autoMp = floraMorphDir / (f.id + ".flora.morph.json");
        if (fs::exists(autoMp))
        {
          f.morphGraphFile = f.id + ".flora.morph.json";
          f.morphGraphJson = ReadFileText(autoMp);
        }
      }
      if (f.morphGraphJson.empty())
      {
        FloraFallbackSpec spec{};
        spec.id = f.id;
        spec.grammar = f.grammar;
        spec.heightM = f.heightM;
        spec.trunkRgb = f.trunkRgb;
        spec.foliageRgb = f.foliageRgb;
        spec.accentRgb = f.accentRgb;
        spec.tags = f.tags;
        spec.functionalGroups = f.functionalGroups;
        f.morphGraphJson = FloraMorphologyEngine::BuildFallbackGraphJson(spec);
        f.morphGraphIsFallback = true;
      }
      wg.flora.push_back(std::move(f));
    }
  }
  if (fs::exists(catDir / "props.json"))
  {
    const auto doc = Json::parse(ReadFileText(catDir / "props.json"));
    for (const auto& j : doc.value("props", Json::array()))
    {
      PropDef p{};
      p.id = j.value("id", "");
      p.name = j.value("name", p.id);
      p.archetype = j.value("archetype", "");
      if (j.contains("scale_range") && j["scale_range"].is_array() && j["scale_range"].size() >= 2)
      {
        p.minScale = j["scale_range"][0].get<double>();
        p.maxScale = j["scale_range"][1].get<double>();
      }
      if (j.contains("tags") && j["tags"].is_array())
        for (const auto& t : j["tags"])
          p.tags.push_back(t.get<std::string>());
      if (j.contains("interactable") && j["interactable"].is_object())
        p.tool = j["interactable"].value("tool", "inspect");
      wg.props.push_back(std::move(p));
    }
  }
  if (fs::exists(catDir / "wonders.json"))
  {
    const auto doc = Json::parse(ReadFileText(catDir / "wonders.json"));
    for (const auto& j : doc.value("wonders", Json::array()))
    {
      WonderDef w{};
      w.id = j.value("id", "");
      w.name = j.value("name", w.id);
      w.sdfStamp = j.value("sdf_stamp", "");
      w.scaleTier = j.value("scale_tier", "landmark");
      w.radiusM = j.value("radius_m", 640.0);
      w.reliefM = j.value("relief_m", 120.0);
      w.maxInstances = std::clamp(j.value("max_instances_per_planet", 2), 1, 8);
      w.minSpacingKm = j.value("min_spacing_km", 800.0);
      const auto c = j.value("constraints", Json::object());
      w.requireLand = c.value("require_land", true);
      if (c.contains("required_lithologies") && c["required_lithologies"].is_array())
        for (const auto& l : c["required_lithologies"])
          w.requiredLithologies.push_back(l.get<std::string>());
      if (c.contains("min_elev_m"))
      {
        w.hasMinElev = true;
        w.minElevM = c["min_elev_m"].get<double>();
      }
      if (c.contains("max_elev_m"))
      {
        w.hasMaxElev = true;
        w.maxElevM = c["max_elev_m"].get<double>();
      }
      if (c.contains("min_temp_c"))
      {
        w.hasMinTemp = true;
        w.minTempC = c["min_temp_c"].get<double>();
      }
      if (c.contains("max_temp_c"))
      {
        w.hasMaxTemp = true;
        w.maxTempC = c["max_temp_c"].get<double>();
      }
      if (c.contains("min_precip_m"))
      {
        w.hasMinPrecip = true;
        w.minPrecipM = c["min_precip_m"].get<double>();
      }
      if (c.contains("max_precip_m"))
      {
        w.hasMaxPrecip = true;
        w.maxPrecipM = c["max_precip_m"].get<double>();
      }
      w.minDischargeM3S = c.value("min_discharge_m3s", 0.0);
      if (c.contains("max_crust_age_myr"))
      {
        w.hasMaxCrustAge = true;
        w.maxCrustAgeMyr = c["max_crust_age_myr"].get<double>();
      }
      const auto ov = j.value("overrides", Json::object());
      w.biomeOverride = ov.value("biome_override", "");
      ReadRgb3(ov, "surface_rgb", w.surfaceR, w.surfaceG, w.surfaceB, &w.hasSurfaceRgb);
      ReadRgb3(ov, "cliff_rgb", w.cliffR, w.cliffG, w.cliffB, &w.hasCliffRgb);
      w.poiLabel = ov.value("poi_label", w.name);
      if (j.contains("micro_climate") && j["micro_climate"].is_object())
      {
        w.microTempOffsetC = j["micro_climate"].value("temp_offset_c", 0.0);
        w.microPrecipMult = j["micro_climate"].value("precip_mult", 1.0);
      }
      if (j.contains("stratigraphy") && j["stratigraphy"].is_object())
      {
        w.wonderShaderId = std::clamp(j["stratigraphy"].value("wonder_shader_id", 0), 0, 5);
        w.strataSummary = j["stratigraphy"].value("summary", "");
      }
      if (j.contains("mineral_veins") && j["mineral_veins"].is_object())
      {
        w.oreDensity = j["mineral_veins"].value("ore_density", 0.40);
        for (const auto& op : j["mineral_veins"].value("ore_prop_kinds", Json::array()))
          w.orePropKinds.push_back(op.get<std::string>());
      }
      for (const auto& sk : j.value("structures", Json::array()))
        w.structureKinds.push_back(sk.get<std::string>());
      if (j.contains("flora_ecology") && j["flora_ecology"].is_object())
      {
        w.floraDensityMult = j["flora_ecology"].value("density_mult", 1.0);
        w.innerClearRadiusNorm = j["flora_ecology"].value("inner_clear_radius_norm", 0.35);
        for (const auto& bt : j["flora_ecology"].value("boost_tags", Json::array()))
          w.floraBoostTags.push_back(bt.get<std::string>());
      }
      for (const auto& vp : j.value("vibe_props", Json::array()))
        w.propKinds.push_back(vp.get<std::string>());
      wg.wonders.push_back(std::move(w));
    }
  }
  if (fs::exists(bindDir / "landform_selection.json"))
  {
    const auto doc = Json::parse(ReadFileText(bindDir / "landform_selection.json"));
    wg.competition.competitionTemp = std::clamp(doc.value("competition_temp", 0.28), 0.08, 1.5);
    wg.competition.coherenceFreq = std::clamp(doc.value("coherence_freq", 2.6), 0.5, 10.0);
    wg.competition.mrfIterations = std::clamp(doc.value("mrf_iterations", 2), 0, 5);
    wg.competition.mrfCoherence = std::clamp(doc.value("mrf_coherence", 1.35), 0.0, 5.0);
    wg.competition.mrfAdjacencyStrength = std::clamp(doc.value("mrf_adjacency_strength", 0.65), 0.0, 4.0);
    wg.competition.adjacencies.clear();
    for (const auto& ja : doc.value("adjacency_affinities", Json::array()))
    {
      if (!ja.is_object())
        continue;
      LandformAdjacency adj{};
      adj.fromId = ja.value("from", "");
      adj.toId = ja.value("to", "");
      adj.bonus = std::clamp(ja.value("bonus", 0.0), -3.0, 3.0);
      if (!adj.fromId.empty() && !adj.toId.empty())
        wg.competition.adjacencies.push_back(std::move(adj));
    }
    const fs::path distDir = root / "distributions";
    for (const auto& j : doc.value("rules", Json::array()))
    {
      LandformRuleSpec r{};
      r.id = j.value("id", "");
      r.landformId = j.value("landform_id", "");
      r.priority = j.value("priority", 0);
      r.weight = j.contains("weight") ? std::max(0.0, j["weight"].get<double>()) : (0.35 + static_cast<double>(r.priority) / 100.0);
      r.coherenceMult = std::clamp(j.value("coherence_mult", 1.0), 0.0, 3.0);
      r.tempMarginC = std::max(0.5, j.value("temp_margin_c", 5.0));
      r.precipMarginM = std::max(0.04, j.value("precip_margin_m", 0.25));
      r.elevMarginM = std::max(20.0, j.value("elev_margin_m", 220.0));
      r.lithologyFloor = std::clamp(j.value("lithology_floor", 0.12), 0.0, 1.0);
      if (j.contains("min_weathering"))
      {
        r.hasMinWeathering = true;
        r.minWeathering = j["min_weathering"].get<double>();
      }
      if (j.contains("max_weathering"))
      {
        r.hasMaxWeathering = true;
        r.maxWeathering = j["max_weathering"].get<double>();
      }
      if (j.contains("max_coastal_dist"))
      {
        r.hasMaxCoastal = true;
        r.maxCoastal = j["max_coastal_dist"].get<double>();
      }
      if (j.contains("dist_graph_file") && j["dist_graph_file"].is_string())
      {
        r.distGraphFile = j["dist_graph_file"].get<std::string>();
        const fs::path gp = distDir / r.distGraphFile;
        if (fs::exists(gp))
          r.distGraphJson = ReadFileText(gp);
      }
      else
      {
        const fs::path autoGp = distDir / (r.landformId + ".dist.json");
        if (fs::exists(autoGp))
        {
          r.distGraphFile = r.landformId + ".dist.json";
          r.distGraphJson = ReadFileText(autoGp);
        }
      }
      ParseEnvPred(j.value("env_predicate", Json::object()), r.pred);
      if (j.contains("domain") && j["domain"].is_string())
      {
        r.domain = j["domain"].get<std::string>();
      }
      else if (const auto* lfDef = FindLandformById(wg, r.landformId))
      {
        r.domain = lfDef->domain;
      }
      else
      {
        r.domain = "land";
      }
      wg.competition.rules.push_back(std::move(r));
    }
  }
  // Biome competition: load optional bindings/biome_selection.json and auto-fill remaining biomes from biomes.json.
  {
    wg.biomeCompetition.competitionTemp = 0.26;
    wg.biomeCompetition.coherenceFreq = 2.2;
    wg.biomeCompetition.mrfIterations = 2;
    wg.biomeCompetition.mrfCoherence = 1.15;
    wg.biomeCompetition.mrfAdjacencyStrength = 0.55;
    std::map<std::string, bool> seenBiomeRules;
    const fs::path bioDistDir = root / "biomes_dist";
    if (fs::exists(bindDir / "biome_selection.json"))
    {
      const auto doc = Json::parse(ReadFileText(bindDir / "biome_selection.json"));
      wg.biomeCompetition.competitionTemp = std::clamp(doc.value("competition_temp", 0.26), 0.08, 1.5);
      wg.biomeCompetition.coherenceFreq = std::clamp(doc.value("coherence_freq", 2.2), 0.5, 10.0);
      wg.biomeCompetition.mrfIterations = std::clamp(doc.value("mrf_iterations", 2), 0, 5);
      wg.biomeCompetition.mrfCoherence = std::clamp(doc.value("mrf_coherence", 1.15), 0.0, 5.0);
      wg.biomeCompetition.mrfAdjacencyStrength = std::clamp(doc.value("mrf_adjacency_strength", 0.55), 0.0, 4.0);
      for (const auto& ja : doc.value("adjacency_affinities", Json::array()))
      {
        if (!ja.is_object())
          continue;
        LandformAdjacency adj{};
        adj.fromId = ja.value("from", "");
        adj.toId = ja.value("to", "");
        adj.bonus = std::clamp(ja.value("bonus", 0.0), -3.0, 3.0);
        if (!adj.fromId.empty() && !adj.toId.empty())
          wg.biomeCompetition.adjacencies.push_back(std::move(adj));
      }
      for (const auto& j : doc.value("rules", Json::array()))
      {
        LandformRuleSpec r{};
        r.id = j.value("id", "");
        r.landformId = j.value("biome_id", j.value("id", ""));
        r.priority = j.value("priority", 50);
        r.weight = j.contains("weight") ? std::max(0.0, j["weight"].get<double>()) : (0.55 + static_cast<double>(r.priority) / 120.0);
        r.coherenceMult = std::clamp(j.value("coherence_mult", 1.0), 0.0, 3.0);
        r.tempMarginC = std::max(0.5, j.value("temp_margin_c", 4.0));
        r.precipMarginM = std::max(0.04, j.value("precip_margin_m", 0.22));
        r.elevMarginM = std::max(20.0, j.value("elev_margin_m", 240.0));
        r.domain = j.value("domain", "land");
        if (j.contains("dist_graph_file") && j["dist_graph_file"].is_string())
        {
          r.distGraphFile = j["dist_graph_file"].get<std::string>();
          const fs::path gp = bioDistDir / r.distGraphFile;
          if (fs::exists(gp))
            r.distGraphJson = ReadFileText(gp);
        }
        else
        {
          const fs::path autoGp = bioDistDir / (r.landformId + ".biome.dist.json");
          if (fs::exists(autoGp))
          {
            r.distGraphFile = r.landformId + ".biome.dist.json";
            r.distGraphJson = ReadFileText(autoGp);
          }
        }
        ParseEnvPred(j.value("env_predicate", Json::object()), r.pred);
        seenBiomeRules[r.landformId] = true;
        wg.biomeCompetition.rules.push_back(std::move(r));
      }
    }
    for (const auto& b : wg.biomes)
    {
      if (seenBiomeRules.count(b.id))
        continue;
      LandformRuleSpec r{};
      r.id = "biome_" + b.id;
      r.landformId = b.id;
      r.priority = b.priority;
      r.weight = (b.priority <= 5) ? 0.35 : (0.65 + static_cast<double>(b.priority) / 140.0);
      r.coherenceMult = 1.0;
      r.tempMarginC = 3.5;
      r.precipMarginM = 0.20;
      r.elevMarginM = 220.0;
      r.domain = b.domain.empty() ? std::string("land") : b.domain;
      r.distGraphFile = b.distGraphFile;
      r.distGraphJson = b.distGraphJson;
      r.pred.hasMinTemp = b.hasMinTemp;
      r.pred.minTempC = b.minTempC;
      r.pred.hasMaxTemp = b.hasMaxTemp;
      r.pred.maxTempC = b.maxTempC;
      r.pred.hasMinPrecip = b.hasMinPrecip;
      r.pred.minPrecipM = b.minPrecipM;
      r.pred.hasMaxPrecip = b.hasMaxPrecip;
      r.pred.maxPrecipM = b.maxPrecipM;
      r.pred.hasMinElev = b.hasMinElev;
      r.pred.minElevM = b.minElevM;
      r.pred.hasMaxElev = b.hasMaxElev;
      r.pred.maxElevM = b.maxElevM;
      wg.biomeCompetition.rules.push_back(std::move(r));
    }
  }
  if (fs::exists(bindDir / "flora_distribution.json"))
  {
    const fs::path floraDistDir = root / "flora_dist";
    const auto doc = Json::parse(ReadFileText(bindDir / "flora_distribution.json"));
    for (const auto& j : doc.value("rules", Json::array()))
    {
      FloraBindingRule r{};
      r.id = j.value("id", "");
      r.name = j.value("name", r.id);
      r.domain = j.value("domain", "land");
      for (const auto& t : j.value("target_tags_all", Json::array()))
        r.targetTagsAll.push_back(t.get<std::string>());
      for (const auto& t : j.value("target_tags_any", Json::array()))
        r.targetTagsAny.push_back(t.get<std::string>());
      for (const auto& t : j.value("exclude_tags", Json::array()))
        r.excludeTags.push_back(t.get<std::string>());
      ParseEnvPred(j.value("env_predicate", Json::object()), r.pred);
      r.densityPerChunk = j.value("density_per_chunk", 6.0);
      r.distributionMode = j.value("distribution_mode", "clustered_stand");
      r.minSpacingM = j.value("min_spacing_m", 4.0);
      r.patchScaleM = j.value("patch_scale_m", 58.0);
      if (j.contains("preferred_biomes") && j["preferred_biomes"].is_array())
        for (const auto& pb : j["preferred_biomes"])
          r.preferredBiomes.push_back(pb.get<std::string>());
      if (j.contains("dist_graph_file") && j["dist_graph_file"].is_string())
      {
        r.distGraphFile = j["dist_graph_file"].get<std::string>();
        const fs::path gp = floraDistDir / r.distGraphFile;
        if (fs::exists(gp))
          r.distGraphJson = ReadFileText(gp);
      }
      else
      {
        const fs::path autoGp = floraDistDir / (r.id + ".flora.dist.json");
        if (fs::exists(autoGp))
        {
          r.distGraphFile = r.id + ".flora.dist.json";
          r.distGraphJson = ReadFileText(autoGp);
        }
      }
      r.microSite = ParseFloraMicroSiteConfig(r.distGraphJson, &r);
      r.hasMicroSite = !r.distGraphJson.empty();
      if (!r.microSite.domain.empty())
        r.domain = r.microSite.domain;
      // Ecological stratum, competitive exclusion group & stand dominance defaults (overridable in JSON)
      std::string defaultStratum = "canopy";
      std::string defaultExcl = "";
      double defaultStandScale = 420.0;
      double defaultDomShare = 0.82;
      int defaultMaxSpecies = 2;
      if (r.domain == "ocean" || r.distributionMode == "marine_reef")
      {
        defaultStratum = "marine";
        defaultExcl = "marine_benthic";
        defaultStandScale = 360.0;
        defaultDomShare = 0.78;
        defaultMaxSpecies = 2;
      }
      else if (r.domain == "freshwater" || r.domain == "shoreline")
      {
        defaultStratum = "aquatic";
        defaultStandScale = 260.0;
        defaultDomShare = 0.78;
        defaultMaxSpecies = 2;
      }
      else if (r.distributionMode == "canopy_understory")
      {
        defaultStratum = "understory";
        defaultStandScale = 280.0;
        defaultDomShare = 0.76;
        defaultMaxSpecies = 2;
      }
      else if (r.distributionMode == "sparse_pioneer")
      {
        defaultStratum = "specialty";
        defaultStandScale = 340.0;
        defaultDomShare = 0.85;
        defaultMaxSpecies = 1;
      }
      else if (r.distributionMode == "monoculture_grove")
      {
        defaultStratum = "canopy";
        defaultExcl = "canopy_dominant";
        defaultStandScale = 460.0;
        defaultDomShare = 0.96;
        defaultMaxSpecies = 1;
      }
      else if (r.distributionMode != "riparian_ribbon")
      {
        defaultStratum = "canopy";
        defaultExcl = "canopy_dominant";
        defaultStandScale = 420.0;
        defaultDomShare = 0.84;
        defaultMaxSpecies = 2;
      }
      r.stratum = j.value("stratum", defaultStratum);
      r.exclusiveGroup = j.value("exclusive_group", defaultExcl);
      r.standScaleM = std::max(64.0, j.value("stand_scale_m", defaultStandScale));
      r.dominantShare = std::clamp(j.value("dominant_share", defaultDomShare), 0.25, 1.0);
      r.maxSpeciesPerChunk = std::clamp(j.value("max_species_per_chunk", defaultMaxSpecies), 1, 6);
      wg.floraRules.push_back(std::move(r));
    }
    for (const auto& j : doc.value("biome_overrides", Json::array()))
    {
      BiomeFloraOverride ov{};
      ov.biomeId = j.value("biome_id", "");
      for (const auto& t : j.value("suppress_tags", Json::array()))
        ov.suppressTags.push_back(t.get<std::string>());
      if (j.contains("species_multipliers") && j["species_multipliers"].is_object())
        for (auto& [k, v] : j["species_multipliers"].items())
          ov.speciesMultipliers.push_back({ k, v.get<double>() });
      wg.biomeFloraOverrides.push_back(std::move(ov));
    }
  }
  if (fs::exists(bindDir / "prop_vibe_rules.json"))
  {
    const auto doc = Json::parse(ReadFileText(bindDir / "prop_vibe_rules.json"));
    for (const auto& j : doc.value("rules", Json::array()))
    {
      PropVibeRule r{};
      r.id = j.value("id", "");
      for (const auto& t : j.value("target_tags_all", Json::array()))
        r.targetTagsAll.push_back(t.get<std::string>());
      for (const auto& t : j.value("target_tags_any", Json::array()))
        r.targetTagsAny.push_back(t.get<std::string>());
      ParseEnvPred(j.value("env_predicate", Json::object()), r.pred);
      r.densityPerChunk = j.value("density_per_chunk", 2.0);
      wg.propRules.push_back(std::move(r));
    }
  }
  if (fs::exists(bindDir / "outcrop_rules.json"))
  {
    const auto doc = Json::parse(ReadFileText(bindDir / "outcrop_rules.json"));
    for (const auto& j : doc.value("rules", Json::array()))
    {
      OutcropRule r{};
      r.id = j.value("id", "");
      r.lithologyId = j.value("lithology_id", "");
      ParseEnvPred(j.value("env_predicate", Json::object()), r.pred);
      r.densityPerChunk = j.value("density_per_chunk", 2.0);
      r.minWeathering = j.value("min_weathering", 0.0);
      r.maxWeathering = j.value("max_weathering", 1.0);
      wg.outcropRules.push_back(std::move(r));
    }
  }
  const fs::path tuningPath = root / "worldgen_tuning.json";
  if (fs::exists(tuningPath))
    wg.tuning = LoadWorldGenTuningFile(tuningPath.string());
  const fs::path structSetsPath = root / "structure_sets.json";
  if (fs::exists(structSetsPath))
    wg.structureRules = LoadStructureRulesFile(structSetsPath.string());
  else
    wg.structureRules = BuildDefaultStructureCatalog();
  RebuildFloraRegistries(wg);
  wg.contentHash = ComputeWorldGenContentHash(wg);
  return wg;
}

namespace
{
void FnvBytes(std::uint64_t& h, const void* data, size_t len)
{
  const auto* p = static_cast<const unsigned char*>(data);
  for (size_t i = 0; i < len; ++i)
  {
    h ^= static_cast<std::uint64_t>(p[i]);
    h *= 0x100000001b3ULL;
  }
}

void FnvStr(std::uint64_t& h, const std::string& s)
{
  const std::uint64_t len = s.size();
  FnvBytes(h, &len, sizeof(len));
  if (!s.empty())
    FnvBytes(h, s.data(), s.size());
}

void FnvInt(std::uint64_t& h, int v)
{
  const std::int32_t x = static_cast<std::int32_t>(v);
  FnvBytes(h, &x, sizeof(x));
}

void FnvBool(std::uint64_t& h, bool v)
{
  const unsigned char b = v ? 1 : 0;
  FnvBytes(h, &b, sizeof(b));
}

void FnvDouble(std::uint64_t& h, double v)
{
  if (v == 0.0)
    v = 0.0; // Canonicalize -0.0 to +0.0.
  const std::int64_t q = static_cast<std::int64_t>(std::llround(v * 1.0e6));
  FnvBytes(h, &q, sizeof(q));
}

void FnvStrVec(std::uint64_t& h, const std::vector<std::string>& vec)
{
  FnvInt(h, static_cast<int>(vec.size()));
  for (const auto& s : vec)
    FnvStr(h, s);
}

void FnvEnvPred(std::uint64_t& h, const EnvPredicate& p)
{
  FnvBool(h, p.hasMinTemp);
  FnvDouble(h, p.minTempC);
  FnvBool(h, p.hasMaxTemp);
  FnvDouble(h, p.maxTempC);
  FnvBool(h, p.hasMinPrecip);
  FnvDouble(h, p.minPrecipM);
  FnvBool(h, p.hasMaxPrecip);
  FnvDouble(h, p.maxPrecipM);
  FnvBool(h, p.hasMinElev);
  FnvDouble(h, p.minElevM);
  FnvBool(h, p.hasMaxElev);
  FnvDouble(h, p.maxElevM);
  FnvDouble(h, p.maxSlopeDeg);
  FnvDouble(h, p.minSoilM);
  FnvStrVec(h, p.lithologies);
}
} // namespace

std::string ComputeWorldGenContentHash(const WorldGenCatalogs& wg)
{
  std::uint64_t h = 0xcbf29ce484222325ULL;
  FnvStr(h, "chunk_sampler_v5_structures_river_viaduct");
  FnvStr(h, SerializeWorldGenTuningJson(wg.tuning));

  FnvInt(h, static_cast<int>(wg.lithologies.size()));
  for (const auto& l : wg.lithologies)
  {
    FnvStr(h, l.id);
    FnvStr(h, l.sourceLithology);
    FnvInt(h, l.shaderPattern);
    FnvDouble(h, l.weatheringSens);
    FnvDouble(h, l.grainScale);
    FnvDouble(h, l.foldSusceptibility);
    FnvDouble(h, l.faultSusceptibility);
    FnvDouble(h, l.porosityDiffusivity);
    FnvStrVec(h, l.tags);
  }

  FnvInt(h, static_cast<int>(wg.landforms.size()));
  for (const auto& lf : wg.landforms)
  {
    FnvStr(h, lf.id);
    FnvDouble(h, lf.ridgeWeight);
    FnvDouble(h, lf.ridgePower);
    FnvDouble(h, lf.terraceStrength);
    FnvDouble(h, lf.terraceStepM);
    FnvDouble(h, lf.mesaPower);
    FnvDouble(h, lf.canyonDepthM);
    FnvDouble(h, lf.karstWeight);
    FnvDouble(h, lf.glacierCarve);
    FnvDouble(h, lf.flatness);
    FnvDouble(h, lf.reliefAmpM);
    FnvStr(h, lf.terrainGraphJson);
    FnvStrVec(h, lf.tags);
  }

  FnvInt(h, static_cast<int>(wg.biomes.size()));
  for (const auto& b : wg.biomes)
  {
    FnvStr(h, b.id);
    FnvInt(h, b.priority);
    FnvBool(h, b.hasMinTemp);
    FnvDouble(h, b.minTempC);
    FnvBool(h, b.hasMaxTemp);
    FnvDouble(h, b.maxTempC);
    FnvBool(h, b.hasMinPrecip);
    FnvDouble(h, b.minPrecipM);
    FnvBool(h, b.hasMaxPrecip);
    FnvDouble(h, b.maxPrecipM);
    FnvDouble(h, b.soilDepthM);
    FnvStr(h, b.domain);
    FnvInt(h, b.groundFabricId);
    FnvBool(h, b.hasWaterTint);
    FnvDouble(h, b.waterTintR);
    FnvDouble(h, b.waterTintG);
    FnvDouble(h, b.waterTintB);
    FnvStr(h, b.distGraphJson);
    FnvStr(h, b.surfaceGraphJson);
    FnvStrVec(h, b.tags);
  }

  FnvInt(h, static_cast<int>(wg.flora.size()));
  for (const auto& f : wg.flora)
  {
    FnvStr(h, f.id);
    FnvStr(h, f.grammar);
    FnvDouble(h, f.heightM);
    FnvDouble(h, f.minMaturity);
    FnvDouble(h, f.maxMaturity);
    FnvStr(h, f.morphGraphJson);
    FnvBool(h, f.preferMorphGraph);
    FnvStr(h, f.wildOrigin);
    FnvBool(h, f.wildSpawnEnabled);
    FnvStrVec(h, f.functionalGroups);
    FnvStrVec(h, f.tags);
  }

  FnvInt(h, static_cast<int>(wg.props.size()));
  for (const auto& p : wg.props)
  {
    FnvStr(h, p.id);
    FnvStr(h, p.archetype);
    FnvDouble(h, p.minScale);
    FnvDouble(h, p.maxScale);
    FnvStrVec(h, p.tags);
  }

  FnvInt(h, static_cast<int>(wg.wonders.size()));
  for (const auto& w : wg.wonders)
  {
    FnvStr(h, w.id);
    FnvStr(h, w.sdfStamp);
    FnvDouble(h, w.radiusM);
    FnvDouble(h, w.reliefM);
    FnvInt(h, w.maxInstances);
    FnvDouble(h, w.minSpacingKm);
    FnvDouble(h, w.oreDensity);
    FnvDouble(h, w.floraDensityMult);
    FnvStrVec(h, w.tags);
  }

  FnvDouble(h, wg.competition.competitionTemp);
  FnvDouble(h, wg.competition.coherenceFreq);
  FnvInt(h, wg.competition.mrfIterations);
  FnvDouble(h, wg.competition.mrfCoherence);
  FnvDouble(h, wg.competition.mrfAdjacencyStrength);
  FnvInt(h, static_cast<int>(wg.competition.adjacencies.size()));
  for (const auto& adj : wg.competition.adjacencies)
  {
    FnvStr(h, adj.fromId);
    FnvStr(h, adj.toId);
    FnvDouble(h, adj.bonus);
  }
  FnvInt(h, static_cast<int>(wg.competition.rules.size()));
  for (const auto& r : wg.competition.rules)
  {
    FnvStr(h, r.landformId);
    FnvDouble(h, r.weight);
    FnvEnvPred(h, r.pred);
    FnvBool(h, r.hasMaxCoastal);
    FnvDouble(h, r.maxCoastal);
    FnvStr(h, r.distGraphJson);
  }

  FnvInt(h, static_cast<int>(wg.floraRules.size()));
  for (const auto& fr : wg.floraRules)
  {
    FnvStr(h, fr.id);
    FnvStr(h, fr.domain);
    FnvStr(h, fr.stratum);
    FnvStr(h, fr.exclusiveGroup);
    FnvStrVec(h, fr.preferredBiomes);
    FnvStrVec(h, fr.targetTagsAll);
    FnvStrVec(h, fr.targetTagsAny);
    FnvStrVec(h, fr.excludeTags);
    FnvEnvPred(h, fr.pred);
    FnvDouble(h, fr.densityPerChunk);
    FnvStr(h, fr.distributionMode);
    FnvDouble(h, fr.minSpacingM);
    FnvDouble(h, fr.patchScaleM);
    FnvDouble(h, fr.standScaleM);
    FnvDouble(h, fr.dominantShare);
    FnvInt(h, fr.maxSpeciesPerChunk);
    FnvStr(h, fr.distGraphJson);
  }

  FnvInt(h, static_cast<int>(wg.biomeFloraOverrides.size()));
  for (const auto& ov : wg.biomeFloraOverrides)
  {
    FnvStr(h, ov.biomeId);
    FnvStrVec(h, ov.suppressTags);
    FnvInt(h, static_cast<int>(ov.speciesMultipliers.size()));
    for (const auto& [k, v] : ov.speciesMultipliers)
    {
      FnvStr(h, k);
      FnvDouble(h, v);
    }
  }

  FnvInt(h, static_cast<int>(wg.propRules.size()));
  for (const auto& pr : wg.propRules)
  {
    FnvStr(h, pr.id);
    FnvStrVec(h, pr.targetTagsAll);
    FnvStrVec(h, pr.targetTagsAny);
    FnvEnvPred(h, pr.pred);
    FnvDouble(h, pr.densityPerChunk);
  }

  FnvInt(h, static_cast<int>(wg.outcropRules.size()));
  for (const auto& oru : wg.outcropRules)
  {
    FnvStr(h, oru.id);
    FnvStr(h, oru.lithologyId);
    FnvEnvPred(h, oru.pred);
    FnvDouble(h, oru.densityPerChunk);
    FnvDouble(h, oru.minWeathering);
    FnvDouble(h, oru.maxWeathering);
  }

  FnvInt(h, static_cast<int>(wg.structureRules.size()));
  for (const auto& sr : wg.structureRules)
  {
    FnvStr(h, sr.id);
    FnvStr(h, sr.templateId);
    FnvInt(h, static_cast<int>(sr.kind));
    FnvInt(h, static_cast<int>(sr.beardifier));
    FnvDouble(h, sr.footprintHalfW);
    FnvDouble(h, sr.footprintHalfD);
    FnvDouble(h, sr.blendSkirtM);
    FnvInt(h, sr.maxInstances);
    FnvDouble(h, sr.minSpacingPlayM);
    FnvBytes(h, &sr.salt, sizeof(sr.salt));
    FnvStrVec(h, sr.tags);
  }

  std::ostringstream oss;
  oss << std::hex << std::setfill('0') << std::setw(16) << h;
  return oss.str();
}

bool HasTag(const std::vector<std::string>& tags, const std::string& tag)
{
  return std::find(tags.begin(), tags.end(), tag) != tags.end();
}

bool FloraClimateCompatible(const FloraDef& f, double tempC, double precipM)
{
  // Thermal belts in mean annual temperature (deg C); a species passes if any of its climate tags accepts the site.
  bool hasThermalTag = false;
  bool thermalOk = false;
  auto check = [&](const char* tag, double lo, double hi)
  {
    if (!HasTag(f.tags, tag))
      return;
    hasThermalTag = true;
    if (tempC >= lo && tempC <= hi)
      thermalOk = true;
  };
  check("tropical", 16.0, 60.0);
  check("subtropical", 8.0, 32.0);
  check("temperate", -4.0, 26.0);
  check("cold_hardy", -30.0, 14.0);
  check("alpine", -30.0, 12.0);
  check("tundra", -40.0, 6.0);
  if (hasThermalTag && !thermalOk)
    return false;
  // Dryland specialists are excluded from wet sites (m / yr) unless they also carry a wet-tolerant tag.
  const bool dryOnly = (HasTag(f.tags, "xerophyte") || HasTag(f.tags, "arid")) && !HasTag(f.tags, "hydrophyte");
  if (dryOnly && precipM > 1.2)
    return false;
  return true;
}

bool MatchesEnv(const EnvPredicate& p, double tempC, double precipM, double elevM, double slopeDeg, double soilM, const std::string& lith)
{
  if (p.hasMinTemp && tempC < p.minTempC)
    return false;
  if (p.hasMaxTemp && tempC > p.maxTempC)
    return false;
  if (p.hasMinPrecip && precipM < p.minPrecipM)
    return false;
  if (p.hasMaxPrecip && precipM > p.maxPrecipM)
    return false;
  if (p.hasMinElev && elevM < p.minElevM)
    return false;
  if (p.hasMaxElev && elevM > p.maxElevM)
    return false;
  if (slopeDeg > p.maxSlopeDeg)
    return false;
  if (soilM < p.minSoilM)
    return false;
  if (!p.lithologies.empty() && std::find(p.lithologies.begin(), p.lithologies.end(), lith) == p.lithologies.end())
    return false;
  return true;
}

std::string CellLithologyGuess(const Geo::CellSurface& cs, const GeochemistryTuning* tuning)
{
  static const GeochemistryTuning kDefaultGeo{};
  const GeochemistryTuning& g = tuning ? *tuning : kDefaultGeo;
  if (cs.elevationMeters > g.gneissMinElevM)
    return "Gneiss";
  if (cs.oceanFraction > g.basaltMinOceanFrac)
    return "Basaltic";
  if (cs.elevationMeters > g.gabbroMinElevM && cs.oceanFraction > g.gabbroMinOceanFrac)
    return "Gabbroic";
  if (cs.elevationMeters > 0.0 && cs.elevationMeters < g.limestoneMaxElevM && cs.precipitationMetersYr > g.limestoneMinPrecipM && cs.oceanFraction < g.limestoneMaxOceanFrac)
    return "Limestone";
  if (cs.precipitationMetersYr < g.sedMaxPrecipM)
    return "Sedimentary";
  return "Granitic";
}

const LithologyDef* FindLithologyForCell(const WorldGenCatalogs& wg, const std::string& srcLith, int cellId)
{
  std::vector<const LithologyDef*> matches;
  for (const auto& l : wg.lithologies)
    if (l.sourceLithology == srcLith)
      matches.push_back(&l);
  if (!matches.empty())
    return matches[static_cast<size_t>(HashU64(static_cast<std::uint64_t>(cellId) * 2654435761ULL)) % matches.size()];
  return wg.lithologies.empty() ? nullptr : &wg.lithologies.front();
}

const LithologyDef* FindLithologyForSource(const WorldGenCatalogs& wg, const std::string& srcLith)
{
  return FindLithologyForCell(wg, srcLith, 0);
}

const LandformDef* FindLandformById(const WorldGenCatalogs& wg, const std::string& id)
{
  for (const auto& lf : wg.landforms)
    if (lf.id == id)
      return &lf;
  return wg.landforms.empty() ? nullptr : &wg.landforms.front();
}

const BiomeDef* FindBiomeById(const WorldGenCatalogs& wg, const std::string& id)
{
  for (const auto& b : wg.biomes)
    if (b.id == id)
      return &b;
  return nullptr;
}

const BiomeDef* MatchWorldgenBiome(const WorldGenCatalogs& wg, const Geo::CellSurface& cs)
{
  const bool isOcean = (cs.waterDepthMeters > 0.0 || cs.elevationMeters <= 0.0);
  const BiomeDef* best = nullptr;
  const BiomeDef* fallbackDomain = nullptr;
  for (const auto& b : wg.biomes)
  {
    const bool bIsOcean = (b.domain == "ocean");
    if (isOcean != bIsOcean)
      continue;
    fallbackDomain = &b;
    if (b.hasMinTemp && cs.temperatureC < b.minTempC)
      continue;
    if (b.hasMaxTemp && cs.temperatureC > b.maxTempC)
      continue;
    if (b.hasMinPrecip && cs.precipitationMetersYr < b.minPrecipM)
      continue;
    if (b.hasMaxPrecip && cs.precipitationMetersYr > b.maxPrecipM)
      continue;
    if (b.hasMinElev && cs.elevationMeters < b.minElevM)
      continue;
    if (b.hasMaxElev && cs.elevationMeters > b.maxElevM)
      continue;
    if (!best || b.priority > best->priority)
      best = &b;
  }
  if (best)
    return best;
  if (fallbackDomain)
    return fallbackDomain;
  return wg.biomes.empty() ? nullptr : &wg.biomes.back();
}

const TerrainRule& MatchTerrainRule(const std::vector<TerrainRule>& rules, const Geo::CellSurface& cs, const std::string& biomeId, const std::string& lith)
{
  static const TerrainRule kFallback{};
  for (const auto& r : rules)
  {
    if (r.hasMinTemp && cs.temperatureC < r.minTempC)
      continue;
    if (r.hasMaxTemp && cs.temperatureC > r.maxTempC)
      continue;
    if (r.hasMinPrecip && cs.precipitationMetersYr < r.minPrecipM)
      continue;
    if (r.hasMaxPrecip && cs.precipitationMetersYr > r.maxPrecipM)
      continue;
    if (r.hasMinElev && cs.elevationMeters < r.minElevM)
      continue;
    if (r.hasMaxElev && cs.elevationMeters > r.maxElevM)
      continue;
    if (!r.biomeIds.empty() && std::find(r.biomeIds.begin(), r.biomeIds.end(), biomeId) == r.biomeIds.end())
      continue;
    if (!r.lithologies.empty() && std::find(r.lithologies.begin(), r.lithologies.end(), lith) == r.lithologies.end())
      continue;
    return r;
  }
  return rules.empty() ? kFallback : rules.back();
}

bool IsFloatingAquaticSpecies(const FloraDef& f)
{
  if (HasTag(f.tags, "floating_aquatic"))
    return true;
  return f.id == "sacred_lotus" || f.id == "giant_waterlily" || f.id == "water_hyacinth";
}

void FloraSpeciesRegistry::Rebuild(const std::vector<FloraDef>& speciesList)
{
  Clear();
  species_.reserve(speciesList.size());
  for (const auto& f : speciesList)
  {
    FloraSpeciesRecord rec{};
    rec.id = f.id;
    rec.name = f.name;
    rec.heightM = f.heightM;
    rec.tags = f.tags;
    rec.roles = f.roles;
    rec.functionalGroups = f.functionalGroups;
    rec.minMaturity = f.minMaturity;
    rec.maxMaturity = f.maxMaturity;
    rec.tool = f.tool;
    rec.wildOrigin = f.wildOrigin;
    rec.wildSpawnEnabled = f.wildSpawnEnabled;
    rec.floatingAquatic = IsFloatingAquaticSpecies(f);
    rec.trunkRgb = f.trunkRgb;
    rec.foliageRgb = f.foliageRgb;
    rec.accentRgb = f.accentRgb;
    indexById_[rec.id] = species_.size();
    species_.push_back(std::move(rec));
  }
}

const FloraSpeciesRecord* FloraSpeciesRegistry::Find(const std::string& id) const
{
  const auto it = indexById_.find(id);
  return (it != indexById_.end()) ? &species_[it->second] : nullptr;
}

bool FloraSpeciesRegistry::IsWildSpawnable(const std::string& id) const
{
  const auto* r = Find(id);
  return r != nullptr && r->wildSpawnEnabled && !HasTag(r->tags, "cultivated_only");
}

bool FloraSpeciesRegistry::IsFloatingAquatic(const std::string& id) const
{
  const auto* r = Find(id);
  return r != nullptr && r->floatingAquatic;
}

bool FloraSpeciesRegistry::IsClimateCompatible(const std::string& id, double tempC, double precipM) const
{
  const auto* r = Find(id);
  if (!r)
    return false;
  FloraDef tmp{};
  tmp.id = r->id;
  tmp.tags = r->tags;
  return FloraClimateCompatible(tmp, tempC, precipM);
}

void FloraDistributionRegistry::Rebuild(const std::vector<FloraBindingRule>& ruleList, const std::vector<BiomeFloraOverride>& overrideList)
{
  Clear();
  rules_.reserve(ruleList.size());
  for (size_t i = 0; i < ruleList.size(); ++i)
  {
    const auto& r = ruleList[i];
    FloraRuleMeta m{};
    m.id = r.id;
    m.name = r.name;
    m.domain = r.domain;
    m.stratum = r.stratum;
    m.exclusiveGroup = r.exclusiveGroup;
    m.preferredBiomes = r.preferredBiomes;
    m.targetTagsAll = r.targetTagsAll;
    m.targetTagsAny = r.targetTagsAny;
    m.excludeTags = r.excludeTags;
    m.densityPerChunk = r.densityPerChunk;
    m.distributionMode = r.distributionMode;
    m.standScaleM = r.standScaleM;
    m.dominantShare = r.dominantShare;
    m.maxSpeciesPerChunk = r.maxSpeciesPerChunk;
    m.catalogIndex = i;
    ruleIndexById_[m.id] = rules_.size();
    rules_.push_back(std::move(m));
  }
  for (const auto& ov : overrideList)
  {
    suppressByBiome_[ov.biomeId] = ov.suppressTags;
    auto& mm = multsByBiome_[ov.biomeId];
    for (const auto& kv : ov.speciesMultipliers)
      mm[kv.first] = kv.second;
  }
}

const FloraRuleMeta* FloraDistributionRegistry::FindRule(const std::string& id) const
{
  const auto it = ruleIndexById_.find(id);
  return (it != ruleIndexById_.end()) ? &rules_[it->second] : nullptr;
}

std::vector<const FloraRuleMeta*> FloraDistributionRegistry::RulesInStratum(const std::string& stratum) const
{
  std::vector<const FloraRuleMeta*> out;
  for (const auto& r : rules_)
    if (r.stratum == stratum)
      out.push_back(&r);
  return out;
}

std::vector<const FloraRuleMeta*> FloraDistributionRegistry::RulesInExclusiveGroup(const std::string& exclusiveGroup) const
{
  std::vector<const FloraRuleMeta*> out;
  if (exclusiveGroup.empty())
    return out;
  for (const auto& r : rules_)
    if (r.exclusiveGroup == exclusiveGroup)
      out.push_back(&r);
  return out;
}

const std::vector<std::string>* FloraDistributionRegistry::SuppressedTagsForBiome(const std::string& biomeId) const
{
  const auto it = suppressByBiome_.find(biomeId);
  return (it != suppressByBiome_.end()) ? &it->second : nullptr;
}

double FloraDistributionRegistry::SpeciesMultiplierForBiome(const std::string& biomeId, const std::string& speciesId) const
{
  const auto it = multsByBiome_.find(biomeId);
  if (it == multsByBiome_.end())
    return 1.0;
  const auto sit = it->second.find(speciesId);
  return (sit != it->second.end()) ? sit->second : 1.0;
}

std::vector<std::string> FloraDistributionRegistry::MatchSpeciesIdsForRule(const FloraSpeciesRegistry& speciesReg,
                                                                           const std::string& ruleId,
                                                                           double coarseTempC,
                                                                           double coarsePrecipM,
                                                                           const std::string& biomeId,
                                                                           bool checkClimate) const
{
  std::vector<std::string> out;
  const auto* rule = FindRule(ruleId);
  if (!rule)
    return out;
  const auto* sup = biomeId.empty() ? nullptr : SuppressedTagsForBiome(biomeId);
  for (const auto& sp : speciesReg.All())
  {
    if (!sp.wildSpawnEnabled || HasTag(sp.tags, "cultivated_only") || HasTag(sp.tags, "deadwood"))
      continue;
    if (checkClimate && rule->domain != "ocean" && !speciesReg.IsClimateCompatible(sp.id, coarseTempC, coarsePrecipM))
      continue;
    bool ok = true;
    for (const auto& t : rule->targetTagsAll)
    {
      if (!HasTag(sp.tags, t))
      {
        ok = false;
        break;
      }
    }
    if (!ok)
      continue;
    if (!rule->targetTagsAny.empty())
    {
      bool anyOk = false;
      for (const auto& t : rule->targetTagsAny)
      {
        if (HasTag(sp.tags, t))
        {
          anyOk = true;
          break;
        }
      }
      if (!anyOk)
        continue;
    }
    for (const auto& t : rule->excludeTags)
    {
      if (HasTag(sp.tags, t))
      {
        ok = false;
        break;
      }
    }
    if (ok && sup)
    {
      for (const auto& t : *sup)
      {
        if (HasTag(sp.tags, t))
        {
          ok = false;
          break;
        }
      }
    }
    if (ok)
      out.push_back(sp.id);
  }
  return out;
}

void FloraModelRegistry::Rebuild(const std::vector<FloraDef>& speciesList)
{
  Clear();
  entries_.reserve(speciesList.size());
  for (const auto& f : speciesList)
  {
    FloraModelEntry e{};
    e.speciesId = f.id;
    e.grammar = f.grammar;
    e.morphGraphFile = f.morphGraphFile;
    e.morphGraphJson = f.morphGraphJson;
    e.preferMorphGraph = f.preferMorphGraph;
    e.isFallback = f.morphGraphIsFallback;
    e.targetHeightM = f.heightM;
    indexBySpecies_[e.speciesId] = entries_.size();
    entries_.push_back(std::move(e));
  }
}

const FloraModelEntry* FloraModelRegistry::Find(const std::string& speciesId) const
{
  const auto it = indexBySpecies_.find(speciesId);
  return (it != indexBySpecies_.end()) ? &entries_[it->second] : nullptr;
}

std::string FloraModelRegistry::ResolveGraphJson(const std::string& speciesId) const
{
  const auto* e = Find(speciesId);
  return e ? e->morphGraphJson : std::string{};
}

void FloraModelRegistry::RegisterOverride(const std::string& speciesId, const std::string& morphGraphJson, bool preferMorph)
{
  const auto it = indexBySpecies_.find(speciesId);
  if (it != indexBySpecies_.end())
  {
    auto& e = entries_[it->second];
    e.morphGraphJson = morphGraphJson;
    e.preferMorphGraph = preferMorph;
    e.isFallback = false;
    return;
  }
  FloraModelEntry e{};
  e.speciesId = speciesId;
  e.morphGraphJson = morphGraphJson;
  e.preferMorphGraph = preferMorph;
  e.isFallback = false;
  indexBySpecies_[e.speciesId] = entries_.size();
  entries_.push_back(std::move(e));
}

void RebuildFloraRegistries(WorldGenCatalogs& wg)
{
  wg.floraSpeciesRegistry.Rebuild(wg.flora);
  wg.floraDistributionRegistry.Rebuild(wg.floraRules, wg.biomeFloraOverrides);
  wg.floraModelRegistry.Rebuild(wg.flora);
}
} // namespace Derivia::WorldGen
