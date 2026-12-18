option(USE_SYSTEM_fmt "Use system fmt" OFF)
if(NOT USE_SYSTEM_fmt)
  set(fmt_FILE_NAME fmt-11.0.2.tar.gz)
  set(fmt_URL
    "https://github.com/fmtlib/fmt/archive/refs/tags/11.0.2.tar.gz"
    CACHE STRING "fmt archive URL")
  set(fmt_DOWNLOAD_PATH
    "${THIRD_PARTY_DOWNLOAD_DIR}/${fmt_FILE_NAME}"
    CACHE STRING "fmt archive path")
  option(fmt_CHECK_MD5 "Verify fmt archive MD5" OFF)
  set(fmt_MD5 "" CACHE STRING "fmt archive MD5 checksum (optional)")
  unset(fmt_DIR CACHE)
else()
  set(fmt_DIR "" CACHE PATH "System fmt path")
  unset(fmt_FILE_NAME CACHE)
  unset(fmt_URL CACHE)
  unset(fmt_DOWNLOAD_PATH CACHE)
  unset(fmt_CHECK_MD5 CACHE)
  unset(fmt_MD5 CACHE)
endif()

if(NOT USE_SYSTEM_fmt)
  download_file_if_not_exist(${fmt_URL} ${fmt_DOWNLOAD_PATH} ${fmt_CHECK_MD5} "${fmt_MD5}")

  set(fmt_CACHE_ARGS
    ${ep_common_args}
    -DCMAKE_INSTALL_PREFIX:PATH=${CMAKE_BINARY_DIR}/fmt-install
    -DBUILD_SHARED_LIBS:BOOL=OFF
    -DFMT_TEST:BOOL=OFF
    -DFMT_DOC:BOOL=OFF
    -DFMT_INSTALL:BOOL=ON
  )

  check_external_cache_change(fmt ${CMAKE_BINARY_DIR}/fmt-build
    ${CMAKE_BINARY_DIR}/fmt-stamp fmt_CACHE_ARGS)
endif()

if(NOT USE_SYSTEM_fmt)
  ExternalProject_Add(
    fmt
    URL ${fmt_DOWNLOAD_PATH}
    PREFIX ${CMAKE_BINARY_DIR}/fmt-prefix
    STAMP_DIR ${CMAKE_BINARY_DIR}/fmt-stamp
    SOURCE_DIR ${CMAKE_BINARY_DIR}/fmt-source
    BINARY_DIR ${CMAKE_BINARY_DIR}/fmt-build
    INSTALL_DIR ${CMAKE_BINARY_DIR}/fmt-install
    DOWNLOAD_NO_PROGRESS FALSE
    UPDATE_COMMAND ""
    PATCH_COMMAND ""
    CMAKE_GENERATOR ${CMAKE_GENERATOR}
    CMAKE_CACHE_ARGS ${fmt_CACHE_ARGS}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    LOG_DOWNLOAD ON
    LOG_CONFIGURE ON
    LOG_BUILD ON
    LOG_INSTALL ON
  )

  set(fmt_DIR ${CMAKE_BINARY_DIR}/fmt-install/lib/cmake/fmt CACHE PATH "fmt install path" FORCE)
  list(APPEND DEP_LIST fmt)
endif()
