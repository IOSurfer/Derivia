#include "Remap.hpp"
#include "DeriviaCore/Math/Spatial/KdTree.hpp"
#include <Eigen/Geometry>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <numeric>
#include <stdexcept>
#include <thread>
#include <unordered_set>

namespace Derivia::Math
{
namespace
{
using Polygon = std::vector<Vec>;

void Deduplicate(Polygon& p)
{
  if (p.empty())
    return;
  Polygon unique;
  unique.reserve(p.size());
  for (const auto& v : p)
    if (unique.empty() || (v - unique.back()).squaredNorm() > 1e-24)
      unique.push_back(v);
  while (unique.size() >= 2 && (unique.front() - unique.back()).squaredNorm() <= 1e-24)
    unique.pop_back();
  p.swap(unique);
}

void Clip(Polygon& p, Vec normal, Polygon& out)
{
  out.clear();
  if (p.empty())
    return;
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
  Deduplicate(out);
  p.swap(out);
}

double TriangleArea(Vec a, Vec b, Vec c)
{
  return 2 * std::atan2(std::abs(a.dot((b - a).cross(c - a))), 1 + a.dot(b) + b.dot(c) + c.dot(a));
}

double Area(const Polygon& p)
{
  double sum = 0;
  for (size_t i = 2; i < p.size(); ++i)
    sum += TriangleArea(p.front(), p[i - 1], p[i]);
  return sum;
}

Vec Centroid(const Polygon& p)
{
  Vec accum = Vec::Zero();
  for (size_t i = 2; i < p.size(); ++i)
  {
    double w = TriangleArea(p.front(), p[i - 1], p[i]);
    Vec tri = p.front() + p[i - 1] + p[i];
    if (tri.squaredNorm() > 0)
      accum += w * tri.normalized();
  }
  if (accum.squaredNorm() <= 1e-30)
  {
    for (const auto& v : p)
      accum += v;
  }
  return accum.normalized();
}

Polygon OrderCellPolygon(Polygon vertices, Vec center)
{
  TangentFrame frame = LocalFrame(center);
  auto angle = [&](Vec p) { return std::atan2(frame.north.dot(p), frame.east.dot(p)); };
  std::ranges::sort(vertices, {}, angle);
  Deduplicate(vertices);
  if (vertices.size() < 3)
    throw std::invalid_argument("Degenerate surface cell");
  return vertices;
}
} // namespace

TangentFrame LocalFrame(Vec direction)
{
  if (!direction.allFinite() || direction.isZero(0))
    throw std::invalid_argument("Invalid direction");
  Vec up = direction.normalized();
  Vec rawEast(-up.y(), up.x(), 0.0);
  Vec east = rawEast.squaredNorm() > 1e-24 ? rawEast.normalized() : Vec(0.0, 1.0, 0.0);
  Vec north = up.cross(east).normalized();
  return { east, north, up };
}

Eigen::Vector2d TangentOffset(const TangentFrame& frame, Vec direction, double scale)
{
  if (!direction.allFinite() || direction.isZero(0) || !std::isfinite(scale) || !(scale > 0))
    throw std::invalid_argument("Invalid tangent projection argument");
  Vec unit = direction.normalized();
  double denom = unit.dot(frame.up);
  if (!(denom > 1e-12))
    throw std::invalid_argument("Direction outside open tangent hemisphere");
  return scale * Eigen::Vector2d(unit.dot(frame.east) / denom, unit.dot(frame.north) / denom);
}

std::vector<std::vector<Vec>> CellPolygons(const SurfaceGrid& grid)
{
  std::vector<Polygon> cells(grid.Size());
  for (const auto& e : grid.Edges())
    for (int id : { e.a, e.b })
    {
      cells[id].push_back(e.start);
      cells[id].push_back(e.end);
    }
  for (int i = 0; i < grid.Size(); ++i)
    cells[i] = OrderCellPolygon(std::move(cells[i]), grid.Center(i));
  return cells;
}

Remap ConservativeRemap(const SurfaceGrid& grid, std::span<const Vec> sites)
{
  if (sites.empty())
    throw std::invalid_argument("Missing source sites");
  for (auto& p : sites)
    if (!(std::abs(p.squaredNorm() - 1) < 1e-10))
      throw std::invalid_argument("Expected unit sites");

  Spatial::KdTree3 siteTree;
  siteTree.Build(sites, 12);

  auto cells = CellPolygons(grid);
  const int nGrid = grid.Size();
  Remap rows(nGrid);
  std::vector<double> totals(sites.size(), 0.0);

  auto processRange = [&](int iBegin, int iEnd, std::vector<double>& localTotals, std::atomic<bool>& failed)
  {
    Polygon piece, scratch;
    std::vector<int> candidates;
    candidates.reserve(32);
    for (int i = iBegin; i < iEnd; ++i)
    {
      if (failed.load(std::memory_order_relaxed))
        return;
      const auto& polygon = cells[i];
      Vec center = grid.Center(i);
      double r = 0.0;
      for (auto& p : polygon)
        r = std::max(r, (p - center).norm());
      // A site farther than nearest + 2r cannot win anywhere inside this cap.
      const auto nn = siteTree.Nearest(center);
      const double nearest = (nn.index >= 0) ? std::sqrt(std::max(0.0, nn.distSq)) : 2.0;
      const double searchR = nearest + 2.0 * r + 1e-12;
      candidates.clear();
      siteTree.RadiusSearch(center,
                            searchR,
                            [&](int idx, double)
                            {
                              candidates.push_back(idx);
                              return true;
                            });
      std::sort(candidates.begin(), candidates.end());
      double covered = 0.0;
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
        rows[i].push_back({ j, a, 0.0 });
        covered += a;
        localTotals[j] += a;
      }
      if (std::abs(covered - grid.SolidAngle(i)) > 1e-9 * grid.SolidAngle(i))
      {
        failed.store(true, std::memory_order_relaxed);
        return;
      }
    }
  };

