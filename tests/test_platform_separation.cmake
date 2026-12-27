if(NOT DEFINED SRC_DIR)
    message(FATAL_ERROR "missing required script arguments")
endif()

file(GLOB core_files "${SRC_DIR}/*.cpp" "${SRC_DIR}/*.hpp")
foreach(file IN LISTS core_files)
    get_filename_component(name "${file}" NAME)
    if(name MATCHES "^platform_")
        continue()
    endif()
    file(READ "${file}" content)
    set(forbidden "_WIN32|_WIN64|WIN32|__linux__|__APPLE__|windows\\.h|unistd\\.h|sys/wait\\.h|sys/stat\\.h|fcntl\\.h|pthread")
    string(REGEX MATCH "${forbidden}" match "${content}")
    if(NOT "${match}" STREQUAL "")
        message(FATAL_ERROR "OS-specific token <${match}> found in core source ${file}")
    endif()
endforeach()

if(NOT EXISTS "${SRC_DIR}/platform.hpp" OR
   NOT EXISTS "${SRC_DIR}/platform_win32.cpp" OR
   NOT EXISTS "${SRC_DIR}/platform_posix.cpp")
    message(FATAL_ERROR "platform layer files are missing")
endif()
