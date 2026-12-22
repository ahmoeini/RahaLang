#include "test_util.hpp"

#include <string>

using namespace raha;
using namespace raha_test;

namespace {

void expectSyntaxError(const std::string& source, int line, const std::string& substr,
                       const char* file, int fileLine) {
    RunOutcome r = runSource(source);
    if (r.ok) {
        reportFailure(file, fileLine, "expected a syntax error, but the program ran");
        return;
    }
    if (!r.hasError) {
        reportFailure(file, fileLine, "RahaError was not thrown");
        return;
    }
    if (r.phase != ErrorPhase::Syntax) {
        reportFailure(file, fileLine,
                      std::string("error phase must be syntax, but was ") + phaseName(r.phase));
    }
    if (line >= 0 && r.line != line) {
        reportFailure(file, fileLine,
                      "wrong line number: " + std::to_string(r.line) + " instead of " +
                          std::to_string(line));
    }
    if (r.message.find(substr) == std::string::npos) {
        reportFailure(file, fileLine,
                      "error message does not contain '" + substr + "': " + r.message);
    }
}

std::string parseOk(const std::string& source, const char* file, int fileLine) {
    try {
        return compileDump(source);
    } catch (const RahaError& e) {
        reportFailure(file, fileLine,
                      std::string("unexpected error during parse: [") + phaseName(e.phase()) +
                          "] line " + std::to_string(e.line()) + ": " + e.message());
        return {};
    }
}

}

#define EXPECT_PARSE_ERROR(src, line, substr) \
    expectSyntaxError((src), (line), (substr), __FILE__, __LINE__)

#define PARSE_OK(src) parseOk((src), __FILE__, __LINE__)

TEST_CASE(parser_simple_statements_and_semicolons) {
    std::string d = PARSE_OK("x = 1; y := 2\nz = x + y\n");
    CHECK_CONTAINS(d, "Program");
    CHECK_CONTAINS(d, "Assign \"=\" x");
    CHECK_CONTAINS(d, "Declare \":=\" y");
    CHECK_CONTAINS(d, "Binary \"+\"");
    CHECK_CONTAINS(d, "Var x");
    CHECK_CONTAINS(d, "Var y");
}

TEST_CASE(parser_brace_block_ignores_indentation) {
    std::string d = PARSE_OK("if true {\nx = 1\n        y = 2\n}\n");
    CHECK_CONTAINS(d, "If");
    CHECK_CONTAINS(d, "Block [brace]");
    CHECK_CONTAINS(d, "Assign \"=\" x");
    CHECK_CONTAINS(d, "Assign \"=\" y");
}

TEST_CASE(parser_colon_block_and_nested_indentation) {
    std::string d = PARSE_OK(
        "if x > 0:\n"
        "    y = 1\n"
        "    if y > 0:\n"
        "        z = 2\n"
        "w = 3\n");
    CHECK_CONTAINS(d, "Block [indent]");
    CHECK_CONTAINS(d, "If");
    CHECK_CONTAINS(d, "Assign \"=\" z");
    CHECK_CONTAINS(d, "Assign \"=\" w");
}

TEST_CASE(parser_mixed_styles_across_nested_blocks) {
    std::string d = PARSE_OK(
        "if true {\n"
        "    x = 0\n"
        "    while x < 3:\n"
        "        x = x + 1\n"
        "}\n"
        "if true:\n"
        "    y = 0\n"
        "    if true {\n"
        "        y = 5\n"
        "    }\n"
        "    print(y)\n");
    CHECK_CONTAINS(d, "While");
    CHECK_CONTAINS(d, "Block [indent]");
    CHECK_CONTAINS(d, "Block [brace]");
}

TEST_CASE(parser_if_else_and_parenthesized_condition) {
    std::string d = PARSE_OK(
        "x = 10\n"
        "if (x > 5 and x < 20) or x == 100 {\n"
        "    print(1)\n"
        "} else if x == 0 {\n"
        "    print(2)\n"
        "} else {\n"
        "    print(3)\n"
        "}\n");
    size_t first = d.find("If");
    size_t second = d.find("If", first + 1);
    CHECK(first != std::string::npos);
    CHECK(second != std::string::npos);
    CHECK_CONTAINS(d, "Binary \"or\"");
    CHECK_CONTAINS(d, "Binary \"and\"");
}