  std::atomic<bool> failed{ false };
  const unsigned int nThreads = (nGrid >= 4096) ? std::min(8u, std::max(1u, std::thread::hardware_concurrency())) : 1u;
  if (nThreads <= 1u)
  {
    processRange(0, nGrid, totals, failed);
  }
  else
  {
    std::vector<std::vector<double>> threadTotals(nThreads, std::vector<double>(sites.size(), 0.0));
    std::vector<std::thread> workers;
    workers.reserve(nThreads);
    for (unsigned int t = 0; t < nThreads; ++t)
    {
      const int i0 = static_cast<int>((static_cast<size_t>(nGrid) * t) / nThreads);
      const int i1 = static_cast<int>((static_cast<size_t>(nGrid) * (t + 1)) / nThreads);
      workers.emplace_back([&, t, i0, i1]() { processRange(i0, i1, threadTotals[t], failed); });
    }
    for (auto& th : workers)
      th.join();
    for (unsigned int t = 0; t < nThreads; ++t)
      for (size_t s = 0; s < sites.size(); ++s)
        totals[s] += threadTotals[t][s];
  }

  if (failed.load())
    throw std::runtime_error("Incomplete target coverage");
  for (double a : totals)
    if (!(a > 0))
      throw std::runtime_error("Unresolved source territory");
  for (auto& row : rows)
    for (auto& e : row)
      e.fraction = e.steradians / totals[e.source];
  return rows;
}

