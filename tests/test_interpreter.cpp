#include "test_util.hpp"

using namespace raha;

TEST_CASE(interpreter_while_and_colon_conditions) {
    EXPECT_OUTPUT(
        R"(i = 1
while i <= 5:
    print(i)
    i = i + 1
x = 3
if x > 5:
    print(100)
else:
    print(200)
if x > 2 and not (x > 10):
    print(300)
)",
        "1\n2\n3\n4\n5\n200\n300\n");
}

TEST_CASE(interpreter_if_else_braces_and_colon_chains) {
    EXPECT_OUTPUT(
        R"(x = 12
if (x > 5 and x < 20) or x == 100 {
    print(1)
} else {
    print(0)
}
y = 3
if y >= 10:
    print(10)
else if y > 0 and not (y > 5):
    print(5)
else:
    print(2)
z = 30
if z < 5 {
    print(10)
} else if z < 20 {
    print(20)
} else {
    print(30)
}
)",
        "1\n5\n30\n");
}

TEST_CASE(interpreter_short_circuit_and_logic) {
    EXPECT_OUTPUT(
        R"(print(false and 1 / 0 == 0)
print(true or 1 / 0 == 0)
print(1 and 2)
print(0 or 5)
print(0 and 1)
print(1 or 0)
print(not 0)
print(not 2.5)
print(not true)
print(true and false or true)
print(false or true and false)
)",
        "false\ntrue\ntrue\ntrue\nfalse\ntrue\ntrue\nfalse\nfalse\ntrue\nfalse\n");
}

TEST_CASE(interpreter_not_precedence_and_unary_minus) {
    EXPECT_OUTPUT(
        R"(print(not 1 == 2)
print(not 0 == 0)
print(not 2 > 3 and 1 < 2)
print(-2 * 3)
print(2 * -3)
print(- -2)
print(-7 + 2 * 3)
print(4 + 2 * 3)
print((4 + 2) * 3)
)",
        "true\nfalse\ntrue\n-6\n-6\n2\n-1\n10\n18\n");
}

TEST_CASE(interpreter_bool_numeric_equality_and_ordering) {
    EXPECT_OUTPUT(
        R"(print(true == 1, false == 0, true != 0, true == 2, false == 2, true == true, false == false, true == false)
print(1 == 1.0, 1 < 1.5, 2.5 > 2, 2 <= 2, 3 >= 4, 3 != 4)
print(true != 1)
print(not false == true)
)",
        "true true true false false true true false\n"
        "true true true true false true\n"
        "false\n"
        "true\n");
}

TEST_CASE(interpreter_numeric_semantics_and_formatting) {
    EXPECT_OUTPUT(
        R"(print(4 / 2)
print(5 / 2)
print(7 / 2)
print(1 / 4)
print(2.5 * 4)
print(1.25 + 2.75)
print(2.5 - 0.5)
print(10 % 3)
print(-7 % 3)
print(5.5 % 2)
print(-5.5 % 2)
)",
        "2\n2.5\n3.5\n0.25\n10\n4\n2\n1\n-1\n1.5\n-1.5\n");
}

TEST_CASE(interpreter_float_shortest_formatting) {
    EXPECT_OUTPUT(
        R"(print(0.1 + 0.2)
print(1.0)
print(2.50)
print(4 / 2)
print(1 / 8)
)",
        "0.30000000000000004\n1\n2.5\n2\n0.125\n");
}

TEST_CASE(interpreter_condition_truthiness) {
    EXPECT_OUTPUT(
        R"(x = 0.0
if x {
    print(1)
} else {
    print(2)
}
x = 0.5
if x {
    print(3)
}
while x {
    x = 0.0
}
print(x)
y = 2.5
if y and not 0 {
    print(4)
}
if 0 and 1 / 0 == 0 {
    print(5)
} else {
    print(6)
}
)",
        "2\n3\n0\n4\n6\n");
}

TEST_CASE(interpreter_print_arrays_and_return_value) {
    EXPECT_OUTPUT(
        R"(a = [1, 2.5, true, [3, 4], []]
print(a)
print(len(a), len(a[4]), a[3][1], [10, 20][1])
print(1, 2.5, true, false, [1, [2, 3], true])
print(4 / 2)
x = print(1)
print(x)
print(print(2))
print()
)",
        "[1, 2.5, true, [3, 4], []]\n"
        "5 0 4 20\n"
        "1 2.5 true false [1, [2, 3], true]\n"
        "2\n"
        "1\n0\n"
        "2\n0\n"
        "\n");
}

TEST_CASE(interpreter_empty_array_loops_and_len) {
    EXPECT_OUTPUT(
        R"(a = []
for v of a {
    print(99)
}
for i in a {
    print(99)
}
foreach v in a {
    print(99)
}
print(len(a), a)
)",
        "0 []\n");
}

