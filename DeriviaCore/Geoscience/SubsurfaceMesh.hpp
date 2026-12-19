#pragma once
#include "Chunks.hpp"
#include "Hydrogeology.hpp"
#include "Petrology.hpp"
#include "Surface.hpp"
#include <span>
#include <string>
#include <vector>

namespace Derivia::Geo
{
enum class SubsurfaceFeature
{
  KarstCave,
  OreBody,
  HydrothermalVein
};

struct SubsurfaceVertex
{
  double eastMeters = 0.0;
  double northMeters = 0.0;
  double elevationMeters = 0.0;
};

struct SubsurfaceTriangle
{
  int v0 = 0;
  int v1 = 0;
  int v2 = 0;
  Math::Vec normal;
  SubsurfaceFeature feature = SubsurfaceFeature::KarstCave;
  LithologyClass lithology = LithologyClass::Basaltic;
  DepositClass deposit = DepositClass::UnenrichedHost;
  std::string label;
};

/// 3D faceted cave-conduit and mineralized ore-body geometry extracted from underground karst & strata.
struct SubsurfaceVolume
{
  int cell = 0;
  int caveChamberCount = 0;
  int oreBodyCount = 0;
  int boundaryPortalCount = 0;
  std::vector<SubsurfaceVertex> vertices;
  std::vector<SubsurfaceTriangle> triangles;
};

/// Generate explorable 3D faceted karst cave conduits and ore-body/vein meshes for a LocalChunk.
SubsurfaceVolume BuildSubsurfaceMesh(const LocalChunk& chunk,
                                     const LocalAquifer& aquifer,
                                     const Catalog* catalog = nullptr,
                                     std::span<const Event> events = {},
                                     const PetrologyCatalog* rules = nullptr);

/// Generate a 3D subsurface mesh with aligned karst/vein portal connectors across shared neighbor Voronoi edges.
SubsurfaceVolume BuildSeamlessSubsurfaceMesh(const Math::SurfaceGrid& grid,
                                             const ChunkIndex& chunks,
                                             const PlanetarySurface& surface,
                                             int cell,
                                             const LocalAquifer& aquifer,
                                             const Catalog* catalog = nullptr,
                                             std::span<const Event> events = {},
                                             const PetrologyCatalog* rules = nullptr);

/// Export SubsurfaceVolume as a grouped Wavefront OBJ string (karst_caves / ore_bodies).
std::string ExportSubsurfaceOBJ(const SubsurfaceVolume& volume);
} // namespace Derivia::Geo
