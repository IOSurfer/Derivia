#include "SurfaceProcesses.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace Derivia::Geo
{
namespace
{
const Mixture kSpecificVolume(1.0 / 2700.0, 1.0 / 2900.0, 1.0 / 3000.0);

std::pair<Mixture, Eigen::VectorXd> ChunkTotals(const LocalChunk& chunk)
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

std::pair<Mixture, Eigen::VectorXd> SplitTopFraction(Layer& layer, double fraction)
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

void PushOrMergeStratum(Subcell& dst, int parcel, int plate, Layer movedLayer)
{
  if (!dst.strata.empty() && dst.strata.back().parcel == parcel && dst.strata.back().plate == plate && dst.strata.back().layer.origin == movedLayer.origin
      && dst.strata.back().layer.depositedMyr == movedLayer.depositedMyr && (dst.strata.back().layer.elements.size() > 0) == (movedLayer.elements.size() > 0))
  {
    dst.strata.back().layer.kg += movedLayer.kg;
    if (movedLayer.elements.size() > 0)
      dst.strata.back().layer.elements += movedLayer.elements;
  }
  else
    dst.strata.push_back({ parcel, plate, 0.0, 0.0, 0.0, std::move(movedLayer) });
}
} // namespace

void ReefParameters::Validate() const
{
  if (!std::isfinite(minTempC) || !std::isfinite(maxTempC) || minTempC >= maxTempC)
    throw std::invalid_argument("reef_temp_range");
  if (!std::isfinite(maxDepthMeters) || maxDepthMeters <= 0.0 || maxDepthMeters > 500.0)
    throw std::invalid_argument("reef_max_depth_m");
  if (!std::isfinite(maxGrowthMetersMyr) || maxGrowthMetersMyr < 0.0 || maxGrowthMetersMyr > 1e5)
    throw std::invalid_argument("reef_growth_m_myr");
}

void AeolianParameters::Validate() const
{
  if (!std::isfinite(maxPrecipitationMYr) || maxPrecipitationMYr <= 0.0 || maxPrecipitationMYr > 100.0)
    throw std::invalid_argument("aeolian_max_precip_m_yr");
  if (!std::isfinite(transportRateMetersMyr) || transportRateMetersMyr < 0.0 || transportRateMetersMyr > 1e4)
    throw std::invalid_argument("aeolian_rate_m_myr");
  if (!std::isfinite(windAzimuthRad))
    throw std::invalid_argument("wind_azimuth_rad");
}

void ImpactParameters::Validate() const
{
  if (!std::isfinite(centerEastMeters) || !std::isfinite(centerNorthMeters))
    throw std::invalid_argument("impact_center");
  if (!std::isfinite(radiusMeters) || radiusMeters <= 0.0)
    throw std::invalid_argument("impact_radius_m");
  if (!std::isfinite(depthMeters) || depthMeters < 0.0 || depthMeters > 1e5)
    throw std::invalid_argument("impact_depth_m");
}

std::vector<double> EvaluateReefGrowth(const PlanetarySurface& surface, const ReefParameters& params)
{
  params.Validate();
  const double halfRange = 0.5 * (params.maxTempC - params.minTempC);
  const double optTemp = 0.5 * (params.maxTempC + params.minTempC);

  std::vector<double> rates(surface.cells.size(), 0.0);
  for (size_t i = 0; i < surface.cells.size(); ++i)
  {
    const auto& cell = surface.cells[i];
    if (cell.waterDepthMeters <= 0.0 || cell.waterDepthMeters > params.maxDepthMeters)
      continue;
    if (cell.temperatureC <= params.minTempC || cell.temperatureC >= params.maxTempC)
      continue;
    const double dT = (cell.temperatureC - optTemp) / halfRange;
    const double thermalFactor = std::max(0.0, 1.0 - dT * dT);
    const double lightFactor = std::exp(-cell.waterDepthMeters / 25.0);
    rates[i] = params.maxGrowthMetersMyr * thermalFactor * lightFactor;
  }
  return rates;
}

std::vector<double> EvaluateAeolianPotential(const PlanetarySurface& surface, const AeolianParameters& params)
{
  params.Validate();
  std::vector<double> potential(surface.cells.size(), 0.0);
  for (size_t i = 0; i < surface.cells.size(); ++i)
  {
    const auto& cell = surface.cells[i];
    if (cell.waterDepthMeters > 0.0 || cell.iceThicknessMeters > 0.0)
      continue;
    if (cell.precipitationMetersYr >= params.maxPrecipitationMYr)
      continue;
    const double aridity = 1.0 - cell.precipitationMetersYr / params.maxPrecipitationMYr;
    potential[i] = params.transportRateMetersMyr * aridity;
  }
  return potential;
}

LocalLandscape ApplyAeolianTransport(const LocalChunk& initial, const AeolianParameters& params, int steps, double dtMyr)
{
  params.Validate();
  if (steps < 0 || steps > 10000)
    throw std::invalid_argument("aeolian_steps");
  if (!std::isfinite(dtMyr) || dtMyr <= 0.0 || dtMyr > 10.0)
    throw std::invalid_argument("aeolian_dt_myr");
  if (initial.resolution < 1 || initial.subcells.empty())
    throw std::invalid_argument("Invalid chunk for aeolian transport");

  LocalChunk chunk = initial;
  const size_t n = chunk.subcells.size();
  const int res = chunk.resolution;
  const auto [initialCrust, initialElements] = ChunkTotals(chunk);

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

  const double wx = std::cos(params.windAzimuthRad);
  const double wy = std::sin(params.windAzimuthRad);
  struct WindLink
  {
    int to;
    double weight;
  };
  std::vector<std::vector<WindLink>> downwind(n);
  for (size_t q = 0; q < n; ++q)
  {
    const auto& s = chunk.subcells[q];
    double weightSum = 0.0;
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
        const double dx = chunk.subcells[other].eastMeters - s.eastMeters;
        const double dy = chunk.subcells[other].northMeters - s.northMeters;
        const double dist = std::hypot(dx, dy);
        if (!(dist > 0.0))
          continue;
        const double align = (dx * wx + dy * wy) / dist;
        if (align > 0.25)
        {
          downwind[q].push_back({ other, align });
          weightSum += align;
        }
      }
    }
    if (weightSum > 0.0)
      for (auto& link : downwind[q])
        link.weight /= weightSum;
  }

  struct Packet
  {
    int to, parcel, plate;
    Layer layer;
  };
  double totalTransportedKg = 0.0;
  std::vector<Packet> deposits;

  for (int step = 0; step < steps; ++step)
  {
    deposits.clear();
    for (size_t q = 0; q < n; ++q)
    {
      if (downwind[q].empty() || chunk.subcells[q].strata.empty() || params.transportRateMetersMyr == 0.0)
        continue;
      double availableTotal = 0.0;
      for (const auto& st : chunk.subcells[q].strata)
        availableTotal += st.layer.kg.sum();
      if (!(availableTotal > 0.0))
        continue;

      const auto& topKg = chunk.subcells[q].strata.back().layer.kg;
      const double vol = topKg.dot(kSpecificVolume);
      const double density = vol > 0.0 ? topKg.sum() / vol : 2700.0;
      double moveKg = std::min(0.15 * availableTotal, params.transportRateMetersMyr * dtMyr * chunk.subcells[q].areaM2 * density);

      auto& strata = chunk.subcells[q].strata;
      while (moveKg > 0.0 && !strata.empty())
      {
        auto& top = strata.back();
        const double layerMass = top.layer.kg.sum();
        if (!(layerMass > 0.0))
        {
          strata.pop_back();
          continue;
        }
        const double take = std::min(moveKg, layerMass);
        const double frac = take / layerMass;
        auto [movedKg, movedElems] = SplitTopFraction(top.layer, frac);
        if (frac >= 1.0)
          strata.pop_back();
        totalTransportedKg += movedKg.sum();

        double sentShare = 0.0;
        for (size_t l = 0; l < downwind[q].size(); ++l)
        {
          const auto& link = downwind[q][l];
          const double w = (l + 1 == downwind[q].size()) ? std::max(0.0, 1.0 - sentShare) : link.weight;
          sentShare += w;
          Mixture partKg = movedKg * w;
          Eigen::VectorXd partElems;
          if (movedElems.size() > 0)
            partElems = movedElems * w;
          deposits.push_back({ link.to, top.parcel, top.plate, { top.layer.depositedMyr, partKg, top.layer.origin, std::move(partElems) } });
        }
        moveKg -= take;
      }
    }
    for (auto& pkt : deposits)
      PushOrMergeStratum(chunk.subcells[pkt.to], pkt.parcel, pkt.plate, std::move(pkt.layer));
    for (size_t q = 0; q < n; ++q)
      SyncSubcell(chunk.subcells[q], baseElevation[q]);
  }

  chunk.timeMyr = initial.timeMyr + steps * dtMyr;
  chunk.minSurfaceMeters = std::numeric_limits<double>::infinity();
  chunk.maxSurfaceMeters = -std::numeric_limits<double>::infinity();

  LocalLandscape result{ std::move(chunk), std::vector<SubcellLandscape>(n), steps * dtMyr, totalTransportedKg, 0, 0 };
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

  const auto [finalCrust, finalElements] = ChunkTotals(result.chunk);
  if (((initialCrust - finalCrust).cwiseAbs().array() > 1e-10 * initialCrust.array().max(1.0)).any())
    throw std::logic_error("Aeolian transport mass balance failed");
  if (initialElements.size() > 0 && ((initialElements - finalElements).cwiseAbs().array() > 1e-10 * initialElements.array().max(1.0)).any())
    throw std::logic_error("Aeolian transport element balance failed");
  return result;
}

