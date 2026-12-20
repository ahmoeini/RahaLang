#include "test_util.hpp"

#include <fstream>
#include <sstream>
#include <string>

namespace {

std::string examplesDir() { return RAHA_EXAMPLES_DIR; }

raha_test::RunOutcome runFile(const std::string& name) {
    const std::string path = examplesDir() + "/" + name;
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        raha_test::reportFailure(__FILE__, __LINE__, "cannot read example file: " + path);
        return {};
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    return raha_test::runSource(ss.str());
}

void expectFileOutput(const std::string& name, const std::string& expected,
                      const char* file, int fileLine) {
    raha_test::RunOutcome r = runFile(name);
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
    raha_test::RunOutcome r = runFile("07_out_of_bounds.rh");
    raha_test::expectError(r, raha::ErrorPhase::Runtime, 3, "out of bounds", __FILE__,
                           __LINE__);
    if (!r.output.empty()) {
        raha_test::reportFailure(__FILE__, __LINE__,
                                 "example 07 must not produce output before the runtime error");
    }
}

TEST_CASE(examples_directory_contains_all_files) {
    const char* names[] = {
        "01_while.rh", "02_factorial.rh", "03_array_forof.rh", "04_if_else_braces.rh",
        "04b_if_else_colon.rh", "05_for_c.rh", "05b_for_range.rh", "06_syntax_error.rh",
        "07_out_of_bounds.rh"};
    for (const char* name : names) {
        std::ifstream in(examplesDir() + "/" + name, std::ios::binary);
        if (!in) {
            raha_test::reportFailure(__FILE__, __LINE__,
                                     std::string("example file does not exist: ") + name);
        }
    }
}
