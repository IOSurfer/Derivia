#include "Petrology.hpp"
#include <algorithm>
#include <cmath>
#include <optional>
#include <stdexcept>
#include <unordered_map>

namespace Derivia::Geo
{
namespace
{
double EnrichmentRatio(const Stratum& st, const Catalog& catalog, const std::string& symbol)
{
  const auto it = catalog.find(symbol);
  if (it == catalog.end())
    return 1.0;
  const double totalMass = st.layer.kg.sum();
  if (!(totalMass > 0.0) || it->second.known.dot(st.layer.kg) < totalMass * (1.0 - 1.0e-10))
    return 1.0;
  const double bulkExpected = it->second.fraction.dot(st.layer.kg);
  if (!(bulkExpected > 0.0))
    return 1.0;
  const Eigen::Index index = static_cast<Eigen::Index>(std::distance(catalog.begin(), it));
  return st.layer.elements[index] / bulkExpected;
}
} // namespace

void ThermalProfile::Validate() const
{
  if (!std::isfinite(surfaceTempC) || surfaceTempC < -150.0 || surfaceTempC > 500.0)
    throw std::invalid_argument("surface_temp_c");
  if (!std::isfinite(geothermalGradientCKm) || geothermalGradientCKm < 0.0 || geothermalGradientCKm > 200.0)
    throw std::invalid_argument("geothermal_gradient_c_km");
  if (!std::isfinite(gravityMS2) || gravityMS2 <= 0.0 || gravityMS2 > 100.0)
    throw std::invalid_argument("gravity_m_s2");
}

MetamorphicFacies ClassifyFacies(double temperatureC, double pressureGPa)
{
  if (!std::isfinite(temperatureC) || !std::isfinite(pressureGPa) || pressureGPa < 0.0)
    throw std::invalid_argument("Invalid P-T state");
  if (temperatureC < 150.0 || pressureGPa < 0.05)
    return MetamorphicFacies::Unmetamorphosed;
  if (temperatureC >= 480.0 && pressureGPa >= 1.2)
    return MetamorphicFacies::Eclogite;
  if (temperatureC < 480.0 && pressureGPa >= 0.6)
    return MetamorphicFacies::Blueschist;
  if (temperatureC < 280.0 && pressureGPa < 0.4)
    return MetamorphicFacies::Zeolite;
  if (temperatureC < 500.0)
    return MetamorphicFacies::Greenschist;
  if (temperatureC < 700.0)
    return MetamorphicFacies::Amphibolite;
  return MetamorphicFacies::Granulite;
}

DrillCore SampleCore(const Subcell& subcell, double maxDepthMeters, const Catalog& catalog, std::span<const Event> events, const ThermalProfile& thermal)
{
  if (!std::isfinite(maxDepthMeters) || !(maxDepthMeters > 0.0))
    throw std::invalid_argument("max_depth_m");
  if (!std::isfinite(subcell.areaM2) || !(subcell.areaM2 > 0.0))
    throw std::invalid_argument("Invalid subcell area");
  thermal.Validate();

  std::unordered_map<std::uint64_t, Process> eventProcess;
  eventProcess.reserve(events.size());
  for (const auto& ev : events)
    eventProcess.emplace(ev.id, ev.process);

  DrillCore core{ subcell.eastMeters, subcell.northMeters, subcell.surfaceMeters, 0.0, {} };
  double aboveMassKg = 0.0;

  for (size_t i = subcell.strata.size(); i > 0; --i)
  {
    const auto& st = subcell.strata[i - 1];
    if (st.topDepthMeters >= maxDepthMeters)
      break;

    const double top = st.topDepthMeters;
    const double bottom = std::min(st.bottomDepthMeters, maxDepthMeters);
    const double span = bottom - top;
    const double frac = st.thicknessMeters > 0.0 ? std::clamp(span / st.thicknessMeters, 0.0, 1.0) : 0.0;

    Stratum clipped = st;
    clipped.bottomDepthMeters = bottom;
    clipped.thicknessMeters = span;
    if (frac < 1.0)
    {
      clipped.layer.kg *= frac;
      if (clipped.layer.elements.size() > 0)
        clipped.layer.elements *= frac;
    }

    const double midMassKg = aboveMassKg + 0.5 * clipped.layer.kg.sum();
    const double pressureGPa = (midMassKg / subcell.areaM2) * thermal.gravityMS2 * 1.0e-9;
    const double midDepthKm = 0.5 * (top + bottom) / 1000.0;
    const double tempC = thermal.surfaceTempC + thermal.geothermalGradientCKm * midDepthKm;
    const MetamorphicFacies facies = ClassifyFacies(tempC, pressureGPa);

    std::optional<Process> proc;
    if (const auto it = eventProcess.find(st.layer.origin); it != eventProcess.end())
      proc = it->second;

    LithologyClass lith = LithologyClass::SedimentaryFelsic;
    const double mass = st.layer.kg.sum();
    if (proc == Process::Precipitation)
      lith = LithologyClass::HydrothermalVeinRock;
    else if (mass > 0.0)
    {
      const double fUcc = st.layer.kg[0] / mass;
      const double fLcc = st.layer.kg[1] / mass;
      const double fMorb = st.layer.kg[2] / mass;
      if (fMorb >= 0.5)
        lith = (proc == Process::Emplacement || facies >= MetamorphicFacies::Greenschist) ? LithologyClass::Gabbroic : LithologyClass::Basaltic;
      else if (fUcc >= fLcc)
      {
        if (proc == Process::Emplacement)
          lith = LithologyClass::Granitic;
        else if (facies >= MetamorphicFacies::Amphibolite)
          lith = LithologyClass::MetamorphicGneiss;
        else
          lith = LithologyClass::SedimentaryFelsic;
      }
      else
      {
        lith = facies >= MetamorphicFacies::Greenschist ? LithologyClass::MetamorphicGneiss : LithologyClass::Granitic;
      }
    }

    DepositClass deposit = DepositClass::UnenrichedHost;
    double enrichment = 1.0;
    if (!catalog.empty() && st.layer.elements.size() == static_cast<Eigen::Index>(catalog.size()))
    {
      const double rCu = EnrichmentRatio(st, catalog, "Cu");
      const double rNi = EnrichmentRatio(st, catalog, "Ni");
      const double rLa = EnrichmentRatio(st, catalog, "La");
      const double rU = EnrichmentRatio(st, catalog, "U");
      enrichment = std::max({ 1.0, rCu, rNi, rLa, rU });
      if (proc == Process::Precipitation && rCu >= 1.3)
        deposit = DepositClass::HydrothermalVein;
      else if (proc == Process::Emplacement && rCu >= 1.3)
        deposit = DepositClass::PorphyryCu;
      else if (rNi >= 1.3)
        deposit = DepositClass::MagmaticNiCu;
      else if (std::max(rLa, rU) >= 1.5)
        deposit = DepositClass::PegmatiteRareMetal;
      else if (enrichment >= 1.25)
        deposit = DepositClass::PlacerConcentration;
    }

    core.intervals.push_back({ top, bottom, tempC, pressureGPa, facies, lith, deposit, enrichment, std::move(clipped) });
    core.totalDepthMeters = bottom;
    aboveMassKg += st.layer.kg.sum();
  }

  return core;
}
} // namespace Derivia::Geo
