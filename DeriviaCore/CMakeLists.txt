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
  # CGALConfig.cmake 里的 GMP 探测逻辑是在"使用方"作用域里重新跑一遍的，不是从
  # CGAL 自己构建时的 CGAL_DISABLE_GMP 设置继承下来的，所以这里要在 find_package
  # 之前再设一遍，否则会去找一个我们压根没编译的 GMP。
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
  # pybind11 默认走的是老式 Python 探测逻辑(依赖 PYTHON_EXECUTABLE 这个旧变量名)，
  # 不会理会我们传进来的 Python3_ROOT_DIR/Python3_EXECUTABLE，结果会找到系统里装的
  # 别的 Python 而不是我们自己源码超构建出来的这个。PYBIND11_FINDPYTHON=ON 强制它
  # 改用现代 find_package(Python3 ...) 路径，这样才会真的用我们指定的解释器。
  set(PYBIND11_FINDPYTHON ON)
  set(Python3_FIND_STRATEGY LOCATION)
  find_package(Python3 REQUIRED COMPONENTS Interpreter Development)
  find_package(pybind11 REQUIRED CONFIG)
  target_link_libraries(DeriviaCore PUBLIC pybind11::embed)
  target_compile_definitions(DeriviaCore PUBLIC DERIVIA_HAS_PYTHON=1)
endif()
