cmake_minimum_required(VERSION 3.16)
project(RahaLang LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(RAHA_PLATFORM "auto" CACHE STRING "Target platform layer: auto, win32, or posix")
set_property(CACHE RAHA_PLATFORM PROPERTY STRINGS auto win32 posix)
if(RAHA_PLATFORM STREQUAL "auto")
    if(WIN32)
        set(RAHA_PLATFORM_EFFECTIVE "win32")
    elseif(UNIX)
        set(RAHA_PLATFORM_EFFECTIVE "posix")
    else()
        message(FATAL_ERROR "RAHA_PLATFORM=auto cannot detect this platform; use win32 or posix")
    endif()
elseif(RAHA_PLATFORM STREQUAL "win32")
    if(NOT WIN32)
        message(FATAL_ERROR "RAHA_PLATFORM=win32 requires a Windows host/toolchain")
    endif()
    set(RAHA_PLATFORM_EFFECTIVE "win32")
elseif(RAHA_PLATFORM STREQUAL "posix")
    if(NOT UNIX)
        message(FATAL_ERROR "RAHA_PLATFORM=posix requires a POSIX host/toolchain")
    endif()
    set(RAHA_PLATFORM_EFFECTIVE "posix")
else()
    message(FATAL_ERROR "Unknown RAHA_PLATFORM '${RAHA_PLATFORM}' (expected auto, win32, or posix)")
endif()

if(RAHA_PLATFORM_EFFECTIVE STREQUAL "win32")
    set(RAHA_PLATFORM_SOURCE src/platform_win32.cpp)
else()
    set(RAHA_PLATFORM_SOURCE src/platform_posix.cpp)
endif()

set(RAHA_STDLIB_PATH "${CMAKE_CURRENT_SOURCE_DIR}/stdlib/std.rh")
set(RAHA_NET_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/stdlib/net.rh")
set(RAHA_TERM_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/stdlib/term.rh")
set(RAHA_SQLITE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/stdlib/sqlite.rh")
set(RAHA_MYSQL_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/stdlib/mysql.rh")
set(RAHA_POSTGRES_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/stdlib/postgres.rh")
set(RAHA_MONGO_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/stdlib/mongo.rh")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${RAHA_STDLIB_PATH}" "${RAHA_NET_MODULE_PATH}" "${RAHA_TERM_MODULE_PATH}"
    "${RAHA_SQLITE_MODULE_PATH}" "${RAHA_MYSQL_MODULE_PATH}"
    "${RAHA_POSTGRES_MODULE_PATH}" "${RAHA_MONGO_MODULE_PATH}")
file(READ "${RAHA_STDLIB_PATH}" RAHA_STDLIB_SOURCE)
string(REPLACE "\r\n" "\n" RAHA_STDLIB_SOURCE "${RAHA_STDLIB_SOURCE}")
string(SHA256 RAHA_STDLIB_HASH "${RAHA_STDLIB_SOURCE}")
file(READ "${RAHA_NET_MODULE_PATH}" RAHA_NET_MODULE_SOURCE)
string(REPLACE "\r\n" "\n" RAHA_NET_MODULE_SOURCE "${RAHA_NET_MODULE_SOURCE}")
string(SHA256 RAHA_NET_MODULE_HASH "${RAHA_NET_MODULE_SOURCE}")
file(READ "${RAHA_TERM_MODULE_PATH}" RAHA_TERM_MODULE_SOURCE)
string(REPLACE "\r\n" "\n" RAHA_TERM_MODULE_SOURCE "${RAHA_TERM_MODULE_SOURCE}")
string(SHA256 RAHA_TERM_MODULE_HASH "${RAHA_TERM_MODULE_SOURCE}")
file(READ "${RAHA_SQLITE_MODULE_PATH}" RAHA_SQLITE_MODULE_SOURCE)
string(REPLACE "\r\n" "\n" RAHA_SQLITE_MODULE_SOURCE "${RAHA_SQLITE_MODULE_SOURCE}")
string(SHA256 RAHA_SQLITE_MODULE_HASH "${RAHA_SQLITE_MODULE_SOURCE}")
file(READ "${RAHA_MYSQL_MODULE_PATH}" RAHA_MYSQL_MODULE_SOURCE)
string(REPLACE "\r\n" "\n" RAHA_MYSQL_MODULE_SOURCE "${RAHA_MYSQL_MODULE_SOURCE}")
string(SHA256 RAHA_MYSQL_MODULE_HASH "${RAHA_MYSQL_MODULE_SOURCE}")
file(READ "${RAHA_POSTGRES_MODULE_PATH}" RAHA_POSTGRES_MODULE_SOURCE)
string(REPLACE "\r\n" "\n" RAHA_POSTGRES_MODULE_SOURCE "${RAHA_POSTGRES_MODULE_SOURCE}")
string(SHA256 RAHA_POSTGRES_MODULE_HASH "${RAHA_POSTGRES_MODULE_SOURCE}")
file(READ "${RAHA_MONGO_MODULE_PATH}" RAHA_MONGO_MODULE_SOURCE)
string(REPLACE "\r\n" "\n" RAHA_MONGO_MODULE_SOURCE "${RAHA_MONGO_MODULE_SOURCE}")
string(SHA256 RAHA_MONGO_MODULE_HASH "${RAHA_MONGO_MODULE_SOURCE}")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated")
file(WRITE "${CMAKE_CURRENT_BINARY_DIR}/generated/stdlib_embed.hpp"
"#pragma once\n\n"
"inline const char* const kEmbeddedStdlibSource = R\"RAHASTDLIB(${RAHA_STDLIB_SOURCE})RAHASTDLIB\";\n"
"inline const char* const kEmbeddedStdlibHash = \"${RAHA_STDLIB_HASH}\";\n"
"inline const char* const kEmbeddedNetModuleSource = R\"RAHANETMODULE(${RAHA_NET_MODULE_SOURCE})RAHANETMODULE\";\n"
"inline const char* const kEmbeddedNetModuleHash = \"${RAHA_NET_MODULE_HASH}\";\n"
"inline const char* const kEmbeddedTermModuleSource = R\"RAHATERMMODULE(${RAHA_TERM_MODULE_SOURCE})RAHATERMMODULE\";\n"
"inline const char* const kEmbeddedTermModuleHash = \"${RAHA_TERM_MODULE_HASH}\";\n"
"inline const char* const kEmbeddedSqliteModuleSource = R\"RAHASQLITEMODULE(${RAHA_SQLITE_MODULE_SOURCE})RAHASQLITEMODULE\";\n"
"inline const char* const kEmbeddedSqliteModuleHash = \"${RAHA_SQLITE_MODULE_HASH}\";\n"
"inline const char* const kEmbeddedMysqlModuleSource = R\"RAHAMYSQLMODULE(${RAHA_MYSQL_MODULE_SOURCE})RAHAMYSQLMODULE\";\n"
"inline const char* const kEmbeddedMysqlModuleHash = \"${RAHA_MYSQL_MODULE_HASH}\";\n"
"inline const char* const kEmbeddedPostgresModuleSource = R\"RAHAPGMODULE(${RAHA_POSTGRES_MODULE_SOURCE})RAHAPGMODULE\";\n"
"inline const char* const kEmbeddedPostgresModuleHash = \"${RAHA_POSTGRES_MODULE_HASH}\";\n"
"inline const char* const kEmbeddedMongoModuleSource = R\"RAHAMONGOMODULE(${RAHA_MONGO_MODULE_SOURCE})RAHAMONGOMODULE\";\n"
"inline const char* const kEmbeddedMongoModuleHash = \"${RAHA_MONGO_MODULE_HASH}\";\n")

# The SQLite amalgamation compiles as C.  Raha links it directly so the
# `sqlite` module is available without an external dependency.
set(RAHA_SQLITE_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/third_party/sqlite/sqlite3.c")
set(RAHA_SQLITE_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/third_party/sqlite/sqlite3.h")
if(NOT EXISTS "${RAHA_SQLITE_SOURCE}")
    message(FATAL_ERROR "SQLite amalgamation is missing at ${RAHA_SQLITE_SOURCE}")
endif()

add_library(raha_core STATIC
    ${RAHA_PLATFORM_SOURCE}
    src/stdlib.cpp
    src/imports.cpp
    src/diagnostic.cpp
    src/lexer.cpp
    src/ast.cpp
    src/parser.cpp
    src/analyzer.cpp
    src/precondition.cpp
    src/guard.cpp
    src/recovery.cpp
    src/risk_nn.cpp
    src/risk_package.cpp
    src/package_manager.cpp
    src/risk.cpp
    src/cache.cpp
    src/data_collector.cpp
    src/environment.cpp
    src/json_utils.cpp
    src/interpreter.cpp
    src/database.cpp
    src/database_common.cpp
    src/database_native.cpp
    src/database_sqlite.cpp
    src/database_mysql.cpp
    src/database_postgres.cpp
    src/database_mongo.cpp
    ${RAHA_SQLITE_SOURCE}
)
target_include_directories(raha_core PUBLIC src)
target_include_directories(raha_core PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
target_include_directories(raha_core PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/third_party/sqlite")
if(RAHA_PLATFORM_EFFECTIVE STREQUAL "win32")
    target_link_libraries(raha_core PUBLIC user32 gdi32 ws2_32)
else()
    find_package(X11 QUIET)
    if(X11_FOUND)
        target_compile_definitions(raha_core PRIVATE RAHA_PLATFORM_HAVE_X11)
        target_include_directories(raha_core PRIVATE ${X11_INCLUDE_DIR})
        target_link_libraries(raha_core PUBLIC ${X11_LIBRARIES})
    endif()
    target_link_libraries(raha_core PUBLIC ${CMAKE_DL_LIBS})
endif()
if(MSVC)
    target_compile_options(raha_core PRIVATE /utf-8 /W4)
else()
    target_compile_options(raha_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(raha src/main.cpp)
target_link_libraries(raha PRIVATE raha_core)

if(WIN32)
    find_program(RAHA_WINDRES NAMES windres x86_64-w64-mingw32-windres)
    set(RAHA_ICON_SRC "${CMAKE_CURRENT_SOURCE_DIR}/website/assets/icon.png")
    set(RAHA_ICON_OUT "${CMAKE_CURRENT_BINARY_DIR}/raha_icon.ico")
    if(RAHA_WINDRES AND EXISTS "${RAHA_ICON_SRC}" AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tools/raha_icon.rc")
        set(RAHA_ICON_RES "${CMAKE_CURRENT_BINARY_DIR}/raha_icon.res")
        add_custom_command(
            OUTPUT "${RAHA_ICON_OUT}"
            COMMAND ${CMAKE_COMMAND} -E env python
                    "${CMAKE_CURRENT_SOURCE_DIR}/tools/make_ico.py"
                    "${RAHA_ICON_SRC}" "${RAHA_ICON_OUT}"
            DEPENDS "${RAHA_ICON_SRC}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/make_ico.py"
            COMMENT "Building ${RAHA_ICON_OUT}"
        )
        add_custom_command(
            OUTPUT "${RAHA_ICON_RES}"
            COMMAND "${RAHA_WINDRES}" -i "${CMAKE_CURRENT_SOURCE_DIR}/tools/raha_icon.rc"
                    -J rc -O coff -O res "${RAHA_ICON_RES}"
            WORKING_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}"
            DEPENDS "${RAHA_ICON_OUT}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/raha_icon.rc"
            COMMENT "Compiling Raha window icon into ${RAHA_ICON_RES}"
        )
        target_sources(raha PRIVATE "${RAHA_ICON_RES}")
    endif()
endif()

add_custom_target(rh_alias ALL
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "$<TARGET_FILE:raha>"
        "$<TARGET_FILE_DIR:raha>/rh${CMAKE_EXECUTABLE_SUFFIX}"
    DEPENDS raha
    COMMENT "Creating rh executable alias"
)

enable_testing()
add_executable(raha_tests
    tests/test_main.cpp
    tests/test_lexer.cpp
    tests/test_parser.cpp
    tests/test_analyzer.cpp
    tests/test_precondition.cpp
    tests/test_guard.cpp
    tests/test_recovery.cpp
    tests/test_risk.cpp
    tests/test_risk_nn.cpp
    tests/test_risk_package.cpp
    tests/test_package_manager.cpp
    tests/test_cache.cpp
    tests/test_data_collector.cpp
    tests/test_interpreter.cpp
    tests/test_memory.cpp
    tests/test_examples.cpp
    tests/test_stage13.cpp
    tests/test_stage14.cpp
    tests/test_stage15.cpp
    tests/test_stage16.cpp
    tests/test_terminal.cpp
    tests/test_database.cpp
    tests/test_prerequisites.cpp
    tests/test_frameworks.cpp
)
target_link_libraries(raha_tests PRIVATE raha_core)
target_include_directories(raha_tests PRIVATE tests)
target_compile_definitions(raha_tests PRIVATE
    RAHA_EXAMPLES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/examples"
    RAHA_FRAMEWORKS_DIR="${CMAKE_CURRENT_SOURCE_DIR}/frameworks"
    RAHA_SERVER_PATH="${CMAKE_CURRENT_SOURCE_DIR}/packagemanager-server/server.rh"
    RAHA_BIN_PATH="$<TARGET_FILE:raha>")
if(MSVC)
    target_compile_options(raha_tests PRIVATE /utf-8)
else()
    target_compile_options(raha_tests PRIVATE -Wall -Wextra)
endif()

# ---------------------------------------------------------------------------
# Windows: copy runtime DLL dependencies next to raha.exe and raha_tests.exe
# so the executables can be launched without the toolchain bin/ on PATH.
# ---------------------------------------------------------------------------
if(WIN32)
    function(raha_copy_runtime_dlls target)
        add_custom_command(TARGET ${target} POST_BUILD
            COMMAND ${CMAKE_COMMAND}
                -DRAHA_EXE=$<TARGET_FILE:${target}>
                -DRAHA_DIR=$<TARGET_FILE_DIR:${target}>
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/copy_runtime_dlls.cmake"
            COMMENT "Copying runtime DLLs next to $<TARGET_FILE_NAME:${target}>"
        )
    endfunction()
    raha_copy_runtime_dlls(raha)
    raha_copy_runtime_dlls(raha_tests)
endif()

add_test(NAME raha_tests COMMAND raha_tests)
add_test(NAME raha_cache_cli
    COMMAND ${CMAKE_COMMAND}
        -DRAHA_BIN=$<TARGET_FILE:raha>
        -DEXAMPLES_DIR=${CMAKE_CURRENT_SOURCE_DIR}/examples
        -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/cache_cli_test
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_cache_cli.cmake
)
add_test(NAME raha_data_cli
    COMMAND ${CMAKE_COMMAND}
        -DRAHA_BIN=$<TARGET_FILE:raha>
        -DEXAMPLES_DIR=${CMAKE_CURRENT_SOURCE_DIR}/examples
        -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/data_cli_test
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_data_cli.cmake
)
add_test(NAME raha_stage13_cli
    COMMAND ${CMAKE_COMMAND}
        -DRAHA_BIN=$<TARGET_FILE:raha>
        -DEXAMPLES_DIR=${CMAKE_CURRENT_SOURCE_DIR}/examples
        -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/stage13_cli_test
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_stage13_cli.cmake
)
add_test(NAME raha_platform_separation
    COMMAND ${CMAKE_COMMAND}
        -DSRC_DIR=${CMAKE_CURRENT_SOURCE_DIR}/src
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_platform_separation.cmake
)
add_test(NAME raha_framework_web
    COMMAND $<TARGET_FILE:raha> ${CMAKE_CURRENT_SOURCE_DIR}/frameworks/web/tests/run_tests.rh --no-cache
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
)
add_test(NAME raha_framework_test
    COMMAND $<TARGET_FILE:raha> ${CMAKE_CURRENT_SOURCE_DIR}/frameworks/test/tests/run_tests.rh --no-cache
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
)
add_test(NAME raha_framework_cli
    COMMAND $<TARGET_FILE:raha> ${CMAKE_CURRENT_SOURCE_DIR}/frameworks/cli/tests/run_tests.rh --no-cache
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
)
add_test(NAME raha_framework_template
    COMMAND $<TARGET_FILE:raha> ${CMAKE_CURRENT_SOURCE_DIR}/frameworks/template/tests/run_tests.rh --no-cache
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
)
add_test(NAME raha_framework_gui
    COMMAND $<TARGET_FILE:raha> ${CMAKE_CURRENT_SOURCE_DIR}/frameworks/gui/tests/run_tests.rh --no-cache
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
)
add_custom_target(raha_website ALL
    COMMAND ${CMAKE_COMMAND}
        -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}
        -DBUILD_DIR=${CMAKE_CURRENT_BINARY_DIR}
        -DRAHA_BIN=$<TARGET_FILE:raha>
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tools/build_website.cmake
    DEPENDS raha
    COMMENT "Building project website and distribution archive"
)
add_test(NAME raha_website_output
    COMMAND ${CMAKE_COMMAND}
        -DBUILD_DIR=${CMAKE_CURRENT_BINARY_DIR}
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_website.cmake
)
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME raha_train_skeleton
        COMMAND ${CMAKE_COMMAND}
            -DRAHA_BIN=$<TARGET_FILE:raha>
            -DEXAMPLES_DIR=${CMAKE_CURRENT_SOURCE_DIR}/examples
            -DPYTHON_EXECUTABLE=${Python3_EXECUTABLE}
            -DSCRIPT_PATH=${CMAKE_CURRENT_SOURCE_DIR}/tools/train_risk_nn_real.py
            -DWEIGHTS_PATH=${CMAKE_CURRENT_SOURCE_DIR}/src/risk_nn_weights.hpp
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/train_skeleton_test
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_train_script.cmake
    )
    add_test(NAME raha_bench_script
        COMMAND ${CMAKE_COMMAND}
            -DRAHA_BIN=$<TARGET_FILE:raha>
            -DPYTHON_EXECUTABLE=${Python3_EXECUTABLE}
            -DSCRIPT_PATH=${CMAKE_CURRENT_SOURCE_DIR}/tools/bench_interpreter.py
            -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/bench_script_test
            -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_bench_script.cmake
    )
endif()