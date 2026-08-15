# ========配置选项========
option(USE_SYSTEM_fmt "是否使用系统中安装的 fmt" OFF)
if(NOT USE_SYSTEM_fmt)
  set(fmt_FILE_NAME fmt-11.0.2.tar.gz)
  set(fmt_URL
    "https://github.com/fmtlib/fmt/archive/refs/tags/11.0.2.tar.gz"
    CACHE STRING "fmt 源码包下载地址")
  set(fmt_DOWNLOAD_PATH
    "${THIRD_PARTY_DOWNLOAD_DIR}/${fmt_FILE_NAME}"
    CACHE STRING "fmt 源码包下载路径")
  option(fmt_CHECK_MD5 "是否校验 fmt 源码包 MD5" OFF)
  set(fmt_MD5 "" CACHE STRING "fmt 源码包 MD5 校验值（可选）")
  unset(fmt_DIR CACHE)
else()
  set(fmt_DIR "" CACHE PATH "系统安装的 fmt 路径")
  unset(fmt_FILE_NAME CACHE)
  unset(fmt_URL CACHE)
  unset(fmt_DOWNLOAD_PATH CACHE)
  unset(fmt_CHECK_MD5 CACHE)
  unset(fmt_MD5 CACHE)
endif()

# ========配置阶段========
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

# ========构建阶段========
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

  set(fmt_DIR ${CMAKE_BINARY_DIR}/fmt-install/lib/cmake/fmt CACHE PATH "fmt 安装路径" FORCE)
  list(APPEND DEP_LIST fmt)
endif()
