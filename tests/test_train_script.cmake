if(NOT DEFINED RAHA_BIN OR NOT DEFINED EXAMPLES_DIR OR NOT DEFINED WORK_DIR OR
   NOT DEFINED PYTHON_EXECUTABLE OR NOT DEFINED SCRIPT_PATH OR NOT DEFINED WEIGHTS_PATH)
    message(FATAL_ERROR "missing required script arguments")
endif()

file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")

function(expect_eq actual expected label)
    if(NOT "${actual}" STREQUAL "${expected}")
        message(FATAL_ERROR "${label}: expected <${expected}> got <${actual}>")
    endif()
endfunction()

function(expect_contains text needle label)
    string(FIND "${text}" "${needle}" pos)
    if(pos EQUAL -1)
        message(FATAL_ERROR "${label}: missing <${needle}> in <${text}>")
    endif()
endfunction()

function(expect_not_contains text needle label)
    string(FIND "${text}" "${needle}" pos)
    if(NOT pos EQUAL -1)
        message(FATAL_ERROR "${label}: unexpected <${needle}> in <${text}>")
    endif()
endfunction()

function(run_raha result_var out_var err_var)
    execute_process(
        COMMAND "${RAHA_BIN}" ${ARGN}
        WORKING_DIRECTORY "${WORK_DIR}"
        RESULT_VARIABLE rc
        OUTPUT_VARIABLE out
        ERROR_VARIABLE err)
    string(REPLACE "\r\n" "\n" out "${out}")
    string(REPLACE "\r\n" "\n" err "${err}")
    set(${result_var} "${rc}" PARENT_SCOPE)
    set(${out_var} "${out}" PARENT_SCOPE)
    set(${err_var} "${err}" PARENT_SCOPE)
endfunction()

function(run_trainer result_var out_var err_var)
    execute_process(
        COMMAND "${PYTHON_EXECUTABLE}" "${SCRIPT_PATH}" ${ARGN}
        WORKING_DIRECTORY "${WORK_DIR}"
        RESULT_VARIABLE rc
        OUTPUT_VARIABLE out
        ERROR_VARIABLE err)
    string(REPLACE "\r\n" "\n" out "${out}")
    string(REPLACE "\r\n" "\n" err "${err}")
    set(${result_var} "${rc}" PARENT_SCOPE)
    set(${out_var} "${out}" PARENT_SCOPE)
    set(${err_var} "${err}" PARENT_SCOPE)
endfunction()

file(SHA256 "${WEIGHTS_PATH}" weights_hash_before)

file(READ "${EXAMPLES_DIR}/60_collect_healthy.rh" healthy_source)
file(WRITE "${WORK_DIR}/healthy.rh" "${healthy_source}")
run_raha(rc out err "${WORK_DIR}/healthy.rh" "--collect-data" "--data-out=healthy.jsonl" "--no-cache")
expect_eq("${rc}" "0" "healthy collect exit")
expect_eq("${out}" "20\n" "healthy collect output")
expect_eq("${err}" "" "healthy collect stderr")

file(READ "${WORK_DIR}/healthy.jsonl" healthy_data)
file(WRITE "${WORK_DIR}/raha_data.jsonl" "${healthy_data}")

run_trainer(rc out err)
expect_eq("${rc}" "0" "trainer default healthy exit")
expect_contains("${out}" "read 1 record(s); labeled (effect != 'none'): 0" "trainer default count")
expect_contains("${out}" "insufficient data" "trainer default insufficient")
expect_contains("${out}" "weights unchanged" "trainer default unchanged")
expect_eq("${err}" "" "trainer default stderr")

file(READ "${EXAMPLES_DIR}/61_collect_guard_oob.rh" oob_source)
file(WRITE "${WORK_DIR}/oob.rh" "${oob_source}")
run_raha(rc out err "${WORK_DIR}/oob.rh" "--collect-data" "--data-out=guard.jsonl" "--no-cache")
expect_eq("${rc}" "1" "guard collect exit")
expect_eq("${out}" "" "guard collect output")
expect_contains("${err}" "[guard]" "guard collect stderr")
file(READ "${WORK_DIR}/guard.jsonl" guard_data)
expect_contains("${guard_data}" "\"outcome\":\"guard\"" "guard data outcome")
string(REPLACE "\r\n" "\n" guard_data "${guard_data}")
string(REGEX REPLACE "\n+$" "" guard_line "${guard_data}")

file(WRITE "${WORK_DIR}/few.jsonl" "")
foreach(index RANGE 1 49)
    file(APPEND "${WORK_DIR}/few.jsonl" "${guard_line}\n")
endforeach()
run_trainer(rc out err "few.jsonl")
expect_eq("${rc}" "0" "trainer 49 labeled exit")
expect_contains("${out}" "labeled (effect != 'none'): 49" "trainer 49 labeled count")
expect_contains("${out}" "insufficient data" "trainer 49 labeled insufficient")
expect_contains("${out}" "need at least 50" "trainer 49 labeled threshold")
expect_not_contains("${out}" "TODO" "trainer 49 labeled no todo")
expect_eq("${err}" "" "trainer 49 labeled stderr")

file(WRITE "${WORK_DIR}/enough.jsonl" "")
foreach(index RANGE 1 50)
    file(APPEND "${WORK_DIR}/enough.jsonl" "${guard_line}\n")
endforeach()
run_trainer(rc out err "--input" "enough.jsonl")
expect_eq("${rc}" "3" "trainer 50 labeled exit")
expect_contains("${out}" "labeled (effect != 'none'): 50" "trainer 50 labeled count")
expect_contains("${out}" "TODO" "trainer 50 labeled todo")
expect_contains("${out}" "not implemented" "trainer 50 labeled not implemented")
expect_contains("${out}" "weights unchanged" "trainer 50 labeled unchanged")
expect_eq("${err}" "" "trainer 50 labeled stderr")

file(WRITE "${WORK_DIR}/bad_json.jsonl" "{not valid json}\n")
run_trainer(rc out err "bad_json.jsonl")
if(rc EQUAL 0)
    message(FATAL_ERROR "trainer bad JSON unexpectedly succeeded")
endif()
expect_eq("${rc}" "2" "trainer bad JSON exit")
expect_contains("${err}" "invalid data" "trainer bad JSON error")
expect_contains("${err}" "invalid JSON" "trainer bad JSON reason")

file(WRITE "${WORK_DIR}/bad_record.jsonl" "{\"line\":1}\n")
run_trainer(rc out err "bad_record.jsonl")
if(rc EQUAL 0)
    message(FATAL_ERROR "trainer bad record unexpectedly succeeded")
endif()
expect_eq("${rc}" "2" "trainer bad record exit")
expect_contains("${err}" "invalid data" "trainer bad record error")
expect_contains("${err}" "missing field(s)" "trainer bad record reason")

run_trainer(rc out err "no_such_data.jsonl")
if(rc EQUAL 0)
    message(FATAL_ERROR "trainer missing file unexpectedly succeeded")
endif()
expect_eq("${rc}" "2" "trainer missing file exit")
expect_contains("${err}" "cannot read data file" "trainer missing file error")

file(SHA256 "${WEIGHTS_PATH}" weights_hash_after)
expect_eq("${weights_hash_after}" "${weights_hash_before}" "trainer modified weights")

file(READ "${CMAKE_CURRENT_LIST_DIR}/../src/risk_nn.hpp" nn_header)
expect_contains("${nn_header}" "kRiskNnVersion = 2" "kRiskNnVersion unchanged")

file(REMOVE_RECURSE "${WORK_DIR}")
