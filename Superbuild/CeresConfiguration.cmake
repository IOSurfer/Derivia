option(USE_SYSTEM_Ceres "Use system Ceres Solver" OFF)
if(NOT USE_SYSTEM_Ceres)
  set(Ceres_FILE_NAME ceres-solver-2.2.0.tar.gz)
  set(Ceres_URL
    "https://github.com/ceres-solver/ceres-solver/archive/refs/tags/2.2.0.tar.gz"
    CACHE STRING "Ceres Solver archive URL")
  set(Ceres_DOWNLOAD_PATH
    "${THIRD_PARTY_DOWNLOAD_DIR}/${Ceres_FILE_NAME}"
    CACHE STRING "Ceres Solver archive path")
  option(Ceres_CHECK_MD5 "Verify Ceres Solver archive MD5" OFF)
  set(Ceres_MD5 "" CACHE STRING "Ceres Solver archive MD5 checksum (optional)")
  unset(Ceres_DIR CACHE)
else()
  set(Ceres_DIR "" CACHE PATH "System Ceres Solver path")
  unset(Ceres_FILE_NAME CACHE)
  unset(Ceres_URL CACHE)
  unset(Ceres_DOWNLOAD_PATH CACHE)
  unset(Ceres_CHECK_MD5 CACHE)
  unset(Ceres_MD5 CACHE)
endif()

if(NOT USE_SYSTEM_Ceres)
  download_file_if_not_exist(${Ceres_URL} ${Ceres_DOWNLOAD_PATH} ${Ceres_CHECK_MD5} "${Ceres_MD5}")

  set(Ceres_CACHE_ARGS
    ${ep_common_args}
    -DCMAKE_INSTALL_PREFIX:PATH=${CMAKE_BINARY_DIR}/Ceres-install
    -DBUILD_SHARED_LIBS:BOOL=OFF
    -DBUILD_TESTING:BOOL=OFF
    -DBUILD_EXAMPLES:BOOL=OFF
    -DBUILD_BENCHMARKS:BOOL=OFF
    -DBUILD_DOCUMENTATION:BOOL=OFF
    -DMINIGLOG:BOOL=ON
    -DGFLAGS:BOOL=OFF
    -DSUITESPARSE:BOOL=OFF
    -DCXSPARSE:BOOL=OFF
    -DEIGENSPARSE:BOOL=ON
    -DEigen3_DIR:PATH=${Eigen3_DIR}
    -DPROVIDE_UNINSTALL_TARGET:BOOL=OFF
  )

  check_external_cache_change(Ceres ${CMAKE_BINARY_DIR}/Ceres-build
    ${CMAKE_BINARY_DIR}/Ceres-stamp Ceres_CACHE_ARGS)
endif()

if(NOT USE_SYSTEM_Ceres)
  ExternalProject_Add(
    Ceres
    URL ${Ceres_DOWNLOAD_PATH}
    PREFIX ${CMAKE_BINARY_DIR}/Ceres-prefix
    STAMP_DIR ${CMAKE_BINARY_DIR}/Ceres-stamp
    SOURCE_DIR ${CMAKE_BINARY_DIR}/Ceres-source
    BINARY_DIR ${CMAKE_BINARY_DIR}/Ceres-build
    INSTALL_DIR ${CMAKE_BINARY_DIR}/Ceres-install
    DOWNLOAD_NO_PROGRESS FALSE
    TIMEOUT 86400
    UPDATE_COMMAND ""
    PATCH_COMMAND ""
    CMAKE_GENERATOR ${CMAKE_GENERATOR}
    CMAKE_CACHE_ARGS ${Ceres_CACHE_ARGS}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    DEPENDS Eigen3
    LOG_DOWNLOAD ON
    LOG_CONFIGURE ON
    LOG_BUILD ON
    LOG_INSTALL ON
  )

  set(Ceres_DIR ${CMAKE_BINARY_DIR}/Ceres-install/lib/cmake/Ceres CACHE PATH "Ceres Solver install path" FORCE)
  list(APPEND DEP_LIST Ceres)
endif()
