#include "DeriviaCore/Runtime/Session.hpp"
#include <CLI/CLI.hpp>
#include <nlohmann/json.hpp>
#include <fstream>
#include <filesystem>
#include <iostream>

namespace
{
using Json = nlohmann::json;
namespace fs = std::filesystem;
std::string Load(const fs::path& path)
{
  std::ifstream stream(path);
  if (!stream)
    throw std::runtime_error("Cannot read " + path.string());
  return { std::istreambuf_iterator<char>(stream), {} };
}
Json Vector(Derivia::Math::Vec v)
{
  return { v.x(), v.y(), v.z() };
}
} // namespace

int main(int argc, char** argv)
{
  CLI::App app{ "Derivia crust evolution" };
  std::string config, data = "Data", output;
  app.add_option("--config", config)->required();
  app.add_option("--data", data);
  app.add_option("--output", output)->required();
  CLI11_PARSE(app, argc, argv);
  try
  {
    using namespace Derivia::Runtime;
    auto input = Load(config);
    auto reference = Json::parse(input).at("field_model") == "igrf14_2025" ? Load(fs::path(data) / "igrf14-2025.json") : "";
    auto scenario = Parse(input, Load(fs::path(data) / "compositions.json"), reference);
    int steps = scenario.steps;
    bool quiet = scenario.verbosity == Level::Quiet;
    Session run(std::move(scenario), [](LogRecord r) { std::clog << Json{ { "event", r.code }, { "time_myr", r.timeMyr }, { "transfers", r.transfers } }.dump() << '\n'; });
    auto initial = run.Read().Inventory();
    for (int i = 0; i < steps; ++i)
      run.Tick();
    auto final = run.Read().Inventory();
    Json header = { { "format", "derivia.crust.v1" }, { "configuration", Json::parse(input) }, { "elapsed_myr", run.Read().timeMyr }, { "channels", { "UCC", "LCC", "NMORB" } } };
    for (auto& omega : run.Read().omega)
      header["omega_rad_myr"].push_back(Vector(omega));
    for (auto& [symbol, entry] : run.Catalog())
    {
      auto a = run.Query(initial, symbol), b = run.Query(final, symbol);
      header["elements"][symbol] = {
        { "initial_kg", a.knownKg }, { "final_kg", b.knownKg }, { "coverage", b.coveredKg / b.totalKg }, { "fractions", Vector(entry.fraction) }, { "known", Vector(entry.known) }
      };
    }
    std::ofstream out;
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out.open(output);
    auto prefix = header.dump();
    prefix.pop_back();
    out << prefix << ",\"parcels\":[";
    bool first = true;
    for (auto& parcel : run.Read().parcels)
    {
      Json layers = Json::array();
      for (auto& layer : parcel.layers)
        layers.push_back({ layer.depositedMyr, Vector(layer.kg) });
      Json row = { { "plate", parcel.plate }, { "normal", Vector(parcel.normal) }, { "field_nT", Vector(run.FieldNT(parcel.normal)) }, { "layers", layers } };
      if (!first)
        out << ',';
      first = false;
      out << row.dump() << '\n';
    }
    out << "],\"events\":[";
    first = true;
    for (auto& e : run.Events())
    {
      if (!first)
        out << ',';
      first = false;
      out << Json{ { "time_myr", e.timeMyr }, { "from", e.from }, { "to", e.to }, { "source_myr", e.sourceMyr }, { "kg", Vector(e.kg) } }.dump() << '\n';
    }
    out << "]}\n";
    out.close();
    if (!quiet)
      std::clog << Json{ { "event", "completed" }, { "transfers", run.Events().size() }, { "time_myr", run.Read().timeMyr } }.dump() << '\n';
  }
  catch (const std::exception& e)
  {
    std::cerr << Json{ { "error", e.what() } }.dump() << '\n';
    return 1;
  }
}