TEST_CASE(parser_colon_else_if_chain) {
    std::string d = PARSE_OK(
        "y = 3\n"
        "if y >= 10:\n"
        "    print(10)\n"
        "else if y > 0 and not (y > 5):\n"
        "    print(5)\n"
        "else:\n"
        "    print(0)\n");
    CHECK_CONTAINS(d, "Unary \"not\"");
    CHECK_CONTAINS(d, "Block [indent]");
    size_t first = d.find("If");
    size_t second = d.find("If", first + 1);
    CHECK(second != std::string::npos);
}

TEST_CASE(parser_loop_forms) {
    std::string d = PARSE_OK(
        "for i = 0; i < 10; i = i + 1 {\n"
        "    print(i)\n"
        "}\n"
        "for j in 0..10:\n"
        "    print(j)\n"
        "arr = [1, 2]\n"
        "for k in arr {\n"
        "    print(k)\n"
        "}\n"
        "for v of arr {\n"
        "    print(v)\n"
        "}\n"
        "foreach v in arr:\n"
        "    print(v)\n");
    CHECK_CONTAINS(d, "ForC i ; i");
    CHECK_CONTAINS(d, "ForIn [range] j");
    CHECK_CONTAINS(d, "ForIn [index] k");
    CHECK_CONTAINS(d, "ForOf v");
    CHECK_CONTAINS(d, "Foreach v");
}

TEST_CASE(parser_while_and_nested_for) {
    std::string d = PARSE_OK(
        "i = 0\n"
        "while i < 3:\n"
        "    for j = 0; j < 2; j = j + 1 {\n"
        "        print(i, j)\n"
        "    }\n"
        "    i = i + 1\n");
    CHECK_CONTAINS(d, "While");
    CHECK_CONTAINS(d, "ForC j ; j");
    CHECK_CONTAINS(d, "Call print");
}

TEST_CASE(parser_typed_declarations) {
    std::string d = PARSE_OK(
        "int a = 1\n"
        "unsigned int b = 2\n"
        "float c = 2.5\n"
        "bool d = true\n"
        "array e = [1, 2]\n"
        "fixed int f = 5\n"
        "fixed unsigned int g = 9\n"
        "fixed float h = 1.5\n"
        "fixed bool i = false\n"
        "fixed array xs = [1, [2, 3]]\n");
    CHECK_CONTAINS(d, "TypedDecl int a");
    CHECK_CONTAINS(d, "TypedDecl unsigned int b");
    CHECK_CONTAINS(d, "TypedDecl float c");
    CHECK_CONTAINS(d, "TypedDecl bool d");
    CHECK_CONTAINS(d, "TypedDecl array e");
    CHECK_CONTAINS(d, "TypedDecl [fixed] int f");
    CHECK_CONTAINS(d, "TypedDecl [fixed] unsigned int g");
    CHECK_CONTAINS(d, "TypedDecl [fixed] float h");
    CHECK_CONTAINS(d, "TypedDecl [fixed] bool i");
    CHECK_CONTAINS(d, "TypedDecl [fixed] array xs");
}

TEST_CASE(parser_shared_statements) {
    std::string d = PARSE_OK(
        "shared x = 1\n"
        "shared y := 2\n"
        "shared z\n"
        "if true {\n"
        "    shared x = 3\n"
        "}\n");
    CHECK_CONTAINS(d, "SharedAssign \"=\" x");
    CHECK_CONTAINS(d, "SharedDeclare \":=\" y");
    CHECK_CONTAINS(d, "SharedUninitialized z");
}

TEST_CASE(parser_shared_uninitialized_requires_end_of_statement) {
    EXPECT_PARSE_ERROR("shared x y\n", 1, "expected '=', ':=', or end of statement");
}

TEST_CASE(parser_function_forms) {
    std::string d = PARSE_OK(
        "function add(a, b) {\n"
        "    return a + b\n"
        "}\n"
        "function empty():\n"
        "    return\n");
    CHECK_CONTAINS(d, "Function add(a, b)");
    CHECK_CONTAINS(d, "Return");
    CHECK_CONTAINS(d, "Function empty()");
    CHECK_CONTAINS(d, "Block [indent]");
}

