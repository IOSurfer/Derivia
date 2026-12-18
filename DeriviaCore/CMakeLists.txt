find_package(Eigen3 REQUIRED CONFIG)
find_package(EnTT REQUIRED CONFIG)
find_package(fmt REQUIRED CONFIG)
find_package(nlohmann_json REQUIRED CONFIG)

set(DeriviaCore_SOURCES
  Reflection/Reflection.cpp
)

add_library(DeriviaCore STATIC ${DeriviaCore_SOURCES})
target_include_directories(DeriviaCore PUBLIC ${DERIVIA_ROOT_DIR})
target_compile_features(DeriviaCore PUBLIC cxx_std_20)
target_link_libraries(DeriviaCore PUBLIC
  Eigen3::Eigen
  EnTT::EnTT
  fmt::fmt
  nlohmann_json::nlohmann_json
)

if(DERIVIA_ENABLE_CGAL)
  set(CGAL_DISABLE_GMP ON)
  find_package(CGAL REQUIRED CONFIG)
  target_link_libraries(DeriviaCore PUBLIC CGAL::CGAL)
  target_compile_definitions(DeriviaCore PUBLIC DERIVIA_HAS_CGAL=1)
endif()

find_package(libigl CONFIG QUIET)
if(libigl_FOUND)
  target_link_libraries(DeriviaCore PUBLIC igl::igl_core)
  target_compile_definitions(DeriviaCore PUBLIC DERIVIA_HAS_LIBIGL=1)
endif()

if(DERIVIA_ENABLE_CERES)
  find_package(Ceres REQUIRED CONFIG)
  target_link_libraries(DeriviaCore PUBLIC Ceres::ceres)
  target_compile_definitions(DeriviaCore PUBLIC DERIVIA_HAS_CERES=1)
endif()

find_package(assimp CONFIG QUIET)
if(assimp_FOUND)
  target_link_libraries(DeriviaCore PUBLIC assimp::assimp)
  target_compile_definitions(DeriviaCore PUBLIC DERIVIA_HAS_ASSIMP=1)
endif()

if(DERIVIA_ENABLE_PYTHON)
  set(PYBIND11_FINDPYTHON ON)
  set(Python3_FIND_STRATEGY LOCATION)
  find_package(Python3 REQUIRED COMPONENTS Interpreter Development)
  find_package(pybind11 REQUIRED CONFIG)
  target_link_libraries(DeriviaCore PUBLIC pybind11::embed)
  target_compile_definitions(DeriviaCore PUBLIC DERIVIA_HAS_PYTHON=1)
endif()
