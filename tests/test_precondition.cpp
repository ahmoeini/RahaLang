#include "test_util.hpp"

#include <string>

using namespace raha;

TEST_CASE(precondition_array_index) {
    const std::string source =
        "function get(arr, i) {\n"
        "    return arr[i]\n"
        "}\n"
        "function typedGet(array a, int idx) {\n"
        "    return a[idx]\n"
        "}\n"
        "function localArray(i) {\n"
        "    arr = [1, 2, 3]\n"
        "    return arr[i]\n"
        "}\n"
        "function aliasArray(array src, int i) {\n"
        "    copied = src\n"
        "    return copied[i]\n"
        "}\n"
        "function literalArray(i) {\n"
        "    return [1, 2, 3][i]\n"
        "}\n"
        "function makeArray() {\n"
        "    return [1, 2]\n"
        "}\n"
        "function unknownUpper(i) {\n"
        "    return makeArray()[i]\n"
        "}\n"
        "function localUnknown(x, i) {\n"
        "    arr = x\n"
        "    return arr[i]\n"
        "}\n"
        "function compoundIndex(arr, i) {\n"
        "    return arr[i + 1]\n"
        "}\n";
    const std::string expected =
        "function get(arr, i):\n"
        "  requires 0 <= i < len(arr)\n"
        "function typedGet(a, idx):\n"
        "  requires 0 <= idx < len(a)\n"
        "function localArray(i):\n"
        "  requires 0 <= i < len(arr)\n"
        "  note: entry check deferred to operation guard for '0 <= i < len(arr)'\n"
        "function aliasArray(src, i):\n"
        "  requires 0 <= i < len(copied)\n"
        "  note: entry check deferred to operation guard for '0 <= i < len(copied)'\n"
        "function literalArray(i):\n"
        "  requires 0 <= i < 3\n"
        "function makeArray():\n"
        "  (no preconditions)\n"
        "function unknownUpper(i):\n"
        "  requires 0 <= i (upper bound unknown)\n"
        "function localUnknown(x, i):\n"
        "  requires 0 <= i (upper bound unknown)\n"
        "function compoundIndex(arr, i):\n"
        "  requires 0 <= i + 1 < len(arr)\n";
    raha_test::RunOutcome r = raha_test::analyzeSource(source);
    raha_test::expectOutput(r, expected, __FILE__, __LINE__);
}

TEST_CASE(precondition_division_and_modulo) {
    const std::string source =
        "function divide(x, y) {\n"
        "    return x / y\n"
        "}\n"
        "function modulo(x, y) {\n"
        "    return x % y\n"
        "}\n"
        "function compound(x, y) {\n"
        "    return x / (y - 1)\n"
        "}\n"
        "function duplicate(x, y) {\n"
        "    a = x / y\n"
        "    b = x % y\n"
        "    return a + b\n"
        "}\n"
        "function constant(x) {\n"
        "    return x / 2\n"
        "}\n";
    const std::string expected =
        "function divide(x, y):\n"
        "  requires y != 0\n"
        "function modulo(x, y):\n"
        "  requires y != 0\n"
        "function compound(x, y):\n"
        "  requires y - 1 != 0\n"
        "function duplicate(x, y):\n"
        "  requires y != 0\n"
        "function constant(x):\n"
        "  (no preconditions)\n";
    raha_test::RunOutcome r = raha_test::analyzeSource(source);
    raha_test::expectOutput(r, expected, __FILE__, __LINE__);
}

TEST_CASE(precondition_pointer_dereference) {
    const std::string source =
        "function read(p) {\n"
        "    return *p\n"
        "}\n"
        "function write(p, v) {\n"
        "    *p = v\n"
        "    return *p\n"
        "}\n"
        "function typed(ptr p) {\n"
        "    return *p\n"
        "}\n"
        "function local(x) {\n"
        "    p = &x\n"
        "    return *p\n"
        "}\n"
        "function two(p) {\n"
        "    return *p + *p\n"
        "}\n";
    const std::string expected =
        "function read(p):\n"
        "  requires p != null\n"
        "function write(p, v):\n"
        "  requires p != null\n"
        "function typed(p):\n"
        "  requires p != null\n"
        "function local(x):\n"
        "  (no preconditions)\n"
        "function two(p):\n"
        "  requires p != null\n";
    raha_test::RunOutcome r = raha_test::analyzeSource(source);
    raha_test::expectOutput(r, expected, __FILE__, __LINE__);
}

