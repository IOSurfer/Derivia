
option(USE_SYSTEM_Python3 "Use system Python 3.12" OFF)
if(NOT USE_SYSTEM_Python3)
  set(Python3Src_GIT_REPOSITORY "https://github.com/python/cpython.git"
    CACHE STRING "CPython repository URL")
  set(Python3Src_GIT_TAG "v3.12.7" CACHE STRING "CPython source tag")
  unset(Python3_ROOT_DIR CACHE)
else()
  set(Python3_ROOT_DIR "" CACHE PATH "System Python 3.12 path")
  unset(Python3Src_GIT_REPOSITORY CACHE)
  unset(Python3Src_GIT_TAG CACHE)
endif()

if(NOT USE_SYSTEM_Python3)
  set(_py_src ${CMAKE_BINARY_DIR}/Python3-source)
  set(_py_build_amd64 ${_py_src}/PCbuild/amd64)
  set(_py_bootstrap_exe ${_py_build_amd64}/python.exe)
  set(_py_install ${CMAKE_BINARY_DIR}/Python3-install)

  set(_py_build_wrapper ${CMAKE_BINARY_DIR}/Python3-build-wrapper.bat)
  file(WRITE ${_py_build_wrapper}
"@echo off\r\n\"${_py_src}/PCbuild/build.bat\" -p x64 -c Release \"/p:PlatformToolset=v145\"\r\n")

  ExternalProject_Add(
    Python3
    GIT_REPOSITORY ${Python3Src_GIT_REPOSITORY}
    GIT_TAG ${Python3Src_GIT_TAG}
    GIT_SHALLOW TRUE
    GIT_PROGRESS TRUE
    PREFIX ${CMAKE_BINARY_DIR}/Python3-prefix
    STAMP_DIR ${CMAKE_BINARY_DIR}/Python3-stamp
    SOURCE_DIR ${_py_src}
    BINARY_DIR ${_py_src}
    INSTALL_DIR ${_py_install}
    UPDATE_COMMAND ""
    PATCH_COMMAND ""
    CONFIGURE_COMMAND cmd.exe /c "${_py_src}/PCbuild/get_externals.bat" --no-tkinter
    BUILD_COMMAND cmd.exe /c "${_py_build_wrapper}"
    INSTALL_COMMAND cmd.exe /c "${_py_bootstrap_exe}" "${_py_src}/PC/layout/main.py"
      -s "${_py_src}" -b "${_py_build_amd64}" --copy "${_py_install}"
      --preset-default --include-dev --include-pip
    LOG_DOWNLOAD ON
    LOG_CONFIGURE ON
    LOG_BUILD ON
    LOG_INSTALL ON
  )

  set(Python3_ROOT_DIR ${_py_install} CACHE PATH "Python 3.12 install path" FORCE)
  set(Python3_EXECUTABLE ${_py_install}/python.exe CACHE FILEPATH "Python 3.12 executable" FORCE)
  list(APPEND DEP_LIST Python3)
endif()