std::vector<SubcellPatch> SubdivideCell(std::span<const Vec> cellBoundary,
                                        Vec cellCenter,
                                        double cellSolidAngle,
                                        int resolution,
                                        std::span<const Vec> sites,
                                        std::span<const Overlap> cellOverlaps)
{
  if (resolution < 1 || resolution > 32)
    throw std::invalid_argument("Invalid subcell resolution");
  if (cellBoundary.size() < 3 || !std::isfinite(cellSolidAngle) || !(cellSolidAngle > 0))
    throw std::invalid_argument("Invalid cell geometry");
  if (cellOverlaps.empty())
    throw std::invalid_argument("Missing cell overlaps");

  std::unordered_set<int> seenSources;
  for (const auto& e : cellOverlaps)
  {
    if (e.source < 0 || e.source >= static_cast<int>(sites.size()) || !seenSources.insert(e.source).second || !std::isfinite(e.steradians) || !(e.steradians > 0)
        || !std::isfinite(e.fraction) || !(e.fraction > 0) || e.fraction > 1 + 1e-12)
      throw std::invalid_argument("Invalid cell overlap entry");
    if (!(std::abs(sites[e.source].squaredNorm() - 1) < 1e-10))
      throw std::invalid_argument("Expected unit sites");
  }

  TangentFrame frame = LocalFrame(cellCenter);
  double minX = 0, maxX = 0, minY = 0, maxY = 0;
  for (size_t v = 0; v < cellBoundary.size(); ++v)
  {
    Eigen::Vector2d pt = TangentOffset(frame, cellBoundary[v], 1.0);
    if (v == 0)
    {
      minX = maxX = pt.x();
      minY = maxY = pt.y();
    }
    else
    {
      minX = std::min(minX, pt.x());
      maxX = std::max(maxX, pt.x());
      minY = std::min(minY, pt.y());
      maxY = std::max(maxY, pt.y());
    }
  }
  if (!(maxX > minX && maxY > minY))
    throw std::invalid_argument("Degenerate cell tangent bounds");

  std::vector<SubcellPatch> patches;
  patches.reserve(static_cast<size_t>(resolution) * resolution);
  Polygon tile, scratch;
  double tileSum = 0;

  for (int northIndex = 0; northIndex < resolution; ++northIndex)
  {
    double y0 = minY + (maxY - minY) * northIndex / resolution;
    double y1 = minY + (maxY - minY) * (northIndex + 1) / resolution;
    for (int eastIndex = 0; eastIndex < resolution; ++eastIndex)
    {
      tile.assign(cellBoundary.begin(), cellBoundary.end());
      if (resolution > 1)
      {
        double x0 = minX + (maxX - minX) * eastIndex / resolution;
        double x1 = minX + (maxX - minX) * (eastIndex + 1) / resolution;
        Clip(tile, frame.east - x0 * frame.up, scratch);
        if (tile.size() < 3)
          continue;
        Clip(tile, x1 * frame.up - frame.east, scratch);
        if (tile.size() < 3)
          continue;
        Clip(tile, frame.north - y0 * frame.up, scratch);
        if (tile.size() < 3)
          continue;
        Clip(tile, y1 * frame.up - frame.north, scratch);
        if (tile.size() < 3)
          continue;
      }
      double area = Area(tile);
      if (area <= cellSolidAngle * 1e-13)
        continue;
      tileSum += area;
      patches.push_back({ eastIndex, northIndex, Centroid(tile), area, tile, {} });
    }
  }
  if (patches.empty() || std::abs(tileSum - cellSolidAngle) > 1e-9 * cellSolidAngle)
    throw std::runtime_error("Incomplete subcell partition");

  const size_t nPatches = patches.size();
  const size_t nSources = cellOverlaps.size();
  std::vector<std::vector<double>> rawAreas(nPatches, std::vector<double>(nSources, 0.0));
  std::vector<double> sourceSums(nSources, 0.0);

  Polygon piece;
  for (size_t m = 0; m < nSources; ++m)
  {
    int j = cellOverlaps[m].source;
    size_t bestQ = 0;
    double bestArea = -1.0;
    for (size_t q = 0; q < nPatches; ++q)
    {
      piece = patches[q].boundary;
      int copies = 1;
      for (size_t other = 0; other < nSources; ++other)
      {
        int k = cellOverlaps[other].source;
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
      double a = piece.size() >= 3 ? Area(piece) / copies : 0.0;
      if (a > bestArea)
      {
        bestArea = a;
        bestQ = q;
      }
      if (a > patches[q].solidAngle * 1e-13)
      {
        rawAreas[q][m] = a;
        sourceSums[m] += a;
      }
    }
    if (!(sourceSums[m] > 0))
    {
      if (bestArea > 0)
      {
        rawAreas[bestQ][m] = bestArea;
        sourceSums[m] = bestArea;
      }
      else
        throw std::runtime_error("Unresolved source overlap in subcell");
    }
  }

  for (size_t q = 0; q < nPatches; ++q)
  {
    double patchCovered = 0;
    for (size_t m = 0; m < nSources; ++m)
    {
      double a = rawAreas[q][m];
      if (!(a > 0))
        continue;
      patchCovered += a;
      patches[q].overlaps.push_back({ cellOverlaps[m].source, a, cellOverlaps[m].fraction * (a / sourceSums[m]) });
    }
    if (patches[q].overlaps.empty() || std::abs(patchCovered - patches[q].solidAngle) > 1e-8 * patches[q].solidAngle)
      throw std::runtime_error("Incomplete subcell source coverage");
  }
  return patches;
}

std::vector<SubcellPatch> SubdivideCell(const SurfaceGrid& target, int cell, int resolution, std::span<const Vec> sites, std::span<const Overlap> cellOverlaps)
{
  if (cell < 0 || cell >= target.Size())
    throw std::out_of_range("Cell index out of range");
  Polygon boundary;
  for (const auto& e : target.Edges())
    if (e.a == cell || e.b == cell)
    {
      boundary.push_back(e.start);
      boundary.push_back(e.end);
    }
  boundary = OrderCellPolygon(std::move(boundary), target.Center(cell));
  return SubdivideCell(boundary, target.Center(cell), target.SolidAngle(cell), resolution, sites, cellOverlaps);
}
} // namespace Derivia::Math
