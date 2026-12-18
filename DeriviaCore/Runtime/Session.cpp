#include "Session.hpp"

#include <cmath>
#include <stdexcept>
#include <utility>

namespace Derivia::Runtime
{
Session::Session(Scenario input, LogSink log)
  : scenario(std::move(input))
  , evolution(scenario.parameters, scenario.elements)
  , sink(std::move(log))
  , processes{ Geo::Reconstruction(scenario.parameters.processes.reach),
               Geo::Tectonics(scenario.parameters.processes),
               Geo::Magmatism(scenario.parameters.processes),
               Geo::Hydrothermal(scenario.parameters.processes),
               Geo::Erosion(scenario.parameters.erosionMetersMyr, scenario.parameters.processes.streamPower),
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
