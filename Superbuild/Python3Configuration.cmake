# 从源码超构建 CPython 3.12（Windows 官方 PCbuild 流程），不是普通 CMake 子项目：
# 1) PCbuild\get_externals.bat 拉取 openssl/zlib/libffi 等外部依赖源码
# 2) PCbuild\build.bat 用 MSBuild 编译出 PCbuild\amd64\python.exe
# 3) PC\layout 工具把构建产物整理成一个可安装的发行目录（含 include/libs 供 pybind11 使用）
# 详见 Docs/BuildDesign.md。

# ========配置选项========
option(USE_SYSTEM_Python3 "是否使用系统中安装的 Python 3.12" OFF)
if(NOT USE_SYSTEM_Python3)
  set(Python3Src_GIT_REPOSITORY "https://github.com/python/cpython.git"
    CACHE STRING "CPython 源码仓库地址")
  set(Python3Src_GIT_TAG "v3.12.7" CACHE STRING "CPython 源码 tag")
  unset(Python3_ROOT_DIR CACHE)
else()
  set(Python3_ROOT_DIR "" CACHE PATH "系统安装的 Python 3.12 路径")
  unset(Python3Src_GIT_REPOSITORY CACHE)
  unset(Python3Src_GIT_TAG CACHE)
endif()

# ========构建阶段========
if(NOT USE_SYSTEM_Python3)
  set(_py_src ${CMAKE_BINARY_DIR}/Python3-source)
  set(_py_build_amd64 ${_py_src}/PCbuild/amd64)
  set(_py_bootstrap_exe ${_py_build_amd64}/python.exe)
  set(_py_install ${CMAKE_BINARY_DIR}/Python3-install)

  # build.bat 用批处理 %1 逐个取参数，未加引号的参数遇到 "=" 会被当成分隔符拆开
  # （build.bat 自己的帮助文本也提到这一点），所以传给它的字符串本身要带一对字面双引号。
  # 但 ExternalProject_Add 生成 stamp .cmake 脚本时，对 COMMAND 列表里本身含双引号的
  # 元素处理有问题（重新序列化时不会转义内部引号，导致生成的脚本语法损坏），所以不能
  # 直接把这个参数塞进 BUILD_COMMAND 列表，而是单独生成一个小的 wrapper.bat，把这个
  # 带引号的参数硬编码在文件里，BUILD_COMMAND 只需要调用这个 wrapper，不再经过
  # CMake 的 command-list 转义。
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
    # 注意: 这些命令参数会被原样写进嵌套 ExternalProject 生成的 stamp .cmake 文件里，
    # 必须用正斜杠路径，否则 nested cmake -P 重新解析时会把 "\P" 这种序列当成非法转义字符。
    # 这台机器上安装的是比 CPython PCbuild 项目文件默认识别的更新的 VS 工具集
    # (v145/14.50)，不显式指定的话 MSBuild 会去找早已不存在的 v140 工具集报错，
    # 所以要用 /p:PlatformToolset 覆盖成实际装的工具集版本。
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

  set(Python3_ROOT_DIR ${_py_install} CACHE PATH "Python 3.12 安装路径" FORCE)
  set(Python3_EXECUTABLE ${_py_install}/python.exe CACHE FILEPATH "Python 3.12 可执行文件" FORCE)
  list(APPEND DEP_LIST Python3)
endif()
