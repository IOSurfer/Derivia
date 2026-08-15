# Ninja-MSVC-Toolchain.cmake
list(APPEND CMAKE_MODULE_PATH ${CMAKE_SOURCE_DIR}/CMake/ThirdParty/FindVcvars)
message(STATUS "CMAKE_MODULE_PATH=${CMAKE_MODULE_PATH}")

set(CMAKE_GENERATOR_PLATFORM x64 CACHE STRING "Build architecture")

find_program(NINJA_EXE NAMES ninja ninja-build)
if (NINJA_EXE)
    set(CMAKE_MAKE_PROGRAM "${NINJA_EXE}" CACHE FILEPATH "Ninja executable" FORCE)
else()
    message(FATAL_ERROR "Ninja not found. Please install Ninja or add it to PATH.")
endif()

# Invoke VS vcvars64.bat
if(NOT DEFINED ENV{VSCMD_ARG_TGT_ARCH})
    # Detect vcvars with FindVcvars.cmake 
    find_package(Vcvars REQUIRED)

    message(STATUS "Using vcvars script: ${Vcvars_BATCH_FILE}")
    message(STATUS "wrapper script generated in: ${Vcvars_WRAPPER_BATCH_FILE}")

    if(EXISTS "${Vcvars_BATCH_FILE}")
        # 注意: cmd.exe 的 /c 解析规则和普通 Win32 argv 解析不一样，它不会把 \" 还原成
        # 字面双引号，所以不能手写 "\"${path}\" && set" 这种整体转义字符串（会被当成
        # 字面反斜杠+引号传给 cmd，导致找不到命令）。分开传参，让 CMake 只对含空格的
        # 路径本身加引号即可。
        execute_process(
            COMMAND cmd.exe /c "${Vcvars_BATCH_FILE}" && set
            OUTPUT_VARIABLE _env_out
            ERROR_VARIABLE _env_err
            OUTPUT_STRIP_TRAILING_WHITESPACE
        )
        # 不能把这段输出当 CMake list 处理（按分号切分）：PATH/INCLUDE/LIB/LIBPATH
        # 本身含有分号，而且很多 Windows 路径以反斜杠结尾（例如 JAVA_HOME=...\），一旦
        # 反斜杠恰好落在换行符转成的分号前面，就会被当成转义分号 `\;`，把这一行和下一
        # 行错误地合并。因此这里手动按 "\n" 切分整个字符串，完全不经过 CMake list。
        set(_env_remaining "${_env_out}")
        string(LENGTH "${_env_remaining}" _env_remaining_len)
        while(_env_remaining_len GREATER 0)
            string(FIND "${_env_remaining}" "\n" _nl_pos)
            if(_nl_pos EQUAL -1)
                set(line "${_env_remaining}")
                set(_env_remaining "")
            else()
                string(SUBSTRING "${_env_remaining}" 0 ${_nl_pos} line)
                math(EXPR _next_pos "${_nl_pos}+1")
                string(SUBSTRING "${_env_remaining}" ${_next_pos} -1 _env_remaining)
            endif()
            string(REGEX REPLACE "\r$" "" line "${line}")
            string(FIND "${line}" "=" eq_pos)
            if(NOT eq_pos EQUAL -1)
                string(SUBSTRING "${line}" 0 ${eq_pos} var)
                math(EXPR val_pos "${eq_pos}+1")
                string(SUBSTRING "${line}" ${val_pos} -1 value)
                set(ENV{${var}} "${value}")
            endif()
            string(LENGTH "${_env_remaining}" _env_remaining_len)
        endwhile()
    else()
        message(FATAL_ERROR "vcvars64.bat not found at ${_VCVARS}")
    endif()
endif()

find_program(MSVC_C_COMPILER cl)
find_program(MSVC_LINKER link)

if (NOT MSVC_C_COMPILER)
    message(FATAL_ERROR "MSVC cl.exe not found in PATH after vcvars64.bat")
endif()

set(CMAKE_C_COMPILER   "${MSVC_C_COMPILER}" CACHE FILEPATH "C Compiler" FORCE)
set(CMAKE_CXX_COMPILER "${MSVC_C_COMPILER}" CACHE FILEPATH "C++ Compiler" FORCE)
set(CMAKE_LINKER       "${MSVC_LINKER}" CACHE FILEPATH "Linker" FORCE)

set(CMAKE_NINJA_FORCE_RESPONSE_FILE ON CACHE BOOL "Use response file")
set(CMAKE_C_USE_RESPONSE_FILE_FOR_OBJECTS ON CACHE BOOL "Use response file")
set(CMAKE_CXX_USE_RESPONSE_FILE_FOR_OBJECTS ON CACHE BOOL "Use response file")
set(CMAKE_C_USE_RESPONSE_FILE_FOR_INCLUDES ON CACHE BOOL "Use response file")
set(CMAKE_CXX_USE_RESPONSE_FILE_FOR_INCLUDES ON CACHE BOOL "Use response file")
set(CMAKE_C_USE_RESPONSE_FILE_FOR_LIBRARIES ON CACHE BOOL "Use response file")
set(CMAKE_CXX_USE_RESPONSE_FILE_FOR_LIBRARIES ON CACHE BOOL "Use response file")
set(CMAKE_CXX_USE_RESPONSE_FILE_FOR_OBJECTS ON CACHE BOOL "Use response file")
set(CMAKE_CXX_RESPONSE_FILE_LINK_FLAG "@" CACHE STRING "Response file link flag")
set(CMAKE_C_RESPONSE_FILE_LINK_FLAG "@" CACHE STRING "Response file link flag")
