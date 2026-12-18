#pragma once
#include "DeriviaCore/Geoscience/Civilization.hpp"
#include "DeriviaCore/Runtime/Session.hpp"
#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace Derivia::Runtime
{
/// Alias preserving direct BiomeSpec access for data-driven BiomeRule specifications.
using BiomeSpec = Geo::BiomeRule;

/// Game item template mapped from economic mineral deposit classes.
struct ItemTemplate
{
  std::string itemId;
  std::string displayName;
  Geo::DepositClass depositClass = Geo::DepositClass::UnenrichedHost;
  double hardnessMohs = 4.0;
  std::vector<std::string> metallurgyTags;
};

/// Parse and validate a BiomeCatalog JSON document (biomes list + optional succession state machine).
Geo::BiomeCatalog ParseBiomeCatalog(std::string_view jsonText);

/// Parse and validate an EcologyCatalog JSON document (rates + climate regime state machine).
Geo::EcologyCatalog ParseEcologyCatalog(std::string_view jsonText);

/// Parse and validate a CivilizationCatalog JSON document (habitability, expansion, archetypes + FSMs).
Geo::CivilizationCatalog ParseCivilizationCatalog(std::string_view jsonText);

/// Unified data registry holding validated scenario, petrology, biome, ecology, civilization and item catalogs.
class DataRegistry
{
public:
  Scenario baseScenario{};
  Geo::PetrologyCatalog petrology{};
  Geo::BiomeCatalog biomeCatalog{};
  Geo::EcologyCatalog ecology = Geo::DefaultEcologyCatalog();
  Geo::CivilizationCatalog civilization = Geo::DefaultCivilizationCatalog();
  std::vector<BiomeSpec> biomes;
  std::vector<ItemTemplate> items;

  /// Load and validate all core configuration and reference tables from JSON documents.
  void Load(std::string_view configJson,
            std::string_view compositionsJson,
            std::string_view referenceJson,
            std::string_view petrologyJson,
            std::string_view biomesJson,
            std::string_view itemsJson);

  /// Load optional data-driven ecology and civilization JSON catalogs (empty views leave existing catalogs untouched).
  void LoadEraCatalogs(std::string_view ecologyJson, std::string_view civilizationJson = {});

  /// Apply JSON override patches to the loaded scenario configuration and optional petrology rules.
  void MergeOverride(std::string_view configOverrideJson, std::string_view petrologyOverrideJson = {});

  /// Append or replace biome rules and optional succession FSM rules from a JSON patch document.
  void MergeBiomeOverride(std::string_view biomeOverrideJson);

  /// Override civilization parameters, archetypes or state machines from a JSON patch document.
  void MergeCivilizationOverride(std::string_view civilizationOverrideJson);

  /// Register or replace a single BiomeRule programmatically and re-validate the catalog.
  void RegisterBiomeRule(Geo::BiomeRule rule);

  /// Register or replace a single ArchetypeRule programmatically and re-validate the catalog.
  void RegisterArchetypeRule(Geo::ArchetypeRule rule);

  /// Lookup the primary ore/mineral template associated with a deposit class, or nullptr.
  const ItemTemplate* FindItemForDeposit(Geo::DepositClass dep) const;

private:
  std::string cachedConfig_;
  std::string cachedCompositions_;
  std::string cachedReference_;
  std::string cachedPetrology_;
};
} // namespace Derivia::Runtime
