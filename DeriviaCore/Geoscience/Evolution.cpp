#include "Evolution.hpp"
#include "DeriviaCore/Math/Noise.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <numeric>
#include <random>
#include <stdexcept>
#include <string_view>
#include <unordered_set>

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

int GeochemicalGroup(std::string_view sym)
{
  static const std::unordered_set<std::string_view> chalcophile{ "Cu", "Zn", "Pb", "Ag", "Au", "As", "Sb", "Bi", "Se", "Te", "Hg", "Cd", "S", "Mo", "In", "Tl", "Ge", "Ga" };
  static const std::unordered_set<std::string_view> siderophile{ "Fe", "Ni", "Co", "Cr", "Mn", "V", "Pt", "Pd", "Ir", "Ru", "Rh", "Os", "W", "Re" };
  static const std::unordered_set<std::string_view> volatileBasin{ "Cl", "Br", "F", "B", "P", "Li", "Sr", "Ca", "Mg" };
  if (chalcophile.contains(sym))
    return 1;
  if (siderophile.contains(sym))
    return 2;
  if (volatileBasin.contains(sym))
    return 3;
  return 0; // Lithophile (REE, U, Th, Zr, Nb, Hf, Ta, K, Rb, Cs, Ba, Be, Y, Sc, Ti, Al, Si, O)
}

bool IsMajorMatrixElement(std::string_view sym)
{
  return sym == "O" || sym == "Si" || sym == "Al" || sym == "Ca" || sym == "Na" || sym == "K" || sym == "Mg";
}

std::uint64_t HashSymbol(std::string_view sym)
{
  std::uint64_t h = 14695981039346656037ull;
  for (unsigned char c : sym)
    h = (h ^ c) * 1099511628211ull;
  return h;
}
} // namespace

void Parameters::Validate() const
{
  auto check = [](double value, double low, double high, const char* key)
  {
    if (!(value >= low && value <= high))
      throw std::invalid_argument(key);
  };
  processes.Validate();
  check(level, 0, 7, "mesh_level");
  check(plateCount, 1, std::min(256, 10 * (1 << (2 * level)) + 2), "plate_count");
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
  {
    total += parcel.Inventory();
    for (auto reservoir : { Reservoir::Mantle, Reservoir::Melt, Reservoir::Fluid })
      for (auto& layer : parcel.Stack(reservoir))
        total += layer.kg;
  }
  return total;
}

Step::Step(const State& s, const Math::SurfaceGrid& g, double r, double dt)
  : state(s)
  , grid(g)
  , radius(r)
  , dtMyr(dt)
  , cells(g.Size())
  , bins(g.Size())
{
  if (s.parcels.size() != g.Size())
    throw std::invalid_argument("Unexpected parcel count");
  for (int i = 0; i < g.Size(); ++i)
  {
    cells[i] = grid.Locate(s.parcels[i].normal);
    bins[cells[i]].push_back(i);
  }
}

