#pragma once
#include "DeriviaCore/Geoscience/Evolution.hpp"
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
  size_t transfers;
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
Scenario Parse(std::string_view config, std::string_view compositions, std::string_view reference);
struct Abundance
{
  double knownKg, coveredKg, totalKg;
};
class Session
{
public:
  explicit Session(Scenario scenario, LogSink sink = {});
  void Tick();
  const Geo::State& Read() const { return evolution.Read(); }
  const auto& Events() const { return history; }
  const auto& Catalog() const { return scenario.elements; }
  Math::Vec FieldNT(Math::Vec positionInRadii) const;
  Abundance Query(const Geo::Mixture& mixture, const std::string& symbol) const;

private:
  Scenario scenario;
  Geo::Evolution evolution;
  LogSink sink;
  std::vector<Geo::Operator> processes;
  std::vector<Geo::Event> history;
};
} // namespace Derivia::Runtime
