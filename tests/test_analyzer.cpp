#include "test_util.hpp"

using namespace raha;

TEST_CASE(analyzer_accepts_valid_combined_program) {
    EXPECT_OK(
        "arr = [1, 2, 3]\n"
        "n = len(arr)\n"
        "print(n, arr[0])\n"
        "if n > 0 and not (n == 0) {\n"
        "    for i in 0..n {\n"
        "        for v of arr {\n"
        "            print(i, v)\n"
        "        }\n"
        "    }\n"
        "}\n"
        "unsigned int u = 7\n"
        "fixed float f = 1.5\n"
        "f = 2.5\n"
        "x = 10\n"
        "if x > 0 {\n"
        "    x := 20\n"
        "    print(x)\n"
        "}\n"
        "print(x)\n"
        "function fact(k) {\n"
        "    if k <= 1 {\n"
        "        return 1\n"
        "    }\n"
        "    return k * fact(k - 1)\n"
        "}\n"
        "print(fact(5), u)\n");
}

TEST_CASE(analyzer_accepts_shared_and_typed_forms) {
    EXPECT_OK(
        "shared g = 1\n"
        "x = 2\n"
        "fixed int k = 5\n"
        "unsigned int u = 6\n"
        "k = u\n"
        "shared x = 3\n"
        "function f() {\n"
        "    shared local := 4\n"
        "    shared local = 5\n"
        "    if true {\n"
        "        shared local = 6\n"
        "    }\n"
        "    print(local)\n"
        "}\n"
        "f()\n");
}

TEST_CASE(analyzer_undefined_variable_and_use_before_declare) {
    EXPECT_ANALYZE_ERROR("print(x)\n", ErrorPhase::Analyze, 1, "not defined");
    EXPECT_ANALYZE_ERROR("print(x)\nx = 1\n", ErrorPhase::Analyze, 1, "not defined");
    EXPECT_ANALYZE_ERROR("if true {\n    y := 1\n}\nprint(y)\n", ErrorPhase::Analyze, 4,
                         "not defined");
}

TEST_CASE(analyzer_conditional_declaration_not_visible_after_if) {
    EXPECT_ANALYZE_ERROR("if true {\n    x := 1\n}\nprint(x)\n", ErrorPhase::Analyze, 4,
                         "not defined");
}

TEST_CASE(analyzer_redeclare_with_colon_eq_same_scope) {
    EXPECT_ERROR("x := 1\nx := 2\n", ErrorPhase::Analyze, 2, "redefinition");
    EXPECT_ERROR("x = 1\nx := 2\n", ErrorPhase::Analyze, 2, "redefinition");
    EXPECT_ERROR("if true {\n    y := 1\n    y := 2\n}\n", ErrorPhase::Analyze, 3,
                 "redefinition");
}

TEST_CASE(analyzer_plain_assignment_declares_or_updates) {
    EXPECT_OK("x = 1\nx = 2\nprint(x)\n");
    EXPECT_OK("x := 1\nx = 2\nprint(x)\n");
    EXPECT_OK("x = 1\nif true {\n    x = 2\n}\nprint(x)\n");
    EXPECT_OK("x = 1\nif true {\n    x := 2\n    print(x)\n}\nprint(x)\n");
}

TEST_CASE(analyzer_typed_decl_mismatch) {
    EXPECT_ANALYZE_ERROR("int x = 1.5\n", ErrorPhase::Analyze, 1, "type mismatch");
    EXPECT_ANALYZE_ERROR("float f = 1\n", ErrorPhase::Analyze, 1, "type mismatch");
    EXPECT_ERROR("bool b = 1\n", ErrorPhase::Analyze, 1, "type mismatch");
    EXPECT_ERROR("bool b = 0\n", ErrorPhase::Analyze, 1, "type mismatch");
    EXPECT_ERROR("array a = 1\n", ErrorPhase::Analyze, 1, "type mismatch");
    EXPECT_ERROR("int x = true\n", ErrorPhase::Analyze, 1, "type mismatch");
    EXPECT_ERROR("float f = true\n", ErrorPhase::Analyze, 1, "type mismatch");
    EXPECT_ANALYZE_ERROR("unsigned int u = 1.5\n", ErrorPhase::Analyze, 1, "type mismatch");
    EXPECT_ERROR("unsigned int u = false\n", ErrorPhase::Analyze, 1, "type mismatch");
    EXPECT_ERROR("array a = 1.5\n", ErrorPhase::Analyze, 1, "type mismatch");
    EXPECT_OK("unsigned int u = 5\nint i = u\n");
    EXPECT_OK("array a = [1, 2.5, true]\n");
}

