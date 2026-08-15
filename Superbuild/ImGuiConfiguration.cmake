# ========配置选项========
set(ImGui_FILE_NAME imgui-1.91.5.tar.gz)
set(ImGui_URL
  "https://github.com/ocornut/imgui/archive/refs/tags/v1.91.5.tar.gz"
  CACHE STRING "imgui 源码包下载地址")
set(ImGui_DOWNLOAD_PATH
  "${THIRD_PARTY_DOWNLOAD_DIR}/${ImGui_FILE_NAME}"
  CACHE STRING "imgui 源码包下载路径")
option(ImGui_CHECK_MD5 "是否校验 imgui 源码包 MD5" OFF)
set(ImGui_MD5 "" CACHE STRING "imgui 源码包 MD5 校验值（可选）")

# ========配置阶段========
download_file_if_not_exist(${ImGui_URL} ${ImGui_DOWNLOAD_PATH} ${ImGui_CHECK_MD5} "${ImGui_MD5}")

set(ImGui_CACHE_ARGS
  ${ep_common_args}
  -DCMAKE_INSTALL_PREFIX:PATH=${CMAKE_BINARY_DIR}/ImGui-install
  -Dglfw3_DIR:PATH=${glfw3_DIR}
)

check_external_cache_change(ImGui ${CMAKE_BINARY_DIR}/ImGui-build
  ${CMAKE_BINARY_DIR}/ImGui-stamp ImGui_CACHE_ARGS)

# ========构建阶段========
ExternalProject_Add(
  ImGui
  URL ${ImGui_DOWNLOAD_PATH}
  PREFIX ${CMAKE_BINARY_DIR}/ImGui-prefix
  STAMP_DIR ${CMAKE_BINARY_DIR}/ImGui-stamp
  SOURCE_DIR ${CMAKE_BINARY_DIR}/ImGui-source
  BINARY_DIR ${CMAKE_BINARY_DIR}/ImGui-build
  INSTALL_DIR ${CMAKE_BINARY_DIR}/ImGui-install
  DOWNLOAD_NO_PROGRESS FALSE
  UPDATE_COMMAND ""
  PATCH_COMMAND ${CMAKE_COMMAND} -E copy
    ${CMAKE_SOURCE_DIR}/Superbuild/ImGuiCMakeLists.txt.in
    ${CMAKE_BINARY_DIR}/ImGui-source/CMakeLists.txt
  CMAKE_GENERATOR ${CMAKE_GENERATOR}
  CMAKE_CACHE_ARGS ${ImGui_CACHE_ARGS}
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  DEPENDS GLFW
  LOG_DOWNLOAD ON
  LOG_CONFIGURE ON
  LOG_BUILD ON
  LOG_INSTALL ON
)

set(imgui_DIR ${CMAKE_BINARY_DIR}/ImGui-install/lib/cmake/imgui CACHE PATH "imgui 安装路径" FORCE)
list(APPEND DEP_LIST ImGui)