TEST_CASE(interpreter_c_style_for) {
    EXPECT_OUTPUT(
        R"(sum = 0
for i = 0; i < 10; i = i + 1 {
    sum = sum + i
}
print(sum)
count = 0
for j = 10; j > 0; j = j - 3:
    count = count + 1
print(count)
n = 0
for k = 0; k < 3; k = k + 1 {
    m = 0
    for j = 0; j < 4; j = j + 1 {
        m = m + j
    }
    n = n + m
}
print(n)
)",
        "45\n4\n18\n");
}

TEST_CASE(interpreter_for_range) {
    EXPECT_OUTPUT(
        R"(for i in 0..3 {
    print(i)
}
for i in 2..5:
    print(i)
for i in -2..1 {
    print(i)
}
for i in 3..3 {
    print(99)
}
for i in 5..2 {
    print(99)
}
unsigned int n = 3
for i in 0..n {
    print(i + 10)
}
for i in 0..len([10, 20, 30]) {
    print(i + 20)
}
)",
        "0\n1\n2\n2\n3\n4\n-2\n-1\n0\n10\n11\n12\n20\n21\n22\n");
}

TEST_CASE(interpreter_for_in_of_arrays) {
    EXPECT_OUTPUT(
        R"(arr = [10, 20, 30]
for i in arr {
    print(i)
}
for v of arr:
    print(v)
foreach v in arr {
    print(v)
}
for v of [1, [2, 3]] {
    print(v)
}
)",
        "0\n1\n2\n10\n20\n30\n10\n20\n30\n1\n[2, 3]\n");
}

TEST_CASE(interpreter_loop_var_shadow_scope) {
    EXPECT_OUTPUT(
        R"(i = 99
for i = 0; i < 2; i = i + 1 {
    print(i)
}
print(i)
for i in 0..2 {
    print(i)
}
print(i)
for i in [7, 8] {
    print(i)
}
print(i)
for i of [7, 8] {
    print(i)
}
print(i)
foreach i in [7, 8] {
    print(i)
}
print(i)
)",
        "0\n1\n99\n0\n1\n99\n0\n1\n99\n7\n8\n99\n7\n8\n99\n");
}

TEST_CASE(interpreter_function_returns_arrays_and_from_loops) {
    EXPECT_OUTPUT(
        R"(function make() {
    return [1, 2, 3]
}
a = make()
print(a, len(a))
function find(arr, target) {
    for i in arr {
        if arr[i] == target {
            return i
        }
    }
    return -1
}
print(find([10, 20, 30], 20), find([10, 20, 30], 99))
function down(n) {
    if n <= 0 {
        return 0
    }
    return 1 + down(n - 1)
}
print(down(90))
g = 10
function readg() {
    return g
}
g = 20
print(readg())
sum = 0
for i = 0; i < 4; i = i + 1:
    sum = sum + i
print(sum)
)",
        "[1, 2, 3] 3\n1 -1\n90\n20\n6\n");
}

TEST_CASE(interpreter_block_scoping_and_shadowing) {
    EXPECT_OUTPUT(
        R"(x = 1
if true {
    x := 2
    print(x)
}
print(x)
if true {
    x = 3
}
print(x)
y = 10
while y < 12:
    z = y
    y = y + 1
print(y)
)",
        "2\n1\n3\n12\n");
}

TEST_CASE(interpreter_functions_recursion_and_returns) {
    EXPECT_OUTPUT(
        R"(function fact(n) {
    if n <= 1 {
        return 1
    }
    return n * fact(n - 1)
}
function fib(n):
    if n < 2:
        return n
    return fib(n - 1) + fib(n - 2)
function sign(x) {
    if x > 0 {
        return 10
    }
    return 20
}
print(fact(5))
print(fact(0))
print(fib(10))
print(sign(5), sign(-5), sign(0))
)",
        "120\n1\n55\n10 20 20\n");
}

TEST_CASE(interpreter_return_forms_and_call_as_statement) {
    EXPECT_OUTPUT(
        R"(function early(x) {
    if x > 0 {
        return 7
    }
    print(0)
    return
    print(1)
}
function ret5() {
    return 5
}
function fall(x) {
    x = x + 1
}
print(early(1))
early(-1)
ret5()
fall(1)
print(1)
)",
        "7\n0\n1\n");
}

TEST_CASE(interpreter_main_is_not_called_automatically) {
    EXPECT_OUTPUT(
        R"(function main() {
    print(1)
}
print(2)
)",
        "2\n");
}

TEST_CASE(interpreter_function_params_and_locals_are_isolated) {
    EXPECT_OUTPUT(
        R"(x = 10
function f(x) {
    x = x + 1
    y = x * 2
    return y
}
print(f(4), x, f(0))
)",
        "10 10 2\n");
}