TEST_CASE(analyzer_typed_decl_redeclare) {
    EXPECT_ERROR("int x = 1\nint x = 2\n", ErrorPhase::Analyze, 2, "redefinition");
    EXPECT_ERROR("x = 1\nint x = 2\n", ErrorPhase::Analyze, 2, "redefinition");
    EXPECT_ERROR("int x = 1\nx := 2\n", ErrorPhase::Analyze, 2, "redefinition");
}

TEST_CASE(analyzer_fixed_type_lock) {
    EXPECT_OK("fixed int k = 1\nk = 2\nk = -3\n");
    EXPECT_OK("unsigned int u = 4\nfixed int k = 1\nk = u\n");
    EXPECT_OK("fixed unsigned int u = 4\nu = 5\n");
    EXPECT_OK("fixed float f = 1.5\nf = 2.5\n");
    EXPECT_OK("fixed bool b = true\nb = false\n");
    EXPECT_OK("fixed array a = [1]\na = [2, 3]\n");

    EXPECT_ANALYZE_ERROR("fixed int k = 1\nk = 2.5\n", ErrorPhase::Analyze, 2, "type mismatch");
    EXPECT_ERROR("fixed int k = 1\nk = true\n", ErrorPhase::Analyze, 2, "type mismatch");
    EXPECT_ERROR("fixed int k = 1\nk = [1]\n", ErrorPhase::Analyze, 2, "type mismatch");
    EXPECT_ANALYZE_ERROR("fixed float f = 1.5\nf = 1\n", ErrorPhase::Analyze, 2, "type mismatch");
    EXPECT_ERROR("fixed bool b = true\nb = 1\n", ErrorPhase::Analyze, 2, "type mismatch");
    EXPECT_ERROR("fixed array a = [1]\na = 5\n", ErrorPhase::Analyze, 2, "type mismatch");
}

TEST_CASE(analyzer_fixed_through_shared_assignment) {
    EXPECT_ANALYZE_ERROR("fixed int k = 1\nif true {\n    shared k = 2.5\n}\n",
                         ErrorPhase::Analyze, 3, "type mismatch");
}

TEST_CASE(analyzer_shared_redeclare_and_function_target) {
    EXPECT_ERROR("x = 1\nif true {\n    shared x := 2\n}\n", ErrorPhase::Analyze, 3,
                 "redefinition");
    EXPECT_OK("if true {\n    shared z := 7\n    print(z)\n}\n");
    EXPECT_ANALYZE_ERROR("if true {\n    shared z := 7\n}\nprint(z)\n", ErrorPhase::Analyze, 4,
                         "not defined");
    EXPECT_OK("function f() {\n    shared v := 1\n    if true {\n        shared v = 2\n    }\n    print(v)\n}\nf()\n");
    EXPECT_ERROR("function f() {\n    shared v := 1\n    shared v := 2\n}\n",
                 ErrorPhase::Analyze, 3, "redefinition");
}

TEST_CASE(analyzer_functions_top_level_and_order) {
    EXPECT_ERROR("function outer() {\n    function inner() {\n        return 1\n    }\n}\n",
                 ErrorPhase::Analyze, 2, "top level");
    EXPECT_ERROR("if true {\n    function f() {\n        return 1\n    }\n}\n",
                 ErrorPhase::Analyze, 2, "top level");
    EXPECT_ERROR("function f() {\n    return 1\n}\nfunction f() {\n    return 2\n}\n",
                 ErrorPhase::Analyze, 4, "already defined");
    EXPECT_ERROR("function f(a, a) {\n    return a\n}\n", ErrorPhase::Analyze, 1,
                 "duplicate parameter");
}

