#include "Registry.hpp"
#include <nlohmann/json.hpp>
#include <cmath>
#include <stdexcept>

namespace Derivia::Runtime
{
namespace
{
using Json = nlohmann::json;

Geo::DepositClass ParseDepositKey(const std::string& key)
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
  throw std::invalid_argument("Unknown deposit_class: " + key);
}

std::vector<BiomeSpec> ParseBiomes(std::string_view jsonText)
{
  const auto j = Json::parse(jsonText);
  if (!j.is_object() || !j.contains("biomes") || !j.at("biomes").is_array())
    throw std::invalid_argument("Expected biomes array");
  std::vector<BiomeSpec> out;
  for (const auto& item : j.at("biomes"))
  {
    BiomeSpec b;
    b.id = item.at("id").get<std::string>();
    b.name = item.at("name").get<std::string>();
    b.minTempC = item.at("min_temp_c").get<double>();
    b.maxTempC = item.at("max_temp_c").get<double>();
    b.minPrecipMYr = item.at("min_precip_m_yr").get<double>();
    b.maxPrecipMYr = item.at("max_precip_m_yr").get<double>();
    b.minElevM = item.at("min_elev_m").get<double>();
    b.maxElevM = item.at("max_elev_m").get<double>();
    b.soilDepthM = item.at("soil_depth_m").get<double>();
    b.canopy = item.at("canopy").get<double>();
    b.shrub = item.at("shrub").get<double>();
    b.grass = item.at("grass").get<double>();
    const auto& rgb = item.at("rgb");
    if (!rgb.is_array() || rgb.size() != 3)
      throw std::invalid_argument("Invalid biome rgb");
    for (size_t k = 0; k < 3; ++k)
    {
      const int v = rgb.at(k).get<int>();
      if (v < 0 || v > 255)
        throw std::invalid_argument("Biome rgb out of [0, 255]");
      b.rgb[k] = v;
    }
    if (b.id.empty() || b.name.empty() || b.minTempC > b.maxTempC || b.minPrecipMYr > b.maxPrecipMYr || b.minElevM > b.maxElevM || b.soilDepthM < 0.0)
      throw std::invalid_argument("Invalid biome envelope: " + b.id);
    out.push_back(std::move(b));
  }
  return out;
}

std::vector<ItemTemplate> ParseItems(std::string_view jsonText)
{
  const auto j = Json::parse(jsonText);
  if (!j.is_object() || !j.contains("items") || !j.at("items").is_array())
    throw std::invalid_argument("Expected items array");
  std::vector<ItemTemplate> out;
  for (const auto& entry : j.at("items"))
  {
    ItemTemplate t;
    t.itemId = entry.at("item_id").get<std::string>();
    t.displayName = entry.at("display_name").get<std::string>();
    t.depositClass = ParseDepositKey(entry.at("deposit_class").get<std::string>());
    t.hardnessMohs = entry.at("hardness_mohs").get<double>();
    t.metallurgyTags = entry.at("metallurgy_tags").get<std::vector<std::string>>();
    if (t.itemId.empty() || t.displayName.empty() || !std::isfinite(t.hardnessMohs) || t.hardnessMohs <= 0.0 || t.hardnessMohs > 10.0)
      throw std::invalid_argument("Invalid item template: " + t.itemId);
    out.push_back(std::move(t));
  }
  return out;
}
} // namespace

void DataRegistry::Load(std::string_view configJson,
                        std::string_view compositionsJson,
                        std::string_view referenceJson,
                        std::string_view petrologyJson,
                        std::string_view biomesJson,
                        std::string_view itemsJson)
{
  cachedConfig_ = std::string(configJson);
  cachedCompositions_ = std::string(compositionsJson);
  cachedReference_ = std::string(referenceJson);
  cachedPetrology_ = std::string(petrologyJson);
  baseScenario = Parse(cachedConfig_, cachedCompositions_, cachedReference_);
  petrology = ParsePetrologyCatalog(cachedPetrology_);
  biomes = ParseBiomes(biomesJson);
  items = ParseItems(itemsJson);
}

void DataRegistry::MergeOverride(std::string_view configOverrideJson, std::string_view petrologyOverrideJson)
{
  if (cachedConfig_.empty())
    throw std::logic_error("DataRegistry::Load must be called before MergeOverride");
  if (!configOverrideJson.empty())
  {
    cachedConfig_ = Configure(cachedConfig_, configOverrideJson);
    baseScenario = Parse(cachedConfig_, cachedCompositions_, cachedReference_);
  }
  if (!petrologyOverrideJson.empty())
  {
    auto basePet = Json::parse(cachedPetrology_);
    const auto patchPet = Json::parse(petrologyOverrideJson);
    if (!patchPet.is_object())
      throw std::invalid_argument("Petrology override must be a JSON object");
    if (patchPet.contains("rocks") && patchPet.at("rocks").is_array())
      for (const auto& r : patchPet.at("rocks"))
        basePet["rocks"].push_back(r);
    if (patchPet.contains("deposits") && patchPet.at("deposits").is_array())
      for (const auto& d : patchPet.at("deposits"))
        basePet["deposits"].push_back(d);
    cachedPetrology_ = basePet.dump();
    petrology = ParsePetrologyCatalog(cachedPetrology_);
  }
}

const ItemTemplate* DataRegistry::FindItemForDeposit(Geo::DepositClass dep) const
{
  for (const auto& item : items)
    if (item.depositClass == dep)
      return &item;
  return nullptr;
}
} // namespace Derivia::Runtime
