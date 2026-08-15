# Derivia 构建方案设计文档

本文档记录 Derivia 的第三方依赖超构建（superbuild）方案，避免这些决策和踩过的坑
之后被遗忘。整体风格参照同系列的 `LarmorDicomAlgorithm` 项目：一个根
`CMakeLists.txt` + `SuperBuild.cmake` 驱动一堆 `ExternalProject_Add`，每个依赖装到
自己独立的 `<Name>-install` 前缀下，最后再嵌套一次 `ExternalProject_Add` 去配置+编译
真正的产品代码（`Product/` → `DeriviaCore` / `DeriviaApps` / `Tests`）。

## 目录结构

```
Derivia/
  CMakeLists.txt              # 超构建入口：C++20、DERIVIA_ENABLE_* 开关
  SuperBuild.cmake            # 按依赖顺序 include 各个 Superbuild/*.cmake
  Superbuild/                 # 每个依赖一个 *Configuration.cmake
  CMake/
    Modules/                  # DownloadPackage / ConfigurationHelper / ...
    Toolchains/Ninja_MSVC.cmake
    ThirdParty/FindVcvars/
  Product/CMakeLists.txt      # "内层"项目，超构建的最后一站，见下文
  DeriviaCore/                # 库：Reflection、Base、IO、Math
  DeriviaApps/                # DeriviaSmokeTest 可执行文件
  Tests/                      # Catch2 单元测试
  Scripts/
    configure_derivia.py      # 生成 build/，走 Ninja + MSVC 工具链
    build_derivia.py          # cmake --build 的包装
```

### 为什么需要 `Product/`

超构建阶段（仓库根 `CMakeLists.txt`）运行的时候，Eigen/CGAL/... 这些依赖只是被
`ExternalProject_Add` "计划"要构建，此时它们还没有真的装到磁盘上，`find_package`
一定会失败。所以 `DeriviaCore`/`DeriviaApps`/`Tests` 不能直接被根项目
`add_subdirectory`，而是要打包成另一次独立的、"依赖全部装好之后才跑"的嵌套
`ExternalProject_Add`（见 `Superbuild/DeriviaProjectConfiguration.cmake`）。`Product/`
就是这次嵌套 configure 的 `SOURCE_DIR`，它只是 `add_subdirectory` 了仓库根下的
`DeriviaCore`/`DeriviaApps`/`Tests`（用相对路径引用，没有挪动这几个目录本身）。

## 依赖清单

| 依赖 | 版本 | 获取方式 | 备注 |
|---|---|---|---|
| Eigen | 3.4.0 | gitlab 源码包 | 头文件库；补丁掉了顶层 `add_subdirectory(blas/lapack)`（见下） |
| fmt | 11.0.2 | GitHub 源码包 | 静态库 |
| nlohmann_json | 3.11.3 | GitHub 源码包 | 头文件库 |
| CLI11 | 2.4.2 | GitHub 源码包 | 头文件库 |
| EnTT | 3.13.2 | GitHub 源码包 | 头文件库，`lib/EnTT/cmake` 下有 Config |
| Catch2 | 3.7.1 | GitHub 源码包 | 编译型，`Catch2::Catch2WithMain` |
| GLFW | 3.4 | GitHub 源码包 | 编译型静态库 |
| imgui | 1.91.5 | GitHub 源码包 | 上游不带 CMakeLists.txt，见下文"imgui 的 CMake 包装" |
| Boost | 1.86.0 | boost.io 官方源码包 | 只解压不编译，仅头文件用途 |
| CGAL | 6.0.1 | **GitHub Release 资产**（非 tag 自动包，见下） | header-only，回退 Boost.Multiprecision |
| libigl | 2.5.0 | GitHub 源码包 | 只启用 `igl::core`，其余模块全部关闭（见下） |
| Assimp | 5.4.3 | GitHub 源码包 | 静态库 |
| Ceres Solver | 2.2.0 | GitHub 源码包 | MINIGLOG，无 SuiteSparse（见下） |
| Python | 3.12.7 | `github.com/python/cpython` 源码（git tag） | Windows PCbuild 流程，见下文"Python 3.12 源码构建" |
| pybind11 | 2.13.6 | GitHub 源码包 | 依赖上面自建的 Python 3.12 |

所有 `*Configuration.cmake` 默认不校验 MD5（`*_CHECK_MD5` 选项默认 OFF），下载地址和
MD5 都是可覆盖的 CACHE 变量，想要更严格的可重现性可以自行填入 MD5 并打开校验开关。

## 关键设计决策

### 1. CGAL 不编译 GMP/MPFR，回退到 Boost.Multiprecision

GMP 官方不支持 MSVC，用 autotools 在 MSVC 下编译非常痛苦。CGAL 官方支持在检测不到
GMP/MPFR 时自动回退到 `Boost.Multiprecision` 作为精确数值类型的后端
（`-DCGAL_DISABLE_GMP:BOOL=TRUE`）。代价是精确谓词计算比原生 GMP 慢一些，对于一般的
几何实验平台够用。因此 Boost 只需要"下载解压头文件"，不需要编译任何 Boost 库
（`Superbuild/BoostConfiguration.cmake`，`CONFIGURE_COMMAND`/`BUILD_COMMAND`/
`INSTALL_COMMAND` 全部为空，和 Larmor 里 `ONNXConfiguration.cmake` 的预编译包下载模式
是同一种写法）。

