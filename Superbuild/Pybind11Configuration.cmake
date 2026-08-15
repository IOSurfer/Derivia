# ========配置选项========
option(USE_SYSTEM_pybind11 "是否使用系统中安装的 pybind11" OFF)
if(NOT USE_SYSTEM_pybind11)
  set(pybind11_FILE_NAME pybind11-2.13.6.tar.gz)
  set(pybind11_URL
    "https://github.com/pybind/pybind11/archive/refs/tags/v2.13.6.tar.gz"
    CACHE STRING "pybind11 源码包下载地址")
  set(pybind11_DOWNLOAD_PATH
    "${THIRD_PARTY_DOWNLOAD_DIR}/${pybind11_FILE_NAME}"
    CACHE STRING "pybind11 源码包下载路径")
  option(pybind11_CHECK_MD5 "是否校验 pybind11 源码包 MD5" OFF)
  set(pybind11_MD5 "" CACHE STRING "pybind11 源码包 MD5 校验值（可选）")
  unset(pybind11_DIR CACHE)
else()
  set(pybind11_DIR "" CACHE PATH "系统安装的 pybind11 路径")
  unset(pybind11_FILE_NAME CACHE)
  unset(pybind11_URL CACHE)
  unset(pybind11_DOWNLOAD_PATH CACHE)
  unset(pybind11_CHECK_MD5 CACHE)
  unset(pybind11_MD5 CACHE)
endif()

# ========配置阶段========
if(NOT USE_SYSTEM_pybind11)
  download_file_if_not_exist(${pybind11_URL} ${pybind11_DOWNLOAD_PATH} ${pybind11_CHECK_MD5} "${pybind11_MD5}")

  set(pybind11_CACHE_ARGS
    ${ep_common_args}
    -DCMAKE_INSTALL_PREFIX:PATH=${CMAKE_BINARY_DIR}/pybind11-install
    -DPYBIND11_TEST:BOOL=OFF
    -DPYBIND11_INSTALL:BOOL=ON
    -DPython3_ROOT_DIR:PATH=${Python3_ROOT_DIR}
    -DPython3_EXECUTABLE:FILEPATH=${Python3_EXECUTABLE}
    -DPython3_FIND_STRATEGY:STRING=LOCATION
  )

  check_external_cache_change(pybind11 ${CMAKE_BINARY_DIR}/pybind11-build
    ${CMAKE_BINARY_DIR}/pybind11-stamp pybind11_CACHE_ARGS)
endif()

# ========构建阶段========
if(NOT USE_SYSTEM_pybind11)
  ExternalProject_Add(
    pybind11
    URL ${pybind11_DOWNLOAD_PATH}
    PREFIX ${CMAKE_BINARY_DIR}/pybind11-prefix
    STAMP_DIR ${CMAKE_BINARY_DIR}/pybind11-stamp
    SOURCE_DIR ${CMAKE_BINARY_DIR}/pybind11-source
    BINARY_DIR ${CMAKE_BINARY_DIR}/pybind11-build
    INSTALL_DIR ${CMAKE_BINARY_DIR}/pybind11-install
    DOWNLOAD_NO_PROGRESS FALSE
    UPDATE_COMMAND ""
    PATCH_COMMAND ""
    CMAKE_GENERATOR ${CMAKE_GENERATOR}
    CMAKE_CACHE_ARGS ${pybind11_CACHE_ARGS}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    DEPENDS Python3
    LOG_DOWNLOAD ON
    LOG_CONFIGURE ON
    LOG_BUILD ON
    LOG_INSTALL ON
  )

  set(pybind11_DIR ${CMAKE_BINARY_DIR}/pybind11-install/share/cmake/pybind11 CACHE PATH "pybind11 安装路径" FORCE)
  list(APPEND DEP_LIST pybind11)
endif()