TEST_CASE(interpreter_runaway_recursion_reports_runtime_error) {
    EXPECT_ERROR(
        R"(function f(n) {
    return f(n + 1)
}
print(f(0))
)",
        ErrorPhase::Runtime, 2, "call depth");
}

TEST_CASE(interpreter_function_without_return_value_strict_errors_in_expression) {
    EXPECT_STRICT_ERROR(
        R"(function f() {
    return
}
x = f()
)",
        4, "returned no value");

    EXPECT_STRICT_ERROR(
        R"(function f(x) {
    x = x + 1
}
print(f(1))
)",
        4, "returned no value");

    EXPECT_STRICT_ERROR(
        R"(function f() { return }
y = 1 + f()
)",
        2, "returned no value");
}

TEST_CASE(interpreter_shared_targets_enclosing_scope) {
    EXPECT_OUTPUT(
        R"(x = 1
i = 0
while i < 2 {
    shared x = i + 2
    i = i + 1
}
print(x)
if true {
    shared z := 7
    shared z = 8
    print(z)
}
function f() {
    shared local := 4
    if true {
        shared local = 5
    }
    print(local)
}
f()
function g(a) {
    shared a = a + 1
    print(a)
}
g(4)
)",
        "3\n8\n5\n5\n");
}

TEST_CASE(interpreter_shared_skips_block_local_shadow) {
    EXPECT_OUTPUT(
        R"(x = 0
if true {
    x := 10
    shared x = 5
    print(x)
}
print(x)
function f(p) {
    if true {
        p := 10
        shared p = 5
        print(p)
    }
    print(p)
}
f(1)
)",
        "10\n5\n10\n5\n");
}

TEST_CASE(interpreter_mixed_block_styles_runtime) {
    EXPECT_OUTPUT(
        R"(if true {
    x = 0
    while x < 3:
        x = x + 1
    print(x)
}
if true:
    y = 0
    if true {
        y = 5
    }
    print(y)
)",
        "3\n5\n");
}

TEST_CASE(interpreter_mixed_brace_and_colon_else_branches) {
    EXPECT_OUTPUT(
        R"(if false:
    print(1)
else {
    print(2)
}
if true {
    print(3)
} else:
    print(4)
if false {
    print(5)
} else:
    print(6)
if false:
    print(7)
else {
    print(8)
}
)",
        "2\n3\n6\n8\n");
}

TEST_CASE(interpreter_comments_semicolons_and_newline_continuation) {
    EXPECT_OUTPUT(
        R"(// header comment
x = 1 +
    2 * 3; y = 2;
print(x + y)
/* block
   comment */
arr = [1,
       2,
       3]
z = (arr[0] +
     arr[2])
print(z)
cond = 1 < 2 and
    3 > 2
print(cond)
w = true and
    false
print(w)
)",
        "9\n4\ntrue\nfalse\n");
}

TEST_CASE(interpreter_numeric_overflow_checks_int) {
    EXPECT_ERROR("print(9223372036854775807 + 1)\n", ErrorPhase::Runtime, 1, "overflow");
    EXPECT_ERROR("print(-9223372036854775807 - 2)\n", ErrorPhase::Runtime, 1, "overflow");
    EXPECT_ERROR("print(9223372036854775807 * 2)\n", ErrorPhase::Runtime, 1, "overflow");
    EXPECT_ERROR("x = -9223372036854775807 - 1\nprint(x - 1)\n", ErrorPhase::Runtime, 2,
                 "overflow");
    EXPECT_ERROR("x = -9223372036854775807 - 1\nprint(-x)\n", ErrorPhase::Runtime, 2,
                 "overflow");
    EXPECT_ERROR("x = -9223372036854775807 - 1\nprint(x * -1)\n", ErrorPhase::Runtime, 2,
                 "overflow");
}

TEST_CASE(interpreter_int_boundary_values) {
    EXPECT_OUTPUT(
        R"(print(9223372036854775807 - 1)
print(-9223372036854775807)
print(-9223372036854775807 - 1)
x = -9223372036854775807 - 1
print(x % -1)
print(-7 % -3)
)",
        "9223372036854775806\n-9223372036854775807\n-9223372036854775808\n0\n-1\n");
}

TEST_CASE(interpreter_runtime_division_and_modulo_by_zero) {
    EXPECT_ERROR_NO_GUARDS("print(1 / 0)\n", ErrorPhase::Runtime, 1, "division by zero");
    EXPECT_ERROR_NO_GUARDS("print(1.5 / 0.0)\n", ErrorPhase::Runtime, 1, "division by zero");
    EXPECT_ERROR_NO_GUARDS("print(1 % 0)\n", ErrorPhase::Runtime, 1, "modulo by zero");
    EXPECT_ERROR_NO_GUARDS("print(1.5 % 0)\n", ErrorPhase::Runtime, 1, "modulo by zero");
    EXPECT_ERROR_NO_GUARDS("x = 0\nprint(5 / x)\n", ErrorPhase::Runtime, 2, "division by zero");
    EXPECT_ERROR_NO_GUARDS("x = 0\nprint(5 % x)\n", ErrorPhase::Runtime, 2, "modulo by zero");
}