TEST_CASE(parser_precedence_and_unary) {
    std::string d = PARSE_OK(
        "a = 1 + 2 * 3\n"
        "b = -2 * 3\n"
        "c = not 1 == 2\n"
        "d = 1 < 2 and 3 > 2 or false\n"
        "e = 10 % 3 + 1\n");
    size_t plus = d.find("Binary \"+\"");
    size_t mul = d.find("Binary \"*\"");
    CHECK(plus != std::string::npos);
    CHECK(mul != std::string::npos);
    std::string firstLine = d.substr(d.find("Assign \"=\" a"));
    size_t aPlus = firstLine.find("Binary \"+\"");
    size_t aMul = firstLine.find("Binary \"*\"");
    CHECK(aPlus != std::string::npos);
    CHECK(aMul != std::string::npos);
    CHECK(aPlus < aMul);
    CHECK_CONTAINS(d, "Unary \"not\"");
    CHECK_CONTAINS(d, "Unary \"-\"");
    CHECK_CONTAINS(d, "Binary \"or\"");
    CHECK_CONTAINS(d, "Binary \"and\"");
}

TEST_CASE(parser_array_and_index_chains) {
    std::string d = PARSE_OK(
        "a = [1, [2, 3], 4.5, true]\n"
        "print(a[1][0])\n"
        "print([10, 20][1])\n"
        "e = []\n");
    CHECK_CONTAINS(d, "ArrayLit");
    CHECK_CONTAINS(d, "Index");
    CHECK_CONTAINS(d, "Call print");
}

TEST_CASE(parser_newlines_and_comments) {
    std::string d = PARSE_OK(
        "// comment\n"
        "x = 1 +\n"
        "    2 * 3 // trailing\n"
        "/* block\n"
        "   comment */\n"
        "y = (1 +\n"
        "     2)\n"
        "arr = [1,\n"
        "       2,\n"
        "       3]\n"
        "z = 1 < 2 and\n"
        "    3 > 2\n"
        "print(x, y, z)\n");
    CHECK_CONTAINS(d, "Assign \"=\" x");
    CHECK_CONTAINS(d, "Assign \"=\" y");
    CHECK_CONTAINS(d, "Assign \"=\" arr");
    CHECK_CONTAINS(d, "Assign \"=\" z");
    CHECK_CONTAINS(d, "Call print");
}

TEST_CASE(parser_syntax_mixing_colon_then_brace) {
    EXPECT_PARSE_ERROR("x = 5\nif x > 0: {\n    y = 1\n}\n", 2, "mixing block styles");
}

TEST_CASE(parser_syntax_colon_inside_brace_as_statement) {
    EXPECT_PARSE_ERROR("if true {\n    x = 1\n    : y = 2\n}\n", 3, "mixing block styles");
}

TEST_CASE(parser_syntax_closing_brace_inside_colon_block) {
    EXPECT_PARSE_ERROR("if true:\n    x = 1\n    }\n", 3, "mixing block styles");
}

TEST_CASE(parser_syntax_colon_block_requires_newline_and_indent) {
    EXPECT_PARSE_ERROR("if true: x = 1\n", 1, "newline");
    EXPECT_PARSE_ERROR("if true:\nx = 1\n", 2, "indented");
    EXPECT_PARSE_ERROR("if true:\n", 2, "empty");
}

TEST_CASE(parser_syntax_bad_indentation) {
    EXPECT_PARSE_ERROR("if true:\n    x = 1\n  y = 2\n", 3, "indentation");
    EXPECT_PARSE_ERROR("if true:\n    x = 1\n        y = 2\n", 3, "indentation");
    EXPECT_PARSE_ERROR("if true:\n    print(1)\n  else:\n    print(2)\n", 3,
                       "indentation");
}

TEST_CASE(parser_syntax_missing_block) {
    EXPECT_PARSE_ERROR("if true\n    x = 1\n", 1, "expected");
    EXPECT_PARSE_ERROR("while true\n", 1, "expected");
}

TEST_CASE(parser_syntax_brace_not_closed) {
    EXPECT_PARSE_ERROR("if true {\n    x = 1\n", -1, "unclosed");
    EXPECT_PARSE_ERROR("x = [1, 2\n", 2, "']'");
    EXPECT_PARSE_ERROR("print(1\n", 2, "')'");
}

