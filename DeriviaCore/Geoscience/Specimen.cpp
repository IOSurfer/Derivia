#include "Specimen.hpp"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <stdexcept>

namespace Derivia::Geo
{
namespace
{
double EstimateDensityKgM3(const Mixture& kg)
{
  const double total = kg.sum();
  if (!(total > 0.0))
    return 2800.0;
  const double vol = kg[0] / 2700.0 + kg[1] / 2900.0 + kg[2] / 3000.0;
  return vol > 0.0 ? total / vol : 2800.0;
}

OreGrade ClassifyOreGrade(double enrichment)
{
  if (enrichment >= 4.0)
    return OreGrade::Bonanza;
  if (enrichment >= 2.5)
    return OreGrade::HighGrade;
  if (enrichment >= 1.5)
    return OreGrade::Economic;
  if (enrichment >= 1.15)
    return OreGrade::LowGrade;
  return OreGrade::Trace;
}
} // namespace

Specimen ExtractSpecimen(const CoreInterval& interval,
                         int cell,
                         double eastMeters,
                         double northMeters,
                         double sampleMassKg,
                         const Catalog& catalog,
                         std::span<const std::uint64_t> provenance,
                         std::uint64_t specimenId)
{
  if (cell < 0)
    throw std::invalid_argument("specimen_cell");
  if (!std::isfinite(eastMeters) || !std::isfinite(northMeters))
    throw std::invalid_argument("specimen_coordinates");
  if (!std::isfinite(sampleMassKg) || !(sampleMassKg > 0.0))
    throw std::invalid_argument("specimen_mass_kg");

  const double rho = EstimateDensityKgM3(interval.stratum.layer.kg);
  Specimen spec{};
  spec.id = specimenId;
  spec.cell = cell;
  spec.eastMeters = eastMeters;
  spec.northMeters = northMeters;
  spec.depthMeters = 0.5 * (interval.topDepthMeters + interval.bottomDepthMeters);
  spec.massKg = sampleMassKg;
  spec.volumeM3 = sampleMassKg / rho;
  spec.rockName = interval.rockName.empty() ? "Crustal Sample" : interval.rockName;
  spec.depositName = interval.depositName.empty() ? "Unenriched Host" : interval.depositName;
  spec.facies = interval.facies;
  spec.lithology = interval.lithology;
  spec.deposit = interval.deposit;
  spec.enrichmentFactor = std::max(1.0, interval.enrichmentFactor);
  spec.grade = ClassifyOreGrade(spec.enrichmentFactor);
  spec.minerals = interval.minerals;
  spec.oreMinerals = interval.oreMinerals;
  spec.provenanceChain.assign(provenance.begin(), provenance.end());
  if (spec.provenanceChain.empty() && interval.stratum.layer.origin != 0)
    spec.provenanceChain.push_back(interval.stratum.layer.origin);

  const double layerMass = interval.stratum.layer.kg.sum();
  if (layerMass > 0.0 && interval.stratum.layer.elements.size() == static_cast<Eigen::Index>(catalog.size()))
  {
    Eigen::Index idx = 0;
    for (const auto& [sym, comp] : catalog)
    {
      if (comp.known.dot(interval.stratum.layer.kg) >= layerMass * (1.0 - 1.0e-10))
        spec.elementPpm.emplace(sym, (1.0e6 * interval.stratum.layer.elements[idx]) / layerMass);
      ++idx;
    }
  }
  return spec;
}

OreItem RefineOreItem(const Specimen& specimen)
{
  if (!(specimen.massKg > 0.0))
    throw std::invalid_argument("specimen_mass_kg");

  OreItem item{};
  item.sourceSpecimenId = specimen.id;
  item.massKg = specimen.massKg;
  item.purity = std::clamp(0.05 * specimen.enrichmentFactor, 0.01, 0.95);

  switch (specimen.deposit)
  {
    case DepositClass::PorphyryCu:
      item.itemId = "ore_porphyry_cu";
      item.displayName = "Porphyry Copper-Molybdenum Ore";
      item.oreClass = "Sulfide Porphyry";
      item.hardnessMohs = 4.5;
      item.metallurgyTags = { "flotation", "smelt_cu", "byproduct_mo_au" };
      break;
    case DepositClass::HydrothermalVein:
      item.itemId = "ore_hydrothermal_vein";
      item.displayName = "Polymetallic Sulfide Vein Ore";
      item.oreClass = "Hydrothermal Sulfide";
      item.hardnessMohs = 5.5;
      item.metallurgyTags = { "crushing", "cyanidation_or_smelt", "cu_zn_au_ag" };
      break;
    case DepositClass::MagmaticNiCu:
      item.itemId = "ore_magmatic_ni_cu";
      item.displayName = "Magmatic Nickel-Copper-PGE Ore";
      item.oreClass = "Magmatic Sulfide";
      item.hardnessMohs = 5.0;
      item.metallurgyTags = { "magnetic_sep", "flash_smelt_ni_cu", "pge_refining" };
      break;
    case DepositClass::PegmatiteRareMetal:
      item.itemId = "ore_rare_metal_pegmatite";
      item.displayName = "Rare-Metal & REE Pegmatite Ore";
      item.oreClass = "Pegmatite Silicate";
      item.hardnessMohs = 6.5;
      item.metallurgyTags = { "dense_media", "acid_leach_ree_u_li" };
      break;
    case DepositClass::PlacerConcentration:
      item.itemId = "ore_heavy_placer";
      item.displayName = "Heavy-Mineral Placer Concentrate";
      item.oreClass = "Alluvial Oxide";
      item.hardnessMohs = 6.0;
      item.metallurgyTags = { "gravity_sep", "electrostatic_ti_zr_ree" };
      break;
    case DepositClass::UnenrichedHost:
      item.itemId = "stone_" + std::to_string(static_cast<int>(specimen.lithology));
      item.displayName = specimen.rockName + " Aggregate";
      item.oreClass = "Host Rock";
      item.hardnessMohs = (specimen.lithology == LithologyClass::Granitic || specimen.lithology == LithologyClass::MetamorphicGneiss) ? 6.5 : 4.5;
      item.metallurgyTags = { "quarry", "masonry" };
      break;
  }
  return item;
}
} // namespace Derivia::Geo
