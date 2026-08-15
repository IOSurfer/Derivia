# 最终阶段：所有第三方依赖都已经计划构建完毕，把 Product/（内层项目，
# add_subdirectory 了 DeriviaCore/DeriviaApps/Tests）作为一次独立的嵌套
# ExternalProject 来配置+编译，这样它的 find_package() 调用发生在依赖真正装好之后。
set(DeriviaProduct_CACHE_ARGS
  ${ep_common_args}
  -DCMAKE_INSTALL_PREFIX:STRING=${CMAKE_BINARY_DIR}/DeriviaProduct-install
  -DDERIVIA_ENABLE_CGAL:BOOL=${DERIVIA_ENABLE_CGAL}
  -DDERIVIA_ENABLE_CERES:BOOL=${DERIVIA_ENABLE_CERES}
  -DDERIVIA_ENABLE_PYTHON:BOOL=${DERIVIA_ENABLE_PYTHON}
  -DDERIVIA_BUILD_TESTS:BOOL=ON
  -DEigen3_DIR:PATH=${Eigen3_DIR}
  -Dfmt_DIR:PATH=${fmt_DIR}
  -Dnlohmann_json_DIR:PATH=${nlohmann_json_DIR}
  -DCLI11_DIR:PATH=${CLI11_DIR}
  -DEnTT_DIR:PATH=${EnTT_DIR}
  -DCatch2_DIR:PATH=${Catch2_DIR}
  -Dglfw3_DIR:PATH=${glfw3_DIR}
  -Dimgui_DIR:PATH=${imgui_DIR}
  -DBOOST_ROOT:PATH=${BOOST_ROOT}
  -DCGAL_DIR:PATH=${CGAL_DIR}
  -Dlibigl_DIR:PATH=${libigl_DIR}
  -Dassimp_DIR:PATH=${assimp_DIR}
  -DCeres_DIR:PATH=${Ceres_DIR}
  -DPython3_ROOT_DIR:PATH=${Python3_ROOT_DIR}
  -DPython3_EXECUTABLE:FILEPATH=${Python3_EXECUTABLE}
  -Dpybind11_DIR:PATH=${pybind11_DIR}
)

check_external_cache_change(DeriviaProduct ${CMAKE_BINARY_DIR}/DeriviaProduct-build
  ${CMAKE_BINARY_DIR}/DeriviaProduct-stamp DeriviaProduct_CACHE_ARGS)

ExternalProject_Add(
  DeriviaProduct
  SOURCE_DIR ${CMAKE_SOURCE_DIR}/Product
  PREFIX ${CMAKE_BINARY_DIR}/DeriviaProduct-prefix
  STAMP_DIR ${CMAKE_BINARY_DIR}/DeriviaProduct-stamp
  BINARY_DIR ${CMAKE_BINARY_DIR}/DeriviaProduct-build
  INSTALL_DIR ${CMAKE_BINARY_DIR}/DeriviaProduct-install
  UPDATE_COMMAND ""
  PATCH_COMMAND ""
  # 目前 DeriviaCore/DeriviaApps/Tests 还没有定义 install() 规则（这是一个开发期的
  # smoke-test 项目，还不需要打包分发），可执行文件直接在 build 树里跑就行，所以不
  # 需要真的跑 install target。
  INSTALL_COMMAND ""
  CMAKE_GENERATOR ${CMAKE_GENERATOR}
  CMAKE_CACHE_ARGS ${DeriviaProduct_CACHE_ARGS}
  DEPENDS ${DEP_LIST}
  BUILD_ALWAYS TRUE
  LOG_DOWNLOAD ON
  LOG_CONFIGURE ON
  LOG_BUILD ON
  LOG_INSTALL ON
)
