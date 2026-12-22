#include "test_util.hpp"

#include <string>

using namespace raha;

namespace {

std::size_t countOccurrences(const std::string& text, const std::string& needle) {
    std::size_t count = 0;
    std::size_t pos = 0;
    while ((pos = text.find(needle, pos)) != std::string::npos) {
        ++count;
        pos += needle.size();
    }
    return count;
}

void expectHealthy(const std::string& source, const std::string& expected,
                   const char* file, int fileLine) {
    raha_test::RunOutcome first = raha_test::runSource(source);
    raha_test::expectOutput(first, expected, file, fileLine);
    raha_test::RunOutcome second = raha_test::runSource(source);
    raha_test::expectOutput(second, expected, file, fileLine);
    CHECK_EQ(first.output, second.output);
    CHECK_EQ(first.warnings, second.warnings);
}

}

TEST_CASE(recovery_undefined_variable_continues_with_warning) {
    raha_test::RunOutcome r = raha_test::runSource(
        "print(missing)\n"
        "print(1 + missing)\n");
    raha_test::expectOutputOnly(r, "0\n1\n", __FILE__, __LINE__);
    CHECK_CONTAINS(r.warnings, "[recover] line 1, col 7: undefined variable 'missing'");
    CHECK_CONTAINS(r.warnings, "[recover] line 2, col 11: undefined variable 'missing'");
    CHECK_EQ(countOccurrences(r.warnings, "[recover]"), static_cast<std::size_t>(2));
}

TEST_CASE(recovery_undefined_variable_only_when_read_runs) {
    expectHealthy(
        "if false {\n"
        "    print(missing)\n"
        "}\n"
        "missing = 4\n"
        "print(missing)\n",
        "4\n", __FILE__, __LINE__);
}

TEST_CASE(recovery_undefined_variable_does_not_defer_structural_errors) {
    EXPECT_ERROR("x = &missing\n", ErrorPhase::Analyze, 1, "not defined");
    EXPECT_ERROR("missing()\n", ErrorPhase::Analyze, 1, "not defined");
    EXPECT_ERROR("missing = 1\nprint(missing())\n", ErrorPhase::Analyze, 2,
                 "not a function");
}

TEST_CASE(recovery_undefined_variable_strict_fails_fast) {
    raha_test::RunOutcome r = raha_test::runSourceStrict(
        "print(missing)\n"
        "print(2)\n");
    raha_test::expectError(r, ErrorPhase::Strict, 1, "undefined variable 'missing'",
                           __FILE__, __LINE__);
    CHECK_EQ(r.warnings, std::string());
}

TEST_CASE(recovery_missing_return_value_defaults_to_zero) {
    raha_test::RunOutcome r = raha_test::runSource(
        "function bare() {\n"
        "    return\n"
        "}\n"
        "function implicit() {\n"
        "    x = 1\n"
        "}\n"
        "print(bare())\n"
        "print(implicit())\n"
        "print(bare() + 2)\n");
    raha_test::expectOutputOnly(r, "0\n0\n2\n", __FILE__, __LINE__);
    CHECK_CONTAINS(r.warnings, "[recover] line 7, col 7: function 'bare' returned no value");
    CHECK_CONTAINS(r.warnings,
                   "[recover] line 8, col 7: function 'implicit' returned no value");
    CHECK_CONTAINS(r.warnings,
                   "[recover] line 9, col 7: function 'bare' returned no value");
    CHECK_EQ(countOccurrences(r.warnings, "[recover]"), static_cast<std::size_t>(3));
}

TEST_CASE(recovery_missing_return_ignored_for_statement_calls) {
    expectHealthy(
        "function bare() {\n"
        "    return\n"
        "}\n"
        "function implicit() {\n"
        "    x = 1\n"
        "}\n"
        "bare()\n"
        "implicit()\n"
        "print(1)\n",
        "1\n", __FILE__, __LINE__);
}

TEST_CASE(recovery_missing_return_strict_fails_at_call_site) {
    raha_test::RunOutcome r = raha_test::runSourceStrict(
        "function f() {\n"
        "    return\n"
        "}\n"
        "print(f() + 1)\n");
    raha_test::expectError(r, ErrorPhase::Strict, 4, "function 'f' returned no value",
                           __FILE__, __LINE__);
    CHECK_EQ(r.warnings, std::string());
}