TEST_CASE(parser_syntax_standalone_else_and_extra_brace) {
    EXPECT_PARSE_ERROR("else {\n    print(1)\n}\n", 1, "else");
    EXPECT_PARSE_ERROR("x = 1\n}\n", 2, "unexpected '}'");
}

TEST_CASE(parser_syntax_typed_declaration_rules) {
    EXPECT_PARSE_ERROR("int x := 5\n", 1, "not ':='");
    EXPECT_PARSE_ERROR("int x\n", 1, "initializer");
    EXPECT_PARSE_ERROR("fixed x = 5\n", 1, "fixed without an explicit type");
    EXPECT_PARSE_ERROR("fixed shared x = 5\n", 1, "typed");
    EXPECT_PARSE_ERROR("shared int x = 1\n", 1, "variable name");
    EXPECT_PARSE_ERROR("unsigned x = 1\n", 1, "unsigned int");
    EXPECT_PARSE_ERROR("int 5 = 1\n", 1, "variable name");
}

TEST_CASE(parser_syntax_unsupported_return_type_and_for) {
    EXPECT_PARSE_ERROR("function int f() {\n    return 1\n}\n", 1, "return type");
    EXPECT_PARSE_ERROR("function f() int {\n    return 1\n}\n", 1, "return type");
    EXPECT_PARSE_ERROR("function f(a, a2)\n", 1, "expected");
    EXPECT_PARSE_ERROR("for i 0; i < 3; i = i + 1 {\n}\n", 1, "for");
    EXPECT_PARSE_ERROR("for i = 0; i < 3; i + 1 {\n}\n", 1, "'='");
    EXPECT_PARSE_ERROR("foreach v arr {\n}\n", 1, "'in'");
}

TEST_CASE(parser_syntax_source_level_constructs) {
    EXPECT_PARSE_ERROR("x = \"hello\"\n", 1, "string");
    EXPECT_PARSE_ERROR("x = 'a'\n", 1, "char");
    EXPECT_PARSE_ERROR("p = a->b\n", 1, "'->'");
    EXPECT_PARSE_ERROR("struct S { int x = 1 }\n", 1, "struct");
    EXPECT_PARSE_ERROR("enum E { A }\n", 1, "enum");
    EXPECT_PARSE_ERROR("char c = 1\n", 1, "char");
    EXPECT_PARSE_ERROR("string s = 1\n", 1, "string");
    EXPECT_PARSE_ERROR("x = new int\n", 1, "new");
    EXPECT_PARSE_ERROR("delete x\n", 1, "delete");
    EXPECT_PARSE_ERROR("x = malloc(4)\n", 1, "malloc");
    EXPECT_PARSE_ERROR("#define X 1\n", 1, "macro");
    EXPECT_PARSE_ERROR("startFrom x\n", 1, "startFrom");
    EXPECT_PARSE_ERROR("startPoint(1)\n", 1, "after startPoint");
    EXPECT_PARSE_ERROR("startPoint = 3\n", 1, "function name after startPoint");
    EXPECT_PARSE_ERROR("label x\n", 1, "':' after label name");
    EXPECT_PARSE_ERROR("goto\n", 1, "label name after goto");
    EXPECT_PARSE_ERROR("*p := 5\n", 1, "not ':='");
}

TEST_CASE(parser_stage2_constructs_dump) {
    std::string d = PARSE_OK(
        "startPoint = main\n"
        "function main() {\n"
        "label loop:\n"
        "    p = &x\n"
        "    *p = 5 + *p\n"
        "    ptr q = &y\n"
        "    goto loop\n"
        "}\n");
    CHECK_CONTAINS(d, "StartPoint \"main\"");
    CHECK_CONTAINS(d, "Label \"loop\"");
    CHECK_CONTAINS(d, "Goto \"loop\"");
    CHECK_CONTAINS(d, "TypedDecl ptr q");
    CHECK_CONTAINS(d, "AddressOf");
    CHECK_CONTAINS(d, "Deref");
    CHECK_CONTAINS(d, "Assign \"=\"");
    CHECK_CONTAINS(d, "target:");

    std::string d2 = PARSE_OK("fixed ptr ptr pp = &x\n");
    CHECK_CONTAINS(d2, "TypedDecl [fixed] ptr ptr pp");

    EXPECT_PARSE_ERROR("ptr p := &x\n", 1, "not ':='");
    EXPECT_PARSE_ERROR("ptr p\n", 1, "initializer");
    EXPECT_PARSE_ERROR("ptr ptr\n", 1, "variable name");
    EXPECT_PARSE_ERROR("startPoint = \n", 1, "function name after startPoint");
    EXPECT_PARSE_ERROR("*p + 1\n", 1, "'=' after dereferenced pointer target");
}

