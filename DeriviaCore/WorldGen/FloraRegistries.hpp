#pragma once

#include <algorithm>
#include <array>
#include <string>
#include <unordered_map>
#include <vector>

namespace Derivia::WorldGen
{
struct FloraDef;
struct FloraBindingRule;
struct BiomeFloraOverride;
struct WorldGenCatalogs;

/// Return true when a species' climate tags are compatible with site temperature (deg C) and precipitation (m / yr).
bool FloraClimateCompatible(const FloraDef& f, double tempC, double precipM);

/// Return true when tag appears in tags.
bool HasTag(const std::vector<std::string>& tags, const std::string& tag);

/// Return true when a flora species floats on top of freshwater surfaces (e.g. lotus, waterlily, water hyacinth).
bool IsFloatingAquaticSpecies(const FloraDef& f);

/// Pure biological species record (decoupled from distribution rules and 3D model generation).
struct FloraSpeciesRecord
{
  std::string id;
  std::string name;
  double heightM = 4.0;
  std::vector<std::string> tags;
  std::vector<std::string> roles;
  std::vector<std::string> functionalGroups;
  double minMaturity = 0.50;
  double maxMaturity = 1.50;
  std::string tool = "axe";
  std::string wildOrigin = "wild_native";
  bool wildSpawnEnabled = true;
  bool floatingAquatic = false;
  std::array<float, 3> trunkRgb{ 0.36f, 0.24f, 0.16f };
  std::array<float, 3> foliageRgb{ 0.22f, 0.50f, 0.30f };
  std::array<float, 3> accentRgb{ 0.30f, 0.58f, 0.34f };
};

/// Decoupled Registry 1: Pure botanical species identity, taxonomy, climate compatibility & ecology.
class FloraSpeciesRegistry
{
public:
  void Clear()
  {
    species_.clear();
    indexById_.clear();
  }

  void Rebuild(const std::vector<FloraDef>& speciesList);

  const FloraSpeciesRecord* Find(const std::string& id) const;
  bool Contains(const std::string& id) const { return indexById_.find(id) != indexById_.end(); }
  size_t Count() const { return species_.size(); }
  const std::vector<FloraSpeciesRecord>& All() const { return species_; }

  bool IsWildSpawnable(const std::string& id) const;
  bool IsFloatingAquatic(const std::string& id) const;
  bool IsClimateCompatible(const std::string& id, double tempC, double precipM) const;

private:
  std::vector<FloraSpeciesRecord> species_;
  std::unordered_map<std::string, size_t> indexById_;
};

/// Lightweight rule index entry stored in FloraDistributionRegistry (value-safe on copy/move).
struct FloraRuleMeta
{
  std::string id;
  std::string name;
  std::string domain = "land";
  std::string stratum = "canopy";
  std::string exclusiveGroup;
  std::vector<std::string> preferredBiomes;
  std::vector<std::string> targetTagsAll;
  std::vector<std::string> targetTagsAny;
  std::vector<std::string> excludeTags;
  double densityPerChunk = 8.0;
  std::string distributionMode = "clustered_stand";
  double standScaleM = 420.0;
  double dominantShare = 0.82;
  int maxSpeciesPerChunk = 2;
  size_t catalogIndex = 0;
};

/// Decoupled Registry 2: Planetary & micro-site ecological distribution rules, strata, competitive exclusion & biome overrides.
class FloraDistributionRegistry
{
public:
  void Clear()
  {
    rules_.clear();
    ruleIndexById_.clear();
    suppressByBiome_.clear();
    multsByBiome_.clear();
  }

  void Rebuild(const std::vector<FloraBindingRule>& ruleList, const std::vector<BiomeFloraOverride>& overrideList);

  const FloraRuleMeta* FindRule(const std::string& id) const;
  bool ContainsRule(const std::string& id) const { return ruleIndexById_.find(id) != ruleIndexById_.end(); }
  size_t RuleCount() const { return rules_.size(); }
  const std::vector<FloraRuleMeta>& AllRules() const { return rules_; }

  std::vector<const FloraRuleMeta*> RulesInStratum(const std::string& stratum) const;
  std::vector<const FloraRuleMeta*> RulesInExclusiveGroup(const std::string& exclusiveGroup) const;

  const std::vector<std::string>* SuppressedTagsForBiome(const std::string& biomeId) const;
  double SpeciesMultiplierForBiome(const std::string& biomeId, const std::string& speciesId) const;

  /// Match all wild-spawnable species IDs from speciesReg eligible for ruleId under optional climate & biome filters.
  std::vector<std::string> MatchSpeciesIdsForRule(const FloraSpeciesRegistry& speciesReg,
                                                  const std::string& ruleId,
                                                  double coarseTempC,
                                                  double coarsePrecipM,
                                                  const std::string& biomeId = "",
                                                  bool checkClimate = true) const;

private:
  std::vector<FloraRuleMeta> rules_;
  std::unordered_map<std::string, size_t> ruleIndexById_;
  std::unordered_map<std::string, std::vector<std::string>> suppressByBiome_;
  std::unordered_map<std::string, std::unordered_map<std::string, double>> multsByBiome_;
};

/// Single species model-generation entry decoupled from species taxonomy and distribution rules.
struct FloraModelEntry
{
  std::string speciesId;
  std::string grammar;
  std::string morphGraphFile;
  std::string morphGraphJson;
  bool preferMorphGraph = true;
  bool isFallback = false;
  double targetHeightM = 4.0;
};

/// Decoupled Registry 3: Procedural morphology DAG & model-generation binding registry.
class FloraModelRegistry
{
public:
  void Clear()
  {
    entries_.clear();
    indexBySpecies_.clear();
  }

  void Rebuild(const std::vector<FloraDef>& speciesList);

  const FloraModelEntry* Find(const std::string& speciesId) const;
  bool Contains(const std::string& speciesId) const { return indexBySpecies_.find(speciesId) != indexBySpecies_.end(); }
  size_t Count() const { return entries_.size(); }
  const std::vector<FloraModelEntry>& All() const { return entries_; }

  /// Resolve the active procedural morphology JSON for a species (empty if unknown).
  std::string ResolveGraphJson(const std::string& speciesId) const;

  /// Register or hot-override a species' procedural morphology graph at runtime without mutating species taxonomy.
  void RegisterOverride(const std::string& speciesId, const std::string& morphGraphJson, bool preferMorph = true);

private:
  std::vector<FloraModelEntry> entries_;
  std::unordered_map<std::string, size_t> indexBySpecies_;
};

/// Rebuild all 3 decoupled flora registries on a WorldGenCatalogs instance after loading or editing catalogs.
void RebuildFloraRegistries(WorldGenCatalogs& wg);
} // namespace Derivia::WorldGen