Evolution::Evolution(Parameters p, Catalog input)
  : grid(p.level)
  , radius(p.radiusKm * 1000)
  , catalog(std::move(input))
  , controls(p.processes)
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
  std::vector<int> contOrder;
  double remaining = 4 * pi * p.continentalFraction;
  for (int id : rank)
  {
    double area = grid.SolidAngle(id);
    if (remaining < area / 2)
      break;
    continental[id] = true;
    contOrder.push_back(id);
    remaining -= area;
  }
  std::vector<double> interiorRank(grid.Size(), 0.0);
  const int contCount = static_cast<int>(contOrder.size());
  for (int k = 0; k < contCount; ++k)
    interiorRank[contOrder[static_cast<size_t>(k)]] = contCount > 1 ? 1.0 - static_cast<double>(k) / static_cast<double>(contCount - 1) : 1.0;

  Math::FractalParameters hypsoFbm{};
  hypsoFbm.octaves = 4;
  hypsoFbm.frequency = 2.4;
  hypsoFbm.lacunarity = 2.1;
  hypsoFbm.gain = 0.5;
  hypsoFbm.basis = Math::NoiseBasis::Simplex;

  struct RiftBasin
  {
    Vec center;
    double depthKm;
    double sigmaRad;
  };
  std::vector<RiftBasin> riftBasins;
  for (int k = 0; k < contCount && riftBasins.size() < 5; ++k)
  {
    const int id = contOrder[static_cast<size_t>(k)];
    if (interiorRank[id] <= 0.42)
      continue;
    const Vec c = grid.Center(id);
    // Spread deterministic basin picks across distinct continental interiors.
    const double pickScore = Math::Hash01(Math::Hash3D(id, p.seed, 0x71f7u));
    if (pickScore < 0.55)
      continue;
    bool farEnough = true;
    for (const auto& b : riftBasins)
      if (b.center.dot(c) >= 0.80)
        farEnough = false;
    if (!farEnough)
      continue;
    const double depthKm = 2.5 + 1.7 * Math::Hash01(Math::Hash3D(id, p.seed, 0x71f8u));
    const double sigmaRad = 0.10 + 0.06 * Math::Hash01(Math::Hash3D(id, p.seed, 0x71f9u));
    riftBasins.push_back({ c, depthKm, sigmaRad });
  }
  if (riftBasins.size() < 5)
  {
    for (int k = 0; k < contCount && riftBasins.size() < 5; ++k)
    {
      const int id = contOrder[static_cast<size_t>(k)];
      if (interiorRank[id] <= 0.42)
        continue;
      const Vec c = grid.Center(id);
      bool farEnough = true;
      for (const auto& b : riftBasins)
        if (b.center.dot(c) >= 0.80)
          farEnough = false;
      if (!farEnough)
        continue;
      const double depthKm = 2.5 + 1.7 * Math::Hash01(Math::Hash3D(id, p.seed, 0x71f8u));
      const double sigmaRad = 0.10 + 0.06 * Math::Hash01(Math::Hash3D(id, p.seed, 0x71f9u));
      riftBasins.push_back({ c, depthKm, sigmaRad });
    }
  }

  const Vec secondary = random.Direction();
  const Vec mixingAxis = random.Direction();
  for (int i = 0; i < grid.Size(); ++i)
  {
    const double area = grid.CellArea(i, radius);
    Vec normal = grid.Center(i);
    int id = 0;
    for (int j = 1; j < p.plateCount; ++j)
      if (centers[j].dot(normal) > centers[id].dot(normal))
        id = j;
    Parcel parcel{ id, normal, {} };
    double texture = std::sin(7 * normal.dot(secondary));
    const double reliefNoise = Math::Fbm3D(normal, static_cast<std::uint64_t>(p.seed) ^ 0x51a7u, hypsoFbm);
    if (continental[i])
    {
      // McKenzie (1978) passive-margin to cratonic shield thickness profile (m) plus interior rift basins.
      double basinThinKm = 0.0;
      for (const auto& b : riftBasins)
      {
        const double arc = std::acos(std::clamp(b.center.dot(normal), -1.0, 1.0));
        basinThinKm += b.depthKm * std::exp(-0.5 * (arc * arc) / (b.sigmaRad * b.sigmaRad));
      }
      const double rawTotalKm = std::clamp(17.8 + 11.2 * std::pow(interiorRank[i], 2.2) + 2.4 * reliefNoise, 16.4, 35.0);
      const double totalKm = basinThinKm > 0.0 ? std::max(16.8, rawTotalKm - basinThinKm) : rawTotalKm;
      const double lower = (totalKm * 0.58 * 1000.0) * 2900.0 * area;
      const double upper = (totalKm * 0.42 * 1000.0) * 2700.0 * area;
      double exchanged = upper * p.crustMixing * (0.5 + 0.5 * std::sin(9 * normal.dot(mixingAxis) + texture));
      parcel.layers.push_back({ 0, Mixture(exchanged, lower - exchanged, 0) });
      parcel.layers.push_back({ 0, Mixture(upper - exchanged, exchanged, 0) });
    }
    else
    {
      const double oceanKm = std::clamp(7.0 * (1.0 + 0.08 * reliefNoise), 5.5, 8.5);
      parcel.layers.push_back({ 0, Mixture(0, 0, oceanKm * 1000.0 * 3000.0 * area) });
    }
    if (controls.mantleKm > 0)
      parcel.mantle.push_back({ 0, Mixture(0, 0, controls.mantleKm * 1000 * 3300 * area) });
    for (auto& layer : parcel.layers)
      layer.origin = state.nextId++;
    for (auto& layer : parcel.mantle)
      layer.origin = state.nextId++;
    state.parcels.push_back(std::move(parcel));
  }

  // Initialize Goldschmidt-grouped regional geochemical provinces via conservative Sinkhorn-Knopp scaling.
  if (controls.partition.size() > 8 && !catalog.empty())
  {
    const int nCells = grid.Size();
    const int nElem = static_cast<int>(catalog.size());
    std::vector<Layer*> layers;
    std::vector<int> layerCell;
    layers.reserve(static_cast<size_t>(nCells) * 2);
    layerCell.reserve(static_cast<size_t>(nCells) * 2);
    for (int i = 0; i < nCells; ++i)
    {
      for (auto& layer : state.parcels[static_cast<size_t>(i)].layers)
      {
        layers.push_back(&layer);
        layerCell.push_back(i);
      }
    }
    const int nLayers = static_cast<int>(layers.size());
    if (nLayers > 0)
    {
      Math::FractalParameters provFbm{};
      provFbm.octaves = 3;
      provFbm.frequency = 3.2;
      provFbm.lacunarity = 2.15;
      provFbm.gain = 0.5;
      provFbm.basis = Math::NoiseBasis::Simplex;

      std::vector<std::array<double, 4>> groupNoise(static_cast<size_t>(nCells));
      for (int i = 0; i < nCells; ++i)
      {
        const Vec c = grid.Center(i);
        for (int g = 0; g < 4; ++g)
          groupNoise[static_cast<size_t>(i)][static_cast<size_t>(g)] =
            Math::Fbm3D(c, static_cast<std::uint64_t>(p.seed) ^ (0x9e3779b97f4a7c15ull * static_cast<std::uint64_t>(g + 1)), provFbm);
      }

      std::vector<int> elemGroup(static_cast<size_t>(nElem), 0);
      std::vector<bool> elemMajor(static_cast<size_t>(nElem), false);
      std::vector<std::uint64_t> elemSeed(static_cast<size_t>(nElem), 0);
      std::vector<Mixture> elemFrac(static_cast<size_t>(nElem));
      {
        int e = 0;
        for (const auto& [sym, entry] : catalog)
        {
          elemGroup[static_cast<size_t>(e)] = GeochemicalGroup(sym);
          elemMajor[static_cast<size_t>(e)] = IsMajorMatrixElement(sym);
          elemSeed[static_cast<size_t>(e)] = static_cast<std::uint64_t>(p.seed) ^ HashSymbol(sym);
          elemFrac[static_cast<size_t>(e)] = entry.fraction;
          ++e;
        }
      }

      // Precompute per-cell amplitude multipliers once per cell instead of per layer for L5 speed.
      Eigen::MatrixXd cellAmp(nCells, nElem);
      for (int i = 0; i < nCells; ++i)
      {
        const Vec c = grid.Center(i);
        for (int e = 0; e < nElem; ++e)
        {
          const double fGrp = groupNoise[static_cast<size_t>(i)][static_cast<size_t>(elemGroup[static_cast<size_t>(e)])];
          const double fEl = Math::Fbm3D(c, elemSeed[static_cast<size_t>(e)], provFbm);
          cellAmp(i, e) =
            elemMajor[static_cast<size_t>(e)] ? std::clamp(std::exp(0.04 * fGrp + 0.03 * fEl), 0.90, 1.12) : std::clamp(std::exp(0.25 * fGrp + 1.05 * fEl), 0.15, 6.5);
        }
      }

      Eigen::MatrixXd mat(nLayers, nElem);
      Eigen::VectorXd rowTarget(nLayers);
      Eigen::VectorXd colTarget = Eigen::VectorXd::Zero(nElem);

      for (int l = 0; l < nLayers; ++l)
      {
        const int cIdx = layerCell[static_cast<size_t>(l)];
        const Mixture& kg = layers[static_cast<size_t>(l)]->kg;
        rowTarget(l) = kg.sum();
        for (int e = 0; e < nElem; ++e)
        {
          const double baseMass = std::max(0.0, elemFrac[static_cast<size_t>(e)].dot(kg));
          colTarget(e) += baseMass;
          mat(l, e) = baseMass > 0.0 ? baseMass * cellAmp(cIdx, e) : 0.0;
        }
      }

      for (int iter = 0; iter < 16; ++iter)
      {
        for (int e = 0; e < nElem; ++e)
        {
          const double s = mat.col(e).sum();
          if (s > 0.0 && colTarget(e) > 0.0)
            mat.col(e) *= (colTarget(e) / s);
        }
        for (int l = 0; l < nLayers; ++l)
        {
          const double s = mat.row(l).sum();
          if (s > 0.0 && rowTarget(l) > 0.0)
            mat.row(l) *= (rowTarget(l) / s);
        }
      }

      for (int l = 0; l < nLayers; ++l)
        layers[static_cast<size_t>(l)]->elements = mat.row(l).transpose();
    }
  }
}

void Evolution::RestoreState(State restored)
{
  if (restored.parcels.size() != static_cast<size_t>(grid.Size()))
    throw std::invalid_argument("RestoreState parcel count does not match grid size");
  state = std::move(restored);
}

} // namespace Derivia::Geo
