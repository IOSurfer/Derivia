# ========配置选项========
option(USE_SYSTEM_GLFW "是否使用系统中安装的 GLFW" OFF)
if(NOT USE_SYSTEM_GLFW)
  set(GLFW_FILE_NAME glfw-3.4.tar.gz)
  set(GLFW_URL
    "https://github.com/glfw/glfw/archive/refs/tags/3.4.tar.gz"
    CACHE STRING "GLFW 源码包下载地址")
  set(GLFW_DOWNLOAD_PATH
    "${THIRD_PARTY_DOWNLOAD_DIR}/${GLFW_FILE_NAME}"
    CACHE STRING "GLFW 源码包下载路径")
  option(GLFW_CHECK_MD5 "是否校验 GLFW 源码包 MD5" OFF)
  set(GLFW_MD5 "" CACHE STRING "GLFW 源码包 MD5 校验值（可选）")
  unset(GLFW_DIR CACHE)
else()
  set(GLFW_DIR "" CACHE PATH "系统安装的 GLFW 路径")
  unset(GLFW_FILE_NAME CACHE)
  unset(GLFW_URL CACHE)
  unset(GLFW_DOWNLOAD_PATH CACHE)
  unset(GLFW_CHECK_MD5 CACHE)
  unset(GLFW_MD5 CACHE)
endif()

# ========配置阶段========
if(NOT USE_SYSTEM_GLFW)
  download_file_if_not_exist(${GLFW_URL} ${GLFW_DOWNLOAD_PATH} ${GLFW_CHECK_MD5} "${GLFW_MD5}")

  set(GLFW_CACHE_ARGS
    ${ep_common_args}
    -DCMAKE_INSTALL_PREFIX:PATH=${CMAKE_BINARY_DIR}/GLFW-install
    -DBUILD_SHARED_LIBS:BOOL=OFF
    -DGLFW_BUILD_EXAMPLES:BOOL=OFF
    -DGLFW_BUILD_TESTS:BOOL=OFF
    -DGLFW_BUILD_DOCS:BOOL=OFF
    -DGLFW_INSTALL:BOOL=ON
  )

  check_external_cache_change(GLFW ${CMAKE_BINARY_DIR}/GLFW-build
    ${CMAKE_BINARY_DIR}/GLFW-stamp GLFW_CACHE_ARGS)
endif()

# ========构建阶段========
if(NOT USE_SYSTEM_GLFW)
  ExternalProject_Add(
    GLFW
    URL ${GLFW_DOWNLOAD_PATH}
    PREFIX ${CMAKE_BINARY_DIR}/GLFW-prefix
    STAMP_DIR ${CMAKE_BINARY_DIR}/GLFW-stamp
    SOURCE_DIR ${CMAKE_BINARY_DIR}/GLFW-source
    BINARY_DIR ${CMAKE_BINARY_DIR}/GLFW-build
    INSTALL_DIR ${CMAKE_BINARY_DIR}/GLFW-install
    DOWNLOAD_NO_PROGRESS FALSE
    UPDATE_COMMAND ""
    PATCH_COMMAND ""
    CMAKE_GENERATOR ${CMAKE_GENERATOR}
    CMAKE_CACHE_ARGS ${GLFW_CACHE_ARGS}
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    LOG_DOWNLOAD ON
    LOG_CONFIGURE ON
    LOG_BUILD ON
    LOG_INSTALL ON
  )

  set(GLFW_DIR ${CMAKE_BINARY_DIR}/GLFW-install/lib/cmake/glfw3 CACHE PATH "GLFW 安装路径" FORCE)
  set(glfw3_DIR ${CMAKE_BINARY_DIR}/GLFW-install/lib/cmake/glfw3 CACHE PATH "GLFW 安装路径 (glfw3 find_package 名)" FORCE)
  list(APPEND DEP_LIST GLFW)
endif()
