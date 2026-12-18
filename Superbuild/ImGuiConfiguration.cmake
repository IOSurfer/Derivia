set(ImGui_FILE_NAME imgui-1.91.5.tar.gz)
set(ImGui_URL
  "https://github.com/ocornut/imgui/archive/refs/tags/v1.91.5.tar.gz"
  CACHE STRING "imgui archive URL")
set(ImGui_DOWNLOAD_PATH
  "${THIRD_PARTY_DOWNLOAD_DIR}/${ImGui_FILE_NAME}"
  CACHE STRING "imgui archive path")
option(ImGui_CHECK_MD5 "Verify imgui archive MD5" OFF)
set(ImGui_MD5 "" CACHE STRING "imgui archive MD5 checksum (optional)")

download_file_if_not_exist(${ImGui_URL} ${ImGui_DOWNLOAD_PATH} ${ImGui_CHECK_MD5} "${ImGui_MD5}")

set(ImGui_CACHE_ARGS
  ${ep_common_args}
  -DCMAKE_INSTALL_PREFIX:PATH=${CMAKE_BINARY_DIR}/ImGui-install
  -Dglfw3_DIR:PATH=${glfw3_DIR}
)

check_external_cache_change(ImGui ${CMAKE_BINARY_DIR}/ImGui-build
  ${CMAKE_BINARY_DIR}/ImGui-stamp ImGui_CACHE_ARGS)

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

set(imgui_DIR ${CMAKE_BINARY_DIR}/ImGui-install/lib/cmake/imgui CACHE PATH "imgui install path" FORCE)
list(APPEND DEP_LIST ImGui)
