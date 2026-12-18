option(USE_SYSTEM_assimp "Use system Assimp" OFF)
if(NOT USE_SYSTEM_assimp)
  set(assimp_FILE_NAME assimp-5.4.3.tar.gz)
  set(assimp_URL
    "https://github.com/assimp/assimp/archive/refs/tags/v5.4.3.tar.gz"
    CACHE STRING "Assimp archive URL")
  set(assimp_DOWNLOAD_PATH
    "${THIRD_PARTY_DOWNLOAD_DIR}/${assimp_FILE_NAME}"
    CACHE STRING "Assimp archive path")
  option(assimp_CHECK_MD5 "Verify Assimp archive MD5" OFF)
  set(assimp_MD5 "" CACHE STRING "Assimp archive MD5 checksum (optional)")
  unset(assimp_DIR CACHE)
else()
  set(assimp_DIR "" CACHE PATH "System Assimp path")
  unset(assimp_FILE_NAME CACHE)
  unset(assimp_URL CACHE)
  unset(assimp_DOWNLOAD_PATH CACHE)
  unset(assimp_CHECK_MD5 CACHE)
  unset(assimp_MD5 CACHE)
endif()

if(NOT USE_SYSTEM_assimp)
  download_file_if_not_exist(${assimp_URL} ${assimp_DOWNLOAD_PATH} ${assimp_CHECK_MD5} "${assimp_MD5}")

  set(assimp_CACHE_ARGS
    ${ep_common_args}
    -DCMAKE_INSTALL_PREFIX:PATH=${CMAKE_BINARY_DIR}/assimp-install
    -DBUILD_SHARED_LIBS:BOOL=OFF
    -DASSIMP_BUILD_TESTS:BOOL=OFF
    -DASSIMP_BUILD_ASSIMP_TOOLS:BOOL=OFF
    -DASSIMP_BUILD_SAMPLES:BOOL=OFF
    -DASSIMP_INSTALL:BOOL=ON
    -DASSIMP_WARNINGS_AS_ERRORS:BOOL=OFF
  )

  check_external_cache_change(assimp ${CMAKE_BINARY_DIR}/assimp-build
    ${CMAKE_BINARY_DIR}/assimp-stamp assimp_CACHE_ARGS)
endif()

if(NOT USE_SYSTEM_assimp)
  ExternalProject_Add(
    assimp
    URL ${assimp_DOWNLOAD_PATH}
    PREFIX ${CMAKE_BINARY_DIR}/assimp-prefix
    STAMP_DIR ${CMAKE_BINARY_DIR}/assimp-stamp
    SOURCE_DIR ${CMAKE_BINARY_DIR}/assimp-source
    BINARY_DIR ${CMAKE_BINARY_DIR}/assimp-build
    INSTALL_DIR ${CMAKE_BINARY_DIR}/assimp-install
    DOWNLOAD_NO_PROGRESS FALSE
    TIMEOUT 86400
    UPDATE_COMMAND ""
    PATCH_COMMAND ""
    CMAKE_GENERATOR ${CMAKE_GENERATOR}
    CMAKE_CACHE_ARGS ${assimp_CACHE_ARGS}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    LOG_DOWNLOAD ON
    LOG_CONFIGURE ON
    LOG_BUILD ON
    LOG_INSTALL ON
  )

  set(assimp_DIR ${CMAKE_BINARY_DIR}/assimp-install/lib/cmake/assimp-5.4 CACHE PATH "Assimp install path" FORCE)
  list(APPEND DEP_LIST assimp)
endif()
