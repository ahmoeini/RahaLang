# Copies runtime DLL dependencies of an executable next to it (Windows only).
if(NOT WIN32)
    return()
endif()

set(_search_dirs
    "$ENV{SystemRoot}/System32"
    "$ENV{SystemRoot}/SysWOW64"
    "$ENV{windir}/System32"
)

# Add the MinGW toolchain bin directory so libgcc/libstdc++/libwinpthread are found.
if(DEFINED ENV{MINGW_PREFIX})
    list(APPEND _search_dirs "$ENV{MINGW_PREFIX}/bin")
endif()
# Common fallback paths (adjust if your MinGW lives elsewhere).
list(APPEND _search_dirs
    "E:/mingw64/bin"
    "C:/msys64/mingw64/bin"
    "C:/mingw64/bin"
)

file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES "${RAHA_EXE}"
    RESOLVED_DEPENDENCIES_VAR _resolved
    UNRESOLVED_DEPENDENCIES_VAR _unresolved
    DIRECTORIES ${_search_dirs}
    PRE_EXCLUDE_REGEXES
        ".*api-ms-win-.*\\.dll$"
        ".*ext-ms-win-.*\\.dll$"
        ".*api-ms-.*\\.dll$"
        ".*ext-ms-.*\\.dll$"
)

foreach(_dll IN LISTS _resolved)
    get_filename_component(_name "${_dll}" NAME)
    string(TOLOWER "${_name}" _lower)
    if(_lower MATCHES "^(kernel32|user32|gdi32|ws2_32|advapi32|shell32|ole32|oleaut32|comdlg32|comctl32|winmm|version|bcrypt|ucrtbase|msvcrt)\\.dll$")
        continue()
    endif()
    get_filename_component(_dll_dir "${_dll}" DIRECTORY)
    if(_dll_dir STREQUAL RAHA_DIR)
        continue()
    endif()
    file(COPY "${_dll}" DESTINATION "${RAHA_DIR}")
endforeach()

if(_unresolved)
    message(WARNING "Unresolved runtime dependencies for ${RAHA_EXE}: ${_unresolved}")
endif()