#include "Session.hpp"
#include "DeriviaCore/Geoscience/Surface.hpp"
#include "DeriviaCore/Math/Sphere/Coordinates.hpp"

#include <algorithm>
#include <cmath>
#include <memory>
#include <numeric>
#include <stdexcept>
#include <utility>

namespace Derivia::Runtime
{
namespace
{
Geo::Operator MakeCachedClimateErosion(double baseMetersMyr, double streamPower, int refreshInterval)
{
  struct Cache
  {
    int calls = 0;
    bool valid = false;
    Geo::PlanetarySurface surface;
  };
  auto cache = std::make_shared<Cache>();
  const int interval = std::max(1, refreshInterval);
  const auto surfParams = Geo::SurfaceParameters::GeologicalCoarse();

  return [baseMetersMyr, streamPower, interval, surfParams, cache](const Geo::Step& step)
  {
    if (!cache->valid || (cache->calls % interval) == 0)
    {
      cache->surface = Geo::ComputeSurface(step.grid, step.state, step.radius, surfParams);
      cache->valid = true;
    }
    ++cache->calls;

    const auto& parcels = step.state.parcels;
    const auto& buckets = step.bins;
    const int n = step.grid.Size();
    const double precipNorm = std::max(0.05, surfParams.basePrecipitationMYr);

    std::vector<double> drainage(n, 0.0), height(n, 0.0);
    for (int i = 0; i < n; ++i)
    {
      drainage[i] = step.Area(i);
      height[i] = parcels[i].Height(step.Area(i));
    }

    std::vector<int> downstream(n), order(n);
    std::iota(order.begin(), order.end(), 0);
    downstream = order;
    for (int i = 0; i < n; ++i)
    {
      const int cell = step.cells[i];
      if (height[i] <= 0.0 || cache->surface.cells[cell].waterDepthMeters > 0.0)
        continue;
      int sink = i;
      auto stencil = step.grid.Neighbors(cell);
      std::vector<int> adjacent(stencil.begin(), stencil.end());
      adjacent.push_back(cell);
      for (int j : adjacent)
        for (int k : buckets[j])
          if (height[k] < height[sink])
            sink = k;
      downstream[i] = sink;
    }

    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return height[a] > height[b]; });
    std::vector<Geo::Transfer> result;
    for (int i : order)
    {
      const int sink = downstream[i];
      if (i == sink)
        continue;
      drainage[sink] += drainage[i];
      const int cell = step.cells[i];
      const auto& cs = cache->surface.cells[cell];
      if (cs.waterDepthMeters > 0.0)
        continue;

      const double rainFactor = std::clamp(cs.precipitationMetersYr / precipNorm, 0.25, 2.8);
      const double iceFactor = cs.iceThicknessMeters > 50.0 ? 1.65 : 1.0;
      const double factor = rainFactor * iceFactor;
      const double relief = height[i] - height[sink];
      double depth = std::min({ baseMetersMyr * factor * step.dtMyr, height[i], 0.25 * relief });
      if (streamPower > 0.0)
      {
        const double arc = std::atan2(parcels[i].normal.cross(parcels[sink].normal).norm(), parcels[i].normal.dot(parcels[sink].normal));
        const double length = std::max(arc * step.radius, 0.25 * std::sqrt(step.Area(i)));
        depth = std::min(depth, -relief * std::expm1(-streamPower * factor * step.dtMyr * std::sqrt(drainage[i]) / length));
      }
      if (depth > 0.0)
        result.push_back({ i, sink, depth * step.Area(i) * 2700.0, Geo::Process::Erosion, Geo::Reservoir::Crust, Geo::Reservoir::Crust });
    }
    return result;
  };
}
} // namespace

Session::Session(Scenario input, LogSink log, SessionOptions options)
  : scenario(std::move(input))
  , evolution(scenario.parameters, scenario.elements)
  , sink(std::move(log))
  , processes{ Geo::Reconstruction(scenario.parameters.processes.reach),
               Geo::Tectonics(scenario.parameters.processes),
               Geo::Magmatism(scenario.parameters.processes),
               Geo::Hydrothermal(scenario.parameters.processes),
               options.climateCoupledErosion
                 ? MakeCachedClimateErosion(scenario.parameters.erosionMetersMyr, scenario.parameters.processes.streamPower, options.climateRefreshInterval)
                 : Geo::Erosion(scenario.parameters.erosionMetersMyr, scenario.parameters.processes.streamPower),
               Geo::Hillslope(scenario.parameters.processes.diffusion) }
{
  if (sink && scenario.verbosity != Level::Quiet)
    sink({ Level::Info, "initialized", 0, 0 });
}
void Session::Tick()
{
  Tick(scenario.dt, {});
}
void Session::Tick(double duration, const Observer& afterCommit)
{
  const double start = Read().timeMyr;
  auto events = evolution.Advance(duration, processes);
  history.insert(history.end(), events.begin(), events.end());
  if (afterCommit)
    afterCommit(Read(), Interval{ start, Read().timeMyr, events });
  if (sink && scenario.verbosity == Level::Debug)
    sink({ Level::Debug, "advanced", Read().timeMyr, events.size() });
}
void Session::RestoreSnapshot(Geo::State restored, std::vector<Geo::Event> events)
{
  evolution.RestoreState(std::move(restored));
  history = std::move(events);
}
std::vector<std::uint64_t> Session::Trace(std::uint64_t id) const
{
  if (!id || id >= Read().nextId)
    throw std::out_of_range("Unknown history ID");
  std::vector<std::uint64_t> result;
  auto base = Read().nextId - history.size();
  while (id)
  {
    result.push_back(id);
    if (id < base)
      break;
    id = history.at(id - base).parent;
  }
  return result;
}
double Session::Mass(const Geo::Layer& layer, const std::string& symbol) const
{
  auto it = scenario.elements.find(symbol);
  if (it == scenario.elements.end())
    throw std::out_of_range(symbol);
  if (!layer.elements.size())
    return it->second.fraction.dot(layer.kg);
  return layer.elements[std::distance(scenario.elements.begin(), it)];
}
Math::Vec Session::FieldNT(Math::Vec p) const
{
  return Math::InternalField(p, scenario.field);
}
Abundance Session::Query(const Geo::Mixture& mixture, const std::string& symbol) const
{
  if (!mixture.allFinite() || mixture.minCoeff() < 0)
    throw std::invalid_argument("Invalid mass");
  auto& entry = scenario.elements.at(symbol);
  return { entry.fraction.dot(mixture), entry.known.dot(mixture), mixture.sum() };
}
} // namespace Derivia::Runtime
