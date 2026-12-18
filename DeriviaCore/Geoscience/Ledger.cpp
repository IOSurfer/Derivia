#include "Evolution.hpp"
#include "DeriviaCore/Math/Sphere/Coordinates.hpp"
#include <stdexcept>
#include <utility>
#include <cmath>

namespace Derivia::Geo
{
const std::vector<Layer>& Parcel::Stack(Reservoir r) const
{
  switch (r)
  {
    case Reservoir::Crust: return layers;
    case Reservoir::Mantle: return mantle;
    case Reservoir::Melt: return melt;
    case Reservoir::Fluid: return fluid;
  }
  throw std::invalid_argument("Unknown reservoir");
}
std::vector<Layer>& Parcel::Stack(Reservoir r)
{
  return const_cast<std::vector<Layer>&>(std::as_const(*this).Stack(r));
}

namespace
{
Eigen::VectorXd Expand(const Catalog& catalog, const Mixture& kg)
{
  Eigen::VectorXd mass(catalog.size());
  int i = 0;
  for (auto& [symbol, entry] : catalog)
    mass[i++] = entry.fraction.dot(kg);
  return mass;
}

Eigen::VectorXd Extract(Layer& layer, const Catalog& catalog, const Processes& controls, Process process, double fraction, double remainder)
{
  bool separate = process == Process::Melting || process == Process::Leaching;
  if (!layer.elements.size() && !separate)
    return {};
  if (catalog.empty())
    throw std::invalid_argument("Fractionation requires a catalog");
  if (!layer.elements.size())
    layer.elements = Expand(catalog, layer.kg);
  if (remainder == 0)
    return layer.elements;
  // Compute the smaller phase directly, avoiding subtraction of nearly equal inventories.
  const bool residual = remainder < fraction;
  double small = residual ? remainder : fraction;
  Eigen::VectorXd moved = layer.elements * small;
  if (separate)
  {
    // Solve for the extraction fraction so differentiated elements still sum to the requested bulk mass.
    Eigen::ArrayXd d = Eigen::ArrayXd::Ones(catalog.size());
    int i = 0;
    for (auto& [symbol, entry] : catalog)
    {
      auto it = controls.partition.find(symbol);
      if (it != controls.partition.end())
        d[i] = it->second;
      ++i;
    }
    if (residual)
      d = d.inverse();
    double low = 0, high = std::min(1., small * std::max(1., d.maxCoeff())), target = layer.elements.sum() * small;
    for (int iteration = 0; iteration < 60; ++iteration)
    {
      double f = (low + high) / 2;
      moved = layer.elements.array() * (f / (d * (1 - f) + f));
      if (moved.sum() < target)
        low = f;
      else
        high = f;
    }
  }
  if (residual)
  {
    Eigen::VectorXd product = layer.elements - moved;
    layer.elements = std::move(moved);
    return product;
  }
  layer.elements -= moved;
  return moved;
}
} // namespace

Eigen::VectorXd State::Elements(const Catalog& catalog) const
{
  Eigen::VectorXd total = Eigen::VectorXd::Zero(catalog.size());
  Mixture unaltered = Mixture::Zero();
  for (auto& parcel : parcels)
    for (auto r : { Reservoir::Crust, Reservoir::Mantle, Reservoir::Melt, Reservoir::Fluid })
      for (auto& l : parcel.Stack(r))
      {
        if (!l.kg.allFinite() || l.kg.minCoeff() < 0)
          throw std::domain_error("Invalid layer mass");
        if (!l.elements.size())
          unaltered += l.kg;
        else
        {
          if (l.elements.size() != total.size() || !l.elements.allFinite() || l.elements.minCoeff() < 0
              || std::abs(l.elements.sum() - l.kg.sum()) > 1e-9 * std::max(1., l.kg.sum()))
            throw std::domain_error("Invalid elemental mass origin=" + std::to_string(l.origin) + " sum=" + std::to_string(l.elements.sum()) + " kg=" + std::to_string(l.kg.sum())
                                    + " minimum=" + std::to_string(l.elements.minCoeff()));
          total += l.elements;
        }
      }
  return total + Expand(catalog, unaltered);
}

std::vector<Event> Evolution::Advance(double dt, std::span<const Operator> processes)
{
  if (!(dt > 0 && dt <= 100))
    throw std::invalid_argument("Invalid step duration");
  State next = state;
  next.timeMyr += dt;
  std::vector<std::vector<size_t>> members(next.omega.size());
  for (size_t i = 0; i < next.parcels.size(); ++i)
    members.at(next.parcels[i].plate).push_back(i);
  for (size_t plate = 0; plate < members.size(); ++plate)
  {
    const auto& ids = members[plate];
    Math::Vertices points(3, ids.size());
    for (size_t j = 0; j < ids.size(); ++j)
      points.col(j) = next.parcels[ids[j]].normal;
    points = Math::RotateBatch(points, next.omega[plate], dt);
    points.colwise().normalize();
    for (size_t j = 0; j < ids.size(); ++j)
      next.parcels[ids[j]].normal = points.col(j);
  }
  std::vector<Transfer> requests;
  const Step step(next, grid, radius, dt);
  for (auto& op : processes)
  {
    auto batch = op(step);
    requests.insert(requests.end(), batch.begin(), batch.end());
  }
  std::vector<Event> events;
  for (auto request : requests)
  {
    auto [from, to, kg, kind, source, destination, speed, target] = request;
    if (kind == Process::Relocation)
    {
      if (from != to || kg != 0)
        throw std::invalid_argument("Invalid relocation");
      next.parcels.at(from).normal = grid.Center(target);
      events.push_back({ next.timeMyr, from, to, 0, Mixture::Zero(), kind, source, destination, next.nextId++, 0, 0, {}, target });
      continue;
    }
    if (from < 0 || from >= grid.Size() || to < 0 || to >= grid.Size() || (from == to && source == destination) || !std::isfinite(speed))
      throw std::invalid_argument("Invalid endpoints");
    if (kind == Process::Transform && kg == 0)
    {
      events.push_back({ next.timeMyr, from, to, 0, Mixture::Zero(), kind, source, destination, next.nextId++, 0, speed, {} });
      continue;
    }
    if (!(kg > 0 && std::isfinite(kg)))
      throw std::invalid_argument("Invalid transfer mass");
    auto& layers = next.parcels.at(from).Stack(source);
    while (kg > 0)
    {
      if (layers.empty())
        throw std::domain_error("Overdrawn parcel");
      auto& top = layers.back();
      double available = top.kg.sum();
      double amount = std::min(kg, available);
      double fraction = amount / available;
      Mixture moved = top.kg * fraction;
      double remainder = (available - amount) / available;
      auto elements = Extract(top, catalog, controls, kind, fraction, remainder);
      events.push_back({ next.timeMyr, from, to, top.depositedMyr, moved, kind, source, destination, next.nextId++, top.origin, speed, std::move(elements) });
      if (amount == available)
        layers.pop_back();
      else
        top.kg *= remainder;
      kg -= amount;
    }
  }
  for (auto& e : events)
    if (e.parent)
      next.parcels[e.to].Stack(e.destination).push_back({ e.timeMyr, e.kg, e.id, e.elements });
  auto before = state.Inventory(), after = next.Inventory();
  if (!after.allFinite() || ((before - after).cwiseAbs().array() > 1e-10 * before.array().max(1.)).any())
    throw std::logic_error("Mass balance failed");
  auto initial = state.Elements(catalog), final = next.Elements(catalog);
  if (((initial - final).cwiseAbs().array() > 1e-10 * initial.array().max(1.)).any())
    throw std::logic_error("Element balance failed");
  state = std::move(next);
  return events;
}
} // namespace Derivia::Geo