TEST_CASE(recovery_numeric_implicit_conversions) {
    raha_test::RunOutcome r = raha_test::runSource(
        "int a = 2.9\n"
        "int b = -2.9\n"
        "unsigned int c = 2.9\n"
        "unsigned int d = -2.9\n"
        "float e = 3\n"
        "fixed int k = 1\n"
        "k = 5.8\n"
        "function take(float x) {\n"
        "    return x\n"
        "}\n"
        "print(a, b, c, d, e, k, take(4))\n");
    raha_test::expectOutputOnly(r, "2 -2 2 0 3 5 4\n", __FILE__, __LINE__);
    CHECK_CONTAINS(r.warnings,
                   "[recover] line 1, col 1: implicit conversion from float to int (2.9 -> 2)");
    CHECK_CONTAINS(r.warnings,
                   "[recover] line 2, col 1: implicit conversion from float to int (-2.9 -> -2)");
    CHECK_CONTAINS(r.warnings,
                   "[recover] line 3, col 1: implicit conversion from float to unsigned int (2.9 -> 2)");
    CHECK_CONTAINS(r.warnings,
                   "[recover] line 4, col 1: implicit conversion from float to unsigned int (-2.9 -> 0)");
    CHECK_CONTAINS(r.warnings,
                   "[recover] line 5, col 1: implicit conversion from int to float (3 -> 3)");
    CHECK_CONTAINS(r.warnings,
                   "[recover] line 7, col 1: implicit conversion from float to int (5.8 -> 5)");
    CHECK_CONTAINS(r.warnings,
                   "[recover] line 11, col 25: implicit conversion from int to float (4 -> 4)");
    CHECK_EQ(countOccurrences(r.warnings, "[recover]"), static_cast<std::size_t>(7));
}

