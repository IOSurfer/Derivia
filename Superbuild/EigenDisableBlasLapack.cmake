# Eigen 3.4.0 的顶层 CMakeLists.txt 无条件 add_subdirectory(blas/lapack)，
# 而 blas/CMakeLists.txt 又无条件 enable_language(Fortran)。我们只需要 Eigen
# 的头文件，不需要它附带的 BLAS/LAPACK 兼容层，直接把这几行摘掉，避免因为环境里
# 一个不可用的 Fortran 编译器（且与 MSVC 的 /machine:x64 链接参数不兼容）而失败。
set(_eigen_cmakelists "${EIGEN_PATCH_TARGET}/CMakeLists.txt")
file(READ "${_eigen_cmakelists}" _content)

set(_old_block [[if(EIGEN_LEAVE_TEST_IN_ALL_TARGET)
  add_subdirectory(blas)
  add_subdirectory(lapack)
else()
  add_subdirectory(blas EXCLUDE_FROM_ALL)
  add_subdirectory(lapack EXCLUDE_FROM_ALL)
endif()]])

string(FIND "${_content}" "${_old_block}" _pos)
if(_pos EQUAL -1)
  message(WARNING "EigenDisableBlasLapack: expected blas/lapack block not found, skipping patch (Eigen source may have changed).")
else()
  string(REPLACE "${_old_block}" "# blas/lapack subdirectories removed by Derivia superbuild patch (Fortran not required)" _content "${_content}")
  file(WRITE "${_eigen_cmakelists}" "${_content}")
  message(STATUS "EigenDisableBlasLapack: patched out blas/lapack subdirectories")
endif()