TEST_CASE(precondition_parameter_dependent_loops) {
    const std::string source =
        "function whileUpper(i, n) {\n"
        "    while i < n {\n"
        "        i = i + 1\n"
        "    }\n"
        "    return i\n"
        "}\n"
        "function whileReverse(i, n) {\n"
        "    while n > i {\n"
        "        i = i + 1\n"
        "    }\n"
        "    return i\n"
        "}\n"
        "function whilePositive(n) {\n"
        "    while n > 0 {\n"
        "        n = n - 1\n"
        "    }\n"
        "    return n\n"
        "}\n"
        "function whileZeroLess(n) {\n"
        "    while 0 < n {\n"
        "        n = n - 1\n"
        "    }\n"
        "    return n\n"
        "}\n"
        "function forBound(n) {\n"
        "    for i = 0; i < n; i = i + 1 {\n"
        "        x = i\n"
        "    }\n"
        "    return 0\n"
        "}\n"
        "function andLoop(i, n) {\n"
        "    while i >= 0 and i < n {\n"
        "        i = i + 1\n"
        "    }\n"
        "    return i\n"
        "}\n"
        "function orLoop(i, n) {\n"
        "    while i < n or n > i {\n"
        "        i = i + 1\n"
        "    }\n"
        "    return i\n"
        "}\n";
    const std::string expected =
        "function whileUpper(i, n):\n"
        "  requires i >= 0\n"
        "function whileReverse(i, n):\n"
        "  requires i >= 0\n"
        "function whilePositive(n):\n"
        "  requires n >= 0\n"
        "function whileZeroLess(n):\n"
        "  requires n >= 0\n"
        "function forBound(n):\n"
        "  requires n >= 0\n"
        "function andLoop(i, n):\n"
        "  requires i >= 0\n"
        "function orLoop(i, n):\n"
        "  (no preconditions)\n";
    raha_test::RunOutcome r = raha_test::analyzeSource(source);
    raha_test::expectOutput(r, expected, __FILE__, __LINE__);
}

TEST_CASE(precondition_no_preconditions_and_ordering) {
    const std::string source =
        "function none(int a, bool b, array xs, ptr p) {\n"
        "    return a\n"
        "}\n"
        "function multi(arr, i, y) {\n"
        "    return arr[i] + 10 / y\n"
        "}\n"
        "function later(arr, i) {\n"
        "    return arr[i]\n"
        "}\n";
    const std::string expected =
        "function none(a, b, xs, p):\n"
        "  (no preconditions)\n"
        "function multi(arr, i, y):\n"
        "  requires 0 <= i < len(arr)\n"
        "  requires y != 0\n"
        "function later(arr, i):\n"
        "  requires 0 <= i < len(arr)\n";
    raha_test::RunOutcome r = raha_test::analyzeSource(source);
    raha_test::expectOutput(r, expected, __FILE__, __LINE__);
}

TEST_CASE(precondition_shadowed_locals_are_not_parameters) {
    const std::string source =
        "function shadowBlock(arr, i) {\n"
        "    if true {\n"
        "        i := 0\n"
        "        print(arr[i])\n"
        "    }\n"
        "    return 0\n"
        "}\n"
        "function shadowLoop(arr, i, j) {\n"
        "    for i = 0; i < j; i = i + 1 {\n"
        "        print(arr[i])\n"
        "    }\n"
        "    return 0\n"
        "}\n";
    const std::string expected =
        "function shadowBlock(arr, i):\n"
        "  (no preconditions)\n"
        "function shadowLoop(arr, i, j):\n"
        "  requires j >= 0\n";
    raha_test::RunOutcome r = raha_test::analyzeSource(source);
    raha_test::expectOutput(r, expected, __FILE__, __LINE__);
}

TEST_CASE(precondition_is_deterministic_and_does_not_execute) {
    const std::string source =
        "function main() {\n"
        "    x = 10 / 0\n"
        "    return x\n"
        "}\n"
        "startPoint = main\n";
    {
        raha_test::RunOutcome first = raha_test::analyzeSource(source);
        raha_test::RunOutcome second = raha_test::analyzeSource(source);
        const std::string expected = "function main():\n  (no preconditions)\n";
        raha_test::expectOutput(first, expected, __FILE__, __LINE__);
        raha_test::expectOutput(second, expected, __FILE__, __LINE__);
        CHECK_EQ(first.output, second.output);
    }
    {
        raha_test::RunOutcome executed = raha_test::runSourceNoGuards(source);
        raha_test::expectError(executed, ErrorPhase::Runtime, 2, "division by zero", __FILE__,
                               __LINE__);
    }
}

TEST_CASE(precondition_errors_follow_analysis_phases) {
    {
        raha_test::RunOutcome r =
            raha_test::analyzeSource("function f(x) {\n    return missing\n}\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 2, "not defined", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::analyzeSource("function f( {\n}\n");
        raha_test::expectError(r, ErrorPhase::Syntax, 1, "function parameter name", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::analyzeSource(
            "startPoint = missing\nfunction main() {\n    return 1\n}\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 1, "startPoint target 'missing'",
                               __FILE__, __LINE__);
    }
}