TEST_CASE(interpreter_unsigned_basic_semantics) {
    EXPECT_OUTPUT(
        R"(unsigned int u = 7
print(u, u + 2, u * 3, u - 7, u % 4, u / 2)
print(u < 8, u == 7, u == 7.0, 7 <= u, u > 8)
int i = 1
print(i + u, 7 % u)
)",
        "7 9 21 0 3 3.5\n"
        "true true true true false\n"
        "8 0\n");
}

TEST_CASE(interpreter_unsigned_full_range) {
    EXPECT_OUTPUT(
        R"(unsigned int u = 1
for i = 0; i < 63; i = i + 1 {
    u = u * 2
}
print(u)
u = (u - 1) * 2 + 1
print(u)
)",
        "9223372036854775808\n18446744073709551615\n");
}

TEST_CASE(interpreter_unsigned_overflow_and_underflow) {
    EXPECT_ERROR(
        R"(unsigned int u = 1
for i = 0; i < 64; i = i + 1 {
    u = u * 2
}
)",
        ErrorPhase::Runtime, 3, "overflow");

    EXPECT_ERROR(
        R"(unsigned int u = 1
for i = 0; i < 63; i = i + 1 {
    u = u * 2
}
u = (u - 1) * 2 + 1
print(u + 1)
)",
        ErrorPhase::Runtime, 6, "overflow");

    EXPECT_ERROR("unsigned int u = 1\nprint(u - 2)\n", ErrorPhase::Runtime, 2,
                 "overflow or underflow");
    EXPECT_ERROR("unsigned int u = 1\nprint(u * 18446744073709551615)\n", ErrorPhase::Syntax,
                 2, "int64");
}

TEST_CASE(interpreter_unsigned_conversion_errors) {
    EXPECT_ERROR("unsigned int u = -1\nprint(u)\n", ErrorPhase::Runtime, 1, "negative");
    EXPECT_ERROR("fixed unsigned int u = 1\nu = -1\n", ErrorPhase::Runtime, 2, "negative");

    EXPECT_ERROR(
        R"(unsigned int u = 1
for i = 0; i < 63; i = i + 1 {
    u = u * 2
}
fixed int k = 1
k = u
)",
        ErrorPhase::Runtime, 6, "outside the int range");

    EXPECT_STRICT_ERROR(
        R"(function id(x) {
    return x
}
fixed int k = 1
k = id(2.5)
)",
        5, "implicit conversion");

    EXPECT_ERROR(
        R"(function neg(a) {
    return -a
}
unsigned int u = 1
print(neg(u))
)",
        ErrorPhase::Runtime, 2, "negating");

    EXPECT_ERROR("unsigned int u = 5\nx = -1 + u\n", ErrorPhase::Runtime, 2,
                 "mixing negative number");
}

TEST_CASE(interpreter_fixed_and_non_fixed_typed_variables) {
    EXPECT_OUTPUT(
        R"(fixed int k = 1
unsigned int u = 3
k = u
print(k)
fixed unsigned int w = 5
w = 7
print(w)
fixed float f = 1.5
f = f + 2
print(f)
fixed bool b = true
b = false
print(b)
fixed array a = [1]
a = [2, 3]
print(a, len(a))
)",
        "3\n7\n3.5\nfalse\n[2, 3] 2\n");

    EXPECT_OUTPUT(
        R"(int d = 5
d = 2.5
print(d)
float f = 2.5
f = 1
print(f)
unsigned int u = 7
u = 2.5
print(u)
)",
        "2.5\n1\n2.5\n");
}

TEST_CASE(interpreter_dynamic_operator_errors_from_unknown_params) {
    EXPECT_ERROR(
        R"(function add(a, b) {
    return a + b
}
print(add(true, 1))
)",
        ErrorPhase::Runtime, 2, "numeric");

    EXPECT_ERROR(
        R"(function lt(a, b) {
    return a < b
}
print(lt(true, 1))
)",
        ErrorPhase::Runtime, 2, "ordered");

    EXPECT_ERROR(
        R"(function eq(a, b) {
    return a == b
}
print(eq([1], [1]))
)",
        ErrorPhase::Runtime, 2, "== or !=");

    EXPECT_ERROR(
        R"(function truth(a) {
    if a {
        return 1
    }
    return 0
}
print(truth([1]))
)",
        ErrorPhase::Runtime, 2, "array in condition");

    EXPECT_ERROR(
        R"(function both(a, b) {
    return a and b
}
print(both([1], true))
)",
        ErrorPhase::Runtime, 2, "array in condition");
}

