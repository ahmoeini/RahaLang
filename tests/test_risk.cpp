#include "test_util.hpp"

#include <string>

namespace {

void expectRisk(const std::string& source, const std::string& expected,
                const char* file, int fileLine) {
    raha_test::RunOutcome r = raha_test::riskSource(source);
    raha_test::expectOutputOnly(r, expected, file, fileLine);
}

}

TEST_CASE(risk_array_parameter_is_boundary) {
    expectRisk(
        "function get(array arr, int i) {\n"
        "    return arr[i]\n"
        "}\n",
        "function get(arr, i):\n"
        "  line 2: arr[i] risk=7 (boundary)\n",
        __FILE__, __LINE__);
}

TEST_CASE(risk_array_constant_known_length_is_low) {
    expectRisk(
        "function first() {\n"
        "    values = [1, 2, 3]\n"
        "    return values[0]\n"
        "}\n"
        "\n"
        "function literal() {\n"
        "    return [4, 5][1]\n"
        "}\n",
        "function first():\n"
        "  line 3: values[0] risk=1 (low)\n"
        "function literal():\n"
        "  line 7: [4, 5][1] risk=1 (low)\n",
        __FILE__, __LINE__);
    expectRisk(
        "function typed() {\n"
        "    array values = [9, 8]\n"
        "    return values[1]\n"
        "}\n",
        "function typed():\n"
        "  line 3: values[1] risk=1 (low)\n",
        __FILE__, __LINE__);
}

TEST_CASE(risk_array_constant_out_of_bounds_is_high) {
    expectRisk(
        "function bad() {\n"
        "    values = [1, 2]\n"
        "    return values[5]\n"
        "}\n",
        "function bad():\n"
        "  line 3: values[5] risk=9 (high)\n",
        __FILE__, __LINE__);
}

TEST_CASE(risk_division_and_modulo_points) {
    expectRisk(
        "function divide(x, y) {\n"
        "    return x / y\n"
        "}\n"
        "\n"
        "function safe(x) {\n"
        "    return x / 2\n"
        "}\n"
        "\n"
        "function zero(x) {\n"
        "    return x % 0\n"
        "}\n",
        "function divide(x, y):\n"
        "  line 2: x / y risk=7 (boundary)\n"
        "function safe(x):\n"
        "  line 6: x / 2 risk=1 (low)\n"
        "function zero(x):\n"
        "  line 10: x % 0 risk=9 (high)\n",
        __FILE__, __LINE__);
}

TEST_CASE(risk_dereference_parameter_is_high_and_address_is_low) {
    expectRisk(
        "function read(ptr p) {\n"
        "    return *p\n"
        "}\n"
        "\n"
        "function local() {\n"
        "    x = 1\n"
        "    return *(&x)\n"
        "}\n",
        "function read(p):\n"
        "  line 2: *p risk=9 (high)\n"
        "function local():\n"
        "  line 7: *&x risk=3 (low)\n",
        __FILE__, __LINE__);
}

TEST_CASE(risk_calls_use_preconditions_and_direct_guard_coverage) {
    expectRisk(
        "function get(array arr, int i) {\n"
        "    return arr[i]\n"
        "}\n"
        "\n"
        "function helper(x) {\n"
        "    return x + 1\n"
        "}\n"
        "\n"
        "function local(i) {\n"
        "    values = [1, 2, 3]\n"
        "    return values[i]\n"
        "}\n"
        "\n"
        "function main() {\n"
        "    get([1, 2], 0)\n"
        "    helper(1)\n"
        "    local(1)\n"
        "}\n",
        "function get(arr, i):\n"
        "  line 2: arr[i] risk=7 (boundary)\n"
        "function local(i):\n"
        "  line 11: values[i] risk=7 (boundary)\n"
        "function main():\n"
        "  line 15: get([1, 2], 0) risk=3 (low)\n"
        "  line 16: helper(1) risk=4 (low)\n"
        "  line 17: local(1) risk=5 (low)\n",
        __FILE__, __LINE__);
}

