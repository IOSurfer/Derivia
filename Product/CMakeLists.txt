# 超构建的"内层"项目：真正的 Derivia 产品代码 (DeriviaCore/DeriviaApps/Tests)。
# 之所以单独用这个小目录而不是直接在仓库根 CMakeLists.txt 里 add_subdirectory，
# 是因为超构建阶段（根 CMakeLists.txt）跑的时候，Eigen/CGAL/... 这些依赖还只是被
# "计划"要构建，还没真正装到磁盘上，此时 find_package 会失败。所以需要
# ExternalProject_Add 把这一层单独拆成一次"依赖都装好之后才跑"的嵌套 configure。
cmake_minimum_required(VERSION 3.20)
project(DeriviaProduct LANGUAGES CXX)

set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_CXX_STANDARD)
  set(CMAKE_CXX_STANDARD 20)
endif()

set(DERIVIA_ROOT_DIR ${CMAKE_CURRENT_SOURCE_DIR}/.. CACHE PATH "Derivia 仓库根目录" FORCE)

option(DERIVIA_ENABLE_CGAL "启用 CGAL" ON)
option(DERIVIA_ENABLE_CERES "启用 Ceres Solver" ON)
option(DERIVIA_ENABLE_PYTHON "启用内嵌 Python 3.12 / pybind11" ON)
option(DERIVIA_BUILD_TESTS "编译 Catch2 单元测试" ON)

add_subdirectory(${DERIVIA_ROOT_DIR}/DeriviaCore ${CMAKE_CURRENT_BINARY_DIR}/DeriviaCore)
add_subdirectory(${DERIVIA_ROOT_DIR}/DeriviaApps ${CMAKE_CURRENT_BINARY_DIR}/DeriviaApps)

if(DERIVIA_BUILD_TESTS)
  enable_testing()
  add_subdirectory(${DERIVIA_ROOT_DIR}/Tests ${CMAKE_CURRENT_BINARY_DIR}/Tests)
endif()
