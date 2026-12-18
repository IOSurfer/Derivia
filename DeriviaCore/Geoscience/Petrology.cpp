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

double ElementPpm(const Stratum& st, const Catalog& catalog, const std::string& symbol)
{
  const auto it = catalog.find(symbol);
  if (it == catalog.end())
    return 0.0;
  const double totalMass = st.layer.kg.sum();
  if (!(totalMass > 0.0) || st.layer.elements.size() != static_cast<Eigen::Index>(catalog.size()))
    return 0.0;
  const Eigen::Index index = static_cast<Eigen::Index>(std::distance(catalog.begin(), it));
  return (1.0e6 * st.layer.elements[index]) / totalMass;
}

bool MatchesProcess(std::span<const Process> allowed, std::optional<Process> actual)
{
  if (allowed.empty())
    return true;
  if (!actual)
    return false;
  return std::ranges::find(allowed, *actual) != allowed.end();
}
} // namespace

void PetrologyCatalog::Validate() const
{
  auto checkRange = [](double lo, double hi, double minAllowed, double maxAllowed, const char* key)
  {
    if (!std::isfinite(lo) || !std::isfinite(hi) || lo < minAllowed || hi > maxAllowed || lo > hi)
      throw std::invalid_argument(key);
  };
  for (const auto& rock : rocks)
  {
    if (rock.name.empty())
      throw std::invalid_argument("rock_rule_name");
    checkRange(rock.minUcc, rock.maxUcc, 0.0, 1.0, "rock_ucc_range");
    checkRange(rock.minLcc, rock.maxLcc, 0.0, 1.0, "rock_lcc_range");
    checkRange(rock.minMorb, rock.maxMorb, 0.0, 1.0, "rock_morb_range");
    checkRange(rock.minTempC, rock.maxTempC, -273.15, 5000.0, "rock_temp_range");
    checkRange(rock.minPressureGPa, rock.maxPressureGPa, 0.0, 100.0, "rock_pressure_range");
  }
  for (const auto& dep : deposits)
  {
    if (dep.name.empty())
      throw std::invalid_argument("deposit_rule_name");
    checkRange(dep.minTempC, dep.maxTempC, -273.15, 5000.0, "deposit_temp_range");
    checkRange(dep.minPressureGPa, dep.maxPressureGPa, 0.0, 100.0, "deposit_pressure_range");
    for (const auto& el : dep.elements)
    {
      if (el.symbol.empty())
        throw std::invalid_argument("element_criterion_symbol");
      if (!std::isfinite(el.minEnrichment) || el.minEnrichment < 0.0)
        throw std::invalid_argument("element_min_enrichment");
      if (!std::isfinite(el.minPpm) || el.minPpm < 0.0)
        throw std::invalid_argument("element_min_ppm");
    }
  }
}

