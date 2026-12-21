#include "Grid.hpp"
#include <Eigen/Geometry>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <unordered_map>

namespace Derivia::Math
{
namespace
{
using Face = std::array<int, 3>;
inline std::uint64_t EdgeKey(int u, int v) noexcept
{
  return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(u)) << 32) | static_cast<std::uint64_t>(static_cast<std::uint32_t>(v));
}
double Arc(Vec a, Vec b)
{
  return std::atan2(a.cross(b).norm(), a.dot(b));
}
double Triangle(Vec a, Vec b, Vec c)
{
  return 2 * std::atan2(std::abs(a.dot(b.cross(c))), 1 + a.dot(b) + b.dot(c) + c.dot(a));
}
} // namespace

double SurfaceGrid::CellArea(int cell, double radius) const
{
  if (!(radius > 0 && std::isfinite(radius)))
    throw std::invalid_argument("Invalid radius");
  return SolidAngle(cell) * radius * radius;
}

Icosphere::Icosphere(int level)
{
  if (level < 0 || level > 7)
    throw std::invalid_argument("Invalid icosphere level");
  const size_t finalSiteCount = static_cast<size_t>(10) * (size_t{ 1 } << (2 * level)) + 2;
  sites.reserve(finalSiteCount);
  const double phi = (1 + std::sqrt(5.)) / 2;
  for (double x : { -1., 1. })
    for (double y : { -phi, phi })
      for (Vec p : { Vec(0, x, y), Vec(x, y, 0), Vec(y, 0, x) })
        sites.push_back(p.normalized());
  std::vector<Face> faces;
  faces.reserve(20);
  auto linked = [&](int a, int b) { return sites[a].dot(sites[b]) > 0; };
  for (int i = 0; i < 12; ++i)
    for (int j = 0; j < i; ++j)
      for (int k = 0; k < j; ++k)
        if (linked(i, j) && linked(j, k) && linked(i, k))
          faces.push_back({ i, j, k });

  levels.reserve(static_cast<size_t>(level) + 1);
  for (int depth = 0; depth <= level; ++depth)
  {
    auto& neighbors = levels.emplace_back(Size());
    for (auto& nb : neighbors)
      nb.reserve(6);
    std::unordered_map<std::uint64_t, int> halves;
    halves.reserve(faces.size() * 2);
    std::vector<Face> next;
    if (depth < level)
      next.reserve(faces.size() * 4);
    else
    {
      areas.resize(Size());
      edges.reserve((faces.size() * 3) / 2);
    }
    std::unordered_map<std::uint64_t, Vec> first;
    if (depth == level)
      first.reserve(faces.size() * 2);
    for (auto face : faces)
    {
      auto [a, b, c] = face;
      Vec corner = (sites[b] - sites[a]).cross(sites[c] - sites[a]).normalized();
      if (corner.dot(sites[a]) < 0)
        corner = -corner;
      Face mid{};
      for (int i = 0; i < 3; ++i)
      {
        auto [u, v] = std::minmax(face[i], face[(i + 1) % 3]);
        const std::uint64_t key = EdgeKey(u, v);
        auto [it, fresh] = halves.emplace(key, Size());
        if (fresh)
        {
          neighbors[u].push_back(v);
          neighbors[v].push_back(u);
          if (depth < level)
            sites.push_back((sites[u] + sites[v]).normalized());
          else
            first.emplace(key, corner);
        }
        else if (depth == level)
        {
          const auto& other = first.at(key);
          edges.push_back({ u, v, other, corner, Arc(other, corner), Arc(sites[u], sites[v]) });
          for (int id : { u, v })
            areas[id] += Triangle(sites[id], other, corner);
        }
        mid[i] = it->second;
      }
      if (depth < level)
      {
        auto [x, y, z] = mid;
        next.insert(next.end(), { { a, x, z }, { b, y, x }, { c, z, y }, { x, y, z } });
      }
    }
    faces.swap(next);
  }
  // A cyclic stencil allows callers to walk the boundary without re-sorting.
  for (int i = 0; i < Size(); ++i)
  {
    Vec u = sites[i].unitOrthogonal(), v = sites[i].cross(u);
    auto angle = [&](int j) { return std::atan2(v.dot(sites[j]), u.dot(sites[j])); };
    std::ranges::sort(levels.back()[i], {}, angle);
  }
}

int Icosphere::Locate(Vec p) const
{
  if (!p.allFinite() || p.isZero(0))
    throw std::invalid_argument("Invalid direction");
  p /= p.cwiseAbs().maxCoeff();
  int best = 0;
  double score = p.dot(sites[0]);
  // Coarse sites retain their IDs. On the convex hull a linear objective has no spurious local maxima.
  for (const auto& graph : levels)
  {
    int prev;
    do
    {
      prev = best;
      for (int i : graph[prev])
      {
        double value = p.dot(sites[i]);
        if (value > score || (value == score && i < best))
        {
          score = value;
          best = i;
        }
      }
    } while (prev != best);
  }
  return best;
}

std::vector<double> DiffusiveFlux(const SurfaceGrid& grid, std::span<const double> f, double k)
{
  if (f.size() != grid.Size() || !(k >= 0 && std::isfinite(k)))
    throw std::invalid_argument("Invalid diffusion inputs");
  std::vector<double> result;
  result.reserve(grid.Edges().size());
  for (const auto& edge : grid.Edges())
  {
    double rate = k * (f[edge.a] - f[edge.b]) * (edge.width / edge.distance);
    if (!std::isfinite(rate))
      throw std::invalid_argument("Nonfinite flux");
    result.push_back(rate);
  }
  return result;
}

std::vector<double> NetInflow(const SurfaceGrid& grid, std::span<const double> rates)
{
  if (rates.size() != grid.Edges().size())
    throw std::invalid_argument("Invalid edge count");
  std::vector<double> result(grid.Size());
  size_t i = 0;
  for (const auto& e : grid.Edges())
  {
    double rate = rates[i++];
    if (!std::isfinite(rate))
      throw std::invalid_argument("Nonfinite flux");
    result[e.a] -= rate;
    result[e.b] += rate;
  }
  return result;
}
} // namespace Derivia::Math
