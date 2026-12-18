#include "Structure.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace Derivia::Geo
{
namespace
{
const Mixture kSpecificVolume(1.0 / 2700.0, 1.0 / 2900.0, 1.0 / 3000.0);

std::pair<Mixture, Eigen::VectorXd> StructureTotals(const LocalChunk& chunk)
{
  Mixture crust = Mixture::Zero();
  Eigen::VectorXd elements;
  for (const auto& s : chunk.subcells)
    for (const auto& st : s.strata)
    {
      crust += st.layer.kg;
      if (st.layer.elements.size() > 0)
      {
        if (elements.size() == 0)
          elements = st.layer.elements;
        else
          elements += st.layer.elements;
      }
    }
  return { crust, elements };
}

std::pair<Mixture, Eigen::VectorXd> SplitLayerFraction(Layer& layer, double fraction)
{
  const double remainder = 1.0 - fraction;
  const bool useResidual = remainder < fraction;
  const double small = useResidual ? remainder : fraction;

  Mixture movedKg;
  if (remainder <= 0.0)
    movedKg = layer.kg;
  else if (useResidual)
  {
    const Mixture remainKg = layer.kg * small;
    movedKg = layer.kg - remainKg;
    layer.kg = remainKg;
  }
  else
  {
    movedKg = layer.kg * small;
    layer.kg -= movedKg;
  }

  Eigen::VectorXd movedElems;
  if (layer.elements.size() > 0)
  {
    if (remainder <= 0.0)
      movedElems = std::move(layer.elements);
    else if (useResidual)
    {
      Eigen::VectorXd remainVec = layer.elements * small;
      movedElems = layer.elements - remainVec;
      layer.elements = std::move(remainVec);
    }
    else
    {
      movedElems = layer.elements * small;
      layer.elements -= movedElems;
    }
  }
  return { movedKg, std::move(movedElems) };
}
} // namespace

void FoldParameters::Validate() const
{
  if (!std::isfinite(strikeRad) || !std::isfinite(phaseRad))
    throw std::invalid_argument("fold_angle");
  if (!std::isfinite(wavelengthMeters) || wavelengthMeters <= 0.0)
    throw std::invalid_argument("fold_wavelength_m");
  if (!std::isfinite(amplitudeMeters))
    throw std::invalid_argument("fold_amplitude_m");
}

void FaultParameters::Validate() const
{
  if (!std::isfinite(originEastMeters) || !std::isfinite(originNorthMeters) || !std::isfinite(strikeRad) || !std::isfinite(throwMeters))
    throw std::invalid_argument("fault_parameter");
  if (!std::isfinite(dipRad) || dipRad <= 0.0 || dipRad > std::numbers::pi * 0.5)
    throw std::invalid_argument("fault_dip_rad");
}

void IntrusionParameters::Validate() const
{
  if (!std::isfinite(centerEastMeters) || !std::isfinite(centerNorthMeters) || !std::isfinite(centerDepthMeters) || centerDepthMeters < 0.0)
    throw std::invalid_argument("intrusion_center");
  if (!std::isfinite(radiusEastMeters) || radiusEastMeters <= 0.0 || !std::isfinite(radiusNorthMeters) || radiusNorthMeters <= 0.0 || !std::isfinite(halfHeightMeters)
      || halfHeightMeters <= 0.0)
    throw std::invalid_argument("intrusion_radii");
  if (!originId)
    throw std::invalid_argument("intrusion_origin_id");
  if (!densityKgM3.allFinite() || densityKgM3.minCoeff() < 0.0 || !(densityKgM3.sum() > 0.0))
    throw std::invalid_argument("intrusion_density");
  if (elementFractions.size() > 0 && (!elementFractions.allFinite() || elementFractions.minCoeff() < 0.0 || std::abs(elementFractions.sum() - 1.0) > 1e-6))
    throw std::invalid_argument("intrusion_element_fractions");
}

void CollapseParameters::Validate() const
{
  if (!std::isfinite(maxSlopeTangent) || maxSlopeTangent <= 0.0 || maxSlopeTangent > 100.0)
    throw std::invalid_argument("collapse_max_slope");
  if (iterations < 0 || iterations > 1000)
    throw std::invalid_argument("collapse_iterations");
}

LocalChunk ApplyFold(const LocalChunk& initial, const FoldParameters& params)
{
  params.Validate();
  if (initial.resolution < 1 || initial.subcells.empty())
    throw std::invalid_argument("Invalid chunk for folding");

  LocalChunk chunk = initial;
  const double nx = -std::sin(params.strikeRad);
  const double ny = std::cos(params.strikeRad);
  const double k = 2.0 * std::numbers::pi / params.wavelengthMeters;

  chunk.minSurfaceMeters = std::numeric_limits<double>::infinity();
  chunk.maxSurfaceMeters = -std::numeric_limits<double>::infinity();
  for (auto& sub : chunk.subcells)
  {
    const double baseElev = sub.surfaceMeters - sub.thicknessMeters;
    const double coord = nx * sub.eastMeters + ny * sub.northMeters;
    const double warp = params.amplitudeMeters * std::sin(k * coord + params.phaseRad);
    SyncSubcell(sub, baseElev + warp);
    chunk.minSurfaceMeters = std::min(chunk.minSurfaceMeters, sub.surfaceMeters);
    chunk.maxSurfaceMeters = std::max(chunk.maxSurfaceMeters, sub.surfaceMeters);
  }
  return chunk;
}

LocalChunk ApplyFault(const LocalChunk& initial, const FaultParameters& params)
{
  params.Validate();
  if (initial.resolution < 1 || initial.subcells.empty())
    throw std::invalid_argument("Invalid chunk for faulting");

  LocalChunk chunk = initial;
  const double nx = -std::sin(params.strikeRad);
  const double ny = std::cos(params.strikeRad);

  chunk.minSurfaceMeters = std::numeric_limits<double>::infinity();
  chunk.maxSurfaceMeters = -std::numeric_limits<double>::infinity();
  for (auto& sub : chunk.subcells)
  {
    const double baseElev = sub.surfaceMeters - sub.thicknessMeters;
    const double signedDist = (sub.eastMeters - params.originEastMeters) * nx + (sub.northMeters - params.originNorthMeters) * ny;
    const double offset = signedDist > 0.0 ? params.throwMeters : 0.0;
    SyncSubcell(sub, baseElev + offset);
    chunk.minSurfaceMeters = std::min(chunk.minSurfaceMeters, sub.surfaceMeters);
    chunk.maxSurfaceMeters = std::max(chunk.maxSurfaceMeters, sub.surfaceMeters);
  }
  return chunk;
}

LocalChunk ApplyIntrusion(const LocalChunk& initial, const IntrusionParameters& params)
{
  params.Validate();
  if (initial.resolution < 1 || initial.subcells.empty())
    throw std::invalid_argument("Invalid chunk for intrusion");

  LocalChunk chunk = initial;
  const auto [beforeHost, beforeElements] = StructureTotals(chunk);

  chunk.minSurfaceMeters = std::numeric_limits<double>::infinity();
  chunk.maxSurfaceMeters = -std::numeric_limits<double>::infinity();

  Mixture expectedAddedCrust = Mixture::Zero();
  Eigen::VectorXd expectedAddedElems = params.elementFractions.size() > 0 ? Eigen::VectorXd::Zero(params.elementFractions.size()) : Eigen::VectorXd{};

  for (auto& sub : chunk.subcells)
  {
    const double rx = (sub.eastMeters - params.centerEastMeters) / params.radiusEastMeters;
    const double ry = (sub.northMeters - params.centerNorthMeters) / params.radiusNorthMeters;
    const double r2 = rx * rx + ry * ry;
    if (r2 >= 1.0)
    {
      chunk.minSurfaceMeters = std::min(chunk.minSurfaceMeters, sub.surfaceMeters);
      chunk.maxSurfaceMeters = std::max(chunk.maxSurfaceMeters, sub.surfaceMeters);
      continue;
    }

    const double baseElev = sub.surfaceMeters - sub.thicknessMeters;
    const double dz = params.halfHeightMeters * std::sqrt(1.0 - r2);
    const double spanMeters = 2.0 * dz;
    const double insertDepth = std::clamp(params.centerDepthMeters - dz, 0.0, sub.thicknessMeters);

    const double intrusionVol = spanMeters * sub.areaM2;
    const Mixture intrusionKg = params.densityKgM3 * intrusionVol;
    Eigen::VectorXd intrusionElems;
    if (params.elementFractions.size() > 0)
      intrusionElems = params.elementFractions * intrusionKg.sum();

    expectedAddedCrust += intrusionKg;
    if (expectedAddedElems.size() > 0)
      expectedAddedElems += intrusionElems;

    Layer body{ chunk.timeMyr, intrusionKg, params.originId, std::move(intrusionElems) };
    Stratum newStratum{ sub.dominantParcel, sub.dominantPlate, spanMeters, 0.0, 0.0, std::move(body) };

    if (sub.strata.empty())
    {
      sub.strata.push_back(std::move(newStratum));
    }
    else
    {
      std::vector<Stratum> rebuilt;
      rebuilt.reserve(sub.strata.size() + 2);
      bool inserted = false;
      for (size_t idx = 0; idx < sub.strata.size(); ++idx)
      {
        auto& host = sub.strata[idx];
        if (!inserted && insertDepth >= host.bottomDepthMeters - 1e-12)
        {
          rebuilt.push_back(std::move(newStratum));
          rebuilt.push_back(std::move(host));
          inserted = true;
          continue;
        }
        if (!inserted && insertDepth > host.topDepthMeters + 1e-12)
        {
          // Strata are ordered bottom-to-top: [insertDepth, bottomDepthMeters] below intrusion, [topDepthMeters, insertDepth] above.
          const double lowerFrac = std::clamp((host.bottomDepthMeters - insertDepth) / host.thicknessMeters, 0.0, 1.0);
          Layer upperCopy = host.layer;
          auto [lowerKg, lowerElems] = SplitLayerFraction(upperCopy, lowerFrac);
          Layer lowerLayer{ host.layer.depositedMyr, lowerKg, host.layer.origin, std::move(lowerElems) };
          rebuilt.push_back({ host.parcel, host.plate, 0.0, 0.0, 0.0, std::move(lowerLayer) });
          rebuilt.push_back(std::move(newStratum));
          rebuilt.push_back({ host.parcel, host.plate, 0.0, 0.0, 0.0, std::move(upperCopy) });
          inserted = true;
          continue;
        }
        rebuilt.push_back(std::move(host));
      }
      if (!inserted)
        rebuilt.push_back(std::move(newStratum));
      sub.strata.swap(rebuilt);
    }

    SyncSubcell(sub, baseElev);
    chunk.minSurfaceMeters = std::min(chunk.minSurfaceMeters, sub.surfaceMeters);
    chunk.maxSurfaceMeters = std::max(chunk.maxSurfaceMeters, sub.surfaceMeters);
  }

  const auto [afterHost, afterElements] = StructureTotals(chunk);
  const Mixture expectedCrust = beforeHost + expectedAddedCrust;
  if (((afterHost - expectedCrust).cwiseAbs().array() > 1e-10 * expectedCrust.array().max(1.0)).any())
    throw std::logic_error("Intrusion mass balance failed");
  if (beforeElements.size() > 0 && expectedAddedElems.size() == 0 && ((afterElements - beforeElements).cwiseAbs().array() > 1e-10 * beforeElements.array().max(1.0)).any())
    throw std::logic_error("Intrusion host element balance failed");
  return chunk;
}

LocalLandscape ApplySlopeCollapse(const LocalChunk& initial, const CollapseParameters& params)
{
  params.Validate();
  if (initial.resolution < 1 || initial.subcells.empty())
    throw std::invalid_argument("Invalid chunk for slope collapse");

  LocalChunk chunk = initial;
  const size_t n = chunk.subcells.size();
  const int res = chunk.resolution;
  const auto [initialCrust, initialElements] = StructureTotals(chunk);

  std::vector<double> initialSurface(n), initialThickness(n), baseElevation(n);
  std::vector<std::uint64_t> initialTopOrigin(n, 0);
  std::vector<int> grid(static_cast<size_t>(res) * res, -1);
  for (size_t q = 0; q < n; ++q)
  {
    initialSurface[q] = chunk.subcells[q].surfaceMeters;
    initialThickness[q] = chunk.subcells[q].thicknessMeters;
    baseElevation[q] = initialSurface[q] - initialThickness[q];
    if (!chunk.subcells[q].strata.empty())
      initialTopOrigin[q] = chunk.subcells[q].strata.back().layer.origin;
    grid[static_cast<size_t>(chunk.subcells[q].northIndex) * res + chunk.subcells[q].eastIndex] = static_cast<int>(q);
  }

  struct Link
  {
    int neighbor;
    double dist;
  };
  std::vector<std::vector<Link>> neighbors8(n);
  for (size_t q = 0; q < n; ++q)
  {
    const auto& s = chunk.subcells[q];
    for (int dn = -1; dn <= 1; ++dn)
    {
      for (int de = -1; de <= 1; ++de)
      {
        if (de == 0 && dn == 0)
          continue;
        const int ne = s.eastIndex + de;
        const int nn = s.northIndex + dn;
        if (ne < 0 || ne >= res || nn < 0 || nn >= res)
          continue;
        const int other = grid[static_cast<size_t>(nn) * res + ne];
        if (other < 0)
          continue;
        const double d = std::hypot(s.eastMeters - chunk.subcells[other].eastMeters, s.northMeters - chunk.subcells[other].northMeters);
        if (d > 0.0)
          neighbors8[q].push_back({ other, d });
      }
    }
  }

  double totalTransportedKg = 0.0;
  for (int iter = 0; iter < params.iterations; ++iter)
  {
    bool movedAny = false;
    std::vector<std::pair<int, std::tuple<int, int, Layer>>> packets;
    for (size_t q = 0; q < n; ++q)
    {
      auto& src = chunk.subcells[q];
      if (src.strata.empty())
        continue;
      int steepest = -1;
      double steepestDist = 0.0;
      double maxExcess = 0.0;
      for (const auto& link : neighbors8[q])
      {
        const double dz = src.surfaceMeters - chunk.subcells[link.neighbor].surfaceMeters;
        const double limit = params.maxSlopeTangent * link.dist;
        if (dz - limit > maxExcess)
        {
          maxExcess = dz - limit;
          steepest = link.neighbor;
          steepestDist = link.dist;
        }
      }
      if (steepest < 0 || !(maxExcess > 1e-6))
        continue;
      (void)steepestDist;
      const double transferDepth = std::min(0.45 * maxExcess, 0.35 * src.thicknessMeters);
      if (!(transferDepth > 1e-9))
        continue;

      const auto& topKg = src.strata.back().layer.kg;
      const double vol = topKg.dot(kSpecificVolume);
      const double density = vol > 0.0 ? topKg.sum() / vol : 2700.0;
      double takeKg = transferDepth * src.areaM2 * density;

      while (takeKg > 0.0 && !src.strata.empty())
      {
        auto& top = src.strata.back();
        const double avail = top.layer.kg.sum();
        if (!(avail > 0.0))
        {
          src.strata.pop_back();
          continue;
        }
        const double amount = std::min(takeKg, avail);
        const double frac = amount / avail;
        auto [movedKg, movedElems] = SplitLayerFraction(top.layer, frac);
        if (frac >= 1.0)
          src.strata.pop_back();
        totalTransportedKg += movedKg.sum();
        packets.push_back({ steepest, { top.parcel, top.plate, Layer{ top.layer.depositedMyr, movedKg, top.layer.origin, std::move(movedElems) } } });
        takeKg -= amount;
        movedAny = true;
      }
    }
    if (!movedAny)
      break;
    for (auto& [to, payload] : packets)
    {
      auto& [parcel, plate, layer] = payload;
      auto& dst = chunk.subcells[to].strata;
      if (!dst.empty() && dst.back().parcel == parcel && dst.back().plate == plate && dst.back().layer.origin == layer.origin && dst.back().layer.depositedMyr == layer.depositedMyr
          && (dst.back().layer.elements.size() > 0) == (layer.elements.size() > 0))
      {
        dst.back().layer.kg += layer.kg;
        if (layer.elements.size() > 0)
          dst.back().layer.elements += layer.elements;
      }
      else
        dst.push_back({ parcel, plate, 0.0, 0.0, 0.0, std::move(layer) });
    }
    for (size_t q = 0; q < n; ++q)
      SyncSubcell(chunk.subcells[q], baseElevation[q]);
  }

  chunk.minSurfaceMeters = std::numeric_limits<double>::infinity();
  chunk.maxSurfaceMeters = -std::numeric_limits<double>::infinity();
  LocalLandscape result{ std::move(chunk), std::vector<SubcellLandscape>(n), 0.0, totalTransportedKg, 0, 0 };
  for (size_t q = 0; q < n; ++q)
  {
    auto& sub = result.chunk.subcells[q];
    SyncSubcell(sub, baseElevation[q]);
    result.chunk.minSurfaceMeters = std::min(result.chunk.minSurfaceMeters, sub.surfaceMeters);
    result.chunk.maxSurfaceMeters = std::max(result.chunk.maxSurfaceMeters, sub.surfaceMeters);

    const double netThick = sub.thicknessMeters - initialThickness[q];
    const bool exposed = (!sub.strata.empty() && initialTopOrigin[q] != 0 && sub.strata.back().layer.origin != initialTopOrigin[q] && netThick < -1e-6);
    if (exposed)
      ++result.exposedOutcropCount;
    for (const auto& site : sub.deposits)
      if (site.outcrop)
        ++result.exposedDepositCount;
    result.metrics[q] = { baseElevation[q], sub.areaM2, sub.surfaceMeters - initialSurface[q], netThick, -1, exposed };
  }

  const auto [finalCrust, finalElements] = StructureTotals(result.chunk);
  if (((initialCrust - finalCrust).cwiseAbs().array() > 1e-10 * initialCrust.array().max(1.0)).any())
    throw std::logic_error("Slope collapse mass balance failed");
  if (initialElements.size() > 0 && ((initialElements - finalElements).cwiseAbs().array() > 1e-10 * initialElements.array().max(1.0)).any())
    throw std::logic_error("Slope collapse element balance failed");
  return result;
}
} // namespace Derivia::Geo
