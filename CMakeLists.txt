cmake_minimum_required(VERSION 3.16)
project(RahaLang LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(raha_core STATIC
    src/diagnostic.cpp
    src/lexer.cpp
    src/ast.cpp
    src/parser.cpp
    src/analyzer.cpp
    src/precondition.cpp
    src/guard.cpp
    src/recovery.cpp
    src/risk_nn.cpp
    src/risk.cpp
    src/cache.cpp
    src/environment.cpp
    src/interpreter.cpp
)
target_include_directories(raha_core PUBLIC src)
if(MSVC)
    target_compile_options(raha_core PRIVATE /utf-8 /W4)
else()
    target_compile_options(raha_core PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(raha src/main.cpp)
target_link_libraries(raha PRIVATE raha_core)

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
    tests/test_cache.cpp
    tests/test_interpreter.cpp
    tests/test_memory.cpp
    tests/test_examples.cpp
)
target_link_libraries(raha_tests PRIVATE raha_core)
target_include_directories(raha_tests PRIVATE tests)
target_compile_definitions(raha_tests PRIVATE RAHA_EXAMPLES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/examples")
if(MSVC)
    target_compile_options(raha_tests PRIVATE /utf-8)
else()
    target_compile_options(raha_tests PRIVATE -Wall -Wextra)
endif()
add_test(NAME raha_tests COMMAND raha_tests)
add_test(NAME raha_cache_cli
    COMMAND ${CMAKE_COMMAND}
        -DRAHA_BIN=$<TARGET_FILE:raha>
        -DEXAMPLES_DIR=${CMAKE_CURRENT_SOURCE_DIR}/examples
        -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/cache_cli_test
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/test_cache_cli.cmake
)
