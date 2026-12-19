#include "DeriviaCore/Geoscience/Biosphere.hpp"
#include "DeriviaCore/Geoscience/Civilization.hpp"
#include "DeriviaCore/Geoscience/Equilibrium.hpp"
#include "DeriviaCore/Geoscience/Orbital.hpp"
#include "DeriviaCore/Runtime/Session.hpp"
#include <catch2/catch_test_macros.hpp>
#include <cmath>
#include <fstream>
#include <set>

using namespace Derivia;
namespace
{
std::string LoadFile(const std::string& path)
{
  std::ifstream in("Data/" + path);
  if (!in)
    throw std::runtime_error(path);
  return { std::istreambuf_iterator<char>(in), {} };
}
} // namespace

TEST_CASE("Symplectic orbital integration conserves energy, angular momentum and seasonal insolation")
{
  Geo::OrbitalState orb{};
  orb.velocityAUYr = Math::Vec(0.0, 6.7, 0.0); // eccentric ellipse
  const double e0 = Geo::SpecificOrbitalEnergy(orb);
  const double l0 = Geo::SpecificAngularMomentum(orb);

  for (int y = 0; y < 200; ++y)
    orb = Geo::IntegrateOrbit(orb, 1.0, 12);

  const double e1 = Geo::SpecificOrbitalEnergy(orb);
  const double l1 = Geo::SpecificAngularMomentum(orb);
  CHECK(std::abs(e1 - e0) <= 1.0e-6 * std::abs(e0));
  CHECK(std::abs(l1 - l0) <= 1.0e-6 * l0);

  const double tide = Geo::TidalForcingFactor(orb);
  CHECK(tide >= 0.7);
  CHECK(tide <= 1.4);

  const double insNorthSummer = Geo::SeasonalInsolation(0.9, 1, 4, orb);
  const double insSouthSummer = Geo::SeasonalInsolation(-0.9, 1, 4, orb);
  CHECK(insNorthSummer > insSouthSummer);
}