TEST_CASE(analyzer_function_must_be_defined_before_call) {
    EXPECT_ERROR("print(f(1))\nfunction f(x) {\n    return x\n}\n", ErrorPhase::Analyze, 1,
                 "not defined");
    EXPECT_ERROR("function a() {\n    return b()\n}\nfunction b() {\n    return 1\n}\n",
                 ErrorPhase::Analyze, 2, "not defined");
    EXPECT_OK("function a() {\n    return 1\n}\nfunction b() {\n    return a()\n}\nprint(b())\n");
}

TEST_CASE(analyzer_function_call_checks) {
    EXPECT_ERROR("function f(a, b) {\n    return a + b\n}\nprint(f(1))\n",
                 ErrorPhase::Analyze, 4, "expects 2 arguments");
    EXPECT_ERROR("function f(a) {\n    return a\n}\nprint(f(1, 2))\n",
                 ErrorPhase::Analyze, 4, "expects 1 argument");
    EXPECT_ERROR("f = 1\nf()\n", ErrorPhase::Analyze, 2, "not a function");
    EXPECT_ERROR("function f() {\n    return 1\n}\nf = 2\n", ErrorPhase::Analyze, 4,
                 "cannot assign to function");
}

TEST_CASE(analyzer_first_class_functions_rejected) {
    EXPECT_ERROR("function f() {\n    return 1\n}\nprint(f)\n", ErrorPhase::Analyze, 4,
                 "first-class");
    EXPECT_ERROR("function f() {\n    return 1\n}\nx = f\n", ErrorPhase::Analyze, 4,
                 "first-class");
    EXPECT_ERROR("function f() {\n    return 1\n}\nprint(f + 1)\n", ErrorPhase::Analyze, 4,
                 "first-class");
}

TEST_CASE(analyzer_builtin_names_reserved) {
    EXPECT_ERROR("print = 1\n", ErrorPhase::Analyze, 1, "reserved");
    EXPECT_ERROR("len = 1\n", ErrorPhase::Analyze, 1, "reserved");
    EXPECT_ERROR("print := 1\n", ErrorPhase::Analyze, 1, "reserved");
    EXPECT_ERROR("int len = 1\n", ErrorPhase::Analyze, 1, "reserved");
    EXPECT_ERROR("function print() {\n    return 1\n}\n", ErrorPhase::Analyze, 1, "reserved");
    EXPECT_ERROR("function len() {\n    return 1\n}\n", ErrorPhase::Analyze, 1, "reserved");
    EXPECT_ERROR("function f(print) {\n    return 1\n}\n", ErrorPhase::Analyze, 1, "reserved");
    EXPECT_ERROR("for len = 0; len < 1; len = len + 1 {\n    print(len)\n}\n",
                 ErrorPhase::Analyze, 1, "reserved");
    EXPECT_ERROR("for print in 0..2 {\n    print(print)\n}\n", ErrorPhase::Analyze, 1,
                 "reserved");
    EXPECT_ERROR("for len of [1, 2] {\n    print(len)\n}\n", ErrorPhase::Analyze, 1,
                 "reserved");
}

TEST_CASE(analyzer_builtin_calls) {
    EXPECT_OK("print()\nprint(1, 2.5, true, [1, 2])\nlen([1, 2])\n");
    EXPECT_ERROR("len()\n", ErrorPhase::Analyze, 1, "len");
    EXPECT_ERROR("len([1], [2])\n", ErrorPhase::Analyze, 1, "len");
    EXPECT_ERROR("len(5)\n", ErrorPhase::Analyze, 1, "only allowed on arrays");
    EXPECT_ERROR("len(true)\n", ErrorPhase::Analyze, 1, "only allowed on arrays");
    EXPECT_ERROR("x = 1.5\nlen(x)\n", ErrorPhase::Analyze, 2, "only allowed on arrays");
}