TEST_CASE(interpreter_dynamic_len_and_iteration_errors) {
    EXPECT_ERROR(
        R"(function id(x) {
    return x
}
x = 1
y = id(2)
print(len(x))
)",
        ErrorPhase::Runtime, 6, "len");

    EXPECT_ERROR(
        R"(function f(a) {
    for v of a {
        print(v)
    }
}
f(5)
)",
        ErrorPhase::Runtime, 2, "for-of is only allowed on arrays");

    EXPECT_ERROR(
        R"(arr = [1]
for v of arr[0] + 1 {
    print(v)
}
)",
        ErrorPhase::Runtime, 2, "for-of is only allowed on arrays");

    EXPECT_ERROR(
        R"(function f(a) {
    foreach v in a {
        print(v)
    }
}
f(5)
)",
        ErrorPhase::Runtime, 2, "foreach (for-of) is only allowed on arrays");

    EXPECT_ERROR(
        R"(function f(a) {
    for v in a {
        print(v)
    }
}
f(5)
)",
        ErrorPhase::Runtime, 2, "for-in is only allowed on arrays or ranges");
}

TEST_CASE(interpreter_dynamic_range_endpoint_errors) {
    EXPECT_ERROR(
        R"(function f(a, b) {
    for i in a..b {
        print(i)
    }
}
f(0.5, 3)
)",
        ErrorPhase::Runtime, 2, "start bound");

    EXPECT_ERROR(
        R"(function f(a, b) {
    for i in a..b {
        print(i)
    }
}
f(0, 2.5)
)",
        ErrorPhase::Runtime, 2, "end bound");
}

TEST_CASE(interpreter_index_and_bounds_runtime_errors) {
    EXPECT_ERROR_NO_GUARDS("arr = [1, 2, 3]\nprint(arr[-1])\n", ErrorPhase::Runtime, 2,
                           "out of bounds");
    EXPECT_ERROR_NO_GUARDS("arr = [1, 2, 3]\nprint(arr[3])\n", ErrorPhase::Runtime, 2,
                           "out of bounds");
    EXPECT_ERROR(
        R"(function get(a, i) {
    return a[i]
}
arr = [1, 2]
print(get(5, 0))
)",
        ErrorPhase::Runtime, 2, "only allowed on arrays");

    EXPECT_ERROR(
        R"(function get(a, i) {
    return a[i]
}
arr = [1, 2]
print(get(arr, 1.5))
)",
        ErrorPhase::Runtime, 2, "array index must be int");

    EXPECT_ERROR_NO_GUARDS(
        R"(function get(a, i) {
    return a[i]
}
arr = [1, 2]
print(get(arr, -1))
)",
        ErrorPhase::Runtime, 2, "out of bounds");

    EXPECT_ERROR_NO_GUARDS(
        R"(function get(a, i) {
    return a[i]
}
arr = [1, 2]
print(get(arr, 2))
)",
        ErrorPhase::Runtime, 2, "out of bounds");
}

TEST_CASE(interpreter_goto_loops_and_blocks) {
    EXPECT_OUTPUT(
        R"(function run() {
    i = 0
label loop:
    if i >= 3 {
        goto done
    }
    print(i)
    i = i + 1
    goto loop
label done:
    print(99)
}
run()
)",
        "0\n1\n2\n99\n");

    EXPECT_OUTPUT(
        R"(function f() {
    x = 1
    if true {
        x = 2
        goto out
        x = 3
    }
label out:
    print(x)
}
f()
)",
        "2\n");

    EXPECT_OUTPUT(
        R"(function f() {
    goto inside
    print(1)
    if true {
label inside:
        print(42)
    }
    print(2)
}
f()
)",
        "42\n2\n");

    EXPECT_OUTPUT(
        R"(function f() {
    for i = 0; i < 5; i = i + 1 {
        if i == 2 {
            goto next
        }
        print(i)
label next:
    }
    print(99)
}
f()
)",
        "0\n1\n3\n4\n99\n");

    EXPECT_OUTPUT(
        R"(function f() {
    for i = 0; i < 10; i = i + 1 {
        if i == 2 {
            goto out
        }
        print(i)
    }
label out:
    print(77)
}
f()
)",
        "0\n1\n77\n");

    EXPECT_OUTPUT(
        R"(function one() {
label same:
    print(1)
    return 0
}
function two() {
label same:
    print(2)
    return 0
}
one()
two()
)",
        "1\n2\n");

    EXPECT_OUTPUT(
        R"(function f() {
    i = 0
label loop:
    x = i
    if i < 2 {
        i = i + 1
        goto loop
    }
    print(x, i)
}
f()
)",
        "2 2\n");
}

