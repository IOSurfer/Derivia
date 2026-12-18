#include "Landscape.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <set>
#include <stdexcept>

namespace Derivia::Geo
{
namespace
{
const Mixture kSpecificVolume(1.0 / 2700.0, 1.0 / 2900.0, 1.0 / 3000.0);
constexpr double kCrustDatumMeters = 12000.0;

struct CardinalEdge
{
  int a, b;
  double distanceMeters, widthMeters;
};

struct NeighborLink
{
  int index;
  double distanceMeters;
};

struct SurfaceProperties
{
  double densityKgM3;
  double erodibility;
};

struct PendingTransfer
{
  int from, to;
  double kg;
};

struct MovedPacket
{
  int to;
  int parcel, plate;
  Layer layer;
};

SurfaceProperties TopProperties(const Subcell& s, const Mixture& erodibility)
{
  if (s.strata.empty())
    return { 2700.0, 0.0 };
  const Mixture& kg = s.strata.back().layer.kg;
  const double mass = kg.sum();
  if (!(mass > 0.0))
    return { 2700.0, 0.0 };
  const double volume = kg.dot(kSpecificVolume);
  const double density = volume > 0.0 ? mass / volume : 2700.0;
  return { density, kg.dot(erodibility) / mass };
}

void RecomputeStrataGeometry(Subcell& subcell, double baseElevationMeters)
{
  double depth = 0.0;
  for (size_t i = subcell.strata.size(); i > 0; --i)
  {
    auto& st = subcell.strata[i - 1];
    st.thicknessMeters = st.layer.kg.dot(kSpecificVolume) / subcell.areaM2;
    st.topDepthMeters = depth;
    depth += st.thicknessMeters;
    st.bottomDepthMeters = depth;
  }
  subcell.thicknessMeters = depth;
  subcell.surfaceMeters = baseElevationMeters + depth;
}

std::pair<Mixture, Eigen::VectorXd> SumCrustAndElements(const LocalChunk& chunk)
{
  Mixture crust = Mixture::Zero();
  Eigen::VectorXd elements;
  for (const auto& s : chunk.subcells)
  {
    for (const auto& st : s.strata)
    {
      crust += st.layer.kg;
      if (st.layer.elements.size() > 0)
      {
        if (elements.size() == 0)
          elements = st.layer.elements;
        else
        {
          if (elements.size() != st.layer.elements.size())
            throw std::invalid_argument("Inconsistent differentiated element catalog size");
          elements += st.layer.elements;
        }
      }
    }
  }
  return { crust, elements };
}

void ComputeDrainage(const LocalChunk& chunk,
                     const std::vector<std::vector<NeighborLink>>& neighbors8,
                     std::vector<double>& drainage,
                     std::vector<int>& downstream,
                     std::vector<double>& slopeDistance,
                     std::vector<int>& order)
{
  const size_t n = chunk.subcells.size();
  drainage.resize(n);
  downstream.assign(n, -1);
  slopeDistance.assign(n, 0.0);
  order.resize(n);
  std::iota(order.begin(), order.end(), 0);

  for (size_t q = 0; q < n; ++q)
  {
    drainage[q] = chunk.subcells[q].areaM2;
    const double h = chunk.subcells[q].surfaceMeters;
    double bestSlope = 0.0;
    double bestSinkHeight = std::numeric_limits<double>::infinity();
    int bestSink = -1;
    double bestDist = 0.0;
    for (const auto& link : neighbors8[q])
    {
      const double nh = chunk.subcells[link.index].surfaceMeters;
      if (!(nh < h))
        continue;
      const double slope = (h - nh) / link.distanceMeters;
      if (slope > bestSlope || (slope == bestSlope && (nh < bestSinkHeight || (nh == bestSinkHeight && link.index < bestSink))))
      {
        bestSlope = slope;
        bestSinkHeight = nh;
        bestSink = link.index;
        bestDist = link.distanceMeters;
      }
    }
    downstream[q] = bestSink;
    slopeDistance[q] = bestDist;
  }

  std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return chunk.subcells[a].surfaceMeters > chunk.subcells[b].surfaceMeters; });
  for (int q : order)
  {
    const int sink = downstream[q];
    if (sink >= 0)
      drainage[sink] += drainage[q];
  }
}
} // namespace

