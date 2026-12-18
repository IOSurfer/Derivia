#pragma once
#include "Petrology.hpp"
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace Derivia::Geo
{
/// Economic ore concentration tier derived from enrichment relative to bulk crust.
enum class OreGrade
{
  Trace,
  LowGrade,
  Economic,
  HighGrade,
  Bonanza
};

/// Provenance-linked geological drill-core specimen or outcrop hand sample.
struct Specimen
{
  std::uint64_t id = 0;
  int cell = 0;
  double eastMeters = 0.0;
  double northMeters = 0.0;
  double depthMeters = 0.0;
  double massKg = 0.0;
  double volumeM3 = 0.0;
  std::string rockName;
  std::string depositName;
  MetamorphicFacies facies = MetamorphicFacies::Unmetamorphosed;
  LithologyClass lithology = LithologyClass::Basaltic;
  DepositClass deposit = DepositClass::UnenrichedHost;
  OreGrade grade = OreGrade::Trace;
  double enrichmentFactor = 1.0;
  std::vector<std::string> minerals;
  std::vector<std::string> oreMinerals;
  std::vector<std::uint64_t> provenanceChain;
  std::map<std::string, double> elementPpm;
};

/// Processable mineral/ore game item refined from a geological Specimen.
struct OreItem
{
  std::string itemId;
  std::string displayName;
  std::string oreClass;
  double massKg = 0.0;
  double purity = 0.0;
  double hardnessMohs = 3.0;
  std::vector<std::string> metallurgyTags;
  std::uint64_t sourceSpecimenId = 0;
};

/// Extract a traceable geological Specimen from a sampled drill-core interval.
Specimen ExtractSpecimen(const CoreInterval& interval,
                         int cell,
                         double eastMeters,
                         double northMeters,
                         double sampleMassKg,
                         const Catalog& catalog = {},
                         std::span<const std::uint64_t> provenance = {},
                         std::uint64_t specimenId = 1);

/// Convert a physical Specimen into a game-ready OreItem with grade and metallurgy metadata.
OreItem RefineOreItem(const Specimen& specimen);
} // namespace Derivia::Geo
