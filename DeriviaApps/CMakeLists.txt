find_package(CLI11 REQUIRED CONFIG)

add_executable(DeriviaSmokeTest main.cpp)
target_link_libraries(DeriviaSmokeTest PRIVATE DeriviaCore CLI11::CLI11)

find_package(glfw3 CONFIG QUIET)
find_package(imgui CONFIG QUIET)
if(glfw3_FOUND AND imgui_FOUND)
  target_link_libraries(DeriviaSmokeTest PRIVATE glfw imgui::imgui)
  target_compile_definitions(DeriviaSmokeTest PRIVATE DERIVIA_HAS_GUI=1)
endif()

if(DERIVIA_ENABLE_PYTHON AND Python3_ROOT_DIR)
  # 内嵌 Python 是动态链接的 (python312.dll)，不像其他依赖都是静态库，运行时找不到就
  # 直接 DLL_NOT_FOUND 崩溃。装完直接拷到 exe 旁边，不用手动改 PATH 就能跑。
  add_custom_command(TARGET DeriviaSmokeTest POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      ${Python3_ROOT_DIR}/python312.dll ${Python3_ROOT_DIR}/python3.dll
      $<TARGET_FILE_DIR:DeriviaSmokeTest>
  )
endif()