TEST_CASE(interpreter_pointer_read_write_and_lifetimes) {
    EXPECT_OUTPUT("x = 10\np = &x\nprint(*p)\n*p = 25\nprint(x, *p)\n",
                  "10\n25 25\n");
    EXPECT_OUTPUT("x = 3\nptr p = &x\n*p = *p + 4\nprint(x)\n", "7\n");
    EXPECT_OUTPUT("x = true\np = &x\n*p = false\nprint(x, *p)\n", "false false\n");
    EXPECT_OUTPUT("fixed int x = 1\np = &x\n*p = 2\nprint(x)\n", "2\n");
    EXPECT_OUTPUT(
        R"(function set(p) {
    *p = 9
}
x = 1
set(&x)
print(x)
)",
        "9\n");
    EXPECT_OUTPUT(
        R"(x = 1
function bump() {
    p = &x
    *p = *p + 4
}
bump()
print(x)
)",
        "5\n");
    EXPECT_OUTPUT(
        R"(function set(p) {
    *p = 9
    print(*p)
}
x = 1
set(&x)
print(x)
)",
        "9\n9\n");

    EXPECT_STRICT_ERROR("fixed int x = 1\np = &x\n*p = 2.5\n", 3, "implicit conversion");
    EXPECT_ERROR_NO_GUARDS(
        R"(function identity(v) {
    return v
}
p = identity(5)
print(*p)
)",
        ErrorPhase::Runtime, 5, "not a pointer");
    EXPECT_ERROR_NO_GUARDS(
        R"(function identity(v) {
    return v
}
p = identity(5)
*p = 7
)",
        ErrorPhase::Runtime, 5, "not a pointer");
    EXPECT_ERROR_NO_GUARDS(
        R"(function makePointer() {
    x = 5
    return &x
}
p = makePointer()
print(*p)
)",
        ErrorPhase::Runtime, 6, "dangling pointer");
    EXPECT_ERROR_NO_GUARDS(
        R"(p = 1
if true {
    x = 5
    p = &x
}
print(*p)
)",
        ErrorPhase::Runtime, 6, "dangling pointer");
    EXPECT_ERROR_NO_GUARDS(
        R"(p = 1
for i in 0..2 {
    p = &i
}
print(*p)
)",
        ErrorPhase::Runtime, 5, "dangling pointer");
    EXPECT_ERROR(
        R"(function addOne(p) {
    return p + 1
}
x = 1
addOne(&x)
)",
        ErrorPhase::Runtime, 2, "not allowed on pointer");
    EXPECT_ERROR(
        R"(function identity(v) {
    return v
}
x = identity([1, 2])
p = &x
)",
        ErrorPhase::Runtime, 5, "cannot take address of array");
    EXPECT_ERROR(
        R"(function identity(v) {
    return v
}
x = 1
y = identity(&x)
p = &y
)",
        ErrorPhase::Runtime, 6, "pointer-to-pointer");
}

TEST_CASE(interpreter_startpoint_and_cli_override) {
    EXPECT_OUTPUT(
        R"(print(1)
x = 5
startPoint = main
function helper() {
    print(2)
}
function main() {
    print(x)
    print(3)
}
print(4)
)",
        "5\n3\n");

    EXPECT_OUTPUT(
        R"(function f() {
    print(1)
}
f()
)",
        "1\n");

    {
        raha_test::RunOutcome r = raha_test::runSource(
            R"(startPoint = first
function first() {
    print(1)
}
function second() {
    print(2)
}
)",
            "second");
        raha_test::expectOutput(r, "2\n", __FILE__, __LINE__);
    }

    EXPECT_OUTPUT(
        R"(x = 5
startPoint = main
function main() {
    x = x + 1
    print(x)
}
)",
        "6\n");
}

TEST_CASE(interpreter_stage3_typed_parameters) {
    EXPECT_OUTPUT(
        R"(function add(int a, int b) {
    return a + b
}
print(add(2, 3))
)",
        "5\n");

    EXPECT_OUTPUT(
        R"(function show(unsigned int u, float f, bool b) {
    print(u, f, b)
}
show(2, 1.5, true)
)",
        "2 1.5 true\n");

    EXPECT_OUTPUT(
        R"(function first(array a, int i) {
    return a[i]
}
print(first([4, 5], 1))
)",
        "5\n");

    EXPECT_OUTPUT(
        R"(function read(ptr p) {
    return *p
}
x = 9
print(read(&x))
)",
        "9\n");

    EXPECT_OUTPUT(
        R"(function change(int x) {
    x = 1.5
    return x
}
print(change(1))
)",
        "1.5\n");

    EXPECT_OUTPUT(
        R"(function keep(fixed int x) {
    x = 2
    return x
}
print(keep(1))
)",
        "2\n");
}