LocalLandscape ApplyImpactCrater(const LocalChunk& initial, const ImpactParameters& params)
{
  params.Validate();
  if (initial.resolution < 1 || initial.subcells.empty())
    throw std::invalid_argument("Invalid chunk for cratering");

  LocalChunk chunk = initial;
  const size_t n = chunk.subcells.size();
  const auto [initialCrust, initialElements] = ChunkTotals(chunk);

  std::vector<double> dist(n), initialSurface(n), initialThickness(n), baseElevation(n);
  std::vector<std::uint64_t> initialTopOrigin(n, 0);
  double maxDist = 0.0;
  for (size_t q = 0; q < n; ++q)
  {
    dist[q] = std::hypot(chunk.subcells[q].eastMeters - params.centerEastMeters, chunk.subcells[q].northMeters - params.centerNorthMeters);
    maxDist = std::max(maxDist, dist[q]);
    initialSurface[q] = chunk.subcells[q].surfaceMeters;
    initialThickness[q] = chunk.subcells[q].thicknessMeters;
    baseElevation[q] = initialSurface[q] - initialThickness[q];
    if (!chunk.subcells[q].strata.empty())
      initialTopOrigin[q] = chunk.subcells[q].strata.back().layer.origin;
  }

  struct EjectaPacket
  {
    int parcel, plate;
    Layer layer;
  };
  std::vector<EjectaPacket> ejecta;
  double totalTransportedKg = 0.0;

  for (size_t q = 0; q < n; ++q)
  {
    if (dist[q] >= params.radiusMeters || chunk.subcells[q].strata.empty() || params.depthMeters == 0.0)
      continue;
    const double ratio = dist[q] / params.radiusMeters;
    const double excDepth = std::min(0.8 * chunk.subcells[q].thicknessMeters, params.depthMeters * (1.0 - ratio * ratio));
    if (!(excDepth > 0.0))
      continue;

    auto& strata = chunk.subcells[q].strata;
    const auto& topKg = strata.back().layer.kg;
    const double vol = topKg.dot(kSpecificVolume);
    const double density = vol > 0.0 ? topKg.sum() / vol : 2700.0;
    double takeKg = excDepth * chunk.subcells[q].areaM2 * density;

    while (takeKg > 0.0 && !strata.empty())
    {
      auto& top = strata.back();
      const double available = top.layer.kg.sum();
      if (!(available > 0.0))
      {
        strata.pop_back();
        continue;
      }
      const double amount = std::min(takeKg, available);
      const double frac = amount / available;
      auto [movedKg, movedElems] = SplitTopFraction(top.layer, frac);
      if (frac >= 1.0)
        strata.pop_back();
      totalTransportedKg += movedKg.sum();
      ejecta.push_back({ top.parcel, top.plate, { top.layer.depositedMyr, movedKg, top.layer.origin, std::move(movedElems) } });
      takeKg -= amount;
    }
  }

  if (!ejecta.empty())
  {
    std::vector<double> rimWeights(n, 0.0);
    double weightSum = 0.0;
    const double outerCutoff = 2.2 * params.radiusMeters;
    for (size_t q = 0; q < n; ++q)
    {
      if (dist[q] >= params.radiusMeters && dist[q] <= outerCutoff)
      {
        const double w = chunk.subcells[q].areaM2 * std::pow(params.radiusMeters / dist[q], 3.0);
        rimWeights[q] = w;
        weightSum += w;
      }
    }
    if (weightSum == 0.0)
    {
      for (size_t q = 0; q < n; ++q)
        if (dist[q] >= params.radiusMeters)
        {
          const double w = chunk.subcells[q].areaM2;
          rimWeights[q] = w;
          weightSum += w;
        }
    }
    if (weightSum == 0.0)
    {
      size_t rimIdx = 0;
      for (size_t q = 1; q < n; ++q)
        if (dist[q] > dist[rimIdx])
          rimIdx = q;
      rimWeights[rimIdx] = 1.0;
      weightSum = 1.0;
    }

    std::vector<size_t> receivers;
    for (size_t q = 0; q < n; ++q)
      if (rimWeights[q] > 0.0)
        receivers.push_back(q);

    for (const auto& pkt : ejecta)
    {
      double sent = 0.0;
      for (size_t r = 0; r < receivers.size(); ++r)
      {
        const size_t q = receivers[r];
        const double w = (r + 1 == receivers.size()) ? std::max(0.0, 1.0 - sent) : (rimWeights[q] / weightSum);
        sent += w;
        Mixture partKg = pkt.layer.kg * w;
        Eigen::VectorXd partElems;
        if (pkt.layer.elements.size() > 0)
          partElems = pkt.layer.elements * w;
        PushOrMergeStratum(chunk.subcells[q], pkt.parcel, pkt.plate, { pkt.layer.depositedMyr, partKg, pkt.layer.origin, std::move(partElems) });
      }
    }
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

  const auto [finalCrust, finalElements] = ChunkTotals(result.chunk);
  if (((initialCrust - finalCrust).cwiseAbs().array() > 1e-10 * initialCrust.array().max(1.0)).any())
    throw std::logic_error("Impact crater mass balance failed");
  if (initialElements.size() > 0 && ((initialElements - finalElements).cwiseAbs().array() > 1e-10 * initialElements.array().max(1.0)).any())
    throw std::logic_error("Impact crater element balance failed");
  return result;
}
} // namespace Derivia::Geo
