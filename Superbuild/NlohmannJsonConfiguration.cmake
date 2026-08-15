# ========配置选项========
option(USE_SYSTEM_nlohmann_json "是否使用系统中安装的 nlohmann_json" OFF)
if(NOT USE_SYSTEM_nlohmann_json)
  set(nlohmann_json_FILE_NAME json-3.11.3.tar.gz)
  set(nlohmann_json_URL
    "https://github.com/nlohmann/json/archive/refs/tags/v3.11.3.tar.gz"
    CACHE STRING "nlohmann_json 源码包下载地址")
  set(nlohmann_json_DOWNLOAD_PATH
    "${THIRD_PARTY_DOWNLOAD_DIR}/${nlohmann_json_FILE_NAME}"
    CACHE STRING "nlohmann_json 源码包下载路径")
  option(nlohmann_json_CHECK_MD5 "是否校验 nlohmann_json 源码包 MD5" OFF)
  set(nlohmann_json_MD5 "" CACHE STRING "nlohmann_json 源码包 MD5 校验值（可选）")
  unset(nlohmann_json_DIR CACHE)
else()
  set(nlohmann_json_DIR "" CACHE PATH "系统安装的 nlohmann_json 路径")
  unset(nlohmann_json_FILE_NAME CACHE)
  unset(nlohmann_json_URL CACHE)
  unset(nlohmann_json_DOWNLOAD_PATH CACHE)
  unset(nlohmann_json_CHECK_MD5 CACHE)
  unset(nlohmann_json_MD5 CACHE)
endif()

# ========配置阶段========
if(NOT USE_SYSTEM_nlohmann_json)
  download_file_if_not_exist(${nlohmann_json_URL} ${nlohmann_json_DOWNLOAD_PATH}
    ${nlohmann_json_CHECK_MD5} "${nlohmann_json_MD5}")

  set(nlohmann_json_CACHE_ARGS
    ${ep_common_args}
    -DCMAKE_INSTALL_PREFIX:PATH=${CMAKE_BINARY_DIR}/nlohmann_json-install
    -DJSON_BuildTests:BOOL=OFF
    -DJSON_Install:BOOL=ON
  )

  check_external_cache_change(nlohmann_json ${CMAKE_BINARY_DIR}/nlohmann_json-build
    ${CMAKE_BINARY_DIR}/nlohmann_json-stamp nlohmann_json_CACHE_ARGS)
endif()

# ========构建阶段========
if(NOT USE_SYSTEM_nlohmann_json)
  ExternalProject_Add(
    nlohmann_json
    URL ${nlohmann_json_DOWNLOAD_PATH}
    PREFIX ${CMAKE_BINARY_DIR}/nlohmann_json-prefix
    STAMP_DIR ${CMAKE_BINARY_DIR}/nlohmann_json-stamp
    SOURCE_DIR ${CMAKE_BINARY_DIR}/nlohmann_json-source
    BINARY_DIR ${CMAKE_BINARY_DIR}/nlohmann_json-build
    INSTALL_DIR ${CMAKE_BINARY_DIR}/nlohmann_json-install
    DOWNLOAD_NO_PROGRESS FALSE
    UPDATE_COMMAND ""
    PATCH_COMMAND ""
    CMAKE_GENERATOR ${CMAKE_GENERATOR}
    CMAKE_CACHE_ARGS ${nlohmann_json_CACHE_ARGS}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    LOG_DOWNLOAD ON
    LOG_CONFIGURE ON
    LOG_BUILD ON
    LOG_INSTALL ON
  )

  set(nlohmann_json_DIR ${CMAKE_BINARY_DIR}/nlohmann_json-install/share/cmake/nlohmann_json
    CACHE PATH "nlohmann_json 安装路径" FORCE)
  list(APPEND DEP_LIST nlohmann_json)
endif()
