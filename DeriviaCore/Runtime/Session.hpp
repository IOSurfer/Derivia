#pragma once
#include "DeriviaCore/Geoscience/Evolution.hpp"
#include "DeriviaCore/Geoscience/Petrology.hpp"
#include <string_view>

namespace Derivia::Runtime
{
enum class Level
{
  Quiet,
  Info,
  Debug
};
struct LogRecord
{
  Level level;
  std::string_view code;
  double timeMyr;
  size_t events;
};
using LogSink = std::function<void(LogRecord)>;
struct Scenario
{
  Geo::Parameters parameters;
  Geo::Catalog elements;
  std::vector<Math::Harmonic> field;
  int steps;
  double dt;
  Level verbosity;
};
/// Merge a typed JSON override object before validation.
std::string Configure(std::string_view base, std::string_view overrides);
Scenario Parse(std::string_view config, std::string_view compositions, std::string_view reference);
/// Parse data-driven rock assemblage and metallogenic deposit classification rules from JSON.
Geo::PetrologyCatalog ParsePetrologyCatalog(std::string_view petrologyJson);
struct Abundance
{
  double knownKg, coveredKg, totalKg;
};
/// A read-only window following a committed geological step. Times are in Myr.
struct Interval
{
  double start, end;
  std::span<const Geo::Event> events;
};
using Observer = std::function<void(const Geo::State&, Interval)>;
/// Optional runtime behavior switches keeping default Session construction backward-compatible.
struct SessionOptions
{
  bool climateCoupledErosion = false;
  int climateRefreshInterval = 4;
};
/// Owns one isolated simulation. Observers must not re-enter the session.
class Session
{
public:
  explicit Session(Scenario scenario, LogSink sink = {}, SessionOptions options = {});
  void Tick();
  void Tick(double durationMyr, const Observer& afterCommit);
  /// Restore a previously simulated geological state and optional event journal without re-running ticks.
  void RestoreSnapshot(Geo::State restored, std::vector<Geo::Event> events = {});
  /// Return the event chain from newest deposit back to an initial layer.
  std::vector<std::uint64_t> Trace(std::uint64_t id) const;
  /// Element kilograms in a layer, including selective extraction.
  double Mass(const Geo::Layer& layer, const std::string& symbol) const;
  const Geo::State& Read() const { return evolution.Read(); }
  const auto& Grid() const { return evolution.Grid(); }
  const auto& Events() const { return history; }
  const auto& Catalog() const { return scenario.elements; }
  Math::Vec FieldNT(Math::Vec positionInRadii) const;
  /// Bulk reference estimate and data coverage before differentiation.
  Abundance Query(const Geo::Mixture& mixture, const std::string& symbol) const;

private:
  Scenario scenario;
  Geo::Evolution evolution;
  LogSink sink;
  std::vector<Geo::Operator> processes;
  std::vector<Geo::Event> history;
};
} // namespace Derivia::Runtime