TEST_CASE(interpreter_stage3_typed_parameter_runtime_checks) {
    EXPECT_STRICT_ERROR(
        R"(function id(v) {
    return v
}
function need(int x) {
    return x
}
print(need(id(1.5)))
)",
        7, "implicit conversion");

    EXPECT_ERROR(
        R"(function id(v) {
    return v
}
function need(unsigned int u) {
    return u
}
print(need(id(-1)))
)",
        ErrorPhase::Runtime, 7, "negative value");

    EXPECT_STRICT_ERROR(
        R"(function set(fixed int x, v) {
    x = v
    return x
}
print(set(1, 1.5))
)",
        2, "implicit conversion");

    EXPECT_ERROR(
        R"(function id(v) {
    return v
}
function first(array a) {
    return len(a)
}
print(first(id(5)))
)",
        ErrorPhase::Runtime, 7, "parameter 'a'");

    EXPECT_ERROR(
        R"(function id(v) {
    return v
}
function read(ptr p) {
    return *p
}
print(read(id(5)))
)",
        ErrorPhase::Runtime, 7, "parameter 'p'");
}

TEST_CASE(interpreter_stage12_print_buffering_parity) {
    std::ostringstream expected;
    for (int i = 0; i < 12000; ++i) {
        expected << i << ' ' << -i << " [1, -2, 3.5, true, false]\n";
    }
    raha_test::RunOutcome bulk = raha_test::runSource(
        R"(arr = [1, -2, 3.5, true, false]
i = 0
while i < 12000 {
    print(i, -i, arr)
    i = i + 1
}
)");
    raha_test::expectOutput(bulk, expected.str(), __FILE__, __LINE__);
    CHECK(bulk.output.size() > 64 * 1024);
}

TEST_CASE(interpreter_stage12_print_partial_output_on_error) {
    std::ostringstream expected;
    for (int i = 0; i < 1000; ++i) expected << i << "\n";
    expected << "10 20";
    const std::string source =
        "i = 0\n"
        "while i < 1000 {\n"
        "    print(i)\n"
        "    i = i + 1\n"
        "}\n"
        "print(10, 20, 1 / 0)\n";
    {
        raha_test::RunOutcome r = raha_test::runSource(source);
        raha_test::expectError(r, ErrorPhase::Guard, 6, "division guard failed", __FILE__,
                               __LINE__);
        CHECK_EQ(r.output, expected.str());
    }
    {
        raha_test::RunOutcome r = raha_test::runSourceNoGuards(source);
        raha_test::expectError(r, ErrorPhase::Runtime, 6, "division by zero", __FILE__,
                               __LINE__);
        CHECK_EQ(r.output, expected.str());
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "function boom() {\n"
            "    return 1 / 0\n"
            "}\n"
            "print(7, 8, boom())\n");
        raha_test::expectError(r, ErrorPhase::Guard, 2, "division guard failed", __FILE__,
                               __LINE__);
        CHECK_EQ(r.output, std::string("7 8"));
    }
    {
        raha_test::RunOutcome r = raha_test::runSourceNoGuards("print(1, 2 / 0)\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 1, "division by zero", __FILE__,
                               __LINE__);
        CHECK_EQ(r.output, std::string("1"));
    }
}

TEST_CASE(interpreter_stage12_slots_scopes_and_globals) {
    EXPECT_OUTPUT(
        R"(x = 1
g = 100
function bump(n) {
    g = g + n
    total = 0
    i = 0
    while i < 4 {
        total = total + i
        i = i + 1
    }
    if true {
        g = g + 1
        k := total + g
        print(k, x, g)
    }
    return total
}
print(bump(5))
print(g)
if true {
    x = 2
    local := x + 10
    print(x, local)
    if true {
        x = 3
        local := 99
        print(x, local)
    }
    print(x, local)
}
print(x)
)",
        "112 1 106\n"
        "6\n"
        "106\n"
        "2 12\n"
        "3 99\n"
        "3 12\n"
        "3\n");
}

TEST_CASE(interpreter_stage12_shared_declarations_and_recovery) {
    EXPECT_OUTPUT(
        R"(shared total = 2
print(total)
if true {
    total = 5
    print(total)
    total := 9
    print(total)
    if true {
        total = total + 1
        print(total)
    }
    print(total)
}
print(total)
function sharedInFunction() {
    shared count := 10
    if true {
        count = count + 5
    }
    return count
}
print(sharedInFunction())
print(sharedInFunction())
)",
        "2\n5\n9\n10\n10\n5\n15\n15\n");

    const std::string uninitialized =
        "shared pending\n"
        "if true {\n"
        "    print(pending)\n"
        "}\n"
        "pending = 7\n"
        "print(pending)\n";
    raha_test::RunOutcome recovered = raha_test::runSource(uninitialized);
    raha_test::expectOutputOnly(recovered, "0\n7\n", __FILE__, __LINE__);
    CHECK_CONTAINS(recovered.warnings, "shared variable 'pending' has no value");

    raha_test::RunOutcome strict = raha_test::runSourceStrict(uninitialized);
    raha_test::expectError(strict, ErrorPhase::Strict, 3,
                           "shared variable 'pending' has no value", __FILE__, __LINE__);
    CHECK_EQ(strict.output, std::string());
}

