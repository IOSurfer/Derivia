#include "DeriviaCore/Runtime/Session.hpp"
#include <CLI/CLI.hpp>
#include "DeriviaCore/Math/Sphere/Remap.hpp"
#include <nlohmann/json.hpp>
#include <fstream>
#include <spdlog/logger.h>
#include <spdlog/sinks/basic_file_sink.h>
#include <spdlog/sinks/stdout_sinks.h>
#include <filesystem>
#include <iostream>

namespace
{
using Json = nlohmann::json;
namespace fs = std::filesystem;
const char* Name(Derivia::Geo::Reservoir r)
{
  constexpr const char* names[] = { "crust", "mantle", "melt", "fluid" };
  return names[static_cast<int>(r)];
}
const char* Name(Derivia::Geo::Process p)
{
  constexpr const char* names[] = {
    "erosion", "subduction", "collision", "rifting", "transform", "melting", "emplacement", "leaching", "precipitation", "relocation", "diffusion"
  };
  return names[static_cast<int>(p)];
}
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
  std::string config, data = "Data", output, overridePath, logPath;
  app.add_option("--config", config)->required();
  app.add_option("--data", data);
  app.add_option("--output", output)->required();
  app.add_option("--override", overridePath, "JSON configuration overrides");
  app.add_option("--log", logPath, "Append structured records to a JSON Lines file");
  bool skipRemap = false;
  app.add_flag("--no-remap", skipRemap, "Omit final fixed-cell overlaps");
  CLI11_PARSE(app, argc, argv);
  try
  {
    using namespace Derivia;
    using namespace Derivia::Runtime;
    auto input = Configure(Load(config), overridePath.empty() ? "{}" : Load(overridePath));
    spdlog::sink_ptr sink;
    if (!logPath.empty())
    {
      if (fs::weakly_canonical(logPath) == fs::weakly_canonical(output))
        throw std::invalid_argument("Output and log paths must differ");
      sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(logPath);
    }
    else
      sink = std::make_shared<spdlog::sinks::stderr_sink_mt>();
    spdlog::logger log("derivia", sink);
    log.set_pattern("%v");
    log.flush_on(spdlog::level::info);
    auto reference = Json::parse(input).at("field_model") == "igrf14_2025" ? Load(fs::path(data) / "igrf14-2025.json") : "";
    auto scenario = Parse(input, Load(fs::path(data) / "compositions.json"), reference);
    int steps = scenario.steps;
    bool quiet = scenario.verbosity == Level::Quiet;
    log.set_level(quiet ? spdlog::level::off : scenario.verbosity == Level::Debug ? spdlog::level::debug : spdlog::level::info);
    auto seed = scenario.parameters.seed;
    Session run(
      std::move(scenario),
      [&](LogRecord r)
      {
        log.log(r.level == Level::Debug ? spdlog::level::debug : spdlog::level::info,
                "{}",
                Json{ { "seed", seed }, { "level", r.level == Level::Debug ? "debug" : "info" }, { "event", r.code }, { "time_myr", r.timeMyr }, { "events", r.events } }.dump());
      });
    auto initial = run.Read().Elements(run.Catalog());
    for (int i = 0; i < steps; ++i)
      run.Tick();
    auto final = run.Read().Inventory();
    auto actual = run.Read().Elements(run.Catalog());
    int index = 0;
    Json header = { { "format", "derivia.crust.v3" }, { "configuration", Json::parse(input) }, { "elapsed_myr", run.Read().timeMyr }, { "channels", { "UCC", "LCC", "NMORB" } } };
    auto& mesh = header["mesh"];
    mesh["type"] = "icosphere-voronoi";
    for (int i = 0; i < run.Grid().Size(); ++i)
    {
      mesh["centers"].push_back(Vector(run.Grid().Center(i)));
      mesh["solid_angles"].push_back(run.Grid().SolidAngle(i));
    }
    for (const auto& edge : run.Grid().Edges())
      mesh["edges"].push_back({ edge.a, edge.b, Vector(edge.start), Vector(edge.end) });
    if (!skipRemap)
    {
      std::vector<Math::Vec> sites;
      for (auto& p : run.Read().parcels)
        sites.push_back(p.normal);
      auto rows = Math::ConservativeRemap(run.Grid(), sites);
      for (auto& row : rows)
      {
        Json entries = Json::array();
        for (auto& e : row)
          entries.push_back({ e.source, e.steradians, e.fraction });
        mesh["overlaps"].push_back(std::move(entries));
      }
    }
    for (auto& omega : run.Read().omega)
      header["omega_rad_myr"].push_back(Vector(omega));
    for (auto& [symbol, entry] : run.Catalog())
    {
      auto b = run.Query(final, symbol);
      header["element_order"].push_back(symbol);
      header["elements"][symbol] = { { "initial_kg", initial[index] },
                                     { "final_kg", actual[index] },
                                     { "coverage", b.coveredKg / b.totalKg },
                                     { "fractions", Vector(entry.fraction) },
                                     { "known", Vector(entry.known) } };
      ++index;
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
      Json row = { { "plate", parcel.plate }, { "normal", Vector(parcel.normal) }, { "field_nT", Vector(run.FieldNT(parcel.normal)) } };
      for (auto r : { Geo::Reservoir::Crust, Geo::Reservoir::Mantle, Geo::Reservoir::Melt, Geo::Reservoir::Fluid })
      {
        Json layers = Json::array();
        for (auto& layer : parcel.Stack(r))
        {
          Json record = { { "time_myr", layer.depositedMyr }, { "kg", Vector(layer.kg) }, { "origin", layer.origin } };
          if (layer.elements.size())
            record["elements_kg"] = std::vector<double>(layer.elements.data(), layer.elements.data() + layer.elements.size());
          layers.push_back(std::move(record));
        }
        row[Name(r)] = std::move(layers);
      }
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
      Json record{ { "id", e.id },
                   { "parent", e.parent },
                   { "process", Name(e.process) },
                   { "source", Name(e.source) },
                   { "destination", Name(e.destination) },
                   { "speed_cm_yr", e.speedCmYr },
                   { "time_myr", e.timeMyr },
                   { "from", e.from },
                   { "to", e.to },
                   { "source_myr", e.sourceMyr },
                   { "kg", Vector(e.kg) } };
      if (e.targetCell >= 0)
        record["target_cell"] = e.targetCell;
      if (e.elements.size())
        record["elements_kg"] = std::vector<double>(e.elements.data(), e.elements.data() + e.elements.size());
      out << record.dump() << '\n';
    }
    out << "]}\n";
    out.close();
    if (!quiet)
      log.info("{}", Json{ { "level", "info" }, { "seed", seed }, { "event", "completed" }, { "events", run.Events().size() }, { "time_myr", run.Read().timeMyr } }.dump());
  }
  catch (const std::exception& e)
  {
    std::cerr << Json{ { "error", e.what() } }.dump() << '\n';
    return 1;
  }
}
