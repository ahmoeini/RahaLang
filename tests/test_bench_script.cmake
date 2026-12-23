if(NOT DEFINED RAHA_BIN OR NOT DEFINED WORK_DIR OR
   NOT DEFINED PYTHON_EXECUTABLE OR NOT DEFINED SCRIPT_PATH)
    message(FATAL_ERROR "missing required script arguments")
endif()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

execute_process(
    COMMAND "${PYTHON_EXECUTABLE}" "${SCRIPT_PATH}"
        --exe "${RAHA_BIN}"
        --baseline-exe "${RAHA_BIN}"
        --iterations 200
        --repeats 1
        --warmup 0
        --timeout 30
    WORKING_DIRECTORY "${WORK_DIR}"
    RESULT_VARIABLE rc
    OUTPUT_VARIABLE out
    ERROR_VARIABLE err)
string(REPLACE "\r\n" "\n" out "${out}")
string(REPLACE "\r\n" "\n" err "${err}")
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "benchmark script failed with ${rc}: ${err}")
endif()
if(NOT "${err}" STREQUAL "")
    message(FATAL_ERROR "benchmark script wrote stderr: ${err}")
endif()

function(expect_contains text needle label)
    string(FIND "${text}" "${needle}" pos)
    if(pos EQUAL -1)
        message(FATAL_ERROR "${label}: missing <${needle}> in <${text}>")
    endif()
endfunction()

expect_contains("${out}" "case" "benchmark header")
expect_contains("${out}" "baseline ms" "benchmark baseline column")
expect_contains("${out}" "speedup" "benchmark speedup column")
foreach(bench_case print arithmetic goto while)
    expect_contains("${out}" "${bench_case}" "benchmark case ${bench_case}")
endforeach()