TEST_CASE("Non-geological biosphere, dynamic civilization and 10-year equilibrium stay coupled and bounded")
{
  auto scenario = Runtime::Parse(LoadFile("example.json"), LoadFile("compositions.json"), LoadFile("igrf14-2025.json"));
  scenario.parameters.level = 2;
  Runtime::Session s(scenario);
  for (int k = 0; k < 4; ++k)
    s.Tick();
  const double radius = scenario.parameters.radiusKm * 1000.0;
  const Geo::ChunkIndex index(s.Grid(), s.Read(), radius);
  const auto surface = Geo::ComputeSurface(s.Grid(), index, Geo::SurfaceParameters::GeologicalCoarse());

  const Geo::OrbitalState orbit0{};
  const auto bio = Geo::RunBiosphereEra(s.Grid(), surface, radius, orbit0, 24, 5.0, 42);
  REQUIRE(bio.cells.size() == static_cast<size_t>(s.Grid().Size()));
  CHECK(bio.elapsedKyr == 120.0);
  std::set<Geo::BiomeClass> distinctBiomes;
  for (const auto& cell : bio.cells)
  {
    distinctBiomes.insert(cell.biome);
    CHECK(cell.nppKgCM2Yr >= 0.0);
    CHECK(cell.biomassKgCM2 >= 0.0);
    CHECK(cell.soilDepthMeters >= 0.0);
  }
  CHECK(distinctBiomes.size() >= 3);
  CHECK_FALSE(bio.events.empty());

  CHECK(Geo::DynamicStepYears(0.0) > Geo::DynamicStepYears(0.5));
  CHECK(Geo::DynamicStepYears(0.5) > Geo::DynamicStepYears(1.0));
  CHECK(Geo::DynamicStepYears(1.0) >= 2.0);

  const auto civ = Geo::RunCivilizationEra(s.Grid(), index, surface, bio, 32, 42);
  CHECK_FALSE(civ.factions.empty());
  CHECK(civ.settlements.size() >= civ.factions.size());
  CHECK(civ.settledLandFraction > 0.05);
  CHECK(civ.settledLandFraction < 0.85);
  CHECK_FALSE(civ.roads.empty());
  CHECK_FALSE(civ.events.empty());
  double maxArtifactDensity = 0.0;
  for (const auto& af : civ.artifactField)
    maxArtifactDensity = std::max(maxArtifactDensity, af.density);
  CHECK(maxArtifactDensity > 0.0);
  for (const auto& fac : civ.factions)
  {
    CHECK(static_cast<int>(fac.era) <= static_cast<int>(Geo::TechEra::EarlyModern1930s));
    CHECK(fac.exploredCount > 0);
    CHECK(fac.detailedCount > 0);
    CHECK(fac.detailedCount + fac.surveyedCount + fac.rumoredCount == fac.exploredCount);
    CHECK_FALSE(fac.scaleId.empty());
  }
  CHECK(civ.maxExplorationTier.size() == static_cast<size_t>(s.Grid().Size()));
  int highTierCells = 0, lowTierCells = 0;
  for (const auto tier : civ.maxExplorationTier)
  {
    if (tier >= static_cast<std::uint8_t>(Geo::ExplorationTier::Surveyed))
      ++highTierCells;
    if (tier <= static_cast<std::uint8_t>(Geo::ExplorationTier::Rumored))
      ++lowTierCells;
  }
  CHECK(highTierCells > 0);
  CHECK(lowTierCells > 0);
  CHECK(civ.agentExplored.size() == civ.factions.size());
  CHECK(civ.wildnessIndex.size() == static_cast<size_t>(s.Grid().Size()));
  CHECK(civ.civilizationIndex.size() == static_cast<size_t>(s.Grid().Size()));
  for (size_t i = 0; i < civ.wildnessIndex.size(); ++i)
  {
    CHECK(civ.wildnessIndex[i] >= 0.0);
    CHECK(civ.wildnessIndex[i] <= 1.0);
    CHECK(std::abs(civ.wildnessIndex[i] + civ.civilizationIndex[i] - 1.0) <= 1.0e-9);
  }
  CHECK_FALSE(civ.discoveries.empty());
  CHECK(civ.history.size() == 12);
  CHECK(civ.history.back().stepIndex == 31);

  const auto eq = Geo::RunEquilibriumWindow(s.Grid(), surface, bio, civ, bio.finalOrbit, radius, 120);
  CHECK(eq.monthsSimulated == 120);
  CHECK(eq.monthly.size() == 120);
  CHECK(eq.isBoundedStable);
  CHECK(eq.maxYearToYearTempDriftC < 0.75);
  CHECK(eq.meanEconomicBalance > 0.0);
  REQUIRE(eq.finalYear.size() == 12);
  CHECK(eq.finalYear[3].solarDeclinationDeg > 10.0);
  CHECK(eq.finalYear[9].solarDeclinationDeg < -10.0);
  CHECK(eq.finalYear[3].itczShiftDeg > 0.0);
  CHECK(eq.finalYear[9].itczShiftDeg < 0.0);
  CHECK(eq.finalYear[0].orbitalRadiusAU > 0.5);
  CHECK(eq.finalYear[0].tidalFactor >= 0.7);
  CHECK(eq.finalYear[0].verticalWindMS.size() == static_cast<size_t>(s.Grid().Size()));
  CHECK(eq.finalYear[0].windEastMS.size() == static_cast<size_t>(s.Grid().Size()));
  CHECK(eq.finalYear[0].windNorthMS.size() == static_cast<size_t>(s.Grid().Size()));
  CHECK(eq.finalYear[0].oceanEastMS.size() == static_cast<size_t>(s.Grid().Size()));
  CHECK(eq.finalYear[0].oceanNorthMS.size() == static_cast<size_t>(s.Grid().Size()));
  CHECK(eq.finalYear[0].surfacePressureHPa.size() == static_cast<size_t>(s.Grid().Size()));
  CHECK(eq.finalYear[0].snowDepthM.size() == static_cast<size_t>(s.Grid().Size()));
  CHECK(eq.finalYear[0].snowlineElevM.size() == static_cast<size_t>(s.Grid().Size()));
  CHECK(eq.finalYear[0].groundwaterM.size() == static_cast<size_t>(s.Grid().Size()));
  CHECK(eq.finalYear[0].baseflowM3S.size() == static_cast<size_t>(s.Grid().Size()));
  CHECK(eq.finalYear[0].lakeDepthM.size() == static_cast<size_t>(s.Grid().Size()));
  CHECK(eq.finalYear[0].meanLandSoilMoisture > 0.0);
  double seasonalWindShift = 0.0;
  double maxSnowShift = 0.0;
  double maxSnowline = 0.0;
  double maxBaseflow = 0.0;
  int lowlands = 0, landCells = 0;
  for (int i = 0; i < s.Grid().Size(); ++i)
  {
    seasonalWindShift += std::abs(eq.finalYear[0].windNorthMS[i] - eq.finalYear[6].windNorthMS[i]);
    if (surface.cells[i].waterDepthMeters == 0.0)
    {
      ++landCells;
      if (surface.cells[i].elevationMeters < 500.0)
        ++lowlands;
      maxSnowShift = std::max(maxSnowShift, std::abs(eq.finalYear[0].snowDepthM[i] - eq.finalYear[6].snowDepthM[i]));
      maxSnowline = std::max(maxSnowline, eq.finalYear[6].snowlineElevM[i]);
      maxBaseflow = std::max(maxBaseflow, eq.finalYear[0].baseflowM3S[i]);
    }
  }
  CHECK(seasonalWindShift > 0.0);
  CHECK(lowlands * 3 >= landCells);
  CHECK(maxSnowShift > 0.0);
  CHECK(maxSnowline > 100.0);
  CHECK(maxBaseflow > 0.0);

  double landRange = 0.0, oceanRange = 0.0;
  int landCount = 0, oceanCount = 0;
  for (int i = 0; i < s.Grid().Size(); ++i)
  {
    if (surface.cells[i].waterDepthMeters > 0.0)
    {
      oceanRange += eq.cells[i].seasonalTempRangeC;
      ++oceanCount;
    }
    else
    {
      landRange += eq.cells[i].seasonalTempRangeC;
      ++landCount;
    }
  }
  REQUIRE(landCount > 0);
  REQUIRE(oceanCount > 0);
  CHECK(landRange / landCount > oceanRange / oceanCount);

  double maxOceanAngleDeg = 0.0;
  for (int i = 0; i < s.Grid().Size(); ++i)
  {
    if (surface.cells[i].waterDepthMeters <= 0.0)
      continue;
    const double e0 = eq.finalYear[0].oceanEastMS[i], n0 = eq.finalYear[0].oceanNorthMS[i];
    const double e6 = eq.finalYear[6].oceanEastMS[i], n6 = eq.finalYear[6].oceanNorthMS[i];
    const double m0 = std::hypot(e0, n0), m6 = std::hypot(e6, n6);
    if (m0 > 0.02 && m6 > 0.02)
    {
      const double cosA = std::clamp((e0 * e6 + n0 * n6) / (m0 * m6), -1.0, 1.0);
      maxOceanAngleDeg = std::max(maxOceanAngleDeg, std::acos(cosA) * 180.0 / 3.14159265358979323846);
    }
  }
  CHECK(maxOceanAngleDeg > 45.0);

  // Climate-coupled erosion option inside Runtime::Session preserves exact global element mass.
  Runtime::Session coupled(scenario, {}, Runtime::SessionOptions{ .climateCoupledErosion = true, .climateRefreshInterval = 2 });
  const auto initElems = coupled.Read().Elements(coupled.Catalog());
  for (int k = 0; k < 4; ++k)
    coupled.Tick();
  const auto finalElems = coupled.Read().Elements(coupled.Catalog());
  REQUIRE(finalElems.size() == initElems.size());
  for (Eigen::Index j = 0; j < initElems.size(); ++j)
    CHECK(std::abs(finalElems[j] - initElems[j]) <= 1.0e-10 * std::max(1.0, initElems[j]));
}
