#pragma once
#include "DeriviaCore/Runtime/Session.hpp"
#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace Derivia::Runtime
{
/// Biome climate envelope, vegetation density weights and low-poly tint loaded from JSON.
struct BiomeSpec
{
  std::string id;
  std::string name;
  double minTempC = -80.0;
  double maxTempC = 60.0;
  double minPrecipMYr = 0.0;
  double maxPrecipMYr = 20.0;
  double minElevM = -15000.0;
  double maxElevM = 15000.0;
  double soilDepthM = 0.5;
  double canopy = 0.0;
  double shrub = 0.0;
  double grass = 0.0;
  std::array<int, 3> rgb{ 128, 128, 128 };
};

/// Game item template mapped from economic mineral deposit classes.
struct ItemTemplate
{
  std::string itemId;
  std::string displayName;
  Geo::DepositClass depositClass = Geo::DepositClass::UnenrichedHost;
  double hardnessMohs = 4.0;
  std::vector<std::string> metallurgyTags;
};

/// Unified data registry holding validated simulation scenario, petrology, biome and item catalogs.
class DataRegistry
{
public:
  Scenario baseScenario{};
  Geo::PetrologyCatalog petrology{};
  std::vector<BiomeSpec> biomes;
  std::vector<ItemTemplate> items;

  /// Load and validate all core configuration and reference tables from JSON documents.
  void Load(std::string_view configJson,
            std::string_view compositionsJson,
            std::string_view referenceJson,
            std::string_view petrologyJson,
            std::string_view biomesJson,
            std::string_view itemsJson);

  /// Apply JSON override patches to the loaded scenario configuration and optional petrology rules.
  void MergeOverride(std::string_view configOverrideJson, std::string_view petrologyOverrideJson = {});

  /// Lookup the primary ore/mineral template associated with a deposit class, or nullptr.
  const ItemTemplate* FindItemForDeposit(Geo::DepositClass dep) const;

private:
  std::string cachedConfig_;
  std::string cachedCompositions_;
  std::string cachedReference_;
  std::string cachedPetrology_;
};
} // namespace Derivia::Runtime