TEST_CASE(analyzer_condition_rules) {
    EXPECT_OK("if true {\n    print(1)\n}\nif 1 {\n    print(2)\n}\nif 0.5 {\n    print(3)\n}\n");
    EXPECT_OK("while false {\n    print(1)\n}\n");
    EXPECT_ERROR("if [1] {\n    print(1)\n}\n", ErrorPhase::Analyze, 1, "condition");
    EXPECT_ERROR("while [1, 2] {\n    print(1)\n}\n", ErrorPhase::Analyze, 1, "condition");
    EXPECT_ERROR("for i = 0; [1]; i = i + 1 {\n    print(i)\n}\n",
                 ErrorPhase::Analyze, 1, "condition");
    EXPECT_ERROR("if not [1] {\n    print(1)\n}\n", ErrorPhase::Analyze, 1, "not");
}

TEST_CASE(analyzer_bool_arithmetic_and_ordering_rules) {
    EXPECT_OK("print(true == 1, false == 0, true != 0, 0 == false, true == true)\n");
    EXPECT_OK("print(true and 1, 0 or false, not 0, not true)\n");
    EXPECT_ERROR("x = true + 1\n", ErrorPhase::Analyze, 1, "numeric");
    EXPECT_ERROR("x = 1 + false\n", ErrorPhase::Analyze, 1, "numeric");
    EXPECT_ERROR("x = true * 2\n", ErrorPhase::Analyze, 1, "numeric");
    EXPECT_ERROR("x = true / 2\n", ErrorPhase::Analyze, 1, "numeric");
    EXPECT_ERROR("x = true % 2\n", ErrorPhase::Analyze, 1, "numeric");
    EXPECT_ERROR("x = -true\n", ErrorPhase::Analyze, 1, "numeric");
    EXPECT_ERROR("print(true < 1)\n", ErrorPhase::Analyze, 1, "ordered");
    EXPECT_ERROR("print(1 <= false)\n", ErrorPhase::Analyze, 1, "ordered");
    EXPECT_ERROR("print(true > false)\n", ErrorPhase::Analyze, 1, "ordered");
    EXPECT_ERROR("print([1] == [1])\n", ErrorPhase::Analyze, 1, "array");
    EXPECT_ERROR("print([1] != [1])\n", ErrorPhase::Analyze, 1, "array");
    EXPECT_ERROR("print([1] < [2])\n", ErrorPhase::Analyze, 1, "ordered");
    EXPECT_ERROR("print([1] and true)\n", ErrorPhase::Analyze, 1, "and");
    EXPECT_ERROR("print(true or [1])\n", ErrorPhase::Analyze, 1, "or");
    EXPECT_ERROR("print(not [1])\n", ErrorPhase::Analyze, 1, "not");
}

TEST_CASE(analyzer_unsigned_rules_static) {
    EXPECT_OK("unsigned int u = 7\nx = u + 2\nprint(x)\n");
    EXPECT_ERROR("unsigned int u = 7\nx = -u\n", ErrorPhase::Analyze, 2, "unsigned int");
    EXPECT_OK("function f(u) {\n    return u\n}\n");
    EXPECT_ERROR("unsigned int u2 = 1\nx = u2 * true\n", ErrorPhase::Analyze, 2,
                 "numeric");
    EXPECT_ERROR("unsigned int u2 = 1\nx = true < u2\n", ErrorPhase::Analyze, 2,
                 "ordered");
}

TEST_CASE(analyzer_index_checks) {
    EXPECT_OK("arr = [1, [2, 3]]\nprint(arr[0], arr[1][1], len(arr))\n");
    EXPECT_ERROR("x = 5\nprint(x[0])\n", ErrorPhase::Analyze, 2, "only allowed on arrays");
    EXPECT_ERROR("print(true[0])\n", ErrorPhase::Analyze, 1, "only allowed on arrays");
    EXPECT_ERROR("arr = [1, 2]\nprint(arr[1.5])\n", ErrorPhase::Analyze, 2,
                 "array index must be int");
    EXPECT_ERROR("arr = [1, 2]\nprint(arr[true])\n", ErrorPhase::Analyze, 2,
                 "array index must be int");
    EXPECT_ERROR("arr = [1, 2]\nx = arr[0] + true\n", ErrorPhase::Analyze, 2, "numeric");
}

