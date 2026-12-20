#include "DeriviaCore/WorldGen/WorldGenTuning.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;
using Json = nlohmann::json;

namespace Derivia::WorldGen
{
namespace
{
std::string ReadTuningText(const fs::path& p)
{
  std::ifstream ifs(p, std::ios::binary);
  if (!ifs)
    return {};
  std::ostringstream oss;
  oss << ifs.rdbuf();
  return oss.str();
}

void ReadDouble(const Json& j, const char* key, double& dst, double lo, double hi)
{
  if (j.contains(key) && j[key].is_number())
    dst = std::clamp(j[key].get<double>(), lo, hi);
}

void ReadInt(const Json& j, const char* key, int& dst, int lo, int hi)
{
  if (j.contains(key) && j[key].is_number_integer())
    dst = std::clamp(j[key].get<int>(), lo, hi);
}
} // namespace

WorldGenTuning ParseWorldGenTuningJson(const std::string& jsonText)
{
  WorldGenTuning t{};
  const auto doc = Json::parse(jsonText);

  if (doc.contains("hydrology") && doc["hydrology"].is_object())
  {
    const auto& h = doc["hydrology"];
    auto& d = t.hydrology;
    ReadDouble(h, "breach_step_m", d.breachStepM, 0.001, 50.0);
    ReadDouble(h, "min_cell_runoff_m3s", d.minCellRunoffM3S, 0.1, 1000.0);
    ReadDouble(h, "precip_to_runoff_scale", d.precipToRunoffScale, 1.0, 5000.0);
    ReadDouble(h, "min_keep_discharge_m3s", d.minKeepDischargeM3S, 0.0, 5000.0);
    ReadInt(h, "min_order1_chain_cells", d.minOrder1ChainCells, 1, 16);
    ReadInt(h, "delta_min_order", d.deltaMinOrder, 1, 6);
    ReadDouble(h, "delta_max_elev_m", d.deltaMaxElevM, 0.0, 3000.0);
    ReadInt(h, "max_terrain_rivers", d.maxTerrainRivers, 10, 20000);
    ReadInt(h, "max_display_rivers", d.maxDisplayRivers, 10, 5000);
    ReadDouble(h, "display_min_discharge_m3s", d.displayMinDischargeM3S, 0.0, 10000.0);
    ReadInt(h, "max_strahler_order", d.maxStrahlerOrder, 1, 12);
    ReadDouble(h, "trunk_min_fallback_elev_m", d.trunkMinFallbackElevM, 0.0, 4000.0);
    ReadDouble(h, "domain_warp_freq_per_m", d.domainWarpFreqPerM, 1e-5, 0.1);
    ReadDouble(h, "domain_warp_amp_m", d.domainWarpAmpM, 0.0, 500.0);
    ReadDouble(h, "headwater_taper_fraction", d.headwaterTaperFraction, 0.05, 1.0);
    ReadDouble(h, "base_order_width_m", d.baseOrderWidthM, 0.5, 100.0);
    ReadDouble(h, "order_width_scale_m", d.orderWidthScaleM, 0.1, 50.0);
    ReadDouble(h, "order_width_exponent", d.orderWidthExponent, 0.5, 3.0);
    ReadDouble(h, "discharge_width_scale_m", d.dischargeWidthScaleM, 0.0, 100.0);
    ReadDouble(h, "min_river_half_width_m", d.minRiverHalfWidthM, 1.0, 200.0);
    ReadDouble(h, "max_river_half_width_m", d.maxRiverHalfWidthM, 5.0, 1000.0);
    ReadDouble(h, "valley_width_multiplier", d.valleyWidthMultiplier, 1.0, 10.0);
    ReadDouble(h, "min_valley_half_width_m", d.minValleyHalfWidthM, 5.0, 500.0);
    ReadDouble(h, "channel_base_depth_m", d.channelBaseDepthM, 0.5, 50.0);
    ReadDouble(h, "channel_discharge_depth_m", d.channelDischargeDepthM, 0.0, 50.0);
    ReadDouble(h, "water_surface_below_land_m", d.waterSurfaceBelowLandM, 0.0, 30.0);
  }

  if (doc.contains("geochemistry") && doc["geochemistry"].is_object())
  {
    const auto& g = doc["geochemistry"];
    auto& d = t.geochemistry;
    ReadDouble(g, "gneiss_min_elev_m", d.gneissMinElevM, 0.0, 10000.0);
    ReadDouble(g, "basalt_min_ocean_frac", d.basaltMinOceanFrac, 0.0, 1.0);
    ReadDouble(g, "gabbro_min_elev_m", d.gabbroMinElevM, 0.0, 10000.0);
    ReadDouble(g, "gabbro_min_ocean_frac", d.gabbroMinOceanFrac, 0.0, 1.0);
    ReadDouble(g, "limestone_max_elev_m", d.limestoneMaxElevM, 0.0, 10000.0);
    ReadDouble(g, "limestone_min_precip_m", d.limestoneMinPrecipM, 0.0, 20.0);
    ReadDouble(g, "limestone_max_ocean_frac", d.limestoneMaxOceanFrac, 0.0, 1.0);
    ReadDouble(g, "sed_max_precip_m", d.sedMaxPrecipM, 0.0, 20.0);
    ReadDouble(g, "weathering_base", d.weatheringBase, 0.0, 1.0);
    ReadDouble(g, "weathering_precip_weight", d.weatheringPrecipWeight, 0.0, 1.0);
    ReadDouble(g, "weathering_temp_weight", d.weatheringTempWeight, 0.0, 1.0);
    ReadDouble(g, "weathering_age_weight", d.weatheringAgeWeight, 0.0, 1.0);
    ReadDouble(g, "weathering_precip_norm_m", d.weatheringPrecipNormM, 0.1, 20.0);
    ReadDouble(g, "weathering_temp_offset_c", d.weatheringTempOffsetC, -50.0, 50.0);
    ReadDouble(g, "weathering_temp_norm_c", d.weatheringTempNormC, 1.0, 120.0);
    ReadDouble(g, "weathering_age_norm_myr", d.weatheringAgeNormMyr, 10.0, 10000.0);
    ReadDouble(g, "fe_base_ppm", d.feBasePpm, 0.0, 500000.0);
    ReadDouble(g, "fe_span_ppm", d.feSpanPpm, 1.0, 500000.0);
    ReadDouble(g, "cu_base_ppm", d.cuBasePpm, 0.0, 50000.0);
    ReadDouble(g, "cu_span_ppm", d.cuSpanPpm, 1.0, 50000.0);
    ReadDouble(g, "s_base_ppm", d.sBasePpm, 0.0, 50000.0);
    ReadDouble(g, "s_span_ppm", d.sSpanPpm, 1.0, 50000.0);
    ReadDouble(g, "mn_base_ppm", d.mnBasePpm, 0.0, 50000.0);
    ReadDouble(g, "mn_span_ppm", d.mnSpanPpm, 1.0, 50000.0);
    ReadDouble(g, "au_norm_ppm", d.auNormPpm, 1e-4, 100.0);
    ReadDouble(g, "hydro_cu_threshold_ppm", d.hydroCuThresholdPpm, 1.0, 10000.0);
    ReadDouble(g, "hydro_au_threshold_ppm", d.hydroAuThresholdPpm, 1e-4, 100.0);
  }

  if (doc.contains("settlement_pads") && doc["settlement_pads"].is_object())
  {
    const auto& s = doc["settlement_pads"];
    auto& d = t.settlementPads;
    ReadInt(s, "max_placed_settlements", d.maxPlacedSettlements, 1, 256);
    ReadInt(s, "min_fallback_candidates", d.minFallbackCandidates, 0, 64);
    ReadInt(s, "max_fallback_candidates", d.maxFallbackCandidates, 1, 64);
    ReadDouble(s, "fallback_max_elev_m", d.fallbackMaxElevM, 0.0, 8000.0);
    ReadDouble(s, "min_settlement_angle_rad", d.minSettlementAngleRad, 0.01, 2.0);
    ReadDouble(s, "min_wonder_angle_rad", d.minWonderAngleRad, 0.01, 2.0);
    ReadDouble(s, "min_playable_height_m", d.minPlayableHeightM, 0.0, 200.0);
    ReadDouble(s, "max_playable_height_m", d.maxPlayableHeightM, 10.0, 5000.0);
    ReadDouble(s, "port_pad_radius_m", d.portPadRadiusM, 10.0, 600.0);
    ReadDouble(s, "port_skirt_m", d.portSkirtM, 5.0, 400.0);
    ReadDouble(s, "town_pad_radius_m", d.townPadRadiusM, 10.0, 600.0);
    ReadDouble(s, "town_skirt_m", d.townSkirtM, 5.0, 400.0);
    ReadDouble(s, "village_pad_radius_m", d.villagePadRadiusM, 10.0, 600.0);
    ReadDouble(s, "village_skirt_m", d.villageSkirtM, 5.0, 400.0);
    ReadDouble(s, "outpost_pad_radius_m", d.outpostPadRadiusM, 10.0, 600.0);
    ReadDouble(s, "outpost_skirt_m", d.outpostSkirtM, 5.0, 400.0);
    ReadDouble(s, "tribe_pad_radius_m", d.tribePadRadiusM, 10.0, 600.0);
    ReadDouble(s, "tribe_skirt_m", d.tribeSkirtM, 5.0, 400.0);
  }

  if (doc.contains("terrain_synthesis") && doc["terrain_synthesis"].is_object())
  {
    const auto& ts = doc["terrain_synthesis"];
    auto& d = t.terrainSynthesis;
    ReadDouble(ts, "ridge_freq_per_m", d.ridgeFreqPerM, 1e-5, 0.1);
    ReadDouble(ts, "broad_freq_per_m", d.broadFreqPerM, 1e-5, 0.1);
    ReadDouble(ts, "karst_freq_per_m", d.karstFreqPerM, 1e-5, 0.1);
    ReadDouble(ts, "micro_freq_per_m", d.microFreqPerM, 1e-4, 0.5);
    ReadDouble(ts, "tropospheric_lapse_rate_c_per_m", d.troposphericLapseRateCPerM, 0.001, 0.02);
    ReadDouble(ts, "snowline_fallback_m", d.snowlineFallbackM, 0.0, 12000.0);
    ReadDouble(ts, "snowline_max_m", d.snowlineMaxM, 100.0, 15000.0);
    ReadDouble(ts, "sea_blend_half_width_m", d.seaBlendHalfWidthM, 10.0, 1000.0);
    ReadDouble(ts, "broad_amp_m", d.broadAmpM, 0.0, 200.0);
    ReadDouble(ts, "shaped_relief_weight", d.shapedReliefWeight, 0.0, 3.0);
    ReadDouble(ts, "micro_amp_m", d.microAmpM, 0.0, 50.0);
    ReadDouble(ts, "road_base_half_width_m", d.roadBaseHalfWidthM, 1.0, 60.0);
    ReadDouble(ts, "road_traffic_half_width_bonus_m", d.roadTrafficHalfWidthBonusM, 0.0, 40.0);
    ReadDouble(ts, "road_max_meander_m", d.roadMaxMeanderM, 0.0, 500.0);
    ReadDouble(ts, "road_meander_frac", d.roadMeanderFrac, 0.0, 0.5);
  }

  if (doc.contains("chunk_spawns") && doc["chunk_spawns"].is_object())
  {
    const auto& cs = doc["chunk_spawns"];
    auto& d = t.chunkSpawns;
    ReadInt(cs, "max_flora_per_chunk", d.maxFloraPerChunk, 0, 1000);
    ReadInt(cs, "max_outcrops_per_chunk", d.maxOutcropsPerChunk, 0, 64);
    ReadInt(cs, "max_vibe_props_per_chunk", d.maxVibePropsPerChunk, 0, 64);
    ReadInt(cs, "self_thinning_grid_res", d.selfThinningGridRes, 4, 128);
    ReadDouble(cs, "wonder_search_radius_mult", d.wonderSearchRadiusMult, 0.5, 4.0);
    ReadDouble(cs, "flora_min_above_water_m", d.floraMinAboveWaterM, 0.0, 50.0);
    ReadDouble(cs, "flora_snowline_buffer_m", d.floraSnowlineBufferM, 0.0, 100.0);
    ReadDouble(cs, "flora_stand_noise_riparian", d.floraStandNoiseRiparian, 0.0, 1.0);
    ReadDouble(cs, "flora_stand_noise_monoculture", d.floraStandNoiseMonoculture, 0.0, 1.0);
    ReadDouble(cs, "flora_stand_noise_understory", d.floraStandNoiseUnderstory, 0.0, 1.0);
    ReadDouble(cs, "flora_stand_noise_sparse", d.floraStandNoiseSparse, 0.0, 1.0);
    ReadDouble(cs, "flora_stand_noise_default", d.floraStandNoiseDefault, 0.0, 1.0);
    ReadDouble(cs, "outcrop_cluster_elev_mid_m", d.outcropClusterElevMidM, 0.0, 10000.0);
    ReadDouble(cs, "outcrop_cluster_elev_high_m", d.outcropClusterElevHighM, 0.0, 10000.0);
    ReadDouble(cs, "outcrop_cluster_slope_mid_deg", d.outcropClusterSlopeMidDeg, 0.0, 89.0);
    ReadDouble(cs, "outcrop_cluster_slope_high_deg", d.outcropClusterSlopeHighDeg, 0.0, 89.0);
    ReadDouble(cs, "vibe_max_slope_deg", d.vibeMaxSlopeDeg, 0.0, 89.0);
    ReadDouble(cs, "wonder_structure_chance", d.wonderStructureChance, 0.0, 1.0);
    if (cs.contains("cluttered_prop_substrings") && cs["cluttered_prop_substrings"].is_array())
    {
      d.clutteredPropSubstrings.clear();
      for (const auto& s : cs["cluttered_prop_substrings"])
        if (s.is_string())
          d.clutteredPropSubstrings.push_back(s.get<std::string>());
    }
  }
  return t;
}

WorldGenTuning LoadWorldGenTuningFile(const std::string& jsonPath)
{
  const fs::path p(jsonPath);
  if (!fs::exists(p))
    return WorldGenTuning{};
  const std::string text = ReadTuningText(p);
  if (text.empty())
    return WorldGenTuning{};
  return ParseWorldGenTuningJson(text);
}

std::string SerializeWorldGenTuningJson(const WorldGenTuning& t)
{
  Json doc = Json::object();
  const auto& h = t.hydrology;
  doc["hydrology"] = {
    { "breach_step_m", h.breachStepM },
    { "min_cell_runoff_m3s", h.minCellRunoffM3S },
    { "precip_to_runoff_scale", h.precipToRunoffScale },
    { "min_keep_discharge_m3s", h.minKeepDischargeM3S },
    { "min_order1_chain_cells", h.minOrder1ChainCells },
    { "delta_min_order", h.deltaMinOrder },
    { "delta_max_elev_m", h.deltaMaxElevM },
    { "max_terrain_rivers", h.maxTerrainRivers },
    { "max_display_rivers", h.maxDisplayRivers },
    { "display_min_discharge_m3s", h.displayMinDischargeM3S },
    { "max_strahler_order", h.maxStrahlerOrder },
    { "trunk_min_fallback_elev_m", h.trunkMinFallbackElevM },
    { "domain_warp_freq_per_m", h.domainWarpFreqPerM },
    { "domain_warp_amp_m", h.domainWarpAmpM },
    { "headwater_taper_fraction", h.headwaterTaperFraction },
    { "base_order_width_m", h.baseOrderWidthM },
    { "order_width_scale_m", h.orderWidthScaleM },
    { "order_width_exponent", h.orderWidthExponent },
    { "discharge_width_scale_m", h.dischargeWidthScaleM },
    { "min_river_half_width_m", h.minRiverHalfWidthM },
    { "max_river_half_width_m", h.maxRiverHalfWidthM },
    { "valley_width_multiplier", h.valleyWidthMultiplier },
    { "min_valley_half_width_m", h.minValleyHalfWidthM },
    { "channel_base_depth_m", h.channelBaseDepthM },
    { "channel_discharge_depth_m", h.channelDischargeDepthM },
    { "water_surface_below_land_m", h.waterSurfaceBelowLandM },
  };
  const auto& g = t.geochemistry;
  doc["geochemistry"] = {
    { "gneiss_min_elev_m", g.gneissMinElevM },
    { "basalt_min_ocean_frac", g.basaltMinOceanFrac },
    { "gabbro_min_elev_m", g.gabbroMinElevM },
    { "gabbro_min_ocean_frac", g.gabbroMinOceanFrac },
    { "limestone_max_elev_m", g.limestoneMaxElevM },
    { "limestone_min_precip_m", g.limestoneMinPrecipM },
    { "limestone_max_ocean_frac", g.limestoneMaxOceanFrac },
    { "sed_max_precip_m", g.sedMaxPrecipM },
    { "weathering_base", g.weatheringBase },
    { "weathering_precip_weight", g.weatheringPrecipWeight },
    { "weathering_temp_weight", g.weatheringTempWeight },
    { "weathering_age_weight", g.weatheringAgeWeight },
    { "weathering_precip_norm_m", g.weatheringPrecipNormM },
    { "weathering_temp_offset_c", g.weatheringTempOffsetC },
    { "weathering_temp_norm_c", g.weatheringTempNormC },
    { "weathering_age_norm_myr", g.weatheringAgeNormMyr },
    { "fe_base_ppm", g.feBasePpm },
    { "fe_span_ppm", g.feSpanPpm },
    { "cu_base_ppm", g.cuBasePpm },
    { "cu_span_ppm", g.cuSpanPpm },
    { "s_base_ppm", g.sBasePpm },
    { "s_span_ppm", g.sSpanPpm },
    { "mn_base_ppm", g.mnBasePpm },
    { "mn_span_ppm", g.mnSpanPpm },
    { "au_norm_ppm", g.auNormPpm },
    { "hydro_cu_threshold_ppm", g.hydroCuThresholdPpm },
    { "hydro_au_threshold_ppm", g.hydroAuThresholdPpm },
  };
  const auto& s = t.settlementPads;
  doc["settlement_pads"] = {
    { "max_placed_settlements", s.maxPlacedSettlements },
    { "min_fallback_candidates", s.minFallbackCandidates },
    { "max_fallback_candidates", s.maxFallbackCandidates },
    { "fallback_max_elev_m", s.fallbackMaxElevM },
    { "min_settlement_angle_rad", s.minSettlementAngleRad },
    { "min_wonder_angle_rad", s.minWonderAngleRad },
    { "min_playable_height_m", s.minPlayableHeightM },
    { "max_playable_height_m", s.maxPlayableHeightM },
    { "port_pad_radius_m", s.portPadRadiusM },
    { "port_skirt_m", s.portSkirtM },
    { "town_pad_radius_m", s.townPadRadiusM },
    { "town_skirt_m", s.townSkirtM },
    { "village_pad_radius_m", s.villagePadRadiusM },
    { "village_skirt_m", s.villageSkirtM },
    { "outpost_pad_radius_m", s.outpostPadRadiusM },
    { "outpost_skirt_m", s.outpostSkirtM },
    { "tribe_pad_radius_m", s.tribePadRadiusM },
    { "tribe_skirt_m", s.tribeSkirtM },
  };
  const auto& ts = t.terrainSynthesis;
  doc["terrain_synthesis"] = {
    { "ridge_freq_per_m", ts.ridgeFreqPerM },
    { "broad_freq_per_m", ts.broadFreqPerM },
    { "karst_freq_per_m", ts.karstFreqPerM },
    { "micro_freq_per_m", ts.microFreqPerM },
    { "tropospheric_lapse_rate_c_per_m", ts.troposphericLapseRateCPerM },
    { "snowline_fallback_m", ts.snowlineFallbackM },
    { "snowline_max_m", ts.snowlineMaxM },
    { "sea_blend_half_width_m", ts.seaBlendHalfWidthM },
    { "broad_amp_m", ts.broadAmpM },
    { "shaped_relief_weight", ts.shapedReliefWeight },
    { "micro_amp_m", ts.microAmpM },
    { "road_base_half_width_m", ts.roadBaseHalfWidthM },
    { "road_traffic_half_width_bonus_m", ts.roadTrafficHalfWidthBonusM },
    { "road_max_meander_m", ts.roadMaxMeanderM },
    { "road_meander_frac", ts.roadMeanderFrac },
  };
  const auto& cs = t.chunkSpawns;
  doc["chunk_spawns"] = {
    { "max_flora_per_chunk", cs.maxFloraPerChunk },
    { "max_outcrops_per_chunk", cs.maxOutcropsPerChunk },
    { "max_vibe_props_per_chunk", cs.maxVibePropsPerChunk },
    { "self_thinning_grid_res", cs.selfThinningGridRes },
    { "wonder_search_radius_mult", cs.wonderSearchRadiusMult },
    { "flora_min_above_water_m", cs.floraMinAboveWaterM },
    { "flora_snowline_buffer_m", cs.floraSnowlineBufferM },
    { "flora_stand_noise_riparian", cs.floraStandNoiseRiparian },
    { "flora_stand_noise_monoculture", cs.floraStandNoiseMonoculture },
    { "flora_stand_noise_understory", cs.floraStandNoiseUnderstory },
    { "flora_stand_noise_sparse", cs.floraStandNoiseSparse },
    { "flora_stand_noise_default", cs.floraStandNoiseDefault },
    { "outcrop_cluster_elev_mid_m", cs.outcropClusterElevMidM },
    { "outcrop_cluster_elev_high_m", cs.outcropClusterElevHighM },
    { "outcrop_cluster_slope_mid_deg", cs.outcropClusterSlopeMidDeg },
    { "outcrop_cluster_slope_high_deg", cs.outcropClusterSlopeHighDeg },
    { "vibe_max_slope_deg", cs.vibeMaxSlopeDeg },
    { "wonder_structure_chance", cs.wonderStructureChance },
    { "cluttered_prop_substrings", cs.clutteredPropSubstrings },
  };
  return doc.dump(2) + "\n";
}
} // namespace Derivia::WorldGen
