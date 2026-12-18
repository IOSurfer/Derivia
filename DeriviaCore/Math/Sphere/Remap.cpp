#include "Remap.hpp"
#include <Eigen/Geometry>
#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>

namespace Derivia::Math
{
namespace
{
using Polygon = std::vector<Vec>;
void Clip(Polygon& p, Vec normal, Polygon& out)
{
  out.clear();
  Vec a = p.back();
  double x = a.dot(normal);
  for (auto b : p)
  {
    double y = b.dot(normal);
    if ((x < 0 && y > 0) || (x > 0 && y < 0))
      out.push_back((std::abs(y) * a + std::abs(x) * b).normalized());
    if (y >= 0)
      out.push_back(b);
    a = b;
    x = y;
  }
  p.swap(out);
}
double Area(const Polygon& p)
{
  double sum = 0;
  for (size_t i = 2; i < p.size(); ++i)
  {
    auto& a = p.front();
    auto& b = p[i - 1];
    auto& c = p[i];
    sum += 2 * std::atan2(std::abs(a.dot((b - a).cross(c - a))), 1 + a.dot(b) + b.dot(c) + c.dot(a));
  }
  return sum;
}
} // namespace
Remap ConservativeRemap(const SurfaceGrid& grid, std::span<const Vec> sites)
{
  if (sites.empty())
    throw std::invalid_argument("Missing source sites");
  std::vector<int> sorted(sites.size());
  std::iota(sorted.begin(), sorted.end(), 0);
  for (auto& p : sites)
    if (!(std::abs(p.squaredNorm() - 1) < 1e-10))
      throw std::invalid_argument("Expected unit sites");
  std::stable_sort(sorted.begin(), sorted.end(), [&](int a, int b) { return sites[a].x() < sites[b].x(); });
  std::vector<Polygon> cells(grid.Size());
  for (auto& e : grid.Edges())
    for (int id : { e.a, e.b })
    {
      cells[id].push_back(e.start);
      cells[id].push_back(e.end);
    }
  Remap rows(grid.Size());
  std::vector<double> totals(sites.size());
  Polygon piece, scratch;
  std::vector<int> candidates;
  for (int i = 0; i < grid.Size(); ++i)
  {
    auto& polygon = cells[i];
    Vec center = grid.Center(i), u = center.unitOrthogonal(), v = center.cross(u);
    auto angle = [&](Vec p) { return std::atan2(v.dot(p), u.dot(p)); };
    std::ranges::sort(polygon, {}, angle);
    polygon.erase(std::unique(polygon.begin(), polygon.end()), polygon.end());
    double r = 0;
    for (auto& p : polygon)
      r = std::max(r, (p - center).norm());
    // A site farther than nearest + 2r cannot win anywhere inside this cap.
    double nearest = 2;
    candidates.clear();
    auto mid = std::lower_bound(sorted.begin(), sorted.end(), center.x(), [&](int j, double x) { return sites[j].x() < x; });
    auto scan = [&](auto first, auto last)
    {
      for (; first != last; ++first)
      {
        int j = *first;
        if (std::abs(sites[j].x() - center.x()) > nearest + 2 * r + 1e-12)
          break;
        double d = (sites[j] - center).norm();
        nearest = std::min(nearest, d);
        if (d <= nearest + 2 * r + 1e-12)
          candidates.push_back(j);
      }
    };
    scan(mid, sorted.end());
    scan(std::make_reverse_iterator(mid), sorted.rend());
    std::erase_if(candidates, [&](int j) { return (sites[j] - center).norm() > nearest + 2 * r + 1e-12; });
    std::sort(candidates.begin(), candidates.end());
    double covered = 0;
    for (int j : candidates)
    {
      piece = polygon;
      int copies = 1;
      for (int k : candidates)
      {
        if (j == k)
          continue;
        Vec n = sites[j] - sites[k];
        if (n.isZero(0))
        {
          ++copies;
          continue;
        }
        Clip(piece, n, scratch);
        if (piece.size() < 3)
          break;
      }
      double a = Area(piece) / copies;
      if (a <= grid.SolidAngle(i) * 1e-13)
        continue;
      rows[i].push_back({ j, a, 0 });
      covered += a;
      totals[j] += a;
    }
    if (std::abs(covered - grid.SolidAngle(i)) > 1e-9 * grid.SolidAngle(i))
      throw std::runtime_error("Incomplete target coverage");
  }
  for (double a : totals)
    if (!(a > 0))
      throw std::runtime_error("Unresolved source territory");
  for (auto& row : rows)
    for (auto& e : row)
      e.fraction = e.steradians / totals[e.source];
  return rows;
}
} // namespace Derivia::Math