TEST_CASE(recovery_numeric_conversion_strict_fails_fast) {
    {
        raha_test::RunOutcome r = raha_test::runSourceStrict("float f = 1\nprint(f)\n");
        raha_test::expectError(r, ErrorPhase::Strict, 1, "implicit conversion", __FILE__,
                               __LINE__);
        CHECK_EQ(r.warnings, std::string());
    }
    {
        raha_test::RunOutcome r =
            raha_test::runSourceStrict("fixed int k = 1\nk = 2.5\n");
        raha_test::expectError(r, ErrorPhase::Strict, 2, "implicit conversion", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSourceStrict(
            "function take(float x) {\n"
            "    return x\n"
            "}\n"
            "print(take(4))\n");
        raha_test::expectError(r, ErrorPhase::Strict, 4, "implicit conversion", __FILE__,
                               __LINE__);
    }
}

TEST_CASE(recovery_non_numeric_and_range_errors_remain_fatal) {
    EXPECT_ERROR("bool b = 1\n", ErrorPhase::Analyze, 1, "type mismatch");
    EXPECT_ERROR("int x = true\n", ErrorPhase::Analyze, 1, "type mismatch");
    EXPECT_ERROR("array a = 1\n", ErrorPhase::Analyze, 1, "type mismatch");
    EXPECT_ERROR("ptr p = 1\n", ErrorPhase::Analyze, 1, "type mismatch");

    {
        raha_test::RunOutcome r = raha_test::runSource("unsigned int u = -1\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 1, "negative", __FILE__, __LINE__);
        CHECK_EQ(r.warnings, std::string());
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function id(x) {\n"
            "    return x\n"
            "}\n"
            "bool b = id(1)\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 4, "type mismatch", __FILE__,
                               __LINE__);
        CHECK_EQ(r.warnings, std::string());
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "unsigned int u = 1\n"
            "for i = 0; i < 63; i = i + 1 {\n"
            "    u = u * 2\n"
            "}\n"
            "fixed int k = 1\n"
            "k = u\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 6, "outside the int range", __FILE__,
                               __LINE__);
        CHECK_EQ(r.warnings, std::string());
    }
}

TEST_CASE(recovery_uninitialized_shared_reads_default_to_zero) {
    raha_test::RunOutcome r = raha_test::runSource(
        "shared total\n"
        "print(total)\n"
        "print(total + 1)\n"
        "total = 7\n"
        "print(total)\n"
        "function readLocal() {\n"
        "    shared local\n"
        "    print(local)\n"
        "    local = 3\n"
        "    print(local)\n"
        "}\n"
        "readLocal()\n");
    raha_test::expectOutputOnly(r, "0\n1\n7\n0\n3\n", __FILE__, __LINE__);
    CHECK_CONTAINS(r.warnings,
                   "[recover] line 2, col 7: shared variable 'total' has no value");
    CHECK_CONTAINS(r.warnings,
                   "[recover] line 3, col 7: shared variable 'total' has no value");
    CHECK_CONTAINS(r.warnings,
                   "[recover] line 8, col 11: shared variable 'local' has no value");
    CHECK_EQ(countOccurrences(r.warnings, "[recover]"), static_cast<std::size_t>(3));
}

TEST_CASE(recovery_uninitialized_shared_through_pointer) {
    raha_test::RunOutcome r = raha_test::runSource(
        "shared x\n"
        "p = &x\n"
        "print(*p)\n"
        "x = 9\n"
        "print(*p)\n");
    raha_test::expectOutputOnly(r, "0\n9\n", __FILE__, __LINE__);
    CHECK_CONTAINS(r.warnings,
                   "[recover] line 3, col 7: shared variable 'x' has no value");
    CHECK_EQ(countOccurrences(r.warnings, "[recover]"), static_cast<std::size_t>(1));
}

TEST_CASE(recovery_uninitialized_shared_strict_fails_fast) {
    raha_test::RunOutcome r = raha_test::runSourceStrict(
        "shared total\n"
        "print(total)\n"
        "print(2)\n");
    raha_test::expectError(r, ErrorPhase::Strict, 2, "shared variable 'total' has no value",
                           __FILE__, __LINE__);
    CHECK_EQ(r.warnings, std::string());
}

TEST_CASE(recovery_uninitialized_shared_redefinition_stays_analysis_error) {
    EXPECT_ERROR("shared x\nshared x\n", ErrorPhase::Analyze, 2, "redefinition");
    EXPECT_ERROR("x = 1\nshared x\n", ErrorPhase::Analyze, 2, "redefinition");
    EXPECT_ERROR("function f() {\n    return 1\n}\nshared f\n", ErrorPhase::Analyze, 4,
                 "already defined as a function");
    EXPECT_ERROR("shared print\n", ErrorPhase::Analyze, 1, "reserved");
}

TEST_CASE(recovery_fatal_guards_take_precedence_over_recovery) {
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "values = [1]\n"
            "print(values[missing + 1])\n");
        raha_test::expectError(r, ErrorPhase::Guard, 2, "array index", __FILE__, __LINE__);
        CHECK_CONTAINS(r.warnings, "[recover] line 2, col 14: undefined variable 'missing'");
        CHECK_EQ(r.output, std::string());

        raha_test::RunOutcome unguarded = raha_test::runSourceNoGuards(
            "values = [1]\n"
            "print(values[missing + 1])\n");
        raha_test::expectError(unguarded, ErrorPhase::Runtime, 2, "out of bounds", __FILE__,
                               __LINE__);
        CHECK_CONTAINS(unguarded.warnings, "[recover]");
    }
    {
        raha_test::RunOutcome r = raha_test::runSource("print(10 / missing)\n");
        raha_test::expectError(r, ErrorPhase::Guard, 1, "division", __FILE__, __LINE__);
        CHECK_CONTAINS(r.warnings, "[recover] line 1, col 12: undefined variable 'missing'");
        CHECK_EQ(r.output, std::string());

        raha_test::RunOutcome unguarded =
            raha_test::runSourceNoGuards("print(10 / missing)\n");
        raha_test::expectError(unguarded, ErrorPhase::Runtime, 1, "division by zero",
                               __FILE__, __LINE__);
        CHECK_CONTAINS(unguarded.warnings, "[recover]");
    }
    {
        raha_test::RunOutcome r = raha_test::runSource("print(10 % missing)\n");
        raha_test::expectError(r, ErrorPhase::Guard, 1, "modulo", __FILE__, __LINE__);

        raha_test::RunOutcome unguarded =
            raha_test::runSourceNoGuards("print(10 % missing)\n");
        raha_test::expectError(unguarded, ErrorPhase::Runtime, 1, "modulo by zero",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource("print(*missing)\n");
        raha_test::expectError(r, ErrorPhase::Guard, 1, "cannot dereference", __FILE__,
                               __LINE__);
        CHECK_CONTAINS(r.warnings, "[recover] line 1, col 8: undefined variable 'missing'");

        raha_test::RunOutcome unguarded =
            raha_test::runSourceNoGuards("print(*missing)\n");
        raha_test::expectError(unguarded, ErrorPhase::Runtime, 1,
                               "invalid pointer dereference", __FILE__, __LINE__);
    }
}