TEST_CASE(analyzer_iteration_static_checks) {
    EXPECT_ERROR("for v of 5 {\n    print(v)\n}\n", ErrorPhase::Analyze, 1, "only allowed on arrays");
    EXPECT_ERROR("arr = [1]\nfor v of len(arr) {\n    print(v)\n}\n", ErrorPhase::Analyze,
                 2, "only allowed on arrays");
    EXPECT_ERROR("foreach v in 5 {\n    print(v)\n}\n", ErrorPhase::Analyze, 1,
                 "only allowed on arrays");
    EXPECT_ERROR("for i in 5 {\n    print(i)\n}\n", ErrorPhase::Analyze, 1, "for-in");
    EXPECT_ERROR("for i in 0.5..3 {\n    print(i)\n}\n", ErrorPhase::Analyze, 1,
                 "must be int");
    EXPECT_ERROR("for i in 0..true {\n    print(i)\n}\n", ErrorPhase::Analyze, 1,
                 "must be int");
    EXPECT_ERROR("for i in [1]..true {\n    print(i)\n}\n", ErrorPhase::Analyze, 1,
                 "must be int");
    EXPECT_OK("for i in -2..3 {\n    print(i)\n}\n");
    EXPECT_OK("unsigned int n = 3\nfor i in 0..n {\n    print(i)\n}\n");
    EXPECT_OK("for i in [1, 2] {\n    print(i)\n}\n");
    EXPECT_OK("for v of [1, 2] {\n    print(v)\n}\n");
    EXPECT_OK("foreach v in [1, 2] {\n    print(v)\n}\n");
}

TEST_CASE(analyzer_return_type_inference_for_typed_decls) {
    EXPECT_OK("float f = 4 / 2\n");
    EXPECT_ANALYZE_ERROR("int i = 4 / 2\n", ErrorPhase::Analyze, 1, "type mismatch");
    EXPECT_OK("int n = len([1, 2])\n");
    EXPECT_ANALYZE_ERROR("float f = len([1])\n", ErrorPhase::Analyze, 1, "type mismatch");
    EXPECT_OK("int r = print(1)\n");
    EXPECT_ANALYZE_ERROR("float r = print(1)\n", ErrorPhase::Analyze, 1, "type mismatch");
}

TEST_CASE(analyzer_function_names_and_shared_function_targets) {
    EXPECT_ERROR("x = 1\nfunction x() {\n    return 1\n}\n", ErrorPhase::Analyze, 2,
                 "already defined");
    EXPECT_ERROR("function f() {\n    return 1\n}\nf := 2\n", ErrorPhase::Analyze, 4,
                 "redefinition");
    EXPECT_ERROR("function f() {\n    return 1\n}\nshared f = 2\n", ErrorPhase::Analyze,
                 4, "cannot assign to function");
    EXPECT_ERROR("function f() {\n    return 1\n}\nshared f := 2\n", ErrorPhase::Analyze,
                 4, "function");
    EXPECT_ANALYZE_ERROR("function f() {\n    shared local := 1\n}\nf()\nprint(local)\n",
                         ErrorPhase::Analyze, 5, "not defined");
}

TEST_CASE(analyzer_return_rules) {
    EXPECT_ERROR("return 1\n", ErrorPhase::Analyze, 1, "inside a function");
    EXPECT_ERROR("return\n", ErrorPhase::Analyze, 1, "inside a function");
    EXPECT_OK("function f(x) {\n    if x > 0 {\n        return 1\n    }\n    return\n}\nf(1)\n");
    EXPECT_OK("function f() {\n    return [1, 2]\n}\n");

    EXPECT_OK("function f(x) {\n    if x > 0 {\n        return 1\n    }\n    return\n}\nprint(f(1))\n");
}