TEST_CASE(parser_stage3_typed_parameters) {
    std::string d = PARSE_OK(
        "function typed(int n, unsigned int u, float f, bool b, array arr, ptr p) {\n"
        "    return n\n"
        "}\n");
    CHECK_CONTAINS(d, "Function typed(int n, unsigned int u, float f, bool b, array arr, ptr p)");

    std::string mixed = PARSE_OK(
        "function mixed(a, fixed int n, ptr ptr pp) {\n"
        "    return a\n"
        "}\n");
    CHECK_CONTAINS(mixed, "Function mixed(a, fixed int n, ptr ptr pp)");

    EXPECT_PARSE_ERROR("function f(fixed x) {\n    return x\n}\n", 1,
                       "fixed without an explicit type");
    EXPECT_PARSE_ERROR("function f(int) {\n}\n", 1, "parameter name after parameter type");
    EXPECT_PARSE_ERROR("function f(unsigned x) {\n}\n", 1, "unsigned int");
    EXPECT_PARSE_ERROR("function f(int x, ) {\n}\n", 1, "function parameter name");
}

TEST_CASE(parser_stage9_memory_constructs) {
    std::string d = PARSE_OK(
        "accessibleMemory = true;\n"
        "autofree h = alloc(16)\n"
        "Handle h2 = alloc(8)\n"
        "function take(Handle p) {\n"
        "    free(p)\n"
        "}\n");
    CHECK_CONTAINS(d, "AccessibleMemory true");
    CHECK_CONTAINS(d, "Autofree h");
    CHECK_CONTAINS(d, "TypedDecl Handle h2");
    CHECK_CONTAINS(d, "Function take(Handle p)");
    CHECK_CONTAINS(d, "Call free");

    std::string dFalse = PARSE_OK("accessibleMemory = false\n");
    CHECK_CONTAINS(dFalse, "AccessibleMemory false");

    EXPECT_PARSE_ERROR("accessibleMemory = 1\n", 1, "expected 'true' or 'false'");
    EXPECT_PARSE_ERROR("accessibleMemory true\n", 1, "'=' after accessibleMemory");
    EXPECT_PARSE_ERROR("autofree h := alloc(4)\n", 1, "not ':='");
    EXPECT_PARSE_ERROR("autofree h alloc(4)\n", 1, "alloc initializer");
    EXPECT_PARSE_ERROR("autofree = alloc(4)\n", 1, "variable name after autofree");
    EXPECT_PARSE_ERROR("Handle h\n", 1, "initializer");
    EXPECT_PARSE_ERROR("Handle h := alloc(4)\n", 1, "not ':='");
    EXPECT_PARSE_ERROR("function f(Handle) {\n}\n", 1, "parameter name");
}

TEST_CASE(parser_syntax_statement_shapes_and_literals) {
    EXPECT_PARSE_ERROR("x = 1 2\n", 1, "end of statement");
    EXPECT_PARSE_ERROR("x\n", 1, "after variable name");
    std::string callStmt = PARSE_OK("f(1)\n");
    CHECK_CONTAINS(callStmt, "ExprStmt");
    EXPECT_PARSE_ERROR("arr = [1, 2]\narr[0] = 5\n", 2, "after variable name");
    EXPECT_PARSE_ERROR("x = 9223372036854775808\n", 1, "int64");
    EXPECT_PARSE_ERROR("x = [1, 2,]\n", 1, "comma");
    EXPECT_PARSE_ERROR("x = 1..2\n", 1, "end of statement");
    EXPECT_PARSE_ERROR("x = 1 + \n", 2, "expression");
}
