#include "DeriviaCore/World/Planet.hpp"
#include <CLI/CLI.hpp>
#include <nlohmann/json.hpp>
#include <fstream>
#include <iostream>

int main(int argc, char** argv)
{
  CLI::App app{ "Generate a spherical planet atlas" };
  std::uint32_t seed = 42;
  int width = 180;
  std::string path;
  app.add_option("--seed", seed);
  app.add_option("--width", width, "Even longitude count (16 to 720)");
  app.add_option("--output", path, "Atlas JSON path")->required();
  CLI11_PARSE(app, argc, argv);
  try
  {
    using Json = nlohmann::json;
    Derivia::World::Planet planet(seed, width);
    Json header = { { "version", 1 },
                    { "seed", seed },
                    { "width", width },
                    { "height", planet.Height() },
                    { "epochs_ma", { 40, 35, 30, 25, 20, 15, 10, 5, 0 } },
                    { "fields", { "elevation",   "plate",    "convergence", "hydrothermal", "vein",     "iron",     "copper", "silica", "sediment", "crust",
                                  "temperature", "humidity", "windE",       "windN",        "currentE", "currentN", "Bx",     "By",     "Bz",       "history" } },
                    { "history_fields", { "plate", "convergence", "elevation", "hydrothermal", "vein" } } };
    for (auto& p : planet.Plates())
      header["plates"].push_back(
        { { "center", { p.center.x(), p.center.y(), p.center.z() } }, { "omega", { p.omega.x(), p.omega.y(), p.omega.z() } }, { "buoyancy", p.buoyancy } });
    std::ofstream out;
    out.exceptions(std::ios::badbit | std::ios::failbit);
    out.open(path);
    std::string prefix = header.dump();
    prefix.pop_back();
    out << prefix << ",\"cells\":[";
    bool first = true;
    for (auto& c : planet.Columns())
    {
      auto& e = c.Present();
      Json history = Json::array();
      for (auto& h : c.history)
        history.push_back({ h.plate, h.convergence, h.elevation, h.hydrothermal, h.vein });
      Json row = { e.elevation,   e.plate,    e.convergence, e.hydrothermal, e.vein,        c.iron,        c.copper,       c.silica,       c.sediment,     c.crust,
                   c.temperature, c.humidity, c.wind.x(),    c.wind.y(),     c.current.x(), c.current.y(), c.magnetic.x(), c.magnetic.y(), c.magnetic.z(), std::move(history) };
      if (!first)
        out << ',';
      first = false;
      out << row.dump() << '\n';
    }
    out << "]}\n";
    out.close();
    std::cout << "Generated " << planet.Columns().size() << " columns in " << path << '\n';
  }
  catch (const std::exception& e)
  {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