TEST_CASE(interpreter_stage12_slot_loop_variants) {
    EXPECT_OUTPUT(
        R"(i = 99
sum = 0
for i = 0; i < 4; i = i + 1 {
    sum = sum + i
}
print(i, sum)
j = 7
rsum = 0
for j in 2..5 {
    rsum = rsum + j
}
print(j, rsum)
arr = [10, 20]
v = 5
osum = 0
for v of arr {
    osum = osum + v
}
print(v, osum)
foreach w in arr {
    osum = osum + w
}
print(osum)
function loops() {
    i = 99
    sum = 0
    for i = 0; i < 4; i = i + 1 {
        sum = sum + i
    }
    print(i, sum)
    j = 7
    rsum = 0
    for j in 2..5 {
        rsum = rsum + j
    }
    print(j, rsum)
    arr = [10, 20]
    v = 5
    osum = 0
    for v of arr {
        osum = osum + v
    }
    print(v, osum)
    foreach w in arr {
        osum = osum + w
    }
    print(osum)
}
loops()
)",
        "99 6\n"
        "7 9\n"
        "5 30\n"
        "60\n"
        "99 6\n"
        "7 9\n"
        "5 30\n"
        "60\n");
}

TEST_CASE(interpreter_stage12_slots_with_goto_and_missing_cell_fallback) {
    EXPECT_OUTPUT(
        R"(function f() {
    total = 0
    i = 0
label loop:
    if i >= 3 {
        goto done
    }
    total = total + i
    i = i + 1
    goto loop
label done:
    return total
}
print(f())
function g() {
    x = 10
    if true {
        x = 20
        goto out
    }
    x = 30
label out:
    print(x)
}
g()
)",
        "3\n20\n");

    raha_test::RunOutcome skipped = raha_test::runSource(
        R"(function h() {
    goto skip
    y := 42
label skip:
    print(y)
}
h()
)");
    raha_test::expectOutputOnly(skipped, "0\n", __FILE__, __LINE__);
    CHECK_CONTAINS(skipped.warnings, "undefined variable 'y'");
}

TEST_CASE(interpreter_stage12_slots_params_recursion_and_pointers) {
    EXPECT_OUTPUT(
        R"(g = 10
function touch(int g, ptr p) {
    g = g + 1
    if true {
        *p = *p + g
        q = &g
        *q = *q + 5
    }
    return g
}
function fact(int n) {
    if n <= 1 {
        return 1
    }
    return n * fact(n - 1)
}
x = 1
print(touch(100, &x), x)
print(fact(6))
function bump() {
    g = g + 1
    if true {
        while g < 15 {
            g = g + 1
        }
    }
    return g
}
print(bump(), bump())
print(g)
)",
        "106 102\n"
        "720\n"
        "15 16\n"
        "16\n");
}

TEST_CASE(interpreter_stage12_slots_typed_autofree_and_shadowing) {
    raha_test::RunOutcome result = raha_test::runSource(
        R"(accessibleMemory = true
function scoped(int n) {
    autofree outer = alloc(32)
    total := 0
    if true {
        Handle inner = alloc(16)
        arr = [1, 2, 3]
        p := &n
        *p = *p + 1
        total = total + arr[1] + n
        free(inner)
    }
    free(outer)
    return total
}
n = 5
print(scoped(n), n)
x = 1
if true {
    x = 2
    if true {
        x = x + 3
        y := 10
        print(x, y)
    }
}
print(x)
)");
    raha_test::expectOutput(result, "8 5\n5 10\n5\n", __FILE__, __LINE__);
}

TEST_CASE(interpreter_stage12_slots_preserve_error_names) {
    raha_test::RunOutcome mismatch = raha_test::runSource(
        "fixed bool flag = true\n"
        "p = &flag\n"
        "*p = 2\n");
    raha_test::expectError(mismatch, ErrorPhase::Runtime, 3, "'flag'", __FILE__,
                           __LINE__);

    raha_test::RunOutcome fixed = raha_test::runSourceStrict(
        "fixed int keepName = 1\n"
        "p = &keepName\n"
        "*p = 2.5\n");
    raha_test::expectError(fixed, ErrorPhase::Strict, 3, "implicit conversion",
                           __FILE__, __LINE__);
}
