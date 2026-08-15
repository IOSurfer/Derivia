# ========配置选项========
option(USE_SYSTEM_Catch2 "是否使用系统中安装的 Catch2" OFF)
if(NOT USE_SYSTEM_Catch2)
  set(Catch2_FILE_NAME Catch2-3.7.1.tar.gz)
  set(Catch2_URL
    "https://github.com/catchorg/Catch2/archive/refs/tags/v3.7.1.tar.gz"
    CACHE STRING "Catch2 源码包下载地址")
  set(Catch2_DOWNLOAD_PATH
    "${THIRD_PARTY_DOWNLOAD_DIR}/${Catch2_FILE_NAME}"
    CACHE STRING "Catch2 源码包下载路径")
  option(Catch2_CHECK_MD5 "是否校验 Catch2 源码包 MD5" OFF)
  set(Catch2_MD5 "" CACHE STRING "Catch2 源码包 MD5 校验值（可选）")
  unset(Catch2_DIR CACHE)
else()
  set(Catch2_DIR "" CACHE PATH "系统安装的 Catch2 路径")
  unset(Catch2_FILE_NAME CACHE)
  unset(Catch2_URL CACHE)
  unset(Catch2_DOWNLOAD_PATH CACHE)
  unset(Catch2_CHECK_MD5 CACHE)
  unset(Catch2_MD5 CACHE)
endif()

# ========配置阶段========
if(NOT USE_SYSTEM_Catch2)
  download_file_if_not_exist(${Catch2_URL} ${Catch2_DOWNLOAD_PATH} ${Catch2_CHECK_MD5} "${Catch2_MD5}")

  set(Catch2_CACHE_ARGS
    ${ep_common_args}
    -DCMAKE_INSTALL_PREFIX:PATH=${CMAKE_BINARY_DIR}/Catch2-install
    -DBUILD_SHARED_LIBS:BOOL=OFF
    -DCATCH_BUILD_TESTING:BOOL=OFF
    -DCATCH_ENABLE_WERROR:BOOL=OFF
    -DCATCH_INSTALL_DOCS:BOOL=OFF
    -DCATCH_INSTALL_EXTRAS:BOOL=ON
  )

  check_external_cache_change(Catch2 ${CMAKE_BINARY_DIR}/Catch2-build
    ${CMAKE_BINARY_DIR}/Catch2-stamp Catch2_CACHE_ARGS)
endif()

# ========构建阶段========
if(NOT USE_SYSTEM_Catch2)
  ExternalProject_Add(
    Catch2
    URL ${Catch2_DOWNLOAD_PATH}
    PREFIX ${CMAKE_BINARY_DIR}/Catch2-prefix
    STAMP_DIR ${CMAKE_BINARY_DIR}/Catch2-stamp
    SOURCE_DIR ${CMAKE_BINARY_DIR}/Catch2-source
    BINARY_DIR ${CMAKE_BINARY_DIR}/Catch2-build
    INSTALL_DIR ${CMAKE_BINARY_DIR}/Catch2-install
    DOWNLOAD_NO_PROGRESS FALSE
    UPDATE_COMMAND ""
    PATCH_COMMAND ""
    CMAKE_GENERATOR ${CMAKE_GENERATOR}
    CMAKE_CACHE_ARGS ${Catch2_CACHE_ARGS}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    LOG_DOWNLOAD ON
    LOG_CONFIGURE ON
    LOG_BUILD ON
    LOG_INSTALL ON
  )

  set(Catch2_DIR ${CMAKE_BINARY_DIR}/Catch2-install/lib/cmake/Catch2 CACHE PATH "Catch2 安装路径" FORCE)
  list(APPEND DEP_LIST Catch2)
endif()