PetrologyCatalog DefaultPetrologyCatalog()
{
  PetrologyCatalog out;
  out.rocks = {
    { "Quartz-Sulfide Hydrothermal Vein",
      LithologyClass::HydrothermalVeinRock,
      { "Quartz", "Pyrite", "Chalcopyrite", "Calcite" },
      { Process::Precipitation },
      0.0,
      1.0,
      0.0,
      1.0,
      0.0,
      1.0,
      -200.0,
      2000.0,
      0.0,
      10.0,
      100 },
    { "Eclogite", LithologyClass::MetamorphicGneiss, { "Omphacite", "Pyrope Garnet", "Rutile", "Kyanite" }, {}, 0.0, 1.0, 0.0, 1.0, 0.4, 1.0, 480.0, 2000.0, 1.2, 10.0, 95 },
    { "Blueschist", LithologyClass::MetamorphicGneiss, { "Glaucophane", "Lawsonite", "Epidote", "Aragonite" }, {}, 0.0, 1.0, 0.0, 1.0, 0.4, 1.0, 150.0, 480.0, 0.6, 10.0, 90 },
    { "Granulite Gneiss",
      LithologyClass::MetamorphicGneiss,
      { "K-Feldspar", "Quartz", "Orthopyroxene", "Sillimanite", "Garnet" },
      {},
      0.0,
      1.0,
      0.0,
      1.0,
      0.0,
      0.6,
      700.0,
      2000.0,
      0.35,
      10.0,
      85 },
    { "Amphibolite", LithologyClass::MetamorphicGneiss, { "Hornblende", "Plagioclase", "Garnet", "Epidote" }, {}, 0.0, 1.0, 0.0, 1.0, 0.0, 1.0, 500.0, 700.0, 0.25, 10.0, 80 },
    { "Greenschist Metabasalt",
      LithologyClass::MetamorphicGneiss,
      { "Chlorite", "Actinolite", "Epidote", "Albite" },
      {},
      0.0,
      1.0,
      0.0,
      1.0,
      0.45,
      1.0,
      280.0,
      500.0,
      0.15,
      0.6,
      75 },
    { "Granodiorite",
      LithologyClass::Granitic,
      { "Plagioclase", "Quartz", "Hornblende", "Biotite" },
      { Process::Emplacement, Process::Melting },
      0.25,
      1.0,
      0.20,
      1.0,
      0.0,
      0.45,
      -200.0,
      2000.0,
      0.05,
      10.0,
      70 },
    { "Granite",
      LithologyClass::Granitic,
      { "Quartz", "Orthoclase", "Plagioclase", "Biotite", "Muscovite" },
      { Process::Emplacement, Process::Melting },
      0.45,
      1.0,
      0.0,
      1.0,
      0.0,
      1.0,
      -200.0,
      2000.0,
      0.05,
      10.0,
      65 },
    { "Rhyolite",
      LithologyClass::Granitic,
      { "Quartz", "Sanidine", "Plagioclase", "Volcanic Glass" },
      { Process::Emplacement, Process::Melting },
      0.50,
      1.0,
      0.0,
      1.0,
      0.0,
      1.0,
      -200.0,
      2000.0,
      0.0,
      0.05,
      60 },
    { "Gabbro", LithologyClass::Gabbroic, { "Ca-Plagioclase", "Clinopyroxene", "Olivine", "Magnetite" }, {}, 0.0, 1.0, 0.0, 1.0, 0.50, 1.0, -200.0, 2000.0, 0.05, 10.0, 55 },
    { "Basalt", LithologyClass::Basaltic, { "Plagioclase", "Augite", "Olivine", "Ilmenite" }, {}, 0.0, 1.0, 0.0, 1.0, 0.50, 1.0, -200.0, 2000.0, 0.0, 0.05, 50 },
    { "Clastic Sandstone & Shale",
      LithologyClass::SedimentaryFelsic,
      { "Quartz", "Feldspar", "Clay Minerals", "Muscovite" },
      {},
      0.40,
      1.0,
      0.0,
      1.0,
      0.0,
      1.0,
      -200.0,
      250.0,
      0.0,
      10.0,
      20 }
  };
  out.deposits = {
    { "Porphyry Cu-Mo-Au",
      DepositClass::PorphyryCu,
      { "Chalcopyrite", "Bornite", "Molybdenite", "Pyrite" },
      { Process::Emplacement },
      { { "Cu", 1.3, 0.0 } },
      -200.0,
      2000.0,
      0.0,
      10.0,
      100 },
    { "Hydrothermal Cu-Zn Vein",
      DepositClass::HydrothermalVein,
      { "Chalcopyrite", "Sphalerite", "Pyrite", "Galena" },
      { Process::Precipitation },
      { { "Cu", 1.3, 0.0 } },
      -200.0,
      2000.0,
      0.0,
      10.0,
      95 },
    { "Epithermal Au-Ag Vein",
      DepositClass::HydrothermalVein,
      { "Electrum", "Native Gold", "Argentite", "Quartz" },
      { Process::Precipitation, Process::Leaching },
      { { "Au", 1.5, 0.0 } },
      -200.0,
      350.0,
      0.0,
      0.2,
      90 },
    { "Volcanogenic Massive Sulfide",
      DepositClass::HydrothermalVein,
      { "Pyrite", "Chalcopyrite", "Sphalerite", "Barite" },
      { Process::Precipitation },
      { { "Zn", 1.4, 0.0 }, { "Cu", 1.2, 0.0 } },
      -200.0,
      400.0,
      0.0,
      10.0,
      85 },
    { "Magmatic Ni-Cu-PGE", DepositClass::MagmaticNiCu, { "Pentlandite", "Pyrrhotite", "Chalcopyrite", "Sperrylite" }, {}, { { "Ni", 1.3, 0.0 } }, -200.0, 2000.0, 0.0, 10.0, 80 },
    { "LCT Rare-Metal Pegmatite", DepositClass::PegmatiteRareMetal, { "Spodumene", "Lepidolite", "Monazite", "Beryl" }, {}, { { "La", 1.5, 0.0 } }, -200.0, 2000.0, 0.0, 10.0, 75 },
    { "IOCG & Uranium Vein", DepositClass::PegmatiteRareMetal, { "Uraninite", "Hematite", "Chalcopyrite", "Magnetite" }, {}, { { "U", 1.5, 0.0 } }, -200.0, 2000.0, 0.0, 10.0, 70 },
    { "Heavy-Mineral Placer",
      DepositClass::PlacerConcentration,
      { "Zircon", "Rutile", "Ilmenite", "Monazite" },
      { Process::Erosion, Process::Diffusion },
      { { "Zr", 1.25, 0.0 } },
      -200.0,
      150.0,
      0.0,
      0.05,
      40 }
  };
  return out;
}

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

