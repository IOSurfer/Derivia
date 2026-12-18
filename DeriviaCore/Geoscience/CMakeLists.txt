find_package(Eigen3 CONFIG REQUIRED)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(CLI11 CONFIG REQUIRED)
if(MSVC)
  add_compile_options(/EHsc /bigobj)
endif()

add_library(DeriviaMath STATIC ../Math/Sphere/Sphere.cpp ../Math/Calculus.cpp)
target_compile_features(DeriviaMath PUBLIC cxx_std_20)
target_include_directories(DeriviaMath PUBLIC ${DERIVIA_ROOT_DIR})
target_link_libraries(DeriviaMath PUBLIC Eigen3::Eigen)

add_library(DeriviaGeo STATIC Evolution.cpp Erosion.cpp)
target_link_libraries(DeriviaGeo PUBLIC DeriviaMath)

add_library(DeriviaRuntime STATIC ../Runtime/Session.cpp)
target_link_libraries(DeriviaRuntime PUBLIC DeriviaGeo PRIVATE nlohmann_json::nlohmann_json)

add_executable(DeriviaSim ../../DeriviaApps/Sim.cpp)
target_link_libraries(DeriviaSim PRIVATE DeriviaRuntime CLI11::CLI11 nlohmann_json::nlohmann_json)

if(DERIVIA_BUILD_TESTS)
  find_package(Catch2 3 CONFIG REQUIRED)
  include(Catch)
  add_executable(GeoTests ../../Tests/TestGeoscience.cpp ../../Tests/TestCalculus.cpp)
  target_link_libraries(GeoTests PRIVATE DeriviaRuntime Catch2::Catch2WithMain)
  catch_discover_tests(GeoTests WORKING_DIRECTORY "${DERIVIA_ROOT_DIR}")
  add_test(NAME SimExample COMMAND DeriviaSim --config ${DERIVIA_ROOT_DIR}/Data/example.json --data ${DERIVIA_ROOT_DIR}/Data --output ${CMAKE_CURRENT_BINARY_DIR}/example-output.json)
endif()
