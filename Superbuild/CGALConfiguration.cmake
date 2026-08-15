# ========配置选项========
option(USE_SYSTEM_CGAL "是否使用系统中安装的 CGAL" OFF)
if(NOT USE_SYSTEM_CGAL)
  # 注意: 不能用 GitHub 的 archive/refs/tags 自动生成源码包，它缺少
  # cmake_uninstall.cmake.in 等 CGAL 官方发布包里才有的生成文件，必须用官方 release 资产。
  set(CGAL_FILE_NAME CGAL-6.0.1.tar.xz)
  set(CGAL_URL
    "https://github.com/CGAL/cgal/releases/download/v6.0.1/CGAL-6.0.1.tar.xz"
    CACHE STRING "CGAL 源码包下载地址")
  set(CGAL_DOWNLOAD_PATH
    "${THIRD_PARTY_DOWNLOAD_DIR}/${CGAL_FILE_NAME}"
    CACHE STRING "CGAL 源码包下载路径")
  option(CGAL_CHECK_MD5 "是否校验 CGAL 源码包 MD5" OFF)
  set(CGAL_MD5 "" CACHE STRING "CGAL 源码包 MD5 校验值（可选）")
  unset(CGAL_DIR CACHE)
else()
  set(CGAL_DIR "" CACHE PATH "系统安装的 CGAL 路径")
  unset(CGAL_FILE_NAME CACHE)
  unset(CGAL_URL CACHE)
  unset(CGAL_DOWNLOAD_PATH CACHE)
  unset(CGAL_CHECK_MD5 CACHE)
  unset(CGAL_MD5 CACHE)
endif()

# ========配置阶段========
if(NOT USE_SYSTEM_CGAL)
  download_file_if_not_exist(${CGAL_URL} ${CGAL_DOWNLOAD_PATH} ${CGAL_CHECK_MD5} "${CGAL_MD5}")

  # 不编译 GMP/MPFR（MSVC 上 autotools 编译不可行），显式回退到 Boost.Multiprecision，
  # 详见 Docs/BuildDesign.md 中的说明。
  set(CGAL_CACHE_ARGS
    ${ep_common_args}
    -DCMAKE_INSTALL_PREFIX:PATH=${CMAKE_BINARY_DIR}/CGAL-install
    -DBOOST_ROOT:PATH=${BOOST_ROOT}
    -DEigen3_DIR:PATH=${Eigen3_DIR}
    -DCGAL_DISABLE_GMP:BOOL=TRUE
    -DWITH_examples:BOOL=OFF
    -DWITH_demos:BOOL=OFF
    -DWITH_tests:BOOL=OFF
    -DCGAL_ENABLE_TESTING:BOOL=OFF
    -DBUILD_TESTING:BOOL=OFF
  )

  check_external_cache_change(CGAL ${CMAKE_BINARY_DIR}/CGAL-build
    ${CMAKE_BINARY_DIR}/CGAL-stamp CGAL_CACHE_ARGS)
endif()

# ========构建阶段========
if(NOT USE_SYSTEM_CGAL)
  ExternalProject_Add(
    CGAL
    URL ${CGAL_DOWNLOAD_PATH}
    PREFIX ${CMAKE_BINARY_DIR}/CGAL-prefix
    STAMP_DIR ${CMAKE_BINARY_DIR}/CGAL-stamp
    SOURCE_DIR ${CMAKE_BINARY_DIR}/CGAL-source
    BINARY_DIR ${CMAKE_BINARY_DIR}/CGAL-build
    INSTALL_DIR ${CMAKE_BINARY_DIR}/CGAL-install
    DOWNLOAD_NO_PROGRESS FALSE
    TIMEOUT 86400
    UPDATE_COMMAND ""
    PATCH_COMMAND ""
    CMAKE_GENERATOR ${CMAKE_GENERATOR}
    CMAKE_CACHE_ARGS ${CGAL_CACHE_ARGS}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    DEPENDS Boost Eigen3
    LOG_DOWNLOAD ON
    LOG_CONFIGURE ON
    LOG_BUILD ON
    LOG_INSTALL ON
  )

  set(CGAL_DIR ${CMAKE_BINARY_DIR}/CGAL-install/lib/cmake/CGAL CACHE PATH "CGAL 安装路径" FORCE)
  list(APPEND DEP_LIST CGAL)
endif()