TEST_CASE(risk_goto_is_low_and_loop_context_adds_one) {
    expectRisk(
        "function jump() {\n"
        "    goto done\n"
        "label done:\n"
        "    return 1\n"
        "}\n"
        "\n"
        "function loop() {\n"
        "    i = 0\n"
        "    while i < 3 {\n"
        "        goto done\n"
        "label done:\n"
        "        i = i + 1\n"
        "    }\n"
        "}\n",
        "function jump():\n"
        "  line 2: goto done risk=3 (low)\n"
        "function loop():\n"
        "  line 10: goto done risk=4 (low)\n",
        __FILE__, __LINE__);
}

TEST_CASE(risk_loop_depth_caps_at_three_levels) {
    expectRisk(
        "function deep(array arr, int i) {\n"
        "    while i < 10 {\n"
        "        while i < 10 {\n"
        "            while i < 10 {\n"
        "                while i < 10 {\n"
        "                    print(arr[i])\n"
        "                }\n"
        "            }\n"
        "        }\n"
        "    }\n"
        "}\n",
        "function deep(arr, i):\n"
        "  line 6: arr[i] risk=10 (high)\n",
        __FILE__, __LINE__);
}

TEST_CASE(risk_if_condition_adds_one_but_body_does_not) {
    expectRisk(
        "function cond(array arr, int i) {\n"
        "    if arr[i] > 0 {\n"
        "        return arr[i]\n"
        "    }\n"
        "    return 0\n"
        "}\n",
        "function cond(arr, i):\n"
        "  line 2: arr[i] risk=8 (boundary)\n"
        "  line 3: arr[i] risk=7 (boundary)\n",
        __FILE__, __LINE__);
}

TEST_CASE(risk_for_loops_include_loop_context) {
    expectRisk(
        "function cLoop(array arr, int i) {\n"
        "    for j = 0; j < 1; j = j + 1 {\n"
        "        print(arr[i])\n"
        "    }\n"
        "}\n"
        "\n"
        "function rangeLoop(array arr, int i) {\n"
        "    for k in 0..2 {\n"
        "        print(arr[i])\n"
        "    }\n"
        "}\n"
        "\n"
        "function arrayLoop(array arr, int i) {\n"
        "    for v of arr {\n"
        "        print(arr[i])\n"
        "    }\n"
        "}\n",
        "function cLoop(arr, i):\n"
        "  line 3: arr[i] risk=8 (boundary)\n"
        "function rangeLoop(arr, i):\n"
        "  line 9: arr[i] risk=8 (boundary)\n"
        "function arrayLoop(arr, i):\n"
        "  line 15: arr[i] risk=8 (boundary)\n",
        __FILE__, __LINE__);
}

TEST_CASE(risk_call_in_loop_and_if_condition) {
    expectRisk(
        "function helper(x) {\n"
        "    return x\n"
        "}\n"
        "\n"
        "function run() {\n"
        "    while true {\n"
        "        while true {\n"
        "            while true {\n"
        "                if helper(1) > 0 {\n"
        "                    return 1\n"
        "                }\n"
        "            }\n"
        "        }\n"
        "    }\n"
        "}\n",
        "function run():\n"
        "  line 9: helper(1) risk=8 (boundary)\n",
        __FILE__, __LINE__);
}

TEST_CASE(risk_nested_points_are_sorted_and_deterministic) {
    const std::string source =
        "function work(array arr, int i, ptr p) {\n"
        "    return arr[i] + *p + (10 / i)\n"
        "}\n";
    raha_test::RunOutcome first = raha_test::riskSource(source);
    raha_test::expectOutputOnly(first,
                                "function work(arr, i, p):\n"
                                "  line 2: arr[i] risk=7 (boundary)\n"
                                "  line 2: *p risk=9 (high)\n"
                                "  line 2: 10 / i risk=7 (boundary)\n",
                                __FILE__, __LINE__);
    raha_test::RunOutcome second = raha_test::riskSource(source);
    raha_test::expectOutputOnly(second, first.output, __FILE__, __LINE__);
}