TEST_CASE(analyzer_loop_var_scope) {
    EXPECT_OK("i = 5\nfor i = 0; i < 3; i = i + 1 {\n    print(i)\n}\nprint(i)\n");
    EXPECT_OK("i = 5\nfor i in 0..3 {\n    print(i)\n}\nprint(i)\n");
    EXPECT_OK("i = 5\nfor i in [1, 2] {\n    print(i)\n}\nprint(i)\n");
    EXPECT_OK("v = 5\nfor v of [1, 2] {\n    print(v)\n}\nprint(v)\n");
    EXPECT_OK("v = 5\nforeach v in [1, 2] {\n    print(v)\n}\nprint(v)\n");
    EXPECT_ANALYZE_ERROR("for i in 0..3 {\n    print(i)\n}\nprint(i)\n", ErrorPhase::Analyze, 4,
                         "not defined");
    EXPECT_ANALYZE_ERROR("for v of [1] {\n    print(v)\n}\nprint(v)\n", ErrorPhase::Analyze, 4,
                         "not defined");
    EXPECT_ANALYZE_ERROR("for j = 0; j < 1; j = j + 1 {\n    print(j)\n}\nprint(j)\n",
                         ErrorPhase::Analyze, 4, "not defined");
}

TEST_CASE(analyzer_loop_variable_type_checks) {
    EXPECT_ERROR("for i = 0; i < 3; i = i + true {\n    print(i)\n}\n",
                 ErrorPhase::Analyze, 1, "numeric");
    EXPECT_ERROR("for i = 0; true < 1; i = i + 1 {\n    print(i)\n}\n",
                 ErrorPhase::Analyze, 1, "ordered");
    EXPECT_OK("for i = 0; i < 3; i = i + 1 {\n    x = i + 1\n}\n");
}

TEST_CASE(analyzer_goto_and_label_rules) {
    EXPECT_OK("function f() {\nlabel start:\n    goto start\n}\n");
    EXPECT_OK("function f() {\n    if true {\n        goto out\n    }\nlabel out:\n    return 1\n}\n");
    EXPECT_ERROR("label top:\n", ErrorPhase::Analyze, 1, "only allowed inside a function");
    EXPECT_ERROR("goto top\n", ErrorPhase::Analyze, 1, "only allowed inside a function");
    EXPECT_ERROR("function f() {\nlabel a:\nlabel a:\n}\n", ErrorPhase::Analyze, 3,
                 "duplicate label");
    EXPECT_ERROR("function f() {\n    if true {\n        while false {\nlabel a:\n        }\n    }\nlabel a:\n}\n",
                 ErrorPhase::Analyze, 7, "duplicate label");
    EXPECT_ERROR("function f() {\n    goto missing\n}\n", ErrorPhase::Analyze, 2,
                 "goto target label 'missing' is not defined");
    EXPECT_ERROR("function a() {\nlabel other:\n    return 1\n}\nfunction b() {\n    goto other\n}\n",
                 ErrorPhase::Analyze, 6, "not defined in function 'b'");
    EXPECT_OK("function a() {\nlabel same:\n    return 1\n}\nfunction b() {\nlabel same:\n    return 2\n}\nprint(a(), b())\n");
}

TEST_CASE(analyzer_startpoint_rules) {
    EXPECT_OK("startPoint = main\nfunction main() {\n    print(1)\n}\n");
    EXPECT_OK("function main() {\n    print(1)\n}\nstartPoint = main\n");
    EXPECT_ERROR("startPoint = missing\n", ErrorPhase::Analyze, 1,
                 "startPoint target 'missing' is not defined");
    EXPECT_ERROR("x = 1\nstartPoint = x\n", ErrorPhase::Analyze, 2, "not a function");
    EXPECT_ERROR("startPoint = main\nfunction main(x) {\n    print(x)\n}\n",
                 ErrorPhase::Analyze, 1, "parameterless function");
    EXPECT_ERROR("startPoint = a\nstartPoint = b\nfunction a() {\n}\nfunction b() {\n}\n",
                 ErrorPhase::Analyze, 2, "duplicate startPoint");
    EXPECT_ERROR("function f() {\n    startPoint = f\n}\n", ErrorPhase::Analyze, 2,
                 "only allowed at top level");
    EXPECT_ERROR("function f() {\n}\nif true {\n    startPoint = f\n}\n",
                 ErrorPhase::Analyze, 4, "only allowed at top level");
}

