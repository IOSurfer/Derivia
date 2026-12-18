
set(Boost_FILE_NAME boost_1_86_0.tar.gz)
set(Boost_URL
  "https://archives.boost.io/release/1.86.0/source/boost_1_86_0.tar.gz"
  CACHE STRING "Boost archive URL")
set(Boost_DOWNLOAD_PATH
  "${THIRD_PARTY_DOWNLOAD_DIR}/${Boost_FILE_NAME}"
  CACHE STRING "Boost archive path")
option(Boost_CHECK_MD5 "Verify Boost archive MD5" OFF)
set(Boost_MD5 "" CACHE STRING "Boost archive MD5 checksum (optional)")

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

set(BOOST_ROOT ${CMAKE_BINARY_DIR}/Boost-install CACHE PATH "Boost install path (headers only)" FORCE)
list(APPEND DEP_LIST Boost)
