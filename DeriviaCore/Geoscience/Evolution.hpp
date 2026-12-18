#pragma once
#include "DeriviaCore/Math/Sphere/Sphere.hpp"
#include <cstdint>
#include <string>
#include <map>
#include <functional>

namespace Derivia::Geo
{
using Math::Vec;
using Mixture = Eigen::Vector3d;
struct Parameters
{
  std::uint32_t seed = 42;
  int rings = 32, plateCount = 14;
  double radiusKm = 6371.2, plateSpeedCmYr = 5, continentalFraction = 0.38;
  double crustMixing = 0.25;
  double erosionMetersMyr = 35, fieldMicroTesla = 30, tiltDegrees = 11, multipoleFraction = 0.12;
  void Validate() const;
};

struct Composition
{
  Mixture fraction;
  Mixture known;
};
using Catalog = std::map<std::string, Composition>;
struct Layer
{
  double depositedMyr;
  Mixture kg;
};
struct Parcel
{
  int plate;
  Vec normal;
  std::vector<Layer> layers;
  Mixture Inventory() const;
  double Height(double area) const;
};
struct Transfer
{
  int from, to;
  double kg;
};
struct Event
{
  double timeMyr;
  int from, to;
  double sourceMyr;
  Mixture kg;
};
struct State
{
  double timeMyr = 0;
  std::vector<Parcel> parcels;
  std::vector<Vec> omega;
  Mixture Inventory() const;
};
struct Step
{
  const State& state;
  const Math::EqualAreaGrid& grid;
  double area, dtMyr;
};
using Operator = std::function<std::vector<Transfer>(const Step&)>;
Operator Erosion(double metersMyr);
std::vector<Math::Harmonic> MagneticModel(const Parameters& parameters);
class Evolution
{
public:
  explicit Evolution(Parameters parameters);
  std::vector<Event> Advance(double dtMyr, std::span<const Operator> processes);
  const State& Read() const { return state; }
  const Math::EqualAreaGrid& Grid() const { return grid; }
  double Area() const { return area; }

private:
  Math::EqualAreaGrid grid;
  double area;
  State state;
};
} // namespace Derivia::Geo
