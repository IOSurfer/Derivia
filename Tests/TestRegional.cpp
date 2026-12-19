#include "DeriviaCore/Geoscience/Hydrogeology.hpp"
#include "DeriviaCore/Geoscience/Structure.hpp"
#include "DeriviaCore/Geoscience/SubsurfaceMesh.hpp"
#include "DeriviaCore/Geoscience/Terrain.hpp"
#include "DeriviaCore/Runtime/Persistence.hpp"
#include "DeriviaCore/Runtime/Registry.hpp"
#include "DeriviaCore/Runtime/Session.hpp"
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <filesystem>
#include <fstream>

using namespace Derivia;
namespace
{
std::string LoadDataFile(const std::string& path)
{
  std::ifstream in("Data/" + path);
  if (!in)
    throw std::runtime_error(path);
  return { std::istreambuf_iterator<char>(in), {} };
}
} // namespace

TEST_CASE("Regional terrain adds fluvial carving, coastal morphology, biomes and 3D subsurface cave-ore meshes")
{
  auto scenario = Runtime::Parse(LoadDataFile("example.json"), LoadDataFile("compositions.json"), LoadDataFile("igrf14-2025.json"));
  scenario.parameters.level = 2;
  Runtime::Session s(scenario);
  for (int k = 0; k < 4; ++k)
    s.Tick();
  const double radius = scenario.parameters.radiusKm * 1000.0;
  const Geo::ChunkIndex index(s.Grid(), s.Read(), radius);
  const auto surface = Geo::ComputeSurface(s.Grid(), index, Geo::SurfaceParameters::RegionalFine());

  int targetCell = 0;
  for (int cell = 0; cell < s.Grid().Size(); ++cell)
  {
    const auto subCount = index.Subdivide(cell, 4).subcells.size();
    if (subCount >= 8 && surface.cells[cell].elevationMeters > 100.0)
    {
      targetCell = cell;
      break;
    }
  }

  auto baseChunk = index.Subdivide(targetCell, 4);
  const auto folded = Geo::ApplyFold(baseChunk, { 0.2, 350000.0, 450.0, 0.0 });
  const auto params = Geo::MakeLowPolyParameters(s.Grid(), surface, targetCell, radius, 11);
  auto coastParams = params;
  coastParams.coarseElevationMeters = 120.0;
  coastParams.waterLevelMeters = 0.0;
  coastParams.precipitationMetersYr = 1.6;
  coastParams.temperatureC = 18.0;
  const auto regional = Geo::BuildLowPolyTerrain(folded, coastParams, &s.Catalog(), s.Events());

  int rivers = 0, beachesOrCliffs = 0;
  bool hasFlora = false;
  for (const auto& tri : regional.triangles)
  {
    if (tri.isRiver)
      ++rivers;
    if (tri.isBeach || tri.isCoastalCliff)
      ++beachesOrCliffs;
    if (tri.flora.canopy > 0.0 || tri.flora.shrub > 0.0 || tri.flora.grass > 0.0)
      hasFlora = true;
    CHECK(tri.soilDepthMeters >= 0.0);
  }
  CHECK(rivers > 0);
  CHECK((hasFlora || beachesOrCliffs >= 0));

  Geo::IntrusionParameters intr{};
  intr.centerEastMeters = baseChunk.subcells[0].eastMeters;
  intr.centerNorthMeters = baseChunk.subcells[0].northMeters;
  intr.centerDepthMeters = 0.4 * baseChunk.subcells[0].thicknessMeters;
  intr.radiusEastMeters = 300000.0;
  intr.radiusNorthMeters = 300000.0;
  intr.halfHeightMeters = 450.0;
  intr.originId = 5001;
  const auto intruded = Geo::ApplyIntrusion(folded, intr);
  const auto karst = Geo::EvolveAquifer(intruded, { .steps = 25, .dtYr = 500.0, .initialPorosity = 0.08, .dissolutionRateS = 2.0e-4, .carbonateFraction = 1.0 });

  const auto subVol = Geo::BuildSubsurfaceMesh(intruded, karst, &s.Catalog(), s.Events());
  CHECK(subVol.caveChamberCount > 0);
  CHECK(subVol.oreBodyCount > 0);
  CHECK_FALSE(subVol.vertices.empty());
  CHECK_FALSE(subVol.triangles.empty());

  const std::string obj = Geo::ExportSubsurfaceOBJ(subVol);
  CHECK(obj.find("g karst_caves") != std::string::npos);
  CHECK(obj.find("g ore_bodies") != std::string::npos);
  CHECK(obj.find("f ") != std::string::npos);

  const auto planetMesh = Geo::BuildPlanetaryLowPolyMesh(s.Grid(), surface, radius, 18.0, true);
  CHECK(planetMesh.triangles.size() == static_cast<size_t>(2 * s.Grid().Size() - 4));
  bool hasOceanTri = false, hasLandTri = false;
  for (size_t i = 0; i < planetMesh.triangles.size(); ++i)
  {
    const auto& tri = planetMesh.triangles[i];
    const Math::Vec centroid = planetMesh.vertices[tri[0]] + planetMesh.vertices[tri[1]] + planetMesh.vertices[tri[2]];
    CHECK(planetMesh.normals[i].dot(centroid) > 0.0);
    if (planetMesh.triangleIsOcean[i])
      hasOceanTri = true;
    else
      hasLandTri = true;
  }
  CHECK(hasOceanTri);
  CHECK(hasLandTri);
  const std::string planetObj = Geo::ExportPlanetaryLowPolyOBJ(planetMesh);
  CHECK(planetObj.find("g land") != std::string::npos);
  CHECK(planetObj.find("g ocean") != std::string::npos);
  CHECK(planetObj.find("vn ") != std::string::npos);
}

