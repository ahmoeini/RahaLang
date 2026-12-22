#include "test_util.hpp"

#include <string>

using namespace raha;

TEST_CASE(guard_entry_array_index_bounds) {
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function get(array arr, int i) {\n"
            "    return arr[i]\n"
            "}\n"
            "print(get([1, 2, 3], 5))\n");
        raha_test::expectError(r, ErrorPhase::Guard, 4,
                               "precondition guard failed at entry to function 'get'",
                               __FILE__, __LINE__);
        raha_test::expectError(r, ErrorPhase::Guard, 4, "0 <= i < len(arr)", __FILE__,
                               __LINE__);
        raha_test::expectError(r, ErrorPhase::Guard, 4,
                               "index expression evaluated to 5, len(arr) = 3", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function get(arr, i) {\n"
            "    return arr[i]\n"
            "}\n"
            "print(get([1, 2, 3], -1))\n");
        raha_test::expectError(r, ErrorPhase::Guard, 4, "0 <= i < len(arr)", __FILE__,
                               __LINE__);
        raha_test::expectError(r, ErrorPhase::Guard, 4, "index expression evaluated to -1",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function get(arr, i) {\n"
            "    return arr[i + 1]\n"
            "}\n"
            "print(get([1, 2, 3], 2))\n");
        raha_test::expectError(r, ErrorPhase::Guard, 4, "0 <= i + 1 < len(arr)", __FILE__,
                               __LINE__);
        raha_test::expectError(r, ErrorPhase::Guard, 4,
                               "index expression evaluated to 3, len(arr) = 3", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function pick(i) {\n"
            "    return [1, 2, 3][i]\n"
            "}\n"
            "print(pick(3))\n");
        raha_test::expectError(r, ErrorPhase::Guard, 4, "0 <= i < 3", __FILE__, __LINE__);
        raha_test::expectError(r, ErrorPhase::Guard, 4,
                               "index expression evaluated to 3, length = 3", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function make() {\n"
            "    return [1, 2]\n"
            "}\n"
            "function first(i) {\n"
            "    return make()[i]\n"
            "}\n"
            "print(first(-1))\n");
        raha_test::expectError(r, ErrorPhase::Guard, 7,
                               "precondition guard failed at entry to function 'first'",
                               __FILE__, __LINE__);
        raha_test::expectError(r, ErrorPhase::Guard, 7, "0 <= i (upper bound unknown)",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function make() {\n"
            "    return [1, 2]\n"
            "}\n"
            "function first(i) {\n"
            "    return make()[i]\n"
            "}\n"
            "print(first(5))\n");
        raha_test::expectError(r, ErrorPhase::Guard, 5,
                               "array index guard failed in function 'first'", __FILE__,
                               __LINE__);
        raha_test::expectError(r, ErrorPhase::Guard, 5,
                               "index 5 out of bounds for array of length 2", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSourceNoGuards(
            "function get(array arr, int i) {\n"
            "    return arr[i]\n"
            "}\n"
            "print(get([1, 2, 3], 5))\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 2, "out of bounds", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function get(array arr, int i) {\n"
            "    return arr[i]\n"
            "}\n"
            "print(get([1, 2, 3], 2))\n");
        raha_test::expectOutput(r, "3\n", __FILE__, __LINE__);
    }
}

TEST_CASE(guard_entry_nonzero_divisor) {
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function divide(x, y) {\n"
            "    return x / y\n"
            "}\n"
            "print(divide(10, 0))\n");
        raha_test::expectError(r, ErrorPhase::Guard, 4,
                               "precondition guard failed at entry to function 'divide'",
                               __FILE__, __LINE__);
        raha_test::expectError(r, ErrorPhase::Guard, 4, "y != 0", __FILE__, __LINE__);
        raha_test::expectError(r, ErrorPhase::Guard, 4, "divisor evaluated to 0", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function divide(x, y) {\n"
            "    return x / (y - 1)\n"
            "}\n"
            "print(divide(10, 1))\n");
        raha_test::expectError(r, ErrorPhase::Guard, 4, "y - 1 != 0", __FILE__, __LINE__);
        raha_test::expectError(r, ErrorPhase::Guard, 4, "divisor evaluated to 0", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function remainder(x, y) {\n"
            "    return x % y\n"
            "}\n"
            "print(remainder(10, 0))\n");
        raha_test::expectError(r, ErrorPhase::Guard, 4, "y != 0", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSourceNoGuards(
            "function divide(x, y) {\n"
            "    return x / y\n"
            "}\n"
            "print(divide(10, 0))\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 2, "division by zero", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function divide(x, y) {\n"
            "    return x / y\n"
            "}\n"
            "function remainder(x, y) {\n"
            "    return x % y\n"
            "}\n"
            "print(divide(12, 3))\n"
            "print(remainder(12, 5))\n");
        raha_test::expectOutput(r, "4\n2\n", __FILE__, __LINE__);
    }
}

TEST_CASE(guard_entry_pointer_non_null) {
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function read(p) {\n"
            "    return *p\n"
            "}\n"
            "print(read(5))\n");
        raha_test::expectError(r, ErrorPhase::Guard, 4,
                               "precondition guard failed at entry to function 'read'",
                               __FILE__, __LINE__);
        raha_test::expectError(r, ErrorPhase::Guard, 4, "p != null", __FILE__, __LINE__);
        raha_test::expectError(r, ErrorPhase::Guard, 4,
                               "parameter 'p' is not a pointer, got int", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function makePointer() {\n"
            "    x = 5\n"
            "    return &x\n"
            "}\n"
            "function read(p) {\n"
            "    return *p\n"
            "}\n"
            "p = makePointer()\n"
            "print(read(p))\n");
        raha_test::expectError(r, ErrorPhase::Guard, 9,
                               "precondition guard failed at entry to function 'read'",
                               __FILE__, __LINE__);
        raha_test::expectError(r, ErrorPhase::Guard, 9,
                               "parameter 'p' is a dangling pointer", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSourceNoGuards(
            "function read(p) {\n"
            "    return *p\n"
            "}\n"
            "print(read(5))\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 2, "not a pointer", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function read(ptr p) {\n"
            "    return *p\n"
            "}\n"
            "x = 9\n"
            "print(read(&x))\n");
        raha_test::expectOutput(r, "9\n", __FILE__, __LINE__);
    }
}

TEST_CASE(guard_entry_loop_lower_bound) {
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function advance(n) {\n"
            "    while n > 0 {\n"
            "        n = n - 1\n"
            "    }\n"
            "    return n\n"
            "}\n"
            "print(advance(-1))\n");
        raha_test::expectError(r, ErrorPhase::Guard, 7,
                               "precondition guard failed at entry to function 'advance'",
                               __FILE__, __LINE__);
        raha_test::expectError(r, ErrorPhase::Guard, 7, "n >= 0", __FILE__, __LINE__);
        raha_test::expectError(r, ErrorPhase::Guard, 7,
                               "parameter 'n' evaluated to -1", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function run(n) {\n"
            "    for i = 0; i < n; i = i + 1 {\n"
            "        x = i\n"
            "    }\n"
            "    return 0\n"
            "}\n"
            "print(run(-2))\n");
        raha_test::expectError(r, ErrorPhase::Guard, 7,
                               "precondition guard failed at entry to function 'run'",
                               __FILE__, __LINE__);
        raha_test::expectError(r, ErrorPhase::Guard, 7, "n >= 0", __FILE__, __LINE__);
        raha_test::expectError(r, ErrorPhase::Guard, 7,
                               "parameter 'n' evaluated to -2", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSourceNoGuards(
            "function advance(n) {\n"
            "    while n > 0 {\n"
            "        n = n - 1\n"
            "    }\n"
            "    return n\n"
            "}\n"
            "print(advance(-1))\n");
        raha_test::expectOutput(r, "-1\n", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function advance(n) {\n"
            "    while n > 0 {\n"
            "        n = n - 1\n"
            "    }\n"
            "    return n\n"
            "}\n"
            "print(advance(2))\n");
        raha_test::expectOutput(r, "0\n", __FILE__, __LINE__);
    }
}

TEST_CASE(guard_direct_array_access) {
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "arr = [1, 2, 3]\n"
            "print(arr[3])\n");
        raha_test::expectError(r, ErrorPhase::Guard, 2,
                               "array index guard failed at top level: index 3 out of bounds "
                               "for array of length 3",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "arr = [1, 2, 3]\n"
            "print(arr[-1])\n");
        raha_test::expectError(r, ErrorPhase::Guard, 2,
                               "array index guard failed at top level: index -1 out of bounds "
                               "for array of length 3",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function local(i) {\n"
            "    arr = [1, 2]\n"
            "    return arr[i]\n"
            "}\n"
            "print(local(5))\n");
        raha_test::expectError(r, ErrorPhase::Guard, 3,
                               "array index guard failed in function 'local': index 5 out of "
                               "bounds for array of length 2",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSourceNoGuards(
            "arr = [1, 2, 3]\n"
            "print(arr[3])\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 2, "out of bounds", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSourceNoGuards(
            "function local(i) {\n"
            "    arr = [1, 2]\n"
            "    return arr[i]\n"
            "}\n"
            "print(local(5))\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 3, "out of bounds", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function identity(v) {\n"
            "    return v\n"
            "}\n"
            "arr = [1, 2, 3]\n"
            "print(arr[identity(1.5)])\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 5, "array index must be int", __FILE__,
                               __LINE__);
    }
}

TEST_CASE(guard_direct_division_and_modulo) {
    {
        raha_test::RunOutcome r = raha_test::runSource("print(1 / 0)\n");
        raha_test::expectError(r, ErrorPhase::Guard, 1,
                               "division guard failed at top level: divisor is zero", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource("print(1 % 0)\n");
        raha_test::expectError(r, ErrorPhase::Guard, 1,
                               "modulo guard failed at top level: divisor is zero", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function compute() {\n"
            "    return 10 / (5 - 5)\n"
            "}\n"
            "print(compute())\n");
        raha_test::expectError(r, ErrorPhase::Guard, 2,
                               "division guard failed in function 'compute': divisor is zero",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource("print(1.5 % 0.0)\n");
        raha_test::expectError(r, ErrorPhase::Guard, 1,
                               "modulo guard failed at top level: divisor is zero", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSourceNoGuards("print(1 / 0)\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 1, "division by zero", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSourceNoGuards("print(1 % 0)\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 1, "modulo by zero", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "unsigned int u = 7\n"
            "print(u / 2)\n"
            "print(7 % 3)\n");
        raha_test::expectOutput(r, "3.5\n1\n", __FILE__, __LINE__);
    }
}

TEST_CASE(guard_direct_dereference_non_pointer_and_dangling) {
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function identity(v) {\n"
            "    return v\n"
            "}\n"
            "function readLocal() {\n"
            "    p = identity(5)\n"
            "    return *p\n"
            "}\n"
            "print(readLocal())\n");
        raha_test::expectError(r, ErrorPhase::Guard, 6,
                               "pointer guard failed in function 'readLocal': cannot "
                               "dereference non-pointer value (got int)",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function identity(v) {\n"
            "    return v\n"
            "}\n"
            "function writeLocal() {\n"
            "    p = identity(5)\n"
            "    *p = 7\n"
            "}\n"
            "writeLocal()\n");
        raha_test::expectError(r, ErrorPhase::Guard, 6,
                               "pointer guard failed in function 'writeLocal': cannot "
                               "dereference non-pointer value (got int)",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function makePointer() {\n"
            "    x = 5\n"
            "    return &x\n"
            "}\n"
            "function readDangling() {\n"
            "    p = makePointer()\n"
            "    return *p\n"
            "}\n"
            "print(readDangling())\n");
        raha_test::expectError(r, ErrorPhase::Guard, 7,
                               "pointer guard failed in function 'readDangling': dangling "
                               "pointer (target is no longer alive)",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSourceNoGuards(
            "function identity(v) {\n"
            "    return v\n"
            "}\n"
            "function readLocal() {\n"
            "    p = identity(5)\n"
            "    return *p\n"
            "}\n"
            "print(readLocal())\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 6, "not a pointer", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSourceNoGuards(
            "function makePointer() {\n"
            "    x = 5\n"
            "    return &x\n"
            "}\n"
            "p = makePointer()\n"
            "print(*p)\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 6, "dangling pointer", __FILE__,
                               __LINE__);
    }
}

TEST_CASE(guard_deferred_preconditions_use_operation_guard) {
    const std::string source =
        "function helper(x) {\n"
        "    return x + 1\n"
        "}\n"
        "function get(arr, i) {\n"
        "    return arr[helper(i)]\n"
        "}\n"
        "print(get([1, 2], 1))\n";
    {
        raha_test::RunOutcome analyzed = raha_test::analyzeSource(source);
        raha_test::expectOutput(
            analyzed,
            "function helper(x):\n"
            "  (no preconditions)\n"
            "function get(arr, i):\n"
            "  requires 0 <= helper(i) < len(arr)\n"
            "  note: entry check deferred to operation guard for '0 <= helper(i) < len(arr)'\n",
            __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(source);
        raha_test::expectError(r, ErrorPhase::Guard, 5,
                               "array index guard failed in function 'get': index 2 out of "
                               "bounds for array of length 2",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function helper(x) {\n"
            "    return x + 1\n"
            "}\n"
            "function get(arr, i) {\n"
            "    return arr[helper(i)]\n"
            "}\n"
            "print(get([1, 2], 0))\n");
        raha_test::expectOutput(r, "2\n", __FILE__, __LINE__);
    }
}

TEST_CASE(guard_healthy_behavior_is_unchanged) {
    const std::string source =
        "function get(array arr, int i) {\n"
        "    return arr[i]\n"
        "}\n"
        "function divide(x, y) {\n"
        "    return x / y\n"
        "}\n"
        "function read(ptr p) {\n"
        "    return *p\n"
        "}\n"
        "function advance(n) {\n"
        "    while n > 0 {\n"
        "        n = n - 1\n"
        "    }\n"
        "    return n\n"
        "}\n"
        "values = [10, 20, 30]\n"
        "print(get(values, 1))\n"
        "print(divide(12, 3))\n"
        "x = 7\n"
        "print(read(&x))\n"
        "print(advance(2))\n";
    raha_test::RunOutcome guarded = raha_test::runSource(source);
    raha_test::RunOutcome unguarded = raha_test::runSourceNoGuards(source);
    raha_test::expectOutput(guarded, "20\n4\n7\n0\n", __FILE__, __LINE__);
    raha_test::expectOutput(unguarded, "20\n4\n7\n0\n", __FILE__, __LINE__);
    CHECK_EQ(guarded.output, unguarded.output);
}

TEST_CASE(guard_errors_are_deterministic) {
    const std::string source =
        "function get(array arr, int i) {\n"
        "    return arr[i]\n"
        "}\n"
        "print(get([1, 2, 3], 4))\n";
    raha_test::RunOutcome first = raha_test::runSource(source);
    raha_test::RunOutcome second = raha_test::runSource(source);
    raha_test::expectError(first, ErrorPhase::Guard, 4, "function 'get'", __FILE__, __LINE__);
    raha_test::expectError(second, ErrorPhase::Guard, 4, "function 'get'", __FILE__, __LINE__);
    CHECK_EQ(first.line, second.line);
    CHECK_EQ(first.col, second.col);
    CHECK_EQ(first.message, second.message);
}