### 2. CGAL 必须用官方 Release 资产，不能用 GitHub 自动生成的 tag 源码包

`https://github.com/CGAL/cgal/archive/refs/tags/v6.0.1.tar.gz`（GitHub 自动打包）缺少
`cmake_uninstall.cmake.in` 等只有官方发布流程才会生成的文件，`configure_file` 会直接
报错退出。必须用 `https://github.com/CGAL/cgal/releases/download/v6.0.1/CGAL-6.0.1.tar.xz`
这个官方 release 资产。

### 3. libigl 作为顶层项目构建时，几乎所有可选模块默认全开

libigl 的 `CMakeLists.txt` 里一堆 `option(LIBIGL_XXX ... ${LIBIGL_TOPLEVEL_PROJECT})`，
而我们用 `ExternalProject_Add` 单独构建它时它恰好就是"顶层项目"，于是 embree、glfw、
imgui、opengl、stb、predicates、spectra、xml、comiso、tetgen、triangle 全部会被默认
打开，每个还会再 `FetchContent` 自己的第三方代码（例如 embree 的 `CMakeLists.txt`
版本策略太老，在新版 CMake 下直接报错）。我们只需要 `igl::core`（以头文件为主的几何
算法），所以在 `Superbuild/LibiglConfiguration.cmake` 里把这些开关全部显式设为 OFF。
如果之后要用到某个模块（比如 `igl::opengl`/`igl::glfw` 做可视化），在这个文件里把对应
开关打开即可。

### 4. Ceres 用内置 MINIGLOG，不编译 glog/gflags/SuiteSparse

Ceres 默认依赖 glog + gflags 做日志，以及 SuiteSparse/CXSparse 做稀疏矩阵分解。对于一
个几何实验平台的求解器烟雾测试场景，这些都是不必要的额外超构建目标。Ceres 自带
`-DMINIGLOG=ON` 选项可以用一个内置的极简日志实现代替 glog/gflags；`-DSUITESPARSE=OFF
-DCXSPARSE=OFF -DEIGENSPARSE=ON` 让它只用 Eigen 自带的稠密/稀疏求解器。以后如果要解
大规模稀疏问题、需要 SuiteSparse 的性能，再单独加一个
`Superbuild/SuiteSparseConfiguration.cmake`。

### 5. imgui 的 CMake 包装

imgui 上游不提供 CMakeLists.txt。`Superbuild/ImGuiConfiguration.cmake` 用
`ExternalProject_Add` 的 `PATCH_COMMAND` 把 `Superbuild/ImGuiCMakeLists.txt.in` 复制成
imgui 源码目录里的 `CMakeLists.txt`，只编译 core 四个源文件加 GLFW/OpenGL3 backend，
装成一个 `imgui::imgui` 静态库目标。选择 GLFW + OpenGL3 backend 是因为 imgui 自带的
`imgui_impl_opengl3` 从 1.89 版本起自带一个精简版 OpenGL loader，不需要再额外引入
glad/glew。

### 6. Python 3.12 源码构建（superbuild 里风险最高的一步）

CPython 在 Windows 上的官方构建方式不是普通 CMake 项目，而是 `PCbuild/` 下的一套
MSBuild 流程，`Superbuild/Python3Configuration.cmake` 里对应拆成三步：

1. `PCbuild\get_externals.bat --no-tkinter`：拉取 openssl/zlib/libffi/sqlite/bzip2/xz/
   mpdecimal 等外部依赖源码（用 `--no-tkinter` 跳过 Tcl/Tk，因为我们自己的 GUI 用的是
   imgui，不需要 Tk）。
2. `PCbuild\build.bat -p x64 -c Release`：用 MSBuild 编译出
   `PCbuild\amd64\python.exe`。这一步依赖当前 shell 已经跑过 vcvars（我们所有构建命令
   都是通过 `CMakeFiles\vcvars64_wrapper.bat` 包起来跑的，所以 cl/link/MSBuild 已经在
   PATH 上，不需要 CPython 自己再用 vswhere 去探测一遍——这台机器上 `vswhere.exe`
   实际上找不到，如果 CPython 自己的探测逻辑依赖它，会失败）。
3. 用刚编译出来的 `python.exe` 自举运行 `PC\layout\main.py`
   （`--preset-default --include-dev --include-pip`），把构建产物整理成一个正常的可
   安装发行目录（含 `python.exe`、`Lib/`、`include/`、`libs/pythonXY.lib`），提供给
   pybind11 的 `find_package(Python3)` 使用。

如果这一步在别的机器上失败，大概率是 `get_externals.bat` 的网络问题（它是从
`github.com/python/cpython-source-deps` 和 `cpython-bin-deps` 拉取子仓库），或者
`PC/layout` 的命令行参数在具体的 3.12.x 补丁版本之间有细微差异。

