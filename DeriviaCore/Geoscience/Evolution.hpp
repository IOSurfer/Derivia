#pragma once
#include "DeriviaCore/Math/Sphere/Grid.hpp"
#include <cstdint>
#include <string>
#include <map>
#include <functional>

namespace Derivia::Geo
{
using Math::Vec;
using Mixture = Eigen::Vector3d;
/// Geological controls. Rates apply over elapsed Myr.
struct Processes
{
  double diffusion = 0;       ///< Hillslope diffusivity in square kilometers per Myr.
  double reach = 1.25;        ///< Maximum tracer correction in equivalent cell widths.
  double mantleKm = 30;       ///< Initial thickness of the accessible mantle proxy.
  double boundaryRate = 0.12; ///< Transfer response per unit of normal strain.
  double slipRatio = 1.5;     ///< Tangential to normal speed threshold for transform motion.
  double streamPower = 0.02;  ///< Linear incision coefficient per Myr. Zero selects capped erosion alone.
  double meltRate = 0.05, eruptionRate = 0.45, fluidRate = 0.03, precipitationRate = 0.5;
  std::map<std::string, double> partition{ { "Cu", 0.25 }, { "Ni", 3 }, { "La", 0.08 }, { "U", 0.05 } };
  void Validate() const;
};
enum class Reservoir
{
  Crust,
  Mantle,
  Melt,
  Fluid
};
enum class Process
{
  Erosion,
  Subduction,
  Collision,
  Rifting,
  Transform,
  Melting,
  Emplacement,
  Leaching,
  Precipitation,
  Relocation,
  Diffusion
};
struct Parameters
{
  std::uint32_t seed = 42;
  int level = 4, plateCount = 14;
  double radiusKm = 6371.2, plateSpeedCmYr = 5, continentalFraction = 0.38;
  double crustMixing = 0.25;
  double erosionMetersMyr = 35, fieldMicroTesla = 30, tiltDegrees = 11, multipoleFraction = 0.12;
  Processes processes;
  void Validate() const;
};

struct Composition
{
  Mixture fraction;
  Mixture known;
};
using Catalog = std::map<std::string, Composition>;
/// A deposition batch. The origin stays stable when only part is withdrawn.
struct Layer
{
  double depositedMyr;
  Mixture kg;
  std::uint64_t origin = 0;
  Eigen::VectorXd elements; ///< Empty for unfractionated rock. Otherwise kilograms in catalog order.
};
struct Parcel
{
  int plate;
  Vec normal;
  std::vector<Layer> layers, mantle, melt, fluid;
  std::vector<Layer>& Stack(Reservoir reservoir);
  const std::vector<Layer>& Stack(Reservoir reservoir) const;
  Mixture Inventory() const;
  double Height(double area) const;
};
/// An operator request. Endpoints are persistent parcel indices.
struct Transfer
{
  int from, to;
  double kg;
  Process process = Process::Erosion;
  Reservoir source = Reservoir::Crust, destination = Reservoir::Crust;
  double speedCmYr = 0;
  int targetCell = -1;
};
/// Committed journal entry. A material event creates layer id by drawing from parent.
struct Event
{
  double timeMyr;
  int from, to;
  double sourceMyr;
  Mixture kg;
  Process process;
  Reservoir source, destination;
  std::uint64_t id, parent;
  double speedCmYr;
  Eigen::VectorXd elements;
  int targetCell = -1;
};
struct State
{
  double timeMyr = 0;
  std::uint64_t nextId = 1;
  Eigen::VectorXd Elements(const Catalog& catalog) const;
  std::vector<Parcel> parcels;
  std::vector<Vec> omega;
  Mixture Inventory() const;
};
struct Step
{
  const State& state;
  const Math::SurfaceGrid& grid;
  double radius, dtMyr;
  std::vector<int> cells;
  std::vector<std::vector<int>> bins;
  Step(const State& s, const Math::SurfaceGrid& g, double r, double dt);
  double Area(int id) const { return grid.CellArea(id, radius); }
};
using Operator = std::function<std::vector<Transfer>(const Step&)>;
/// Operators propose movements. Only the ledger can change the stacks.
Operator Reconstruction(double reach);
/// Resolve local relative velocity into normal and strike-slip motion.
Operator Tectonics(Processes controls);
/// Extract from recycled mantle and emplace available melt.
Operator Magmatism(Processes controls);
/// Leach melt and precipitate earlier fluid into solid layers.
Operator Hydrothermal(Processes controls);
/// Exchange sediment across shared cell edges.
Operator Hillslope(double km2Myr);
/// Drain along descending elevation and apply a linear stream-power law.
Operator Erosion(double metersMyr, double streamPower = 0);
std::vector<Math::Harmonic> MagneticModel(const Parameters& parameters);
class Evolution
{
public:
  explicit Evolution(Parameters parameters, Catalog catalog = {});
  /// Rotate, gather independent requests, and commit only after mass validation.
  std::vector<Event> Advance(double dtMyr, std::span<const Operator> processes);
  /// Replace live parcel state from a verified snapshot matching this grid's cell count.
  void RestoreState(State restored);
  const State& Read() const { return state; }
  const Math::SurfaceGrid& Grid() const { return grid; }
  double Radius() const { return radius; }

private:
  Math::Icosphere grid;
  double radius;
  State state;
  Catalog catalog;
  Processes controls;
};
} // namespace Derivia::Geo
