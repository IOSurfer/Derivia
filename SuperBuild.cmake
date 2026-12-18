include(SetupThirdPartyDirs)
setup_third_party_dirs()

set(DEP_LIST "")

include(${CMAKE_SOURCE_DIR}/Superbuild/EigenConfiguration.cmake)
include(${CMAKE_SOURCE_DIR}/Superbuild/FmtConfiguration.cmake)
include(${CMAKE_SOURCE_DIR}/Superbuild/NlohmannJsonConfiguration.cmake)
include(${CMAKE_SOURCE_DIR}/Superbuild/CLI11Configuration.cmake)
include(${CMAKE_SOURCE_DIR}/Superbuild/EnTTConfiguration.cmake)

include(${CMAKE_SOURCE_DIR}/Superbuild/Catch2Configuration.cmake)
include(${CMAKE_SOURCE_DIR}/Superbuild/GLFWConfiguration.cmake)
include(${CMAKE_SOURCE_DIR}/Superbuild/ImGuiConfiguration.cmake)

include(${CMAKE_SOURCE_DIR}/Superbuild/BoostConfiguration.cmake)
if(DERIVIA_ENABLE_CGAL)
  include(${CMAKE_SOURCE_DIR}/Superbuild/CGALConfiguration.cmake)
endif()
include(${CMAKE_SOURCE_DIR}/Superbuild/LibiglConfiguration.cmake)

include(${CMAKE_SOURCE_DIR}/Superbuild/AssimpConfiguration.cmake)
if(DERIVIA_ENABLE_CERES)
  include(${CMAKE_SOURCE_DIR}/Superbuild/CeresConfiguration.cmake)
endif()
if(DERIVIA_ENABLE_PYTHON)
  include(${CMAKE_SOURCE_DIR}/Superbuild/Python3Configuration.cmake)
  include(${CMAKE_SOURCE_DIR}/Superbuild/Pybind11Configuration.cmake)
endif()

include(${CMAKE_SOURCE_DIR}/Superbuild/DeriviaProjectConfiguration.cmake)
