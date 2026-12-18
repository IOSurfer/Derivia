#include "Evolution.hpp"
#include <cmath>
#include <algorithm>
#include <numeric>
#include <numbers>
#include <random>
#include <stdexcept>

namespace Derivia::Geo
{
namespace
{
constexpr double pi = std::numbers::pi;
struct Random
{
  std::mt19937 engine;
  double Unit() { return engine() / 4294967296.; }
  Vec Direction()
  {
    double z = 2 * Unit() - 1, r = std::sqrt(1 - z * z), a = 2 * pi * Unit();
    return { r * std::cos(a), r * std::sin(a), z };
  }
};
} // namespace

void Parameters::Validate() const
{
  auto check = [](double value, double low, double high, const char* key)
  {
    if (!(value >= low && value <= high))
      throw std::invalid_argument(key);
  };
  check(rings, 2, 256, "rings");
  check(plateCount, 1, std::min(256, 2 * rings * rings), "plate_count");
  check(radiusKm, 100, 100000, "radius_km");
  check(plateSpeedCmYr, 0, 100, "plate_speed_cm_yr");
  check(continentalFraction, 0, 1, "continental_fraction");
  check(crustMixing, 0, 1, "crust_mixing");
  check(erosionMetersMyr, 0, 5000, "erosion_m_myr");
  check(fieldMicroTesla, 0, 500, "equatorial_field_uT");
  check(tiltDegrees, 0, 180, "tilt_deg");
  check(multipoleFraction, 0, 1, "multipole_fraction");
}

std::vector<Math::Harmonic> MagneticModel(const Parameters& p)
{
  p.Validate();
  Random rng{ std::mt19937(p.seed ^ 0xdabbad00u) };
  double tilt = p.tiltDegrees * pi / 180, a = 2 * pi * rng.Unit(), b = -p.fieldMicroTesla * 1000;
  std::vector<Math::Harmonic> result{ { 1, 0, b * std::cos(tilt), 0 }, { 1, 1, b * std::sin(tilt) * std::cos(a), b * std::sin(tilt) * std::sin(a) } };
  for (int n = 2; n <= 6; ++n)
    for (int m = 0; m <= n; ++m)
    {
      double scale = b * p.multipoleFraction / (n * n);
      result.push_back({ n, m, scale * (2 * rng.Unit() - 1), m ? scale * (2 * rng.Unit() - 1) : 0 });
    }
  return result;
}

Mixture Parcel::Inventory() const
{
  Mixture sum = Mixture::Zero();
  for (auto& l : layers)
    sum += l.kg;
  return sum;
}

double Parcel::Height(double area) const
{
  return Inventory().dot(Mixture(1. / 2700, 1. / 2900, 1. / 3000)) / area - 12000;
}

Mixture State::Inventory() const
{
  Mixture total = Mixture::Zero();
  for (auto& parcel : parcels)
    total += parcel.Inventory();
  return total;
}

Evolution::Evolution(Parameters p)
  : grid(p.rings)
  , area(grid.Area(p.radiusKm * 1000))
{
  p.Validate();
  Random random{ std::mt19937(p.seed) };
  std::vector<Vec> centers;
  std::vector<int> sites(grid.Size());
  std::iota(sites.begin(), sites.end(), 0);
  for (int i = 0; i < p.plateCount; ++i)
  {
    int selected = i + int(random.Unit() * (grid.Size() - i));
    std::swap(sites[i], sites[selected]);
    centers.push_back(grid.Center(sites[i]));
    state.omega.push_back(random.Direction() * (10 * p.plateSpeedCmYr / p.radiusKm));
  }
  std::vector<double> scores(grid.Size());
  for (int mode = 0; mode < 16; ++mode)
  {
    Vec axis = random.Direction();
    double phase = 2 * pi * random.Unit();
    for (int i = 0; i < grid.Size(); ++i)
      scores[i] += std::sin((3 + mode) * axis.dot(grid.Center(i)) + phase) / (3 + mode);
  }
  std::vector<int> rank(grid.Size());
  std::iota(rank.begin(), rank.end(), 0);
  std::stable_sort(rank.begin(), rank.end(), [&](int a, int b) { return scores[a] > scores[b]; });
  std::vector<bool> continental(grid.Size());
  for (int i = 0; i < std::lround(p.continentalFraction * grid.Size()); ++i)
    continental[rank[i]] = true;
  const Vec secondary = random.Direction();
  const Vec mixingAxis = random.Direction();
  for (int i = 0; i < grid.Size(); ++i)
  {
    Vec normal = grid.Center(i);
    int id = 0;
    for (int j = 1; j < p.plateCount; ++j)
      if (centers[j].dot(normal) > centers[id].dot(normal))
        id = j;
    Parcel parcel{ id, normal, {} };
    double texture = std::sin(7 * normal.dot(secondary));
    double thickness = 1 + 0.08 * texture;
    if (continental[i])
    {
      double lower = 20000 * 2900. * area * thickness;
      double upper = 14000 * 2700. * area * thickness;
      double exchanged = upper * p.crustMixing * (0.5 + 0.5 * std::sin(9 * normal.dot(mixingAxis) + texture));
      parcel.layers.push_back({ 0, Mixture(exchanged, lower - exchanged, 0) });
      parcel.layers.push_back({ 0, Mixture(upper - exchanged, exchanged, 0) });
    }
    else
      parcel.layers.push_back({ 0, Mixture(0, 0, 7000 * 3000. * area * thickness) });
    state.parcels.push_back(std::move(parcel));
  }
}

std::vector<Event> Evolution::Advance(double dt, std::span<const Operator> processes)
{
  if (!(dt > 0 && dt <= 100))
    throw std::invalid_argument("Invalid step duration");
  State next = state;
  next.timeMyr += dt;
  for (auto& parcel : next.parcels)
    parcel.normal = Math::Rotate(parcel.normal, next.omega.at(parcel.plate), dt).normalized();
  std::vector<Transfer> transfers;
  for (auto& op : processes)
  {
    auto requests = op({ next, grid, area, dt });
    transfers.insert(transfers.end(), requests.begin(), requests.end());
  }
  std::vector<Event> events;
  for (auto [from, to, kg] : transfers)
  {
    if (from == to || !(kg > 0 && std::isfinite(kg)) || to < 0 || to >= grid.Size())
      throw std::invalid_argument("Invalid transfer");
    auto& layers = next.parcels.at(from).layers;
    while (kg > 0)
    {
      if (layers.empty())
        throw std::domain_error("Overdrawn parcel");
      auto& top = layers.back();
      double available = top.kg.sum();
      double amount = std::min(kg, available);
      Mixture moved = top.kg * (amount / available);
      events.push_back({ next.timeMyr, from, to, top.depositedMyr, moved });
      if (amount == available)
        layers.pop_back();
      else
        top.kg -= moved;
      kg -= amount;
    }
  }
  // Deposits become available only after all withdrawals in the step.
  for (auto& event : events)
    next.parcels[event.to].layers.push_back({ event.timeMyr, event.kg });
  auto before = state.Inventory(), after = next.Inventory();
  if (!after.allFinite() || ((before - after).cwiseAbs().array() > 1e-10 * before.array().max(1.)).any())
    throw std::logic_error("Mass balance failed");
  state = std::move(next);
  return events;
}
} // namespace Derivia::Geo
