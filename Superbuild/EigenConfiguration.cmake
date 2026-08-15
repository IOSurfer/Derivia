# ========配置选项========
option(USE_SYSTEM_Eigen3 "是否使用系统中安装的 Eigen3" OFF)
if(NOT USE_SYSTEM_Eigen3)
  set(Eigen3_FILE_NAME eigen-3.4.0.tar.gz)
  set(Eigen3_URL
    "https://gitlab.com/libeigen/eigen/-/archive/3.4.0/eigen-3.4.0.tar.gz"
    CACHE STRING "Eigen3 源码包下载地址")
  set(Eigen3_DOWNLOAD_PATH
    "${THIRD_PARTY_DOWNLOAD_DIR}/${Eigen3_FILE_NAME}"
    CACHE STRING "Eigen3 源码包下载路径")
  option(Eigen3_CHECK_MD5 "是否校验 Eigen3 源码包 MD5" OFF)
  set(Eigen3_MD5 "" CACHE STRING "Eigen3 源码包 MD5 校验值（可选）")
  unset(Eigen3_DIR CACHE)
else()
  set(Eigen3_DIR "" CACHE PATH "系统安装的 Eigen3 路径")
  unset(Eigen3_FILE_NAME CACHE)
  unset(Eigen3_URL CACHE)
  unset(Eigen3_DOWNLOAD_PATH CACHE)
  unset(Eigen3_CHECK_MD5 CACHE)
  unset(Eigen3_MD5 CACHE)
endif()

# ========配置阶段========
if(NOT USE_SYSTEM_Eigen3)
  download_file_if_not_exist(${Eigen3_URL} ${Eigen3_DOWNLOAD_PATH} ${Eigen3_CHECK_MD5} "${Eigen3_MD5}")

  set(Eigen3_CACHE_ARGS
    ${ep_common_args}
    -DCMAKE_INSTALL_PREFIX:PATH=${CMAKE_BINARY_DIR}/Eigen3-install
    -DBUILD_TESTING:BOOL=OFF
    -DEIGEN_BUILD_DOC:BOOL=OFF
    -DEIGEN_BUILD_TESTING:BOOL=OFF
    -DEIGEN_BUILD_PKGCONFIG:BOOL=OFF
  )

  check_external_cache_change(Eigen3 ${CMAKE_BINARY_DIR}/Eigen3-build
    ${CMAKE_BINARY_DIR}/Eigen3-stamp Eigen3_CACHE_ARGS)
endif()

# ========构建阶段========
if(NOT USE_SYSTEM_Eigen3)
  ExternalProject_Add(
    Eigen3
    URL ${Eigen3_DOWNLOAD_PATH}
    PREFIX ${CMAKE_BINARY_DIR}/Eigen3-prefix
    STAMP_DIR ${CMAKE_BINARY_DIR}/Eigen3-stamp
    SOURCE_DIR ${CMAKE_BINARY_DIR}/Eigen3-source
    BINARY_DIR ${CMAKE_BINARY_DIR}/Eigen3-build
    INSTALL_DIR ${CMAKE_BINARY_DIR}/Eigen3-install
    DOWNLOAD_NO_PROGRESS FALSE
    UPDATE_COMMAND ""
    PATCH_COMMAND ${CMAKE_COMMAND} -DEIGEN_PATCH_TARGET=${CMAKE_BINARY_DIR}/Eigen3-source
      -P ${CMAKE_SOURCE_DIR}/Superbuild/EigenDisableBlasLapack.cmake
    CMAKE_GENERATOR ${CMAKE_GENERATOR}
    CMAKE_CACHE_ARGS ${Eigen3_CACHE_ARGS}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    LOG_DOWNLOAD ON
    LOG_CONFIGURE ON
    LOG_BUILD ON
    LOG_INSTALL ON
  )

  set(Eigen3_DIR ${CMAKE_BINARY_DIR}/Eigen3-install/share/eigen3/cmake CACHE PATH "Eigen3 安装路径" FORCE)
  list(APPEND DEP_LIST Eigen3)
endif()