TEST_CASE(analyzer_pointer_rules) {
    EXPECT_OK("x = 10\np = &x\n*p = 20\ny = *p + 1\n");
    EXPECT_OK("x = 1.5\nptr p = &x\n*p = 2.5\n");
    EXPECT_OK("b = true\nfixed ptr p = &b\n");
    EXPECT_OK("function f() {\n    x = 5\n    return &x\n}\n");
    EXPECT_OK("function mutate(p) {\n    *p = 9\n}\nx = 1\nmutate(&x)\n");

    EXPECT_ERROR("x = 1\np = &x\nq = &p\n", ErrorPhase::Analyze, 3, "pointer-to-pointer");
    EXPECT_ERROR("x = 1\nptr ptr p = &x\n", ErrorPhase::Analyze, 2, "pointer-to-pointer");
    EXPECT_ERROR("x = 1\np = &x\nprint(**p)\n", ErrorPhase::Analyze, 3, "pointer-to-pointer");
    EXPECT_ERROR("arr = [1, 2]\np = &arr\n", ErrorPhase::Analyze, 2, "array");
    EXPECT_ERROR("arr = [1, 2]\np = &arr[0]\n", ErrorPhase::Analyze, 2, "local variable");
    EXPECT_ERROR("function f() {\n    return 1\n}\np = &f\n", ErrorPhase::Analyze, 4,
                 "address of function");
    EXPECT_ERROR("x = 1\nprint(&5)\n", ErrorPhase::Analyze, 2, "local variable");
    EXPECT_ERROR("x = 1\np = &x\nq = p + 1\n", ErrorPhase::Analyze, 3,
                 "not allowed on pointer");
    EXPECT_ERROR("x = 1\np = &x\nq = p == p\n", ErrorPhase::Analyze, 3,
                 "not allowed on pointer");
    EXPECT_ERROR("x = 1\np = &x\nif p {\n    print(1)\n}\n", ErrorPhase::Analyze, 3,
                 "condition");
    EXPECT_ERROR("x = 1\np = &x\nprint(-p)\n", ErrorPhase::Analyze, 3,
                 "not allowed on pointer");
    EXPECT_ERROR("x = 1\np = &x\nprint(not p)\n", ErrorPhase::Analyze, 3,
                 "not allowed on pointer");
    EXPECT_ERROR("x = 1\np = &x\nprint(p[0])\n", ErrorPhase::Analyze, 3,
                 "index access on pointer");
    EXPECT_ERROR("x = 1\nprint(*x)\n", ErrorPhase::Analyze, 2, "only allowed on pointer");
    EXPECT_ERROR("x = 1\nptr p = 5\n", ErrorPhase::Analyze, 2, "type mismatch");
    EXPECT_ERROR("x = 1\nint p = &x\n", ErrorPhase::Analyze, 2, "type mismatch");
    EXPECT_ERROR("x = 1\ny = 2\np = &x\n*p = &y\n", ErrorPhase::Analyze, 4,
                 "pointer-to-pointer");
    EXPECT_ERROR("x = 1\na = [1]\np = &x\n*p = a\n", ErrorPhase::Analyze, 4, "array");
}