TEST_CASE(recovery_missing_goto_and_structural_errors_remain_analysis_errors) {
    raha_test::RunOutcome defaultRun = raha_test::runSource(
        "function f() {\n"
        "    goto nowhere\n"
        "}\n"
        "f()\n");
    raha_test::expectError(defaultRun, ErrorPhase::Analyze, 2, "goto target label",
                           __FILE__, __LINE__);

    raha_test::RunOutcome strictRun = raha_test::runSourceStrict(
        "function f() {\n"
        "    goto nowhere\n"
        "}\n"
        "f()\n");
    raha_test::expectError(strictRun, ErrorPhase::Analyze, 2, "goto target label",
                           __FILE__, __LINE__);

    EXPECT_ERROR("ptr ptr p = 0\n", ErrorPhase::Analyze, 1, "pointer-to-pointer");
    EXPECT_ERROR("x := 1\nx := 2\n", ErrorPhase::Analyze, 2, "redefinition");
    EXPECT_ERROR("x = 1\nprint(*x)\n", ErrorPhase::Analyze, 2, "dereference");
}

TEST_CASE(recovery_no_guards_and_start_are_orthogonal) {
    {
        raha_test::RunOutcome r = raha_test::runSourceNoGuards(
            "print(missing)\n"
            "print(missing + 4)\n");
        raha_test::expectOutputOnly(r, "0\n4\n", __FILE__, __LINE__);
        CHECK_EQ(countOccurrences(r.warnings, "[recover]"), static_cast<std::size_t>(2));
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function main() {\n"
            "    print(missing)\n"
            "}\n",
            "main");
        raha_test::expectOutputOnly(r, "0\n", __FILE__, __LINE__);
        CHECK_CONTAINS(r.warnings, "[recover] line 2, col 11: undefined variable 'missing'");
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function main() {\n"
            "    print(missing)\n"
            "}\n",
            "main", false);
        raha_test::expectOutputOnly(r, "0\n", __FILE__, __LINE__);
        CHECK_CONTAINS(r.warnings, "[recover]");
    }
    {
        raha_test::RunOutcome r = raha_test::runSourceStrict(
            "function main() {\n"
            "    print(missing)\n"
            "}\n",
            "main", false);
        raha_test::expectError(r, ErrorPhase::Strict, 2, "undefined variable 'missing'",
                               __FILE__, __LINE__);
    }
}

TEST_CASE(recovery_is_deterministic_and_preserves_healthy_programs) {
    const std::string recoverable =
        "shared total\n"
        "function f() {\n"
        "    return\n"
        "}\n"
        "int n = 3.7\n"
        "print(missing, total, f(), n)\n";
    raha_test::RunOutcome first = raha_test::runSource(recoverable);
    raha_test::RunOutcome second = raha_test::runSource(recoverable);
    raha_test::expectOutputOnly(first, "0 0 0 3\n", __FILE__, __LINE__);
    raha_test::expectOutputOnly(second, "0 0 0 3\n", __FILE__, __LINE__);
    CHECK_EQ(first.output, second.output);
    CHECK_EQ(first.warnings, second.warnings);
    CHECK_EQ(countOccurrences(first.warnings, "[recover]"), static_cast<std::size_t>(4));

    EXPECT_OUTPUT(
        "function sumFirst(array values, int count) {\n"
        "    total = 0\n"
        "    i = 0\n"
        "    while i < count {\n"
        "        total = total + values[i]\n"
        "        i = i + 1\n"
        "    }\n"
        "    return total\n"
        "}\n"
        "print(sumFirst([2, 4, 6], 3))\n",
        "12\n");
}
