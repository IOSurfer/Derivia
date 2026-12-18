#include "Chunks.hpp"
namespace Derivia::Geo
{
ChunkIndex::ChunkIndex(const Math::SurfaceGrid& grid, const State& state, double radius)
  : snapshot(state)
  , radiusSquared(radius * radius)
{
  std::vector<Vec> sites;
  for (auto& p : state.parcels)
    sites.push_back(p.normal);
  rows = Math::ConservativeRemap(grid, sites);
  for (int i = 0; i < grid.Size(); ++i)
  {
    centers.push_back(grid.Center(i));
    areas.push_back(grid.CellArea(i, radius));
  }
}
Chunk ChunkIndex::Generate(int cell) const
{
  Chunk result{ cell, centers.at(cell), areas.at(cell), snapshot.timeMyr, {} };
  for (auto& e : rows.at(cell))
  {
    const auto& p = snapshot.parcels[e.source];
    auto scale = [&](std::vector<Layer> stack)
    {
      for (auto& layer : stack)
      {
        layer.kg *= e.fraction;
        layer.elements *= e.fraction;
      }
      return stack;
    };
    result.columns.push_back({ e.source, p.plate, e.steradians * radiusSquared, scale(p.layers), scale(p.mantle), scale(p.melt), scale(p.fluid) });
  }
  return result;
}
} // namespace Derivia::Geo
