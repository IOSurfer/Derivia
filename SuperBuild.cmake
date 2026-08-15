include(SetupThirdPartyDirs)
setup_third_party_dirs()

set(DEP_LIST "")

# ======== Tier 1: 纯头文件 / 轻量依赖 ========
include(${CMAKE_SOURCE_DIR}/Superbuild/EigenConfiguration.cmake)
include(${CMAKE_SOURCE_DIR}/Superbuild/FmtConfiguration.cmake)
include(${CMAKE_SOURCE_DIR}/Superbuild/NlohmannJsonConfiguration.cmake)
include(${CMAKE_SOURCE_DIR}/Superbuild/CLI11Configuration.cmake)
include(${CMAKE_SOURCE_DIR}/Superbuild/EnTTConfiguration.cmake)

# ======== Tier 2: 轻量/中量编译型依赖 ========
include(${CMAKE_SOURCE_DIR}/Superbuild/Catch2Configuration.cmake)
include(${CMAKE_SOURCE_DIR}/Superbuild/GLFWConfiguration.cmake)
include(${CMAKE_SOURCE_DIR}/Superbuild/ImGuiConfiguration.cmake)

# ======== Tier 3: 重量级几何依赖 ========
include(${CMAKE_SOURCE_DIR}/Superbuild/BoostConfiguration.cmake)
if(DERIVIA_ENABLE_CGAL)
  include(${CMAKE_SOURCE_DIR}/Superbuild/CGALConfiguration.cmake)
endif()
include(${CMAKE_SOURCE_DIR}/Superbuild/LibiglConfiguration.cmake)

# ======== Tier 4: 最重 / 风险最高的依赖 ========
include(${CMAKE_SOURCE_DIR}/Superbuild/AssimpConfiguration.cmake)
if(DERIVIA_ENABLE_CERES)
  include(${CMAKE_SOURCE_DIR}/Superbuild/CeresConfiguration.cmake)
endif()
if(DERIVIA_ENABLE_PYTHON)
  include(${CMAKE_SOURCE_DIR}/Superbuild/Python3Configuration.cmake)
  include(${CMAKE_SOURCE_DIR}/Superbuild/Pybind11Configuration.cmake)
endif()

# ======== 最终阶段: 构建 Derivia 本体 ========
include(${CMAKE_SOURCE_DIR}/Superbuild/DeriviaProjectConfiguration.cmake)