DrillCore SampleCore(const Subcell& subcell,
                     double maxDepthMeters,
                     const Catalog& catalog,
                     std::span<const Event> events,
                     const ThermalProfile& thermal,
                     const PetrologyCatalog* rules)
{
  if (!std::isfinite(maxDepthMeters) || !(maxDepthMeters > 0.0))
    throw std::invalid_argument("max_depth_m");
  if (!std::isfinite(subcell.areaM2) || !(subcell.areaM2 > 0.0))
    throw std::invalid_argument("Invalid subcell area");
  thermal.Validate();
  const PetrologyCatalog activeRules = rules ? *rules : DefaultPetrologyCatalog();
  activeRules.Validate();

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
    std::string rockName = "Mixed Crustal Rock";
    std::vector<std::string> minerals{ "Plagioclase", "Quartz" };
    const double mass = st.layer.kg.sum();
    const double fUcc = mass > 0.0 ? st.layer.kg[0] / mass : 0.0;
    const double fLcc = mass > 0.0 ? st.layer.kg[1] / mass : 0.0;
    const double fMorb = mass > 0.0 ? st.layer.kg[2] / mass : 0.0;

    if (proc == Process::Precipitation)
    {
      lith = LithologyClass::HydrothermalVeinRock;
      rockName = "Quartz-Sulfide Hydrothermal Vein";
      minerals = { "Quartz", "Pyrite", "Chalcopyrite" };
    }
    else if (mass > 0.0)
    {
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

    const RockRule* matchedRock = nullptr;
    for (const auto& rule : activeRules.rocks)
    {
      if (matchedRock && rule.priority < matchedRock->priority)
        continue;
      if (!MatchesProcess(rule.processes, proc))
        continue;
      if (fUcc < rule.minUcc || fUcc > rule.maxUcc || fLcc < rule.minLcc || fLcc > rule.maxLcc || fMorb < rule.minMorb || fMorb > rule.maxMorb)
        continue;
      if (tempC < rule.minTempC || tempC > rule.maxTempC || pressureGPa < rule.minPressureGPa || pressureGPa > rule.maxPressureGPa)
        continue;
      matchedRock = &rule;
    }
    if (matchedRock)
    {
      lith = matchedRock->lithology;
      rockName = matchedRock->name;
      minerals = matchedRock->minerals;
    }

    DepositClass deposit = DepositClass::UnenrichedHost;
    std::string depositName = "Unenriched Host";
    std::vector<std::string> oreMinerals;
    double enrichment = 1.0;
    if (!catalog.empty() && st.layer.elements.size() == static_cast<Eigen::Index>(catalog.size()))
    {
      const double rCu = EnrichmentRatio(st, catalog, "Cu");
      const double rNi = EnrichmentRatio(st, catalog, "Ni");
      const double rLa = EnrichmentRatio(st, catalog, "La");
      const double rU = EnrichmentRatio(st, catalog, "U");
      enrichment = std::max({ 1.0, rCu, rNi, rLa, rU });

      const DepositRule* matchedDep = nullptr;
      double matchedPeak = 1.0;
      for (const auto& rule : activeRules.deposits)
      {
        if (matchedDep && rule.priority < matchedDep->priority)
          continue;
        if (!MatchesProcess(rule.processes, proc))
          continue;
        if (tempC < rule.minTempC || tempC > rule.maxTempC || pressureGPa < rule.minPressureGPa || pressureGPa > rule.maxPressureGPa)
          continue;
        if (rule.elements.empty())
          continue;
        bool ok = true;
        double rulePeak = 1.0;
        for (const auto& crit : rule.elements)
        {
          const double r = EnrichmentRatio(st, catalog, crit.symbol);
          const double ppm = ElementPpm(st, catalog, crit.symbol);
          if (r < crit.minEnrichment || ppm < crit.minPpm)
          {
            ok = false;
            break;
          }
          rulePeak = std::max(rulePeak, r);
        }
        if (ok)
        {
          matchedDep = &rule;
          matchedPeak = rulePeak;
        }
      }
      if (matchedDep)
      {
        deposit = matchedDep->deposit;
        depositName = matchedDep->name;
        oreMinerals = matchedDep->oreMinerals;
        enrichment = std::max(enrichment, matchedPeak);
      }
      else if (enrichment >= 1.25)
      {
        deposit = DepositClass::PlacerConcentration;
        depositName = "Heavy-Mineral Placer";
        oreMinerals = { "Zircon", "Rutile", "Ilmenite" };
      }
    }

    core.intervals.push_back({ top,
                               bottom,
                               tempC,
                               pressureGPa,
                               facies,
                               lith,
                               deposit,
                               enrichment,
                               std::move(rockName),
                               std::move(minerals),
                               std::move(depositName),
                               std::move(oreMinerals),
                               std::move(clipped) });
    core.totalDepthMeters = bottom;
    aboveMassKg += st.layer.kg.sum();
  }

  return core;
}
} // namespace Derivia::Geo