TEST_CASE(risk_no_points_and_empty_functions_are_omitted) {
    expectRisk(
        "function unused(x) {\n"
        "    return x + 1\n"
        "}\n"
        "\n"
        "print(1 + 2)\n",
        "(no risk points)\n",
        __FILE__, __LINE__);
    expectRisk(
        "function empty(x) {\n"
        "    return x + 1\n"
        "}\n"
        "\n"
        "function risky(array arr, int i) {\n"
        "    return arr[i]\n"
        "}\n",
        "function risky(arr, i):\n"
        "  line 6: arr[i] risk=7 (boundary)\n",
        __FILE__, __LINE__);
}

TEST_CASE(risk_structural_errors_remain_errors_and_recoverable_deferred) {
    {
        raha_test::RunOutcome r = raha_test::riskSource(
            "function f() {\n"
            "    goto nowhere\n"
            "}\n");
        raha_test::expectError(r, raha::ErrorPhase::Analyze, 2, "goto target label",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::riskSource("ptr ptr p = 0\n");
        raha_test::expectError(r, raha::ErrorPhase::Analyze, 1, "pointer-to-pointer",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::riskSource("x := 1\nx := 2\n");
        raha_test::expectError(r, raha::ErrorPhase::Analyze, 2, "redefinition", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::riskSource("function f( {\n");
        raha_test::expectError(r, raha::ErrorPhase::Syntax, 1, "", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::riskSource("print(missing)\n");
        raha_test::expectOutputOnly(r, "(no risk points)\n", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::riskSource("int x = 1.5\nprint(x)\n");
        raha_test::expectOutputOnly(r, "(no risk points)\n", __FILE__, __LINE__);
    }
}

TEST_CASE(risk_analysis_does_not_change_execution_or_guards) {
    const std::string healthy =
        "shared total\n"
        "total = [1, 2, 3]\n"
        "print(total[1])\n";
    {
        raha_test::RunOutcome before = raha_test::runSource(healthy);
        raha_test::expectOutput(before, "2\n", __FILE__, __LINE__);
        raha_test::RunOutcome risk = raha_test::riskSource(healthy);
        raha_test::expectOutputOnly(risk,
                                    "top level:\n"
                                    "  line 3: total[1] risk=1 (low)\n",
                                    __FILE__, __LINE__);
        raha_test::RunOutcome after = raha_test::runSource(healthy);
        raha_test::expectOutput(after, "2\n", __FILE__, __LINE__);
        CHECK_EQ(before.output, after.output);
        CHECK_EQ(before.warnings, after.warnings);
    }
    {
        const std::string recoverable = "print(missing)\n";
        raha_test::RunOutcome risk = raha_test::riskSource(recoverable);
        raha_test::expectOutputOnly(risk, "(no risk points)\n", __FILE__, __LINE__);
        raha_test::RunOutcome first = raha_test::runSource(recoverable);
        raha_test::RunOutcome second = raha_test::runSource(recoverable);
        raha_test::expectOutputOnly(first, "0\n", __FILE__, __LINE__);
        CHECK_CONTAINS(first.warnings, "[recover]");
        CHECK_EQ(first.warnings, second.warnings);
    }
    {
        const std::string guarded =
            "values = [1]\n"
            "print(values[3])\n";
        raha_test::RunOutcome risk = raha_test::riskSource(guarded);
        raha_test::expectOutputOnly(risk,
                                    "top level:\n"
                                    "  line 2: values[3] risk=9 (high)\n",
                                    __FILE__, __LINE__);
        raha_test::RunOutcome guardedRun = raha_test::runSource(guarded);
        raha_test::expectError(guardedRun, raha::ErrorPhase::Guard, 2, "array index guard",
                               __FILE__, __LINE__);
        raha_test::RunOutcome unguardedRun = raha_test::runSourceNoGuards(guarded);
        raha_test::expectError(unguardedRun, raha::ErrorPhase::Runtime, 2, "out of bounds",
                               __FILE__, __LINE__);
    }
}