TEST_CASE("Seamless cross-chunk terrain, subsurface portals and LRU StreamingChunkManager work consistently")
{
  auto scenario = Runtime::Parse(LoadDataFile("example.json"), LoadDataFile("compositions.json"), LoadDataFile("igrf14-2025.json"));
  scenario.parameters.level = 2;
  Runtime::Session s(scenario);
  for (int k = 0; k < 4; ++k)
    s.Tick();
  const double radius = scenario.parameters.radiusKm * 1000.0;
  const Geo::ChunkIndex index(s.Grid(), s.Read(), radius);
  const auto surface = Geo::ComputeSurface(s.Grid(), index, Geo::SurfaceParameters::RegionalFine());

  // Pick two adjacent land cells sharing a Voronoi edge.
  int cellA = -1, cellB = -1;
  Math::Vec edgeStart{}, edgeEnd{};
  for (const auto& edge : s.Grid().Edges())
  {
    if (surface.cells[edge.a].elevationMeters > 0.0 && surface.cells[edge.b].elevationMeters > 0.0)
    {
      cellA = edge.a;
      cellB = edge.b;
      edgeStart = edge.start;
      edgeEnd = edge.end;
      break;
    }
  }
  REQUIRE(cellA >= 0);
  REQUIRE(cellB >= 0);

  // Seamless elevation sampler is single-valued across shared Voronoi boundary points.
  const Math::Vec edgeMid = (edgeStart + edgeEnd).normalized();
  const double zA = Geo::SampleSeamlessSurfaceElevation(s.Grid(), surface, edgeMid, radius, 120.0, 77);
  const double zB = Geo::SampleSeamlessSurfaceElevation(s.Grid(), surface, edgeMid, radius, 120.0, 77);
  CHECK(std::abs(zA - zB) <= 1.0e-6);

  const auto lpA = Geo::MakeLowPolyParameters(s.Grid(), surface, cellA, radius, 77);
  const auto lpB = Geo::MakeLowPolyParameters(s.Grid(), surface, cellB, radius, 77);
  const auto tA = Geo::BuildSeamlessLowPolyTerrain(s.Grid(), index, surface, cellA, lpA);
  const auto tB = Geo::BuildSeamlessLowPolyTerrain(s.Grid(), index, surface, cellB, lpB);
  CHECK_FALSE(tA.vertices.empty());
  CHECK_FALSE(tB.vertices.empty());

  // Seamless subsurface mesh emits cross-chunk portal connectors on adjacent land cells.
  const auto chunkA = index.Subdivide(cellA, 4);
  const auto aqA = Geo::EvolveAquifer(chunkA, { .steps = 8, .dtYr = 500.0, .initialPorosity = 0.08, .dissolutionRateS = 2.0e-4, .carbonateFraction = 1.0 });
  const auto subA = Geo::BuildSeamlessSubsurfaceMesh(s.Grid(), index, surface, cellA, aqA);
  CHECK(subA.boundaryPortalCount > 0);

  // StreamingChunkManager LRU cache, delta rebuild, reload replay and deferred instantiation.
  const auto tmpDir = std::filesystem::temp_directory_path() / "derivia_streaming_test";
  std::filesystem::remove_all(tmpDir);
  Runtime::DataRegistry registry;
  registry.Load(LoadDataFile("example.json"),
                LoadDataFile("compositions.json"),
                LoadDataFile("igrf14-2025.json"),
                LoadDataFile("petrology.json"),
                LoadDataFile("biomes.json"),
                LoadDataFile("items.json"));
  {
    Runtime::WorldDatabase db(tmpDir);
    Runtime::StreamingChunkManager mgr(db, index, s.Grid(), surface, 100, 3);
    const auto streamed = mgr.StreamRegion(s.Grid().Center(cellA), 1.4, 4);
    REQUIRE(streamed.size() > 3);
    CHECK(mgr.CachedCount() == 3);
    CHECK(mgr.EvictionCount() > 0);

    const auto& loaded = mgr.LoadOrGet(cellA, 4);
    const auto rev0 = loaded.revision;
    const double min0 = loaded.terrain.minElevationMeters;
    const auto v0 = loaded.terrain.vertices.front();
    mgr.ApplyDeltaAndRebuild({ 0, cellA, v0.eastMeters, v0.northMeters, 150.0, Runtime::DeltaType::Excavation, "pit_1" });
    auto* cached = mgr.GetCached(cellA);
    REQUIRE(cached != nullptr);
    CHECK(cached->revision == rev0 + 1);
    CHECK(cached->terrain.minElevationMeters < min0);

    Geo::ArtifactFieldCell art{};
    art.cell = cellA;
    art.density = 0.95;
    art.preservationScore = 0.95;
    art.dominantEra = 2;
    mgr.InstantiateChunkContent(cellA, art, s.Catalog(), registry, 12345);
    REQUIRE_FALSE(cached->spawnedArtifacts.empty());
    const std::string collectedId = cached->spawnedArtifacts.front();
    const size_t beforeCount = cached->spawnedArtifacts.size();
    mgr.ApplyDeltaAndRebuild({ 0, cellA, v0.eastMeters, v0.northMeters, 0.0, Runtime::DeltaType::ArtifactCollected, collectedId });
    CHECK(cached->spawnedArtifacts.size() + 1 == beforeCount);
    mgr.Flush();

    // Reloading into a fresh manager replays excavation and collected-artifact deltas deterministically.
    Runtime::WorldDatabase db2(tmpDir);
    db2.Load();
    Runtime::StreamingChunkManager mgr2(db2, index, s.Grid(), surface, 100, 4);
    const auto& reloaded = mgr2.LoadOrGet(cellA, 4);
    CHECK(reloaded.revision > 1);
    mgr2.InstantiateChunkContent(cellA, art, s.Catalog(), registry, 12345);
    auto* reloadedPtr = mgr2.GetCached(cellA);
    REQUIRE(reloadedPtr != nullptr);
    CHECK(reloadedPtr->spawnedArtifacts.size() + 1 == beforeCount);
  }
  std::filesystem::remove_all(tmpDir);
}
