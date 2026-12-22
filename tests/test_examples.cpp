#include "test_util.hpp"

#include <fstream>
#include <sstream>
#include <string>

namespace {

std::string examplesDir() { return RAHA_EXAMPLES_DIR; }

raha_test::RunOutcome runFile(const std::string& name, const std::string& cliStart = {},
                              bool guardsEnabled = true) {
    const std::string path = examplesDir() + "/" + name;
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        raha_test::reportFailure(__FILE__, __LINE__, "cannot read example file: " + path);
        return {};
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return raha_test::runSource(ss.str(), cliStart, guardsEnabled);
}

raha_test::RunOutcome runFileNoGuards(const std::string& name,
                                      const std::string& cliStart = {}) {
    return runFile(name, cliStart, false);
}

raha_test::RunOutcome runFileStrict(const std::string& name,
                                    const std::string& cliStart = {},
                                    bool guardsEnabled = true) {
    const std::string path = examplesDir() + "/" + name;
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        raha_test::reportFailure(__FILE__, __LINE__, "cannot read example file: " + path);
        return {};
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return raha_test::runSource(ss.str(), cliStart, guardsEnabled, true);
}

std::size_t countOccurrences(const std::string& text, const std::string& needle) {
    std::size_t count = 0;
    std::size_t pos = 0;
    while ((pos = text.find(needle, pos)) != std::string::npos) {
        ++count;
        pos += needle.size();
    }
    return count;
}

raha_test::RunOutcome runFileAnalyze(const std::string& name) {
    const std::string path = examplesDir() + "/" + name;
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        raha_test::reportFailure(__FILE__, __LINE__, "cannot read example file: " + path);
        return {};
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return raha_test::analyzeSource(ss.str());
}

raha_test::RunOutcome runFileRisk(const std::string& name) {
    const std::string path = examplesDir() + "/" + name;
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        raha_test::reportFailure(__FILE__, __LINE__, "cannot read example file: " + path);
        return {};
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return raha_test::riskSource(ss.str());
}

std::string readExampleSource(const std::string& name);

raha_test::RunOutcome runFileWithMemory(const std::string& name, bool accessibleMemory = true,
                                        bool gcEnabled = true, bool gcWarnOnly = false) {
    return raha_test::runSource(readExampleSource(name), {}, true, false, accessibleMemory,
                                gcEnabled, gcWarnOnly);
}

raha_test::RunOutcome analyzeFileWithMemory(const std::string& name,
                                            bool accessibleMemory = true) {
    return raha_test::analyzeSource(readExampleSource(name), accessibleMemory);
}

raha_test::RunOutcome riskFileWithMemory(const std::string& name,
                                         bool accessibleMemory = true) {
    return raha_test::riskSource(readExampleSource(name), accessibleMemory);
}

std::string readExampleSource(const std::string& name) {
    const std::string path = examplesDir() + "/" + name;
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        raha_test::reportFailure(__FILE__, __LINE__, "cannot read example file: " + path);
        return {};
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void expectFileOutput(const std::string& name, const std::string& expected,
                      const char* file, int fileLine) {
    raha_test::RunOutcome r = runFile(name);
    raha_test::expectOutput(r, expected, file, fileLine);
}

void expectFileAnalyzeOutput(const std::string& name, const std::string& expected,
                             const char* file, int fileLine) {
    raha_test::RunOutcome r = runFileAnalyze(name);
    raha_test::expectOutput(r, expected, file, fileLine);
}

}

TEST_CASE(example_01_while) {
    expectFileOutput("01_while.rh", "1\n2\n3\n4\n5\n6\n7\n8\n9\n10\n", __FILE__, __LINE__);
}

TEST_CASE(example_02_factorial) {
    expectFileOutput("02_factorial.rh", "120\n1\n", __FILE__, __LINE__);
}

TEST_CASE(example_03_array_forof) {
    expectFileOutput("03_array_forof.rh",
                     "10\n30\n100\n0\n1\n2\n3\n10\n20\n30\n40\n", __FILE__, __LINE__);
}

TEST_CASE(example_04_if_else_braces) {
    expectFileOutput("04_if_else_braces.rh", "1\n5\n", __FILE__, __LINE__);
}

TEST_CASE(example_04b_if_else_colon) {
    expectFileOutput("04b_if_else_colon.rh", "1\n5\n", __FILE__, __LINE__);
}

TEST_CASE(example_05_for_c) {
    expectFileOutput("05_for_c.rh", "45\n", __FILE__, __LINE__);
}

TEST_CASE(example_05b_for_range) {
    expectFileOutput("05b_for_range.rh", "0\n1\n2\n10\n11\n12\n", __FILE__, __LINE__);
}

TEST_CASE(example_06_syntax_error) {
    raha_test::RunOutcome r = runFile("06_syntax_error.rh");
    raha_test::expectError(r, raha::ErrorPhase::Syntax, 2, "mixing block styles", __FILE__, __LINE__);
    if (r.hasError && r.col != 11) {
        raha_test::reportFailure(__FILE__, __LINE__,
                                 "example 06 error column must be 11, but was " +
                                     std::to_string(r.col));
    }
}

TEST_CASE(example_07_out_of_bounds) {
    raha_test::RunOutcome r = runFileNoGuards("07_out_of_bounds.rh");
    raha_test::expectError(r, raha::ErrorPhase::Runtime, 3, "out of bounds", __FILE__,
                           __LINE__);
    if (!r.output.empty()) {
        raha_test::reportFailure(__FILE__, __LINE__,
                                 "example 07 must not produce output before the runtime error");
    }
}

TEST_CASE(example_08_goto_loop) {
    expectFileOutput("08_goto_loop.rh", "0\n1\n2\n99\n", __FILE__, __LINE__);
}

TEST_CASE(example_09_duplicate_label) {
    raha_test::RunOutcome r = runFile("09_duplicate_label.rh");
    raha_test::expectError(r, raha::ErrorPhase::Analyze, 4, "duplicate label", __FILE__, __LINE__);
}

TEST_CASE(example_10_missing_label) {
    raha_test::RunOutcome r = runFile("10_missing_label.rh");
    raha_test::expectError(r, raha::ErrorPhase::Analyze, 2, "goto target label 'nowhere' is not defined",
                           __FILE__, __LINE__);
}

TEST_CASE(example_11_pointer_write) {
    expectFileOutput("11_pointer_write.rh", "10\n25 25\n7 7\n", __FILE__, __LINE__);
}

TEST_CASE(example_12_invalid_pointer_deref) {
    raha_test::RunOutcome r = runFileNoGuards("12_invalid_pointer_deref.rh");
    raha_test::expectError(r, raha::ErrorPhase::Runtime, 6, "invalid pointer dereference",
                           __FILE__, __LINE__);
    if (!r.output.empty()) {
        raha_test::reportFailure(__FILE__, __LINE__,
                                 "example 12 must not produce output before the runtime error");
    }
}

TEST_CASE(example_13_dangling_pointer) {
    raha_test::RunOutcome r = runFileNoGuards("13_dangling_pointer.rh");
    raha_test::expectError(r, raha::ErrorPhase::Runtime, 7, "dangling pointer", __FILE__, __LINE__);
    if (!r.output.empty()) {
        raha_test::reportFailure(__FILE__, __LINE__,
                                 "example 13 must not produce output before the runtime error");
    }
}

TEST_CASE(example_14_startpoint_main) {
    expectFileOutput("14_startpoint_main.rh", "5\n3\n", __FILE__, __LINE__);
}

TEST_CASE(example_15_startpoint_cli_override) {
    raha_test::RunOutcome r = runFile("15_startpoint_cli_override.rh", "second");
    raha_test::expectOutput(r, "2\n", __FILE__, __LINE__);
}

TEST_CASE(example_16_missing_start_target) {
    raha_test::RunOutcome r = runFile("16_missing_start_target.rh");
    raha_test::expectError(r, raha::ErrorPhase::Analyze, 1,
                           "startPoint target 'missingMain' is not defined", __FILE__, __LINE__);
}

TEST_CASE(example_17_parameterized_start_target) {
    raha_test::RunOutcome r = runFile("17_parameterized_start_target.rh");
    raha_test::expectError(r, raha::ErrorPhase::Analyze, 1, "parameterless function",
                           __FILE__, __LINE__);
}

TEST_CASE(example_18_precondition_array_index) {
    expectFileOutput("18_precondition_array_index.rh", "20\n", __FILE__, __LINE__);
    expectFileAnalyzeOutput("18_precondition_array_index.rh",
                            "function get(arr, i):\n"
                            "  requires 0 <= i < len(arr)\n",
                            __FILE__, __LINE__);
}

TEST_CASE(example_19_precondition_division) {
    expectFileOutput("19_precondition_division.rh", "4\n", __FILE__, __LINE__);
    expectFileAnalyzeOutput("19_precondition_division.rh",
                            "function divide(x, y):\n"
                            "  requires y != 0\n",
                            __FILE__, __LINE__);
}

TEST_CASE(example_20_precondition_pointer) {
    expectFileOutput("20_precondition_pointer.rh", "7\n", __FILE__, __LINE__);
    expectFileAnalyzeOutput("20_precondition_pointer.rh",
                            "function read(p):\n"
                            "  requires p != null\n",
                            __FILE__, __LINE__);
}

TEST_CASE(example_21_precondition_loop) {
    expectFileOutput("21_precondition_loop.rh", "3\n", __FILE__, __LINE__);
    expectFileAnalyzeOutput("21_precondition_loop.rh",
                            "function advance(i, n):\n"
                            "  requires i >= 0\n",
                            __FILE__, __LINE__);
}

TEST_CASE(example_22_precondition_none) {
    expectFileOutput("22_precondition_none.rh", "5\n", __FILE__, __LINE__);
    expectFileAnalyzeOutput("22_precondition_none.rh",
                            "function add(a, b):\n"
                            "  (no preconditions)\n",
                            __FILE__, __LINE__);
}

TEST_CASE(examples_stage4_guard_defaults) {
    {
        raha_test::RunOutcome r = runFile("07_out_of_bounds.rh");
        raha_test::expectError(r, raha::ErrorPhase::Guard, 3,
                               "array index guard failed at top level", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = runFile("12_invalid_pointer_deref.rh");
        raha_test::expectError(r, raha::ErrorPhase::Guard, 6,
                               "cannot dereference non-pointer value (got int)", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = runFile("13_dangling_pointer.rh");
        raha_test::expectError(r, raha::ErrorPhase::Guard, 7, "dangling pointer", __FILE__,
                               __LINE__);
    }
}

TEST_CASE(examples_stage4_guard_array_bounds) {
    raha_test::RunOutcome guarded = runFile("23_guard_array_bounds.rh");
    raha_test::expectError(guarded, raha::ErrorPhase::Guard, 6,
                           "precondition guard failed at entry to function 'get'", __FILE__,
                           __LINE__);
    raha_test::expectError(guarded, raha::ErrorPhase::Guard, 6,
                           "index expression evaluated to 5, len(arr) = 3", __FILE__,
                           __LINE__);
    raha_test::RunOutcome unguarded = runFileNoGuards("23_guard_array_bounds.rh");
    raha_test::expectError(unguarded, raha::ErrorPhase::Runtime, 2, "out of bounds", __FILE__,
                           __LINE__);
}

TEST_CASE(examples_stage4_guard_division) {
    raha_test::RunOutcome guarded = runFile("24_guard_division.rh");
    raha_test::expectError(guarded, raha::ErrorPhase::Guard, 5,
                           "precondition guard failed at entry to function 'divide'", __FILE__,
                           __LINE__);
    raha_test::expectError(guarded, raha::ErrorPhase::Guard, 5, "y != 0", __FILE__, __LINE__);
    raha_test::RunOutcome unguarded = runFileNoGuards("24_guard_division.rh");
    raha_test::expectError(unguarded, raha::ErrorPhase::Runtime, 2, "division by zero",
                           __FILE__, __LINE__);
}

TEST_CASE(examples_stage4_guard_pointer) {
    raha_test::RunOutcome guarded = runFile("25_guard_pointer.rh");
    raha_test::expectError(guarded, raha::ErrorPhase::Guard, 10,
                           "precondition guard failed at entry to function 'read'", __FILE__,
                           __LINE__);
    raha_test::expectError(guarded, raha::ErrorPhase::Guard, 10,
                           "parameter 'p' is not a pointer, got int", __FILE__, __LINE__);
    raha_test::RunOutcome unguarded = runFileNoGuards("25_guard_pointer.rh");
    raha_test::expectError(unguarded, raha::ErrorPhase::Runtime, 2, "not a pointer", __FILE__,
                           __LINE__);
}

TEST_CASE(examples_stage4_guard_loop) {
    raha_test::RunOutcome guarded = runFile("26_guard_loop.rh");
    raha_test::expectError(guarded, raha::ErrorPhase::Guard, 8,
                           "precondition guard failed at entry to function 'countdown'", __FILE__,
                           __LINE__);
    raha_test::expectError(guarded, raha::ErrorPhase::Guard, 8,
                           "parameter 'n' evaluated to -2", __FILE__, __LINE__);
    raha_test::RunOutcome unguarded = runFileNoGuards("26_guard_loop.rh");
    raha_test::expectOutput(unguarded, "-2\n", __FILE__, __LINE__);
}

TEST_CASE(examples_stage4_guard_healthy_output_unchanged) {
    raha_test::RunOutcome guarded = runFile("27_guard_healthy.rh");
    raha_test::expectOutput(guarded, "12\n4\n9\n", __FILE__, __LINE__);
    raha_test::RunOutcome unguarded = runFileNoGuards("27_guard_healthy.rh");
    raha_test::expectOutput(unguarded, "12\n4\n9\n", __FILE__, __LINE__);
    CHECK_EQ(guarded.output, unguarded.output);
}

TEST_CASE(examples_stage4_analyze_output_unchanged) {
    raha_test::RunOutcome analyzed = runFileAnalyze("28_guard_analyze_unchanged.rh");
    raha_test::expectOutput(analyzed,
                            "function get(arr, i):\n"
                            "  requires 0 <= i < len(arr)\n"
                            "function divide(x, y):\n"
                            "  requires y != 0\n"
                            "function read(p):\n"
                            "  requires p != null\n"
                            "function advance(n):\n"
                            "  requires n >= 0\n",
                            __FILE__, __LINE__);
    raha_test::RunOutcome guarded = runFile("28_guard_analyze_unchanged.rh");
    raha_test::expectError(guarded, raha::ErrorPhase::Guard, 21,
                           "precondition guard failed at entry to function 'get'", __FILE__,
                           __LINE__);
    raha_test::RunOutcome unguarded = runFileNoGuards("28_guard_analyze_unchanged.rh");
    raha_test::expectError(unguarded, raha::ErrorPhase::Runtime, 2, "out of bounds", __FILE__,
                           __LINE__);
}

TEST_CASE(examples_stage5_recovery_defaults) {
    {
        raha_test::RunOutcome r = runFile("29_recover_undefined.rh");
        raha_test::expectOutputOnly(r, "0\n2\n", __FILE__, __LINE__);
        CHECK_CONTAINS(r.warnings,
                       "[recover] line 1, col 7: undefined variable 'missing'");
        CHECK_EQ(countOccurrences(r.warnings, "[recover]"), static_cast<std::size_t>(2));
    }
    {
        raha_test::RunOutcome r = runFile("30_recover_missing_return.rh");
        raha_test::expectOutputOnly(r, "0\n0\n", __FILE__, __LINE__);
        CHECK_CONTAINS(r.warnings,
                       "[recover] line 9, col 7: function 'bare' returned no value");
        CHECK_CONTAINS(r.warnings,
                       "[recover] line 10, col 7: function 'implicit' returned no value");
        CHECK_EQ(countOccurrences(r.warnings, "[recover]"), static_cast<std::size_t>(2));
    }
    {
        raha_test::RunOutcome r = runFile("31_recover_numeric.rh");
        raha_test::expectOutputOnly(r, "2 3 7 4\n", __FILE__, __LINE__);
        CHECK_CONTAINS(r.warnings,
                       "[recover] line 1, col 1: implicit conversion from float to int");
        CHECK_EQ(countOccurrences(r.warnings, "[recover]"), static_cast<std::size_t>(4));
    }
    {
        raha_test::RunOutcome r = runFile("32_recover_shared.rh");
        raha_test::expectOutputOnly(r, "0\n5\n", __FILE__, __LINE__);
        CHECK_CONTAINS(r.warnings,
                       "[recover] line 2, col 7: shared variable 'total' has no value");
        CHECK_EQ(countOccurrences(r.warnings, "[recover]"), static_cast<std::size_t>(1));
    }
}

TEST_CASE(examples_stage5_strict_mode) {
    {
        raha_test::RunOutcome r = runFileStrict("29_recover_undefined.rh");
        raha_test::expectError(r, raha::ErrorPhase::Strict, 1, "undefined variable 'missing'",
                               __FILE__, __LINE__);
        CHECK_EQ(r.warnings, std::string());
    }
    {
        raha_test::RunOutcome r = runFileStrict("30_recover_missing_return.rh");
        raha_test::expectError(r, raha::ErrorPhase::Strict, 9, "returned no value", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = runFileStrict("31_recover_numeric.rh");
        raha_test::expectError(r, raha::ErrorPhase::Strict, 1, "implicit conversion", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = runFileStrict("32_recover_shared.rh");
        raha_test::expectError(r, raha::ErrorPhase::Strict, 2, "shared variable 'total'",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = runFileStrict("33_recover_strict.rh");
        raha_test::expectError(r, raha::ErrorPhase::Strict, 5, "returned no value", __FILE__,
                               __LINE__);
    }
}

TEST_CASE(examples_stage5_fatal_guard_precedence) {
    raha_test::RunOutcome guarded = runFile("34_recover_fatal_guard.rh");
    raha_test::expectError(guarded, raha::ErrorPhase::Guard, 1, "division guard failed",
                           __FILE__, __LINE__);
    CHECK_CONTAINS(guarded.warnings, "[recover]");
    CHECK_EQ(guarded.output, std::string());

    raha_test::RunOutcome unguarded = runFileNoGuards("34_recover_fatal_guard.rh");
    raha_test::expectError(unguarded, raha::ErrorPhase::Runtime, 1, "division by zero",
                           __FILE__, __LINE__);
    CHECK_CONTAINS(unguarded.warnings, "[recover]");
    CHECK_EQ(unguarded.output, std::string());

    raha_test::RunOutcome strict = runFileStrict("34_recover_fatal_guard.rh");
    raha_test::expectError(strict, raha::ErrorPhase::Strict, 1, "undefined variable",
                           __FILE__, __LINE__);
}

TEST_CASE(examples_stage5_no_guards_recovery_orthogonal) {
    raha_test::RunOutcome r = runFileNoGuards("29_recover_undefined.rh");
    raha_test::expectOutputOnly(r, "0\n2\n", __FILE__, __LINE__);
    CHECK_EQ(countOccurrences(r.warnings, "[recover]"), static_cast<std::size_t>(2));

    raha_test::RunOutcome healthy = runFileNoGuards("35_recover_healthy.rh");
    raha_test::expectOutput(healthy, "5\n", __FILE__, __LINE__);
}

TEST_CASE(examples_stage5_healthy_and_analyze_unchanged) {
    {
        raha_test::RunOutcome r = runFile("35_recover_healthy.rh");
        raha_test::expectOutput(r, "5\n", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = runFileStrict("35_recover_healthy.rh");
        raha_test::expectOutput(r, "5\n", __FILE__, __LINE__);
    }
    expectFileAnalyzeOutput("35_recover_healthy.rh",
                            "function add(a, b):\n"
                            "  (no preconditions)\n",
                            __FILE__, __LINE__);
    expectFileAnalyzeOutput("30_recover_missing_return.rh",
                            "function bare():\n"
                            "  (no preconditions)\n"
                            "function implicit():\n"
                            "  (no preconditions)\n",
                            __FILE__, __LINE__);
    {
        raha_test::RunOutcome r = runFileAnalyze("29_recover_undefined.rh");
        raha_test::expectError(r, raha::ErrorPhase::Analyze, 1, "not defined", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = runFileAnalyze("31_recover_numeric.rh");
        raha_test::expectError(r, raha::ErrorPhase::Analyze, 1, "type mismatch", __FILE__,
                               __LINE__);
    }
}

TEST_CASE(examples_stage6_risk_reports) {
    {
        raha_test::RunOutcome r = runFileRisk("36_risk_array_input.rh");
        raha_test::expectOutputOnly(r,
                                    "top level:\n"
                                    "  line 5: get([10, 20, 30], 1) risk=3 (low)\n"
                                    "function get(arr, i):\n"
                                    "  line 2: arr[i] risk=7 (boundary)\n",
                                    __FILE__, __LINE__);
        raha_test::RunOutcome second = runFileRisk("36_risk_array_input.rh");
        CHECK_EQ(r.output, second.output);
        expectFileOutput("36_risk_array_input.rh", "20\n", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = runFileRisk("37_risk_array_constant.rh");
        raha_test::expectOutputOnly(r,
                                    "top level:\n"
                                    "  line 6: first() risk=4 (low)\n"
                                    "function first():\n"
                                    "  line 3: values[0] risk=1 (low)\n",
                                    __FILE__, __LINE__);
        expectFileOutput("37_risk_array_constant.rh", "10\n", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = runFileRisk("38_risk_division_input.rh");
        raha_test::expectOutputOnly(r,
                                    "top level:\n"
                                    "  line 5: divide(10, 2) risk=3 (low)\n"
                                    "function divide(x, y):\n"
                                    "  line 2: x / y risk=7 (boundary)\n",
                                    __FILE__, __LINE__);
        expectFileOutput("38_risk_division_input.rh", "5\n", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = runFileRisk("39_risk_deref_input.rh");
        raha_test::expectOutputOnly(r,
                                    "top level:\n"
                                    "  line 6: read(&value) risk=3 (low)\n"
                                    "function read(p):\n"
                                    "  line 2: *p risk=9 (high)\n",
                                    __FILE__, __LINE__);
        expectFileOutput("39_risk_deref_input.rh", "5\n", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = runFileRisk("40_risk_goto.rh");
        raha_test::expectOutputOnly(r,
                                    "top level:\n"
                                    "  line 7: jump() risk=4 (low)\n"
                                    "function jump():\n"
                                    "  line 2: goto done risk=3 (low)\n",
                                    __FILE__, __LINE__);
        expectFileOutput("40_risk_goto.rh", "1\n", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = runFileRisk("41_risk_none.rh");
        raha_test::expectOutputOnly(r, "(no risk points)\n", __FILE__, __LINE__);
        expectFileOutput("41_risk_none.rh", "9\n", __FILE__, __LINE__);
    }
}

TEST_CASE(examples_stage6_risk_runs_over_all_prior_examples) {
    const char* validNames[] = {
        "01_while.rh", "02_factorial.rh", "03_array_forof.rh", "04_if_else_braces.rh",
        "04b_if_else_colon.rh", "05_for_c.rh", "05b_for_range.rh", "07_out_of_bounds.rh",
        "08_goto_loop.rh", "11_pointer_write.rh", "12_invalid_pointer_deref.rh",
        "13_dangling_pointer.rh", "14_startpoint_main.rh", "15_startpoint_cli_override.rh",
        "18_precondition_array_index.rh", "19_precondition_division.rh",
        "20_precondition_pointer.rh", "21_precondition_loop.rh", "22_precondition_none.rh",
        "23_guard_array_bounds.rh", "24_guard_division.rh", "25_guard_pointer.rh",
        "26_guard_loop.rh", "27_guard_healthy.rh", "28_guard_analyze_unchanged.rh",
        "29_recover_undefined.rh", "30_recover_missing_return.rh",
        "31_recover_numeric.rh", "32_recover_shared.rh", "33_recover_strict.rh",
        "34_recover_fatal_guard.rh", "35_recover_healthy.rh",
        "36_risk_array_input.rh", "37_risk_array_constant.rh",
        "38_risk_division_input.rh", "39_risk_deref_input.rh", "40_risk_goto.rh",
        "41_risk_none.rh", "42_cache_healthy.rh", "43_cache_fatal_oob.rh",
        "55_memory_risk_alloc_constant.rh", "56_memory_risk_alloc_parameter.rh",
        "57_memory_risk_free.rh", "58_memory_risk_autofree.rh",
        "59_memory_risk_loop.rh", "60_collect_healthy.rh",
        "61_collect_guard_oob.rh", "62_collect_leak.rh",
        "63_collect_recover.rh"};
    for (const char* name : validNames) {
        raha_test::RunOutcome first = runFileRisk(name);
        raha_test::RunOutcome second = runFileRisk(name);
        if (!first.ok) {
            raha_test::reportFailure(__FILE__, __LINE__,
                                     std::string("risk failed for ") + name + ": [" +
                                         raha::phaseName(first.phase) + "] line " +
                                         std::to_string(first.line) + ": " + first.message);
            continue;
        }
        if (first.output.empty() || first.output != second.output) {
            raha_test::reportFailure(__FILE__, __LINE__,
                                     std::string("risk output is empty or non-deterministic for ") +
                                         name);
        }
    }
    const char* invalidNames[] = {"06_syntax_error.rh", "09_duplicate_label.rh",
                                  "10_missing_label.rh", "16_missing_start_target.rh",
                                  "17_parameterized_start_target.rh"};
    for (const char* name : invalidNames) {
        raha_test::RunOutcome first = runFileRisk(name);
        raha_test::RunOutcome second = runFileRisk(name);
        if (first.ok || !first.hasError) {
            raha_test::reportFailure(__FILE__, __LINE__,
                                     std::string("risk must report an error for ") + name);
            continue;
        }
        if (!second.hasError || first.phase != second.phase || first.line != second.line ||
            first.message != second.message) {
            raha_test::reportFailure(__FILE__, __LINE__,
                                     std::string("risk error is not deterministic for ") + name);
        }
    }
}

TEST_CASE(examples_stage6_healthy_output_unchanged_by_risk) {
    raha_test::RunOutcome before = runFile("27_guard_healthy.rh");
    raha_test::expectOutput(before, "12\n4\n9\n", __FILE__, __LINE__);
    raha_test::RunOutcome risk = runFileRisk("27_guard_healthy.rh");
    if (!risk.ok || risk.output.empty()) {
        raha_test::reportFailure(__FILE__, __LINE__,
                                 "risk analysis failed for 27_guard_healthy.rh");
    }
    raha_test::RunOutcome after = runFile("27_guard_healthy.rh");
    raha_test::expectOutput(after, "12\n4\n9\n", __FILE__, __LINE__);
    CHECK_EQ(before.output, after.output);
    CHECK_EQ(before.warnings, after.warnings);
}

TEST_CASE(examples_stage7_cache_acceptance) {
    const std::string healthy = readExampleSource("42_cache_healthy.rh");
    CHECK(!healthy.empty());
    raha_test::RunOutcome baseline = raha_test::runSource(healthy);
    raha_test::expectOutput(baseline, "20\n5\n", __FILE__, __LINE__);
    raha_test::TempDirectory directory("example42_cache");
    const std::string path = directory.file("42_cache_healthy.rh");
    raha_test::CachedRunResult first = raha_test::runSourceWithCache(path, healthy);
    raha_test::expectOutput(first.run, "20\n5\n", __FILE__, __LINE__);
    CHECK(first.cacheStatus == raha::CacheStatus::Miss);
    CHECK(first.cacheWritten);
    CHECK(!first.cacheHit);
    raha_test::CachedRunResult second = raha_test::runSourceWithCache(path, healthy);
    raha_test::expectOutput(second.run, "20\n5\n", __FILE__, __LINE__);
    CHECK(second.cacheStatus == raha::CacheStatus::Hit);
    CHECK(second.cacheHit);
    CHECK(!second.cacheWritten);
    CHECK_EQ(second.run.output, baseline.output);

    const std::string changedSource = healthy + "print(1 + 1)\n";
    raha_test::CachedRunResult changed =
        raha_test::runSourceWithCache(path, changedSource);
    raha_test::expectOutput(changed.run, "20\n5\n2\n", __FILE__, __LINE__);
    CHECK(changed.cacheStatus == raha::CacheStatus::Miss);
    CHECK(changed.cacheWritten);
    raha_test::CachedRunResult changedAgain =
        raha_test::runSourceWithCache(path, changedSource);
    raha_test::expectOutput(changedAgain.run, "20\n5\n2\n", __FILE__, __LINE__);
    CHECK(changedAgain.cacheStatus == raha::CacheStatus::Hit);

    raha_test::CachedRunResult noGuards =
        raha_test::runSourceWithCache(path, changedSource, false);
    raha_test::expectOutput(noGuards.run, "20\n5\n2\n", __FILE__, __LINE__);
    CHECK(noGuards.cacheStatus == raha::CacheStatus::Miss);
    CHECK(noGuards.cacheWritten);
    raha_test::CachedRunResult noGuardsAgain =
        raha_test::runSourceWithCache(path, changedSource, false);
    raha_test::expectOutput(noGuardsAgain.run, "20\n5\n2\n", __FILE__, __LINE__);
    CHECK(noGuardsAgain.cacheStatus == raha::CacheStatus::Hit);

    raha::CacheConfig config;
    const std::string cacheFile =
        raha::cacheFilePath(path, raha::cacheKeyHex(changedSource, config));
    std::string bytes;
    {
        std::ifstream in(cacheFile, std::ios::binary);
        std::ostringstream ss;
        ss << in.rdbuf();
        bytes = ss.str();
    }
    CHECK(!bytes.empty());
    if (!bytes.empty()) {
        bytes[bytes.size() - 1] = static_cast<char>(bytes.back() ^ 0x41);
        std::ofstream out(cacheFile, std::ios::binary | std::ios::trunc);
        out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    }
    raha_test::CachedRunResult corrupt = raha_test::runSourceWithCache(path, changedSource);
    raha_test::expectOutput(corrupt.run, "20\n5\n2\n", __FILE__, __LINE__);
    CHECK(corrupt.cacheStatus == raha::CacheStatus::Invalid);
    CHECK(!corrupt.cacheHit);
    CHECK(corrupt.cacheWritten);
    raha_test::CachedRunResult repairedAgain =
        raha_test::runSourceWithCache(path, changedSource);
    CHECK(repairedAgain.cacheStatus == raha::CacheStatus::Hit);

    raha_test::CachedRunResult noCache =
        raha_test::runSourceWithCache(path, changedSource, true, false, {}, true);
    raha_test::expectOutput(noCache.run, "20\n5\n2\n", __FILE__, __LINE__);
    CHECK(!noCache.cacheHit);
    CHECK(!noCache.cacheWritten);
    CHECK(raha::clearCache(path));
    CHECK(!std::filesystem::exists(raha::cacheDirectoryPath(path)));

    const std::string fatal = readExampleSource("43_cache_fatal_oob.rh");
    CHECK(!fatal.empty());
    raha_test::RunOutcome fatalBaseline = raha_test::runSource(fatal);
    raha_test::expectError(fatalBaseline, raha::ErrorPhase::Guard, 2, "array index guard",
                           __FILE__, __LINE__);
    raha_test::TempDirectory fatalDirectory("example43_cache");
    const std::string fatalPath = fatalDirectory.file("43_cache_fatal_oob.rh");
    raha_test::CachedRunResult fatalFirst =
        raha_test::runSourceWithCache(fatalPath, fatal);
    raha_test::expectError(fatalFirst.run, raha::ErrorPhase::Guard, 2, "array index guard",
                           __FILE__, __LINE__);
    CHECK(fatalFirst.cacheStatus == raha::CacheStatus::Miss);
    CHECK(fatalFirst.cacheWritten);
    raha_test::CachedRunResult fatalSecond =
        raha_test::runSourceWithCache(fatalPath, fatal);
    raha_test::expectError(fatalSecond.run, raha::ErrorPhase::Guard, 2,
                           "array index guard", __FILE__, __LINE__);
    CHECK(fatalSecond.cacheStatus == raha::CacheStatus::Hit);
    CHECK(fatalSecond.cacheHit);
    CHECK(!fatalSecond.cacheWritten);
    CHECK_EQ(fatalSecond.run.message, fatalFirst.run.message);
    CHECK_EQ(fatalSecond.run.line, fatalFirst.run.line);
}

TEST_CASE(examples_stage8_nn_acceptance) {
    const std::string source = readExampleSource("44_nn_cache_mix.rh");
    CHECK(!source.empty());
    raha_test::RunOutcome baseline = runFile("44_nn_cache_mix.rh");
    raha_test::expectOutput(baseline, "20\n3\n", __FILE__, __LINE__);

    raha_test::TempDirectory directory("example44_nn_cache");
    const std::string path = directory.file("44_nn_cache_mix.rh");
    raha_test::CachedRunResult first = raha_test::runSourceWithCache(path, source);
    raha_test::expectOutput(first.run, "20\n3\n", __FILE__, __LINE__);
    CHECK(first.cacheStatus == raha::CacheStatus::Miss);
    CHECK(!first.cacheHit);
    CHECK(first.cacheWritten);
    CHECK_EQ(first.risk.nnEvaluated, 3);
    CHECK_EQ(first.risk.nnSkippedCached, 0);
    CHECK_EQ(first.risk.fallbackCount, 0);
    CHECK_CONTAINS(first.risk.report, "risk=7 (boundary)");
    CHECK_CONTAINS(first.risk.report, "risk=3 (low)");

    raha_test::CachedRunResult second = raha_test::runSourceWithCache(path, source);
    raha_test::expectOutput(second.run, "20\n3\n", __FILE__, __LINE__);
    CHECK(second.cacheStatus == raha::CacheStatus::Hit);
    CHECK(second.cacheHit);
    CHECK(!second.cacheWritten);
    CHECK_EQ(second.risk.nnEvaluated, 1);
    CHECK_EQ(second.risk.nnSkippedCached, 2);
    CHECK_EQ(second.risk.fallbackCount, 0);
    CHECK_EQ(second.run.output, baseline.output);
    CHECK_EQ(second.run.warnings, baseline.warnings);

    raha_test::CachedRunResult noCache =
        raha_test::runSourceWithCache(path, source, true, false, {}, true);
    raha_test::expectOutput(noCache.run, "20\n3\n", __FILE__, __LINE__);
    CHECK(!noCache.cacheHit);
    CHECK(!noCache.cacheWritten);
    CHECK_EQ(noCache.risk.nnEvaluated, 3);
    CHECK_EQ(noCache.risk.nnSkippedCached, 0);

    raha_test::DetailedRiskOutcome normal =
        raha_test::runRiskDetailed(source, raha::RiskDebugMode::None);
    CHECK(normal.run.ok);
    CHECK(normal.run.warnings.empty());
    CHECK_CONTAINS(normal.run.output, "risk=7 (boundary)");
    raha_test::DetailedRiskOutcome nn =
        raha_test::runRiskDetailed(source, raha::RiskDebugMode::Nn);
    CHECK(nn.run.ok);
    CHECK_CONTAINS(nn.run.output, "nn=7 (boundary)");
    CHECK(nn.run.output.find("risk=") == std::string::npos);
    raha_test::DetailedRiskOutcome heuristic =
        raha_test::runRiskDetailed(source, raha::RiskDebugMode::Heuristic);
    CHECK(heuristic.run.ok);
    CHECK_CONTAINS(heuristic.run.output, "heuristic=7 (boundary)");
    CHECK(heuristic.run.output.find("risk=") == std::string::npos);
    raha_test::DetailedRiskOutcome both =
        raha_test::runRiskDetailed(source, raha::RiskDebugMode::Both);
    CHECK(both.run.ok);
    CHECK_CONTAINS(both.run.output, "risk=7 (boundary)");
    CHECK_CONTAINS(both.run.output, "heuristic=7 (boundary)");
    CHECK_CONTAINS(both.run.output, "nn=7 (boundary)");
    CHECK_EQ(both.run.output,
             raha_test::runRiskDetailed(source, raha::RiskDebugMode::Both).run.output);

    const std::string fatal = readExampleSource("45_nn_fatal_oob.rh");
    CHECK(!fatal.empty());
    raha_test::RunOutcome fatalBaseline = runFile("45_nn_fatal_oob.rh");
    raha_test::expectError(fatalBaseline, raha::ErrorPhase::Guard, 3,
                           "array index guard", __FILE__, __LINE__);
    raha_test::TempDirectory fatalDirectory("example45_nn_fatal");
    const std::string fatalPath = fatalDirectory.file("45_nn_fatal_oob.rh");
    raha_test::CachedRunResult fatalFirst =
        raha_test::runSourceWithCache(fatalPath, fatal);
    raha_test::expectError(fatalFirst.run, raha::ErrorPhase::Guard, 3,
                           "array index guard", __FILE__, __LINE__);
    CHECK(fatalFirst.cacheStatus == raha::CacheStatus::Miss);
    CHECK(fatalFirst.cacheWritten);
    CHECK_EQ(fatalFirst.risk.nnEvaluated, 1);
    CHECK_CONTAINS(fatalFirst.risk.report, "risk=7 (boundary)");
    raha_test::CachedRunResult fatalSecond =
        raha_test::runSourceWithCache(fatalPath, fatal);
    raha_test::expectError(fatalSecond.run, raha::ErrorPhase::Guard, 3,
                           "array index guard", __FILE__, __LINE__);
    CHECK(fatalSecond.cacheStatus == raha::CacheStatus::Hit);
    CHECK(fatalSecond.cacheHit);
    CHECK(!fatalSecond.cacheWritten);
    CHECK_EQ(fatalSecond.risk.nnEvaluated, 1);
    CHECK_EQ(fatalSecond.run.message, fatalFirst.run.message);
    CHECK_EQ(fatalSecond.run.line, fatalFirst.run.line);
    CHECK_EQ(fatalSecond.run.output, fatalFirst.run.output);
}

TEST_CASE(example_46_memory_alloc_free) {
    raha_test::RunOutcome r = runFile("46_memory_alloc_free.rh");
    raha_test::expectOutputOnly(r, "3\n", __FILE__, __LINE__);
    CHECK_EQ(r.warnings, std::string());
}

TEST_CASE(example_47_memory_leak) {
    raha_test::RunOutcome r = runFile("47_memory_leak.rh");
    raha_test::expectOutputOnly(r, "1\n", __FILE__, __LINE__);
    CHECK_EQ(r.warnings,
             "[leak] line 2: allocated 1024 bytes (variable 'h'), never freed; freed by cleanup\n"
             "[leak] line 4: autofree variable 'y' (512 bytes) was not freed; freed by cleanup\n");
    raha_test::RunOutcome noGc = runFileWithMemory("47_memory_leak.rh", false, false, false);
    raha_test::expectOutputOnly(noGc, "1\n", __FILE__, __LINE__);
    CHECK_EQ(noGc.warnings, std::string());
    raha_test::RunOutcome warnOnly = runFileWithMemory("47_memory_leak.rh", false, true, true);
    raha_test::expectOutputOnly(warnOnly, "1\n", __FILE__, __LINE__);
    CHECK_EQ(warnOnly.warnings, r.warnings);
}

TEST_CASE(example_48_memory_block_scope) {
    raha_test::RunOutcome r = runFile("48_memory_block_scope.rh");
    raha_test::expectOutputOnly(r, "2\n", __FILE__, __LINE__);
    CHECK_EQ(r.warnings, std::string());
}

TEST_CASE(example_49_memory_invalid_free) {
    for (bool guards : {true, false}) {
        raha_test::RunOutcome r = runFile("49_memory_invalid_free.rh", {}, guards);
        raha_test::expectError(r, raha::ErrorPhase::Guard, 5,
                               "free guard failed at top level: double free of handle",
                               __FILE__, __LINE__);
        CHECK_EQ(r.warnings, std::string());
        CHECK_EQ(r.output, std::string());
    }
}

TEST_CASE(example_50_memory_handle_type_error) {
    raha_test::RunOutcome r = runFile("50_memory_handle_type_error.rh");
    raha_test::expectError(r, raha::ErrorPhase::Analyze, 5,
                           "cannot mix Handle and ptr values in assignment to 'p'", __FILE__,
                           __LINE__);
}

TEST_CASE(example_51_memory_without_access) {
    raha_test::RunOutcome r = runFile("51_memory_without_access.rh");
    raha_test::expectError(r, raha::ErrorPhase::Analyze, 1,
                           "alloc/free require accessibleMemory = true", __FILE__, __LINE__);
    raha_test::RunOutcome withAccess = runFileWithMemory("51_memory_without_access.rh");
    raha_test::expectOutputOnly(withAccess, "", __FILE__, __LINE__);
    CHECK_EQ(withAccess.warnings, std::string());
}

TEST_CASE(example_52_memory_invalid_size) {
    raha_test::RunOutcome r = runFile("52_memory_invalid_size.rh");
    raha_test::expectError(r, raha::ErrorPhase::Runtime, 2,
                           "alloc size must be greater than 0 (got: 0)", __FILE__, __LINE__);
    CHECK_EQ(r.warnings, std::string());
}

TEST_CASE(example_53_memory_risk_points) {
    raha_test::RunOutcome risk = runFileRisk("53_memory_risk_excluded.rh");
    CHECK(risk.ok);
    CHECK_EQ(risk.output,
             "top level:\n"
             "  line 3: alloc(64) risk=3 (low)\n"
             "  line 4: free(h) risk=4 (low)\n"
             "  line 5: autofree y = alloc(32) risk=4 (low)\n"
             "  line 6: values[1] risk=1 (low)\n"
             "  line 7: free(y) risk=4 (low)\n");
    raha_test::RunOutcome r = runFile("53_memory_risk_excluded.rh");
    raha_test::expectOutputOnly(r, "20\n", __FILE__, __LINE__);
    CHECK_EQ(r.warnings, std::string());
}

TEST_CASE(example_54_memory_cli_access) {
    raha_test::RunOutcome noFlag = runFile("54_memory_cli_access.rh");
    raha_test::expectError(noFlag, raha::ErrorPhase::Analyze, 1,
                           "alloc/free require accessibleMemory = true", __FILE__, __LINE__);
    raha_test::RunOutcome withFlag = runFileWithMemory("54_memory_cli_access.rh");
    raha_test::expectOutputOnly(withFlag, "5\n", __FILE__, __LINE__);
    CHECK_EQ(withFlag.warnings, std::string());
    {
        raha_test::RunOutcome analyze = analyzeFileWithMemory("54_memory_cli_access.rh");
        CHECK(analyze.ok);
    }
    {
        raha_test::RunOutcome risk = riskFileWithMemory("54_memory_cli_access.rh");
        CHECK(risk.ok);
        CHECK_EQ(risk.output,
                 "top level:\n"
                 "  line 1: alloc(16) risk=3 (low)\n"
                 "  line 2: free(h) risk=4 (low)\n"
                 "  line 3: autofree a = alloc(8) risk=4 (low)\n"
                 "  line 4: free(a) risk=4 (low)\n");
    }
}

TEST_CASE(example_55_memory_risk_alloc_constant) {
    raha_test::RunOutcome risk = runFileRisk("55_memory_risk_alloc_constant.rh");
    CHECK(risk.ok);
    CHECK_CONTAINS(risk.output, "line 2: alloc(64) risk=3 (low)");
    CHECK_CONTAINS(risk.output, "line 3: free(h) risk=4 (low)");
    CHECK_CONTAINS(risk.output, "risk=3 (low)");
}

TEST_CASE(example_56_memory_risk_alloc_parameter) {
    raha_test::RunOutcome risk = runFileRisk("56_memory_risk_alloc_parameter.rh");
    CHECK(risk.ok);
    CHECK_EQ(risk.output,
             "function make(n):\n"
             "  line 3: alloc(n) risk=7 (boundary)\n");
    raha_test::DetailedRiskOutcome both =
        raha_test::runRiskDetailed(readExampleSource("56_memory_risk_alloc_parameter.rh"),
                                   raha::RiskDebugMode::Both);
    CHECK(both.run.ok);
    CHECK_CONTAINS(both.run.output,
                   "line 3: alloc(n) risk=7 (boundary) heuristic=7 (boundary) nn=7 (boundary)");
    CHECK_EQ(both.run.output,
             raha_test::runRiskDetailed(readExampleSource("56_memory_risk_alloc_parameter.rh"),
                                        raha::RiskDebugMode::Both)
                 .run.output);
}

TEST_CASE(example_57_memory_risk_free) {
    raha_test::RunOutcome risk = runFileRisk("57_memory_risk_free.rh");
    CHECK(risk.ok);
    CHECK_EQ(risk.output,
             "function release(h):\n"
             "  line 3: free(h) risk=4 (low)\n");
}

TEST_CASE(example_58_memory_risk_autofree) {
    raha_test::RunOutcome risk = runFileRisk("58_memory_risk_autofree.rh");
    CHECK(risk.ok);
    CHECK_EQ(risk.output,
             "function scoped():\n"
             "  line 3: autofree a = alloc(64) risk=4 (low)\n");
}

TEST_CASE(example_59_memory_risk_loop) {
    raha_test::RunOutcome risk = runFileRisk("59_memory_risk_loop.rh");
    CHECK(risk.ok);
    CHECK_CONTAINS(risk.output, "line 5: alloc(n) risk=8 (boundary)");
    CHECK_CONTAINS(risk.output, "line 13: alloc(n) risk=9 (high)");
}

TEST_CASE(example_60_collect_healthy) {
    raha_test::RunOutcome run = runFile("60_collect_healthy.rh");
    raha_test::expectOutput(run, "20\n", __FILE__, __LINE__);
}

TEST_CASE(example_61_collect_guard_oob) {
    raha_test::RunOutcome guarded = runFile("61_collect_guard_oob.rh");
    raha_test::expectError(guarded, raha::ErrorPhase::Guard, 2,
                           "array index guard failed at top level: index 5 out of bounds for array of length 3",
                           __FILE__, __LINE__);
    CHECK_EQ(guarded.output, std::string());
    raha_test::RunOutcome unguarded = runFileNoGuards("61_collect_guard_oob.rh");
    raha_test::expectError(unguarded, raha::ErrorPhase::Runtime, 2,
                           "array index out of bounds: index 5 for length 3", __FILE__,
                           __LINE__);
    CHECK_EQ(unguarded.output, std::string());
}

TEST_CASE(example_62_collect_leak) {
    const std::string source = readExampleSource("62_collect_leak.rh");
    raha_test::RunOutcome normal = raha_test::runSource(source);
    raha_test::expectOutputOnly(normal, "1\n", __FILE__, __LINE__);
    CHECK_CONTAINS(normal.warnings,
                   "[leak] line 2: allocated 1024 bytes (variable 'h'), never freed; freed by cleanup");
    raha_test::RunOutcome noGc = raha_test::runSource(source, {}, true, false, false, false, false);
    raha_test::expectOutputOnly(noGc, "1\n", __FILE__, __LINE__);
    CHECK_EQ(noGc.warnings, std::string());
    raha_test::RunOutcome warnOnly = raha_test::runSource(source, {}, true, false, false, true, true);
    raha_test::expectOutputOnly(warnOnly, "1\n", __FILE__, __LINE__);
    CHECK_EQ(warnOnly.warnings, normal.warnings);
}

TEST_CASE(example_63_collect_recover) {
    raha_test::RunOutcome normal = runFile("63_collect_recover.rh");
    raha_test::expectOutputOnly(normal, "10\n", __FILE__, __LINE__);
    CHECK_CONTAINS(normal.warnings,
                   "[recover] line 2, col 14: undefined variable 'missing'; using default 0");
    raha_test::RunOutcome strict = runFileStrict("63_collect_recover.rh");
    raha_test::expectError(strict, raha::ErrorPhase::Strict, 2,
                           "undefined variable 'missing'", __FILE__, __LINE__);
    CHECK_EQ(strict.output, std::string());
}

TEST_CASE(examples_stage9_leak_cleanup_acceptance) {
    const std::string source = readExampleSource("47_memory_leak.rh");
    raha_test::RunOutcome normal =
        raha_test::runSource(source, {}, true, false, true);
    raha_test::expectOutputOnly(normal, "1\n", __FILE__, __LINE__);
    CHECK_CONTAINS(normal.warnings, "[leak] line 2: allocated 1024 bytes");
    raha_test::RunOutcome noGc =
        raha_test::runSource(source, {}, true, false, true, false, false);
    raha_test::expectOutputOnly(noGc, "1\n", __FILE__, __LINE__);
    CHECK_EQ(noGc.warnings, std::string());
    raha_test::RunOutcome warnOnly =
        raha_test::runSource(source, {}, true, false, true, true, true);
    raha_test::expectOutputOnly(warnOnly, "1\n", __FILE__, __LINE__);
    CHECK_EQ(warnOnly.warnings, normal.warnings);
}

TEST_CASE(examples_stage1_and_stage2_analyze_successfully) {
    const char* names[] = {
        "01_while.rh", "02_factorial.rh", "03_array_forof.rh", "04_if_else_braces.rh",
        "04b_if_else_colon.rh", "05_for_c.rh", "05b_for_range.rh", "07_out_of_bounds.rh",
        "08_goto_loop.rh", "11_pointer_write.rh", "12_invalid_pointer_deref.rh",
        "13_dangling_pointer.rh", "14_startpoint_main.rh", "15_startpoint_cli_override.rh",
        "18_precondition_array_index.rh", "19_precondition_division.rh",
        "20_precondition_pointer.rh", "21_precondition_loop.rh", "22_precondition_none.rh",
        "23_guard_array_bounds.rh", "24_guard_division.rh", "25_guard_pointer.rh",
        "26_guard_loop.rh", "27_guard_healthy.rh", "28_guard_analyze_unchanged.rh",
        "30_recover_missing_return.rh", "32_recover_shared.rh", "33_recover_strict.rh",
        "35_recover_healthy.rh", "36_risk_array_input.rh", "37_risk_array_constant.rh",
        "38_risk_division_input.rh", "39_risk_deref_input.rh", "40_risk_goto.rh",
        "41_risk_none.rh", "42_cache_healthy.rh", "43_cache_fatal_oob.rh",
        "44_nn_cache_mix.rh", "45_nn_fatal_oob.rh",
        "46_memory_alloc_free.rh", "47_memory_leak.rh", "48_memory_block_scope.rh",
        "49_memory_invalid_free.rh", "52_memory_invalid_size.rh",
        "53_memory_risk_excluded.rh", "55_memory_risk_alloc_constant.rh",
        "56_memory_risk_alloc_parameter.rh", "57_memory_risk_free.rh",
        "58_memory_risk_autofree.rh", "59_memory_risk_loop.rh",
        "60_collect_healthy.rh", "61_collect_guard_oob.rh",
        "62_collect_leak.rh"};
    for (const char* name : names) {
        raha_test::RunOutcome first = runFileAnalyze(name);
        raha_test::RunOutcome second = runFileAnalyze(name);
        if (!first.ok) {
            raha_test::reportFailure(__FILE__, __LINE__,
                                     std::string("analyze failed for ") + name + ": [" +
                                         raha::phaseName(first.phase) + "] line " +
                                         std::to_string(first.line) + ": " + first.message);
        }
        if (!second.ok || first.output != second.output) {
            raha_test::reportFailure(__FILE__, __LINE__,
                                     std::string("analyze output is not deterministic for ") + name);
        }
    }
}

TEST_CASE(examples_intentionally_invalid_still_fail_analyze) {
    {
        raha_test::RunOutcome r = runFileAnalyze("06_syntax_error.rh");
        raha_test::expectError(r, raha::ErrorPhase::Syntax, 2, "mixing block styles", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = runFileAnalyze("09_duplicate_label.rh");
        raha_test::expectError(r, raha::ErrorPhase::Analyze, 4, "duplicate label", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = runFileAnalyze("10_missing_label.rh");
        raha_test::expectError(r, raha::ErrorPhase::Analyze, 2, "goto target label", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = runFileAnalyze("16_missing_start_target.rh");
        raha_test::expectError(r, raha::ErrorPhase::Analyze, 1, "startPoint target", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = runFileAnalyze("17_parameterized_start_target.rh");
        raha_test::expectError(r, raha::ErrorPhase::Analyze, 1, "parameterless function",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = runFileAnalyze("50_memory_handle_type_error.rh");
        raha_test::expectError(r, raha::ErrorPhase::Analyze, 5,
                               "cannot mix Handle and ptr values", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = runFileAnalyze("51_memory_without_access.rh");
        raha_test::expectError(r, raha::ErrorPhase::Analyze, 1,
                               "alloc/free require accessibleMemory = true", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = runFileAnalyze("54_memory_cli_access.rh");
        raha_test::expectError(r, raha::ErrorPhase::Analyze, 1,
                               "alloc/free require accessibleMemory = true", __FILE__,
                               __LINE__);
    }
}

TEST_CASE(examples_directory_contains_all_files) {
    const char* names[] = {
        "01_while.rh", "02_factorial.rh", "03_array_forof.rh", "04_if_else_braces.rh",
        "04b_if_else_colon.rh", "05_for_c.rh", "05b_for_range.rh", "06_syntax_error.rh",
        "07_out_of_bounds.rh", "08_goto_loop.rh", "09_duplicate_label.rh",
        "10_missing_label.rh", "11_pointer_write.rh", "12_invalid_pointer_deref.rh",
        "13_dangling_pointer.rh", "14_startpoint_main.rh", "15_startpoint_cli_override.rh",
        "16_missing_start_target.rh", "17_parameterized_start_target.rh",
        "18_precondition_array_index.rh", "19_precondition_division.rh",
        "20_precondition_pointer.rh", "21_precondition_loop.rh", "22_precondition_none.rh",
        "23_guard_array_bounds.rh", "24_guard_division.rh", "25_guard_pointer.rh",
        "26_guard_loop.rh", "27_guard_healthy.rh", "28_guard_analyze_unchanged.rh",
        "29_recover_undefined.rh", "30_recover_missing_return.rh",
        "31_recover_numeric.rh", "32_recover_shared.rh", "33_recover_strict.rh",
        "34_recover_fatal_guard.rh", "35_recover_healthy.rh",
        "36_risk_array_input.rh", "37_risk_array_constant.rh",
        "38_risk_division_input.rh", "39_risk_deref_input.rh", "40_risk_goto.rh",
        "41_risk_none.rh", "42_cache_healthy.rh", "43_cache_fatal_oob.rh",
        "44_nn_cache_mix.rh", "45_nn_fatal_oob.rh",
        "46_memory_alloc_free.rh", "47_memory_leak.rh", "48_memory_block_scope.rh",
        "49_memory_invalid_free.rh", "50_memory_handle_type_error.rh",
        "51_memory_without_access.rh", "52_memory_invalid_size.rh",
        "53_memory_risk_excluded.rh", "54_memory_cli_access.rh",
        "55_memory_risk_alloc_constant.rh", "56_memory_risk_alloc_parameter.rh",
        "57_memory_risk_free.rh", "58_memory_risk_autofree.rh",
        "59_memory_risk_loop.rh", "60_collect_healthy.rh",
        "61_collect_guard_oob.rh", "62_collect_leak.rh",
        "63_collect_recover.rh"};
    for (const char* name : names) {
        std::ifstream in(examplesDir() + "/" + name, std::ios::binary);
        if (!in) {
            raha_test::reportFailure(__FILE__, __LINE__,
                                     std::string("example file does not exist: ") + name);
        }
    }
}
