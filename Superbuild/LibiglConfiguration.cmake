# ========配置选项========
option(USE_SYSTEM_libigl "是否使用系统中安装的 libigl" OFF)
if(NOT USE_SYSTEM_libigl)
  set(libigl_FILE_NAME libigl-2.5.0.tar.gz)
  set(libigl_URL
    "https://github.com/libigl/libigl/archive/refs/tags/v2.5.0.tar.gz"
    CACHE STRING "libigl 源码包下载地址")
  set(libigl_DOWNLOAD_PATH
    "${THIRD_PARTY_DOWNLOAD_DIR}/${libigl_FILE_NAME}"
    CACHE STRING "libigl 源码包下载路径")
  option(libigl_CHECK_MD5 "是否校验 libigl 源码包 MD5" OFF)
  set(libigl_MD5 "" CACHE STRING "libigl 源码包 MD5 校验值（可选）")
  unset(libigl_DIR CACHE)
else()
  set(libigl_DIR "" CACHE PATH "系统安装的 libigl 路径")
  unset(libigl_FILE_NAME CACHE)
  unset(libigl_URL CACHE)
  unset(libigl_DOWNLOAD_PATH CACHE)
  unset(libigl_CHECK_MD5 CACHE)
  unset(libigl_MD5 CACHE)
endif()

# ========配置阶段========
if(NOT USE_SYSTEM_libigl)
  download_file_if_not_exist(${libigl_URL} ${libigl_DOWNLOAD_PATH} ${libigl_CHECK_MD5} "${libigl_MD5}")

  # libigl 自带的 CMake 通过 FetchContent 拉取 Eigen，这里指向我们已经构建好的
  # Eigen3-source，避免重复下载/版本不一致。
  # libigl 作为顶层项目构建时，CMakeLists.txt 里几乎所有可选模块（embree/glfw/imgui/
  # opengl/stb/predicates/spectra/xml/comiso/tetgen/triangle...）默认全部为 ON，
  # 每个都会再拉取自己的第三方依赖。我们只要 igl::core（头文件为主的几何算法），
  # 其余全部显式关掉，避免超出范围的下载和构建。
  set(libigl_CACHE_ARGS
    ${ep_common_args}
    -DCMAKE_INSTALL_PREFIX:PATH=${CMAKE_BINARY_DIR}/libigl-install
    -DLIBIGL_INSTALL:BOOL=ON
    -DLIBIGL_BUILD_TESTS:BOOL=OFF
    -DLIBIGL_BUILD_TUTORIALS:BOOL=OFF
    -DLIBIGL_USE_STATIC_LIBRARY:BOOL=OFF
    -DLIBIGL_EMBREE:BOOL=OFF
    -DLIBIGL_GLFW:BOOL=OFF
    -DLIBIGL_IMGUI:BOOL=OFF
    -DLIBIGL_OPENGL:BOOL=OFF
    -DLIBIGL_STB:BOOL=OFF
    -DLIBIGL_PREDICATES:BOOL=OFF
    -DLIBIGL_SPECTRA:BOOL=OFF
    -DLIBIGL_XML:BOOL=OFF
    -DLIBIGL_COPYLEFT_CORE:BOOL=OFF
    -DLIBIGL_COPYLEFT_CGAL:BOOL=OFF
    -DLIBIGL_COPYLEFT_COMISO:BOOL=OFF
    -DLIBIGL_COPYLEFT_TETGEN:BOOL=OFF
    -DLIBIGL_RESTRICTED_TRIANGLE:BOOL=OFF
    -DLIBIGL_GLFW_TESTS:BOOL=OFF
    -DFETCHCONTENT_SOURCE_DIR_EIGEN:PATH=${CMAKE_BINARY_DIR}/Eigen3-source
  )

  check_external_cache_change(libigl ${CMAKE_BINARY_DIR}/libigl-build
    ${CMAKE_BINARY_DIR}/libigl-stamp libigl_CACHE_ARGS)
endif()

# ========构建阶段========
if(NOT USE_SYSTEM_libigl)
  ExternalProject_Add(
    libigl
    URL ${libigl_DOWNLOAD_PATH}
    PREFIX ${CMAKE_BINARY_DIR}/libigl-prefix
    STAMP_DIR ${CMAKE_BINARY_DIR}/libigl-stamp
    SOURCE_DIR ${CMAKE_BINARY_DIR}/libigl-source
    BINARY_DIR ${CMAKE_BINARY_DIR}/libigl-build
    INSTALL_DIR ${CMAKE_BINARY_DIR}/libigl-install
    DOWNLOAD_NO_PROGRESS FALSE
    TIMEOUT 86400
    UPDATE_COMMAND ""
    PATCH_COMMAND ""
    CMAKE_GENERATOR ${CMAKE_GENERATOR}
    CMAKE_CACHE_ARGS ${libigl_CACHE_ARGS}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    DEPENDS Eigen3
    LOG_DOWNLOAD ON
    LOG_CONFIGURE ON
    LOG_BUILD ON
    LOG_INSTALL ON
  )

  set(libigl_DIR ${CMAKE_BINARY_DIR}/libigl-install/lib/cmake/igl CACHE PATH "libigl 安装路径" FORCE)
  list(APPEND DEP_LIST libigl)
endif()