void LandscapeParameters::Validate() const
{
  auto check = [](double value, double low, double high, const char* key)
  {
    if (!(std::isfinite(value) && value >= low && value <= high))
      throw std::invalid_argument(key);
  };
  if (steps < 0 || steps > 10000)
    throw std::invalid_argument("steps");
  check(dtMyr, 1e-6, 10.0, "dt_myr");
  check(diffusivityKm2Myr, 0.0, 1e4, "diffusivity_km2_myr");
  check(streamPowerMyr, 0.0, 1e3, "stream_power_myr");
  check(incisionCapMetersMyr, 0.0, 1e5, "incision_cap_m_myr");
  check(upliftMetersMyr, 0.0, 1e4, "uplift_m_myr");
  check(precipitationMetersYr, 0.0, 100.0, "precipitation_m_yr");
  if (!std::isfinite(seaLevelMeters))
    throw std::invalid_argument("sea_level_m");
  check(glacierErosionMetersMyr, 0.0, 1e4, "glacier_erosion_m_myr");
  if (!erodibility.allFinite() || erodibility.minCoeff() <= 0.0 || erodibility.maxCoeff() > 1e3)
    throw std::invalid_argument("erodibility");
}

LocalLandscape EvolveLandscape(const LocalChunk& initial, const LandscapeParameters& params)
{
  params.Validate();
  if (initial.resolution < 1 || initial.subcells.empty())
    throw std::invalid_argument("Invalid local chunk for landscape evolution");
  for (const auto& s : initial.subcells)
    if (!std::isfinite(s.areaM2) || !(s.areaM2 > 0.0))
      throw std::invalid_argument("Invalid subcell area");

  LocalChunk chunk = initial;
  const size_t n = chunk.subcells.size();
  const int res = chunk.resolution;

  const auto [initialCrustKg, initialElements] = SumCrustAndElements(chunk);
  std::vector<double> initialSurface(n), initialThickness(n);
  std::vector<std::uint64_t> initialTopOrigin(n, 0);
  std::vector<double> baseElevation(n, -kCrustDatumMeters);
  for (size_t q = 0; q < n; ++q)
  {
    initialSurface[q] = chunk.subcells[q].surfaceMeters;
    initialThickness[q] = chunk.subcells[q].thicknessMeters;
    baseElevation[q] = initialSurface[q] - initialThickness[q];
    if (!chunk.subcells[q].strata.empty())
      initialTopOrigin[q] = chunk.subcells[q].strata.back().layer.origin;
  }

  std::vector<int> grid(static_cast<size_t>(res) * res, -1);
  for (size_t q = 0; q < n; ++q)
  {
    const auto& s = chunk.subcells[q];
    if (s.eastIndex < 0 || s.eastIndex >= res || s.northIndex < 0 || s.northIndex >= res)
      throw std::invalid_argument("Subcell index outside chunk resolution");
    const size_t slot = static_cast<size_t>(s.northIndex) * res + s.eastIndex;
    if (grid[slot] >= 0)
      throw std::invalid_argument("Duplicate subcell coordinate");
    grid[slot] = static_cast<int>(q);
  }

  std::vector<CardinalEdge> edges4;
  std::vector<std::vector<NeighborLink>> neighbors8(n);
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
        const double dist = std::hypot(s.eastMeters - chunk.subcells[other].eastMeters, s.northMeters - chunk.subcells[other].northMeters);
        if (!(dist > 0.0))
          continue;
        neighbors8[q].push_back({ other, dist });
        if (std::abs(de) + std::abs(dn) == 1 && static_cast<int>(q) < other)
        {
          const double width = 0.5 * (std::sqrt(s.areaM2) + std::sqrt(chunk.subcells[other].areaM2));
          edges4.push_back({ static_cast<int>(q), other, dist, width });
        }
      }
    }
  }

  std::vector<double> upliftRate(n, 0.0);
  if (params.upliftMetersMyr > 0.0)
  {
    std::set<int> plates;
    int highPlate = chunk.subcells[0].dominantPlate;
    double highestSurface = -std::numeric_limits<double>::infinity();
    double maxRadius = 0.0;
    for (const auto& s : chunk.subcells)
    {
      plates.insert(s.dominantPlate);
      if (s.surfaceMeters > highestSurface || (s.surfaceMeters == highestSurface && s.dominantPlate < highPlate))
      {
        highestSurface = s.surfaceMeters;
        highPlate = s.dominantPlate;
      }
      maxRadius = std::max(maxRadius, std::hypot(s.eastMeters, s.northMeters));
    }
    if (plates.size() > 1)
    {
      for (size_t q = 0; q < n; ++q)
        if (chunk.subcells[q].dominantPlate == highPlate)
          upliftRate[q] = params.upliftMetersMyr;
    }
    else if (maxRadius > 0.0)
    {
      for (size_t q = 0; q < n; ++q)
      {
        const double r = std::hypot(chunk.subcells[q].eastMeters, chunk.subcells[q].northMeters);
        upliftRate[q] = params.upliftMetersMyr * std::max(0.0, 1.0 - r / (maxRadius * 1.05));
      }
    }
  }

  double totalTransportedKg = 0.0;
  std::vector<double> drainage, slopeDistance, outKg, donorMass, scale;
  std::vector<int> downstream, order;
  std::vector<PendingTransfer> requests;
  std::vector<MovedPacket> depositsQueue;

  for (int step = 0; step < params.steps; ++step)
  {
    for (size_t q = 0; q < n; ++q)
    {
      baseElevation[q] += upliftRate[q] * params.dtMyr;
      chunk.subcells[q].surfaceMeters = baseElevation[q] + chunk.subcells[q].thicknessMeters;
    }

    requests.clear();
    if (params.diffusivityKm2Myr > 0.0)
    {
      const double diffusivityM2Myr = params.diffusivityKm2Myr * 1e6;
      for (const auto& edge : edges4)
      {
        const double slope = (chunk.subcells[edge.a].surfaceMeters - chunk.subcells[edge.b].surfaceMeters) / edge.distanceMeters;
        if (slope == 0.0)
          continue;
        const int from = slope > 0.0 ? edge.a : edge.b;
        const int to = slope > 0.0 ? edge.b : edge.a;
        const auto props = TopProperties(chunk.subcells[from], params.erodibility);
        if (!(props.erodibility > 0.0))
          continue;
        const double kg = diffusivityM2Myr * std::abs(slope) * edge.widthMeters * props.erodibility * props.densityKgM3 * params.dtMyr;
        if (kg > 0.0)
          requests.push_back({ from, to, kg });
      }
    }

    ComputeDrainage(chunk, neighbors8, drainage, downstream, slopeDistance, order);
    if ((params.streamPowerMyr > 0.0 && params.incisionCapMetersMyr > 0.0 && params.precipitationMetersYr > 0.0) || params.glacierErosionMetersMyr > 0.0)
    {
      const double precipScale = std::sqrt(params.precipitationMetersYr);
      for (int q : order)
      {
        const int sink = downstream[q];
        if (sink < 0)
          continue;
        const auto props = TopProperties(chunk.subcells[q], params.erodibility);
        if (!(props.erodibility > 0.0) || !(chunk.subcells[q].thicknessMeters > 0.0))
          continue;
        const double relief = chunk.subcells[q].surfaceMeters - chunk.subcells[sink].surfaceMeters;
        double depth = 0.0;
        if (chunk.subcells[q].surfaceMeters > params.seaLevelMeters && params.streamPowerMyr > 0.0 && params.incisionCapMetersMyr > 0.0 && params.precipitationMetersYr > 0.0)
        {
          const double kf = params.streamPowerMyr * props.erodibility * precipScale;
          depth = -relief * std::expm1(-kf * params.dtMyr * std::sqrt(drainage[q]) / slopeDistance[q]);
          depth = std::min({ depth, params.incisionCapMetersMyr * props.erodibility * params.dtMyr, 0.25 * relief, chunk.subcells[q].thicknessMeters });
        }
        if (chunk.subcells[q].surfaceMeters > params.seaLevelMeters && params.glacierErosionMetersMyr > 0.0)
        {
          const double slope = std::min(1.0, relief / slopeDistance[q]);
          const double glacial = params.glacierErosionMetersMyr * props.erodibility * slope * params.dtMyr;
          depth = std::min({ depth + glacial, 0.25 * relief, chunk.subcells[q].thicknessMeters });
        }
        if (depth > 0.0)
          requests.push_back({ q, sink, depth * chunk.subcells[q].areaM2 * props.densityKgM3 });
      }
    }

    outKg.assign(n, 0.0);
    donorMass.assign(n, 0.0);
    for (size_t q = 0; q < n; ++q)
      for (const auto& st : chunk.subcells[q].strata)
        donorMass[q] += st.layer.kg.sum();
    for (const auto& req : requests)
      outKg[req.from] += req.kg;
    scale.assign(n, 0.0);
    for (size_t q = 0; q < n; ++q)
      if (outKg[q] > 0.0 && donorMass[q] > 0.0)
        scale[q] = std::min(1.0, 0.15 * donorMass[q] / outKg[q]);

    depositsQueue.clear();
    for (const auto& req : requests)
    {
      double kg = req.kg * scale[req.from];
      if (!(kg > 0.0))
        continue;
      auto& strata = chunk.subcells[req.from].strata;
      while (kg > 0.0 && !strata.empty())
      {
        auto& top = strata.back();
        const double available = top.layer.kg.sum();
        if (!(available > 0.0))
        {
          strata.pop_back();
          continue;
        }
        const double amount = std::min(kg, available);
        const double fraction = amount / available;
        const double remainder = (available - amount) / available;
        const bool residual = remainder < fraction;
        const double small = residual ? remainder : fraction;

        Mixture movedKg;
        if (remainder == 0.0)
          movedKg = top.layer.kg;
        else if (residual)
        {
          const Mixture remainKg = top.layer.kg * small;
          movedKg = top.layer.kg - remainKg;
          top.layer.kg = remainKg;
        }
        else
        {
          movedKg = top.layer.kg * small;
          top.layer.kg -= movedKg;
        }

        Eigen::VectorXd movedElements;
        if (top.layer.elements.size() > 0)
        {
          if (remainder == 0.0)
            movedElements = std::move(top.layer.elements);
          else if (residual)
          {
            Eigen::VectorXd remainVec = top.layer.elements * small;
            movedElements = top.layer.elements - remainVec;
            top.layer.elements = std::move(remainVec);
          }
          else
          {
            movedElements = top.layer.elements * small;
            top.layer.elements -= movedElements;
          }
        }

        totalTransportedKg += movedKg.sum();
        depositsQueue.push_back({ req.to, top.parcel, top.plate, { top.layer.depositedMyr, movedKg, top.layer.origin, std::move(movedElements) } });
        if (remainder == 0.0)
          strata.pop_back();
        kg -= amount;
      }
    }

    for (auto& packet : depositsQueue)
    {
      auto& dst = chunk.subcells[packet.to].strata;
      if (!dst.empty() && dst.back().parcel == packet.parcel && dst.back().plate == packet.plate && dst.back().layer.origin == packet.layer.origin
          && dst.back().layer.depositedMyr == packet.layer.depositedMyr && (dst.back().layer.elements.size() > 0) == (packet.layer.elements.size() > 0))
      {
        dst.back().layer.kg += packet.layer.kg;
        if (packet.layer.elements.size() > 0)
          dst.back().layer.elements += packet.layer.elements;
      }
      else
        dst.push_back({ packet.parcel, packet.plate, 0.0, 0.0, 0.0, std::move(packet.layer) });
    }

    for (size_t q = 0; q < n; ++q)
      RecomputeStrataGeometry(chunk.subcells[q], baseElevation[q]);
  }

  ComputeDrainage(chunk, neighbors8, drainage, downstream, slopeDistance, order);

  chunk.timeMyr = initial.timeMyr + params.steps * params.dtMyr;
  chunk.minSurfaceMeters = std::numeric_limits<double>::infinity();
  chunk.maxSurfaceMeters = -std::numeric_limits<double>::infinity();

  LocalLandscape result{ std::move(chunk), std::vector<SubcellLandscape>(n), params.steps * params.dtMyr, totalTransportedKg, 0, 0 };
  for (size_t q = 0; q < n; ++q)
  {
    auto& subcell = result.chunk.subcells[q];
    RecomputeStrataGeometry(subcell, baseElevation[q]);
    result.chunk.minSurfaceMeters = std::min(result.chunk.minSurfaceMeters, subcell.surfaceMeters);
    result.chunk.maxSurfaceMeters = std::max(result.chunk.maxSurfaceMeters, subcell.surfaceMeters);

    for (auto& col : subcell.columns)
      col.crust.clear();
    for (const auto& st : subcell.strata)
    {
      auto it = std::ranges::find_if(subcell.columns, [&](const Column& c) { return c.parcel == st.parcel && c.plate == st.plate; });
      if (it == subcell.columns.end())
      {
        subcell.columns.push_back({ st.parcel, st.plate, 0.0, { st.layer }, {}, {}, {} });
      }
      else
        it->crust.push_back(st.layer);
    }

    std::vector<DepositSite> updatedDeposits;
    for (size_t i = subcell.strata.size(); i > 0; --i)
    {
      const auto& st = subcell.strata[i - 1];
      if (st.layer.elements.size() > 0)
        updatedDeposits.push_back({ st.parcel, st.plate, Reservoir::Crust, i == subcell.strata.size(), st.topDepthMeters, st.bottomDepthMeters, st.layer });
    }
    for (Reservoir res : { Reservoir::Fluid, Reservoir::Melt })
    {
      for (const auto& col : subcell.columns)
      {
        const auto& stack = res == Reservoir::Fluid ? col.fluid : col.melt;
        for (size_t i = stack.size(); i > 0; --i)
        {
          const auto& layer = stack[i - 1];
          if (layer.elements.size() > 0)
            updatedDeposits.push_back({ col.parcel, col.plate, res, false, subcell.thicknessMeters, subcell.thicknessMeters, layer });
        }
      }
    }
    subcell.deposits = std::move(updatedDeposits);

    const double netElev = subcell.surfaceMeters - initialSurface[q];
    const double netThick = subcell.thicknessMeters - initialThickness[q];
    const bool exposed = (!subcell.strata.empty() && initialTopOrigin[q] != 0 && subcell.strata.back().layer.origin != initialTopOrigin[q] && netThick < -1e-6);
    if (exposed)
      ++result.exposedOutcropCount;
    for (const auto& site : subcell.deposits)
      if (site.outcrop)
        ++result.exposedDepositCount;
    result.metrics[q] = { baseElevation[q], drainage[q], netElev, netThick, downstream[q], exposed };
  }

  const auto [finalCrustKg, finalElements] = SumCrustAndElements(result.chunk);
  if (!finalCrustKg.allFinite() || ((initialCrustKg - finalCrustKg).cwiseAbs().array() > 1e-10 * initialCrustKg.array().max(1.0)).any())
    throw std::logic_error("Local landscape mass balance failed");
  if (initialElements.size() != finalElements.size()
      || (initialElements.size() > 0 && ((initialElements - finalElements).cwiseAbs().array() > 1e-10 * initialElements.array().max(1.0)).any()))
    throw std::logic_error("Local landscape element balance failed");

  return result;
}
} // namespace Derivia::Geo
