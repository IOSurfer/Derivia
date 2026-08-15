# Boost 仅以"解压头文件、不编译"的方式引入，供 CGAL 的 header-only 内核和
# Boost.Multiprecision（GMP/MPFR 的回退方案）使用。参见 Docs/BuildDesign.md。

# ========配置选项========
set(Boost_FILE_NAME boost_1_86_0.tar.gz)
set(Boost_URL
  "https://archives.boost.io/release/1.86.0/source/boost_1_86_0.tar.gz"
  CACHE STRING "Boost 源码包下载地址")
set(Boost_DOWNLOAD_PATH
  "${THIRD_PARTY_DOWNLOAD_DIR}/${Boost_FILE_NAME}"
  CACHE STRING "Boost 源码包下载路径")
option(Boost_CHECK_MD5 "是否校验 Boost 源码包 MD5" OFF)
set(Boost_MD5 "" CACHE STRING "Boost 源码包 MD5 校验值（可选）")

# ========构建阶段（只下载解压，不编译，Boost 以头文件方式使用）========
ExternalProject_Add(
  Boost
  URL ${Boost_URL}
  PREFIX ${CMAKE_BINARY_DIR}/Boost-prefix
  STAMP_DIR ${CMAKE_BINARY_DIR}/Boost-stamp
  SOURCE_DIR ${CMAKE_BINARY_DIR}/Boost-install
  DOWNLOAD_DIR ${THIRD_PARTY_DOWNLOAD_DIR}
  DOWNLOAD_NO_PROGRESS FALSE
  CONFIGURE_COMMAND ""
  BUILD_COMMAND ""
  INSTALL_COMMAND ""
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  LOG_DOWNLOAD ON
)

set(BOOST_ROOT ${CMAKE_BINARY_DIR}/Boost-install CACHE PATH "Boost 安装路径（仅头文件）" FORCE)
list(APPEND DEP_LIST Boost)