### 7. Windows `vcvars` 环境变量解析的坑（`CMake/Toolchains/Ninja_MSVC.cmake`）

这两个是调通 Ninja+MSVC 工具链时踩到的、和依赖无关但会导致所有编译从根上失败的坑，
记录下来避免以后重新踩一遍：

- **不能用 `cmd.exe /c "\"${Vcvars_BATCH_FILE}\" && set"` 这种整体转义字符串。**
  cmd.exe 的 `/c` 解析规则不是标准 Win32 argv 解析，它不会把 `\"` 还原成字面双引号，
  会整个当成字面字符传下去，导致"命令未找到"。正确写法是把路径和 `&& set` 分开传给
  `execute_process` 的 `COMMAND`，让 CMake 只对含空格的路径本身加引号。
- **不能把 `vcvars64.bat && set` 的输出当 CMake list（按分号切分）处理。**
  `PATH`/`INCLUDE`/`LIB`/`LIBPATH` 本身就含有分号，而且很多 Windows 路径以反斜杠结尾
  （比如 `JAVA_HOME=...\`），一旦这个反斜杠恰好落在换行符转成的分号前面，就会被当成
  转义分号 `\;`，把这一行和下一行错误合并（实测中 `LIB` 那一行就是这样被吞进了
  `JAVA_HOME` 里，导致链接阶段找不到 `kernel32.lib`）。现在改成手动按 `"\n"`
  切分整段字符串，完全不经过 CMake 的 list/分号转义机制。

### 8. `download_file_if_not_exist` / `configure_network_proxy` 的空参数坑

`CMake/Modules/DownloadPackage.cmake` 和 `ConfigureNetworkProxy.cmake` 里如果某个
CACHE 变量（比如某个依赖的 MD5、或者没配代理时的 `CUSTOM_HTTPS_PROXY`）是空字符串，
不加引号直接 `${VAR}` 传给函数调用，CMake 会把这个空参数直接"吃掉"，导致函数收到的
实参数量对不上，报 "Function invoked with incorrect arguments"；`curl -x
${CUSTOM_HTTPS_PROXY} -o ...` 在代理为空时也会因为 `-x` 后面直接跟 `-o` 而把 `-o`
当成代理地址解析，报一堆看起来毫不相关的 URL/proxy 错误。统一做法：所有可能为空的
变量传参时都要加引号 `"${VAR}"`；`curl` 的 `-x` 只在代理非空时才加进命令行。

### 9. 已知的小尾巴（不影响构建，值得记一下）

- `DeriviaSmokeTest`/`DeriviaTests` 链接的是动态的 `python312.dll`（不像其他依赖都是
  静态库），运行时会因为找不到这个 DLL 直接以 `STATUS_DLL_NOT_FOUND` 崩溃。已经在
  `DeriviaApps/CMakeLists.txt` / `Tests/CMakeLists.txt` 里加了 `POST_BUILD` 步骤把
  `python312.dll`/`python3.dll` 拷到可执行文件旁边，所以从 `build_derivia.py` 出来的
  产物可以直接跑，不需要手动改 `PATH`。
- 运行时会打印一条 `Could not find platform independent libraries <prefix>`
  的警告：内嵌解释器用默认的路径探测逻辑找不到我们自建 Python 的 `Lib/` 标准库目录
  （因为可执行文件不在 `Python3-install/` 里）。这不影响像 `print()` 这种内建功能，
  但如果之后要在嵌入的脚本里 `import os`/`import json` 之类的标准库模块，大概率会失败。
  彻底解决需要在创建解释器前用 `PyConfig` 显式设置 `home`/`pythonpath` 指向
  `Python3-install`（而不是依赖自动探测），这部分留作后续工作。

## 如何新增一个依赖

1. 在 `Superbuild/` 下新建 `XxxConfiguration.cmake`，照抄 `Superbuild/EigenConfiguration.cmake`
   或 `Superbuild/GLFWConfiguration.cmake` 的结构（配置选项 → 下载 → `ExternalProject_Add`
   → 设置 `Xxx_DIR` → `list(APPEND DEP_LIST Xxx)`）。
2. 在 `SuperBuild.cmake` 里按依赖顺序 `include()` 这个新文件。
3. 如果下游（`DeriviaCore`/`DeriviaApps`）要用它，在
   `Superbuild/DeriviaProjectConfiguration.cmake` 的 `DeriviaProduct_CACHE_ARGS`
   里把新的 `Xxx_DIR` 传下去，并在 `DeriviaCore/CMakeLists.txt` 里 `find_package`。

## 构建方式

```
python Scripts/configure_derivia.py [--disable-cgal] [--disable-ceres] [--disable-python]
python Scripts/build_derivia.py [target] [-j N]
```

`--disable-*` 系列开关对应 `DERIVIA_ENABLE_CGAL` / `DERIVIA_ENABLE_CERES` /
`DERIVIA_ENABLE_PYTHON`，用于分阶段调试时跳过还没调通、或者本次不关心的重依赖。
