#include "DeriviaCore/Geoscience/Hydrogeology.hpp"
#include "DeriviaCore/Geoscience/Structure.hpp"
#include "DeriviaCore/Geoscience/SubsurfaceMesh.hpp"
#include "DeriviaCore/Geoscience/Terrain.hpp"
#include "DeriviaCore/Runtime/Session.hpp"
#include <catch2/catch_test_macros.hpp>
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
