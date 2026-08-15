find_package(Catch2 3 REQUIRED CONFIG)

add_executable(DeriviaTests TestReflection.cpp)
target_link_libraries(DeriviaTests PRIVATE DeriviaCore Catch2::Catch2WithMain)

if(DERIVIA_ENABLE_PYTHON AND Python3_ROOT_DIR)
  add_custom_command(TARGET DeriviaTests POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      ${Python3_ROOT_DIR}/python312.dll ${Python3_ROOT_DIR}/python3.dll
      $<TARGET_FILE_DIR:DeriviaTests>
  )
endif()

include(CTest)
include(Catch)
catch_discover_tests(DeriviaTests)
