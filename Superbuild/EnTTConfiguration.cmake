option(USE_SYSTEM_EnTT "Use system EnTT" OFF)
if(NOT USE_SYSTEM_EnTT)
  set(EnTT_FILE_NAME EnTT-3.13.2.tar.gz)
  set(EnTT_URL
    "https://github.com/skypjack/entt/archive/refs/tags/v3.13.2.tar.gz"
    CACHE STRING "EnTT archive URL")
  set(EnTT_DOWNLOAD_PATH
    "${THIRD_PARTY_DOWNLOAD_DIR}/${EnTT_FILE_NAME}"
    CACHE STRING "EnTT archive path")
  option(EnTT_CHECK_MD5 "Verify EnTT archive MD5" OFF)
  set(EnTT_MD5 "" CACHE STRING "EnTT archive MD5 checksum (optional)")
  unset(EnTT_DIR CACHE)
else()
  set(EnTT_DIR "" CACHE PATH "System EnTT path")
  unset(EnTT_FILE_NAME CACHE)
  unset(EnTT_URL CACHE)
  unset(EnTT_DOWNLOAD_PATH CACHE)
  unset(EnTT_CHECK_MD5 CACHE)
  unset(EnTT_MD5 CACHE)
endif()

if(NOT USE_SYSTEM_EnTT)
  download_file_if_not_exist(${EnTT_URL} ${EnTT_DOWNLOAD_PATH} ${EnTT_CHECK_MD5} "${EnTT_MD5}")

  set(EnTT_CACHE_ARGS
    ${ep_common_args}
    -DCMAKE_INSTALL_PREFIX:PATH=${CMAKE_BINARY_DIR}/EnTT-install
    -DENTT_BUILD_TESTING:BOOL=OFF
    -DENTT_BUILD_DOCS:BOOL=OFF
    -DENTT_BUILD_EXAMPLE:BOOL=OFF
    -DENTT_INSTALL:BOOL=ON
  )

  check_external_cache_change(EnTT ${CMAKE_BINARY_DIR}/EnTT-build
    ${CMAKE_BINARY_DIR}/EnTT-stamp EnTT_CACHE_ARGS)
endif()

if(NOT USE_SYSTEM_EnTT)
  ExternalProject_Add(
    EnTT
    URL ${EnTT_DOWNLOAD_PATH}
    PREFIX ${CMAKE_BINARY_DIR}/EnTT-prefix
    STAMP_DIR ${CMAKE_BINARY_DIR}/EnTT-stamp
    SOURCE_DIR ${CMAKE_BINARY_DIR}/EnTT-source
    BINARY_DIR ${CMAKE_BINARY_DIR}/EnTT-build
    INSTALL_DIR ${CMAKE_BINARY_DIR}/EnTT-install
    DOWNLOAD_NO_PROGRESS FALSE
    UPDATE_COMMAND ""
    PATCH_COMMAND ""
    CMAKE_GENERATOR ${CMAKE_GENERATOR}
    CMAKE_CACHE_ARGS ${EnTT_CACHE_ARGS}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    LOG_DOWNLOAD ON
    LOG_CONFIGURE ON
    LOG_BUILD ON
    LOG_INSTALL ON
  )

  set(EnTT_DIR ${CMAKE_BINARY_DIR}/EnTT-install/lib/EnTT/cmake CACHE PATH "EnTT install path" FORCE)
  list(APPEND DEP_LIST EnTT)
endif()
