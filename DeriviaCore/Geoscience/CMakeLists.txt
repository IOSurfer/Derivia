find_package(Eigen3 CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(CLI11 CONFIG REQUIRED)
if(MSVC)
  add_compile_options(/EHsc /bigobj)
endif()
find_package(spdlog 1.12 CONFIG QUIET)
if(NOT TARGET spdlog::spdlog)
  if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
  endif()
  include(FetchContent)
  FetchContent_Declare(spdlog
    URL https://codeload.github.com/gabime/spdlog/tar.gz/refs/tags/v1.15.3
    URL_HASH SHA256=15a04e69c222eb6c01094b5c7ff8a249b36bb22788d72519646fb85feb267e67
  )
  FetchContent_MakeAvailable(spdlog)
endif()

add_library(DeriviaMath STATIC
  ../Math/Sphere/Remap.cpp
  ../Math/Sphere/Grid.cpp
  ../Math/Sphere/Sphere.cpp
  ../Math/Sphere/Coordinates.cpp
  ../Math/Calculus.cpp
  ../Math/Noise.cpp
  ../Math/Spatial/Bvh.cpp
  ../Math/Spatial/DynamicBvh.cpp
  ../Math/Spatial/KdTree.cpp
  ../Math/Spatial/SpatialHashGrid.cpp
)
target_compile_features(DeriviaMath PUBLIC cxx_std_20)
target_include_directories(DeriviaMath PUBLIC ${DERIVIA_ROOT_DIR})
target_link_libraries(DeriviaMath PUBLIC Eigen3::Eigen)

add_library(DeriviaGeo STATIC Biosphere.cpp Chunks.cpp Civilization.cpp Equilibrium.cpp Geodynamics.cpp Hydrogeology.cpp Landscape.cpp Mechanism.cpp Orbital.cpp Petrology.cpp Specimen.cpp Structure.cpp SubsurfaceMesh.cpp Surface.cpp SurfaceProcesses.cpp Terrain.cpp Hillslope.cpp Evolution.cpp Erosion.cpp Ledger.cpp Tectonics.cpp Reconstruction.cpp Geochemistry.cpp)
target_link_libraries(DeriviaGeo PUBLIC DeriviaMath)

add_library(DeriviaRuntime STATIC ../Runtime/Session.cpp ../Runtime/Configuration.cpp ../Runtime/Registry.cpp ../Runtime/Persistence.cpp ../Runtime/WorldECS.cpp)
target_link_libraries(DeriviaRuntime PUBLIC DeriviaGeo PRIVATE nlohmann_json::nlohmann_json)

add_library(DeriviaWorldGen STATIC
  ../WorldGen/RuleGraph.cpp
  ../WorldGen/GeomorphOperators.cpp
  ../WorldGen/TerrainSolvers.cpp
  ../WorldGen/LandformCompetition.cpp
  ../WorldGen/WorldProjection.cpp
  ../WorldGen/WorldGenTuning.cpp
  ../WorldGen/WorldCatalog.cpp
  ../WorldGen/PlanetPostProcess.cpp
  ../WorldGen/StructureSystem.cpp
  ../WorldGen/PlanetAtlas.cpp
  ../WorldGen/CellSimulation.cpp
  ../WorldGen/ChunkSampler.cpp
  ../WorldGen/ChunkFloraSpawns.cpp
  ../WorldGen/PlanetSnapshotIO.cpp
  ../WorldGen/ChunkDiskCache.cpp
  ../WorldGen/FloraMorphology.cpp
  ../WorldGen/FloraMorphologyRecipes.cpp
  ../WorldGen/FloraDistribution.cpp
  ../WorldGen/WeatherSystem.cpp
  ../WorldGen/SkyAtmosphere.cpp
)
target_link_libraries(DeriviaWorldGen PUBLIC DeriviaGeo PRIVATE nlohmann_json::nlohmann_json)

add_library(DeriviaLifeSim STATIC
  ../LifeSim/LifeCatalog.cpp
  ../LifeSim/LifePolicyNet.cpp
  ../LifeSim/LifeEngine.cpp
  ../LifeSim/LifeScorer.cpp
)
target_compile_features(DeriviaLifeSim PUBLIC cxx_std_20)
target_include_directories(DeriviaLifeSim PUBLIC ${DERIVIA_ROOT_DIR})
target_link_libraries(DeriviaLifeSim PRIVATE nlohmann_json::nlohmann_json)

add_executable(DeriviaLifeBench ../../DeriviaApps/LifeBench.cpp)
target_link_libraries(DeriviaLifeBench PRIVATE DeriviaLifeSim CLI11::CLI11 nlohmann_json::nlohmann_json)

add_executable(DeriviaSim ../../DeriviaApps/Sim.cpp)
target_link_libraries(DeriviaSim PRIVATE DeriviaRuntime spdlog::spdlog CLI11::CLI11 nlohmann_json::nlohmann_json)

if(DERIVIA_BUILD_TESTS)
  find_package(Catch2 3 CONFIG REQUIRED)
  include(Catch)
  add_executable(GeoTests ../../Tests/TestGrid.cpp ../../Tests/TestGeoscience.cpp ../../Tests/TestCalculus.cpp ../../Tests/TestNoise.cpp ../../Tests/TestSpatial.cpp ../../Tests/TestBridge.cpp ../../Tests/TestEras.cpp ../../Tests/TestRegional.cpp ../../Tests/TestMechanisms.cpp ../../Tests/TestWorldGen.cpp ../../Tests/TestFlora.cpp ../../Tests/TestWeather.cpp ../../Tests/TestAtmosphere.cpp ../../Tests/TestStructures.cpp ../../Tests/TestLifeSim.cpp)
  target_link_libraries(GeoTests PRIVATE DeriviaRuntime DeriviaWorldGen DeriviaLifeSim Catch2::Catch2WithMain)
  catch_discover_tests(GeoTests WORKING_DIRECTORY "${DERIVIA_ROOT_DIR}")
  add_test(NAME SimExample COMMAND DeriviaSim --config ${DERIVIA_ROOT_DIR}/Data/example.json --data ${DERIVIA_ROOT_DIR}/Data --output ${CMAKE_CURRENT_BINARY_DIR}/example-output.json)
endif()