TEST_CASE(analyzer_cli_start_validation) {
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "startPoint = first\nfunction first() {\n    print(1)\n}\nfunction second() {\n    print(2)\n}\n",
            "second");
        raha_test::expectOutput(r, "2\n", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource("function f() {\n}\n", "missing");
        raha_test::expectError(r, ErrorPhase::Analyze, 1, "--start target 'missing' is not defined",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r =
            raha_test::runSource("function f(x) {\n    return x\n}\n", "f");
        raha_test::expectError(r, ErrorPhase::Analyze, 1, "parameterless function",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r =
            raha_test::runSource("x = 1\nfunction f() {\n}\n", "x");
        raha_test::expectError(r, ErrorPhase::Analyze, 1, "not a function", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "startPoint = missing\nfunction f() {\n    print(1)\n}\n", "f");
        raha_test::expectError(r, ErrorPhase::Analyze, 1, "startPoint target 'missing' is not defined",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = raha_test::runSource(
            "startPoint = a\nstartPoint = b\nfunction a() {\n}\nfunction b() {\n}\n", "a");
        raha_test::expectError(r, ErrorPhase::Analyze, 2, "duplicate startPoint", __FILE__,
                               __LINE__);
    }
}

TEST_CASE(analyzer_stage3_typed_parameters) {
    EXPECT_OK(
        "function add(int a, int b) {\n"
        "    return a + b\n"
        "}\n"
        "print(add(2, 3))\n");
    EXPECT_OK(
        "function all(int a, unsigned int b, float c, bool d, array e, ptr f) {\n"
        "    return a\n"
        "}\n"
        "x = 1\n"
        "print(all(1, 2, 1.5, true, [1], &x))\n");
    EXPECT_OK(
        "function fixedParam(fixed int x) {\n"
        "    x = 2\n"
        "    return x\n"
        "}\n"
        "print(fixedParam(1))\n");
    {
        raha_test::RunOutcome r = raha_test::analyzeSource(
            "function id(v) {\n"
            "    return v\n"
            "}\n"
            "function need(int x) {\n"
            "    return x\n"
            "}\n"
            "print(need(id(1.5)))\n");
        CHECK(r.ok);
    }
    {
        raha_test::RunOutcome r = raha_test::analyzeSource(
            "function change(int x) {\n"
            "    x = 1.5\n"
            "    return x\n"
            "}\n"
            "print(change(1))\n");
        CHECK(r.ok);
    }

    EXPECT_ERROR(
        "function f(int x) {\n"
        "    return x\n"
        "}\n"
        "print(f(true))\n",
        ErrorPhase::Analyze, 4, "argument 1 for parameter 'x'");
    EXPECT_ANALYZE_ERROR(
        "function f(float x) {\n"
        "    return x\n"
        "}\n"
        "print(f(1))\n",
        ErrorPhase::Analyze, 4, "argument 1 for parameter 'x'");
    EXPECT_ANALYZE_ERROR(
        "function f(unsigned int x) {\n"
        "    return x\n"
        "}\n"
        "print(f(1.5))\n",
        ErrorPhase::Analyze, 4, "argument 1 for parameter 'x'");
    EXPECT_ERROR(
        "function f(bool x) {\n"
        "    return x\n"
        "}\n"
        "print(f(1))\n",
        ErrorPhase::Analyze, 4, "argument 1 for parameter 'x'");
    EXPECT_ERROR(
        "function f(array a) {\n"
        "    return len(a)\n"
        "}\n"
        "print(f(5))\n",
        ErrorPhase::Analyze, 4, "argument 1 for parameter 'a'");
    EXPECT_ERROR(
        "function f(ptr p) {\n"
        "    return *p\n"
        "}\n"
        "print(f(5))\n",
        ErrorPhase::Analyze, 4, "argument 1 for parameter 'p'");
    EXPECT_ANALYZE_ERROR(
        "function f(fixed int x) {\n"
        "    x = 1.5\n"
        "    return x\n"
        "}\n",
        ErrorPhase::Analyze, 2, "type mismatch");
    EXPECT_ERROR(
        "function f(ptr ptr p) {\n"
        "    return 1\n"
        "}\n",
        ErrorPhase::Analyze, 1, "pointer-to-pointer");
    EXPECT_ERROR(
        "function f(int x, float x) {\n"
        "    return x\n"
        "}\n",
        ErrorPhase::Analyze, 1, "duplicate parameter 'x'");
    EXPECT_ERROR(
        "startPoint = main\n"
        "function main(int x) {\n"
        "    return x\n"
        "}\n",
        ErrorPhase::Analyze, 1, "parameterless function");
}
