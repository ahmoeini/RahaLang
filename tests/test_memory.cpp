#include "test_util.hpp"

#include <string>
#include <vector>

using namespace raha;

namespace {

raha_test::RunOutcome runMem(const std::string& source, bool cliAccessible = false,
                             bool guardsEnabled = true, bool strict = false,
                             bool gcEnabled = true, bool gcWarnOnly = false) {
    return raha_test::runSource(source, {}, guardsEnabled, strict, cliAccessible, gcEnabled,
                                gcWarnOnly);
}

raha_test::RunOutcome analyzeMem(const std::string& source, bool cliAccessible = false) {
    return raha_test::analyzeSource(source, cliAccessible);
}

Program parseProgram(const std::string& source) {
    Lexer lexer(source);
    std::vector<Token> tokens = lexer.tokenize();
    Parser parser(std::move(tokens));
    return parser.parseProgram();
}

}

TEST_CASE(memory_analyzer_accessible_memory_rules) {
    CHECK(analyzeMem("accessibleMemory = true\n").ok);
    CHECK(analyzeMem("accessibleMemory = true\nprint(1)\n").ok);
    CHECK(analyzeMem("accessibleMemory = false\nprint(1)\n").ok);
    CHECK(analyzeMem("print(1)\n").ok);
    CHECK(analyzeMem("h = alloc(8)\nfree(h)\nprint(1)\n", true).ok);
    CHECK(analyzeMem("accessibleMemory = false\nh = alloc(8)\nfree(h)\n", true).ok);
    CHECK(analyzeMem("accessibleMemory = true\nh = alloc(8)\nfree(h)\n").ok);

    {
        raha_test::RunOutcome r = analyzeMem("h = alloc(8)\nfree(h)\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 1,
                               "alloc/free require accessibleMemory = true", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem("free(1)\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 1,
                               "alloc/free require accessibleMemory = true", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem("accessibleMemory = false\nh = alloc(8)\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 2,
                               "alloc/free require accessibleMemory = true", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r =
            analyzeMem("accessibleMemory = true\naccessibleMemory = false\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 2,
                               "duplicate accessibleMemory declaration", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r =
            analyzeMem("function f() {\n    accessibleMemory = true\n}\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 2,
                               "accessibleMemory is only allowed at top level", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r =
            analyzeMem("if true {\n    accessibleMemory = true\n}\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 2,
                               "accessibleMemory is only allowed at top level", __FILE__,
                               __LINE__);
    }
}

TEST_CASE(memory_analyzer_autofree_rules) {
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "autofree a = alloc(4)\n"
            "function f() {\n"
            "    autofree b = alloc(8)\n"
            "    if true {\n"
            "        autofree c = alloc(12)\n"
            "        free(b)\n"
            "        free(c)\n"
            "    }\n"
            "}\n"
            "f()\n"
            "free(a)\n");
        CHECK(r.ok);
    }
    {
        raha_test::RunOutcome r = analyzeMem("accessibleMemory = true\nautofree a = alloc(4)\nfree(a)\n");
        CHECK(r.ok);
    }
    {
        raha_test::RunOutcome r = analyzeMem("autofree x = alloc(4)\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 1,
                               "autofree only valid with accessibleMemory = true", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r =
            analyzeMem("accessibleMemory = false\nautofree x = alloc(4)\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 2,
                               "autofree only valid with accessibleMemory = true", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem("accessibleMemory = true\nautofree x = 5\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 2,
                               "autofree requires alloc initialization", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r =
            analyzeMem("accessibleMemory = true\nautofree x = alloc(4) + 1\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 2,
                               "autofree requires alloc initialization", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r =
            analyzeMem("accessibleMemory = true\nx = 1\nautofree x = alloc(4)\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 3, "redefinition of variable 'x'",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\nautofree x = alloc(4)\nautofree x = alloc(8)\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 3, "redefinition of variable 'x'",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "if true {\n"
            "    autofree x = alloc(4)\n"
            "    autofree x = alloc(8)\n"
            "}\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 4, "redefinition of variable 'x'",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "if true {\n"
            "    autofree x = alloc(4)\n"
            "}\n"
            "free(x)\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 5, "not defined", __FILE__,
                               __LINE__);
    }
}

TEST_CASE(memory_analyzer_handle_isolation) {
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "Handle h = alloc(16)\n"
            "free(h)\n"
            "function take(Handle h) {\n"
            "    free(h)\n"
            "}\n"
            "take(alloc(8))\n");
        CHECK(r.ok);
    }
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "x = 1\n"
            "p = &x\n"
            "Handle h = p\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 4,
                               "cannot mix Handle and ptr values in declaration for 'h'",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "h = alloc(4)\n"
            "ptr p = h\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 3,
                               "cannot mix Handle and ptr values in declaration for 'p'",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "h = alloc(4)\n"
            "x = 1\n"
            "p = &x\n"
            "p = h\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 5,
                               "cannot mix Handle and ptr values in assignment to 'p'",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "h = alloc(4)\n"
            "x = 1\n"
            "p = &x\n"
            "h = p\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 5,
                               "cannot mix Handle and ptr values in assignment to 'h'",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "function take(Handle h) {\n"
            "    free(h)\n"
            "}\n"
            "x = 1\n"
            "p = &x\n"
            "take(p)\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 7,
                               "cannot mix Handle and ptr values in argument 1", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "function take(ptr p) {\n"
            "    return *p\n"
            "}\n"
            "h = alloc(4)\n"
            "take(h)\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 6,
                               "cannot mix Handle and ptr values in argument 1", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "h = alloc(4)\n"
            "print(*h)\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 3,
                               "dereference (*) is not allowed on Handle values", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "h = alloc(4)\n"
            "*h = 1\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 3,
                               "dereference (*) is not allowed on Handle values", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "x = 1\n"
            "p = &x\n"
            "h = alloc(4)\n"
            "*p = h\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 5,
                               "cannot assign a Handle through pointer dereference", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "h = alloc(4)\n"
            "p = &h\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 3,
                               "cannot take address of Handle variable 'h'", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "h = alloc(4)\n"
            "print(h[0])\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 3,
                               "index access on Handle values is not supported", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "h = alloc(4)\n"
            "print(-h)\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 3, "not allowed on Handle values",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "h = alloc(4)\n"
            "print(not h)\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 3, "not allowed on Handle values",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "h = alloc(4)\n"
            "k = h == h\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 3, "not allowed on Handle values",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "h = alloc(4)\n"
            "k = h + 1\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 3, "not allowed on Handle values",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "h = alloc(4)\n"
            "if h {\n"
            "    print(1)\n"
            "}\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 3, "must be Bool or numeric (got: handle)",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "x = 1\n"
            "p = &x\n"
            "free(5)\n"
            "free(p)\n");
        CHECK(r.ok);
    }
}

TEST_CASE(memory_analyzer_builtin_and_void_rules) {
    {
        raha_test::RunOutcome r = analyzeMem("accessibleMemory = true\nalloc = 1\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 2, "reserved", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem("accessibleMemory = true\nfree = 1\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 2, "reserved", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem("accessibleMemory = true\nfunction alloc() {\n}\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 2, "reserved", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r =
            analyzeMem("accessibleMemory = true\nfunction f(alloc) {\n}\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 2, "reserved", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem("accessibleMemory = true\nx = alloc()\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 2,
                               "built-in alloc expects 1 argument, but got 0", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem("accessibleMemory = true\nx = alloc(1, 2)\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 2,
                               "built-in alloc expects 1 argument, but got 2", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r =
            analyzeMem("accessibleMemory = true\nh = alloc(4)\nfree(h, h)\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 3,
                               "built-in free expects 1 argument, but got 2", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r =
            analyzeMem("accessibleMemory = true\nh = alloc(4)\nx = free(h)\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 3,
                               "does not return a value and cannot be used in an assignment",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r =
            analyzeMem("accessibleMemory = true\nh = alloc(4)\nprint(free(h))\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 3,
                               "does not return a value and cannot be printed", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "h = alloc(4)\n"
            "function f() {\n"
            "    return free(h)\n"
            "}\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 4,
                               "does not return a value and cannot be returned", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "h = alloc(4)\n"
            "function f(x) {\n"
            "    return x\n"
            "}\n"
            "f(free(h))\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 6,
                               "does not return a value and cannot be used as an argument",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r =
            analyzeMem("accessibleMemory = true\nh = alloc(4)\nk = alloc(free(h))\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 3,
                               "does not return a value and cannot be used as an alloc size",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r =
            analyzeMem("accessibleMemory = true\nh = alloc(4)\nfree(free(h))\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 3,
                               "does not return a value and cannot be freed", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "h = alloc(4)\n"
            "for i = free(h); i < 1; i = i + 1 {\n"
            "}\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 3,
                               "does not return a value and cannot be used as a for initializer",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = analyzeMem(
            "accessibleMemory = true\n"
            "h = alloc(4)\n"
            "for i = 0; i < 1; i = free(h) {\n"
            "}\n");
        raha_test::expectError(r, ErrorPhase::Analyze, 3,
                               "does not return a value and cannot be used as a for update",
                               __FILE__, __LINE__);
    }
}

TEST_CASE(memory_analysis_records_are_collected) {
    const std::string source =
        "accessibleMemory = true\n"
        "h = alloc(16)\n"
        "function f() {\n"
        "    autofree a = alloc(32)\n"
        "    free(a)\n"
        "}\n"
        "f()\n"
        "free(h)\n";
    Program program = parseProgram(source);
    Analyzer analyzer;
    analyzer.analyze(program, false, false);
    CHECK(analyzer.accessibleMemory());
    const std::vector<MemoryAnalysisRecord>& records = analyzer.memoryAnalysis();
    CHECK_EQ(records.size(), static_cast<std::size_t>(5));
    if (records.size() == 5) {
        CHECK(records[0].kind == MemoryAnalysisKind::Alloc);
        CHECK_EQ(records[0].functionName, std::string());
        CHECK_EQ(records[0].line, 2);
        CHECK_EQ(records[0].variable, std::string());
        CHECK_EQ(records[0].detail, std::string("alloc"));

        CHECK(records[1].kind == MemoryAnalysisKind::Autofree);
        CHECK_EQ(records[1].functionName, std::string("f"));
        CHECK_EQ(records[1].line, 4);
        CHECK_EQ(records[1].variable, std::string("a"));
        CHECK_EQ(records[1].detail, std::string("autofree"));

        CHECK(records[2].kind == MemoryAnalysisKind::Alloc);
        CHECK_EQ(records[2].functionName, std::string("f"));
        CHECK_EQ(records[2].line, 4);
        CHECK_EQ(records[2].variable, std::string());
        CHECK_EQ(records[2].detail, std::string("alloc"));

        CHECK(records[3].kind == MemoryAnalysisKind::Free);
        CHECK_EQ(records[3].functionName, std::string("f"));
        CHECK_EQ(records[3].line, 5);
        CHECK_EQ(records[3].detail, std::string("free"));

        CHECK(records[4].kind == MemoryAnalysisKind::Free);
        CHECK_EQ(records[4].functionName, std::string());
        CHECK_EQ(records[4].line, 8);
        CHECK_EQ(records[4].detail, std::string("free"));
    }

    Program cliProgram = parseProgram("h = alloc(4)\nfree(h)\n");
    Analyzer cliAnalyzer;
    cliAnalyzer.analyze(cliProgram, false, true);
    CHECK(cliAnalyzer.accessibleMemory());
    CHECK_EQ(cliAnalyzer.memoryAnalysis().size(), static_cast<std::size_t>(2));
}

TEST_CASE(memory_runtime_alloc_free_and_cleanup) {
    {
        raha_test::RunOutcome r = runMem(
            "Handle h = alloc(64)\nfree(h)\nk = alloc(16)\nfree(k)\nprint(1)\n", true);
        raha_test::expectOutputOnly(r, "1\n", __FILE__, __LINE__);
        CHECK_EQ(r.warnings, std::string());
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "function release(Handle h) {\n"
            "    free(h)\n"
            "}\n"
            "release(alloc(24))\n"
            "print(3)\n");
        raha_test::expectOutputOnly(r, "3\n", __FILE__, __LINE__);
        CHECK_EQ(r.warnings, std::string());
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "h = alloc(1024)\n"
            "autofree y = alloc(512)\n"
            "print(1)\n");
        raha_test::expectOutputOnly(r, "1\n", __FILE__, __LINE__);
        CHECK_EQ(r.warnings,
                 "[leak] line 2: allocated 1024 bytes (variable 'h'), never freed; freed by cleanup\n"
                 "[leak] line 3: autofree variable 'y' (512 bytes) was not freed; freed by cleanup\n");
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "a = alloc(8)\n"
            "b = alloc(16)\n"
            "free(a)\n");
        raha_test::expectOutputOnly(r, "", __FILE__, __LINE__);
        CHECK_EQ(r.warnings,
                 "[leak] line 3: allocated 16 bytes (variable 'b'), never freed; freed by cleanup\n");
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "h = alloc(8)\n"
            "h = alloc(16)\n"
            "free(h)\n");
        raha_test::expectOutputOnly(r, "", __FILE__, __LINE__);
        CHECK_EQ(r.warnings,
                 "[leak] line 2: allocated 8 bytes (variable 'h'), never freed; freed by cleanup\n");
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "autofree y = alloc(32)\n"
            "free(y)\n"
            "print(4)\n");
        raha_test::expectOutputOnly(r, "4\n", __FILE__, __LINE__);
        CHECK_EQ(r.warnings, std::string());
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "function f() {\n"
            "    autofree b = alloc(12)\n"
            "}\n"
            "f()\n");
        raha_test::expectOutputOnly(r, "", __FILE__, __LINE__);
        CHECK_EQ(r.warnings,
                 "[leak] line 3: autofree variable 'b' (12 bytes) was not freed; freed by cleanup\n");
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "alloc(8)\n"
            "print(1)\n");
        raha_test::expectOutputOnly(r, "1\n", __FILE__, __LINE__);
        CHECK_EQ(r.warnings,
                 "[leak] line 2: allocated 8 bytes (unnamed handle), never freed; freed by cleanup\n");
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "free(alloc(4))\n"
            "print(1)\n");
        raha_test::expectOutputOnly(r, "1\n", __FILE__, __LINE__);
        CHECK_EQ(r.warnings, std::string());
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "function id(v) {\n"
            "    return v\n"
            "}\n"
            "h = id(alloc(16))\n"
            "free(h)\n"
            "print(1)\n");
        raha_test::expectOutputOnly(r, "1\n", __FILE__, __LINE__);
        CHECK_EQ(r.warnings, std::string());
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "autofree top = alloc(20)\n"
            "function main() {\n"
            "    print(6)\n"
            "}\n"
            "startPoint = main\n");
        raha_test::expectOutputOnly(r, "6\n", __FILE__, __LINE__);
        CHECK_EQ(r.warnings,
                 "[leak] line 2: autofree variable 'top' (20 bytes) was not freed; freed by cleanup\n");
    }
    {
        raha_test::RunOutcome r = runMem("accessibleMemory = true\nprint(7)\n");
        raha_test::expectOutputOnly(r, "7\n", __FILE__, __LINE__);
        CHECK_EQ(r.warnings, std::string());
    }
}

TEST_CASE(memory_runtime_cleanup_modes_and_fatal_errors) {
    const std::string leakSource =
        "accessibleMemory = true\n"
        "h = alloc(64)\n"
        "print(2)\n";
    raha_test::RunOutcome normal = runMem(leakSource);
    raha_test::expectOutputOnly(normal, "2\n", __FILE__, __LINE__);
    CHECK_EQ(normal.warnings,
             "[leak] line 2: allocated 64 bytes (variable 'h'), never freed; freed by cleanup\n");

    {
        raha_test::RunOutcome r = runMem(leakSource, false, true, false, false, false);
        raha_test::expectOutputOnly(r, "2\n", __FILE__, __LINE__);
        CHECK_EQ(r.warnings, std::string());
    }
    {
        raha_test::RunOutcome r = runMem(leakSource, false, true, false, true, true);
        raha_test::expectOutputOnly(r, "2\n", __FILE__, __LINE__);
        CHECK_EQ(r.warnings, normal.warnings);
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "autofree y = alloc(12)\n");
        raha_test::expectOutputOnly(r, "", __FILE__, __LINE__);
        CHECK_CONTAINS(r.warnings, "autofree variable 'y'");
        raha_test::RunOutcome noGc = runMem(
            "accessibleMemory = true\n"
            "autofree y = alloc(12)\n",
            false, true, false, false, false);
        raha_test::expectOutputOnly(noGc, "", __FILE__, __LINE__);
        CHECK_EQ(noGc.warnings, std::string());
        raha_test::RunOutcome warnOnly = runMem(
            "accessibleMemory = true\n"
            "autofree y = alloc(12)\n",
            false, true, false, true, true);
        raha_test::expectOutputOnly(warnOnly, "", __FILE__, __LINE__);
        CHECK_EQ(warnOnly.warnings, r.warnings);
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "left = alloc(32)\n"
            "values = [1]\n"
            "index = 2\n"
            "print(values[index])\n");
        raha_test::expectError(r, ErrorPhase::Guard, 5, "array index guard", __FILE__,
                               __LINE__);
        CHECK_EQ(r.warnings, std::string());
        CHECK_EQ(r.output, std::string());
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "left = alloc(32)\n"
            "x = 1 / 0\n",
            false, false);
        raha_test::expectError(r, ErrorPhase::Runtime, 3, "division by zero", __FILE__,
                               __LINE__);
        CHECK_EQ(r.warnings, std::string());
        CHECK_EQ(r.output, std::string());
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "left = alloc(32)\n"
            "x = missing\n",
            false, true, true);
        raha_test::expectError(r, ErrorPhase::Strict, 3, "undefined variable", __FILE__,
                               __LINE__);
        CHECK_EQ(r.warnings, std::string());
        CHECK_EQ(r.output, std::string());
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "h = alloc(48)\n"
            "x = missing\n"
            "print(1)\n");
        raha_test::expectOutputOnly(r, "1\n", __FILE__, __LINE__);
        CHECK_CONTAINS(r.warnings, "[recover] line 3");
        CHECK_CONTAINS(r.warnings,
                       "[leak] line 2: allocated 48 bytes (variable 'h'), never freed; freed by cleanup\n");
    }
}

TEST_CASE(memory_runtime_invalid_free_is_always_a_guard) {
    const std::string doubleFree =
        "accessibleMemory = true\n"
        "left = alloc(8)\n"
        "h = alloc(4)\n"
        "free(h)\n"
        "free(h)\n"
        "print(1)\n";
    for (bool guards : {true, false}) {
        raha_test::RunOutcome r = runMem(doubleFree, false, guards);
        raha_test::expectError(r, ErrorPhase::Guard, 5,
                               "free guard failed at top level: double free of handle",
                               __FILE__, __LINE__);
        CHECK_EQ(r.warnings, std::string());
        CHECK_EQ(r.output, std::string());
    }
    for (bool guards : {true, false}) {
        raha_test::RunOutcome r =
            runMem("accessibleMemory = true\nfree(5)\n", false, guards);
        raha_test::expectError(r, ErrorPhase::Guard, 2,
                               "cannot free non-Handle value (got: int)", __FILE__, __LINE__);
    }
    for (bool guards : {true, false}) {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "x = 1\n"
            "p = &x\n"
            "free(p)\n",
            false, guards);
        raha_test::expectError(r, ErrorPhase::Guard, 4,
                               "cannot free non-Handle value (got: ptr)", __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "function release(Handle h) {\n"
            "    free(h)\n"
            "}\n"
            "h = alloc(8)\n"
            "free(h)\n"
            "release(h)\n");
        raha_test::expectError(r, ErrorPhase::Guard, 3,
                               "free guard failed in function 'release': double free of handle",
                               __FILE__, __LINE__);
        CHECK_EQ(r.warnings, std::string());
    }
}

TEST_CASE(memory_runtime_alloc_size_errors) {
    {
        raha_test::RunOutcome r = runMem("accessibleMemory = true\nh = alloc(0)\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 2,
                               "alloc size must be greater than 0 (got: 0)", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = runMem("accessibleMemory = true\nh = alloc(-5)\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 2,
                               "alloc size must be greater than 0 (got: -5)", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "unsigned int u = 0\n"
            "h = alloc(u)\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 3,
                               "alloc size must be greater than 0 (got: 0)", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = runMem("accessibleMemory = true\nh = alloc(1.5)\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 2,
                               "alloc size must be an integer (got: float)", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = runMem("accessibleMemory = true\nh = alloc(true)\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 2,
                               "alloc size must be an integer (got: bool)", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = runMem("accessibleMemory = true\nh = alloc([1, 2])\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 2,
                               "alloc size must be an integer (got: array)", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome r = runMem("accessibleMemory = true\nh = alloc(0)\n", false, false);
        raha_test::expectError(r, ErrorPhase::Runtime, 2,
                               "alloc size must be greater than 0 (got: 0)", __FILE__,
                               __LINE__);
    }
}

TEST_CASE(memory_runtime_handle_isolation_for_dynamic_values) {
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "function id(v) {\n"
            "    return v\n"
            "}\n"
            "h = alloc(8)\n"
            "print(*id(h))\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 6,
                               "dereference (*) is not allowed on Handle values", __FILE__,
                               __LINE__);
        CHECK_EQ(r.warnings, std::string());
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "function id(v) {\n"
            "    return v\n"
            "}\n"
            "x = 1\n"
            "p = &x\n"
            "*p = id(alloc(8))\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 7,
                               "cannot assign a Handle through pointer dereference", __FILE__,
                               __LINE__);
        CHECK_EQ(r.warnings, std::string());
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "function id(v) {\n"
            "    return v\n"
            "}\n"
            "h = id(alloc(8))\n"
            "p = &h\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 6,
                               "cannot take address of Handle variable 'h'", __FILE__,
                               __LINE__);
        CHECK_EQ(r.warnings, std::string());
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "function id(v) {\n"
            "    return v\n"
            "}\n"
            "h = id(alloc(8))\n"
            "print(h[0])\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 6,
                               "index access on Handle values is not supported", __FILE__,
                               __LINE__);
        CHECK_EQ(r.warnings, std::string());
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "function id(v) {\n"
            "    return v\n"
            "}\n"
            "h = id(alloc(8))\n"
            "print(-h)\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 6, "not allowed on Handle values",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "function id(v) {\n"
            "    return v\n"
            "}\n"
            "h = id(alloc(8))\n"
            "print(h + 1)\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 6, "not allowed on Handle values",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "function id(v) {\n"
            "    return v\n"
            "}\n"
            "h = id(alloc(8))\n"
            "if h {\n"
            "    print(1)\n"
            "}\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 6,
                               "handle value cannot be used in a condition/logical context",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "function id(v) {\n"
            "    return v\n"
            "}\n"
            "x = 1\n"
            "p = &x\n"
            "p = id(alloc(8))\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 7,
                               "cannot mix Handle and ptr values in assignment to 'p'",
                               __FILE__, __LINE__);
        CHECK_EQ(r.warnings, std::string());
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "function id(v) {\n"
            "    return v\n"
            "}\n"
            "h = alloc(8)\n"
            "x = 1\n"
            "p = &x\n"
            "h = id(p)\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 8,
                               "cannot mix Handle and ptr values in assignment to 'h'",
                               __FILE__, __LINE__);
        CHECK_EQ(r.warnings, std::string());
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "function id(v) {\n"
            "    return v\n"
            "}\n"
            "function take(Handle h) {\n"
            "    free(h)\n"
            "}\n"
            "take(id(5))\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 8,
                               "parameter 'h' has type Handle, but value has type int",
                               __FILE__, __LINE__);
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "function id(v) {\n"
            "    return v\n"
            "}\n"
            "function take(ptr p) {\n"
            "    return *p\n"
            "}\n"
            "take(id(alloc(8)))\n");
        raha_test::expectError(r, ErrorPhase::Runtime, 8,
                               "parameter 'p' has type ptr, but value has type handle",
                               __FILE__, __LINE__);
        CHECK_EQ(r.warnings, std::string());
    }
    {
        raha_test::RunOutcome r = runMem(
            "accessibleMemory = true\n"
            "function id(v) {\n"
            "    return v\n"
            "}\n"
            "h = id(alloc(16))\n"
            "free(h)\n"
            "print(1)\n");
        raha_test::expectOutputOnly(r, "1\n", __FILE__, __LINE__);
        CHECK_EQ(r.warnings, std::string());
    }
}

TEST_CASE(memory_risk_reports_alloc_free_and_autofree) {
    const std::string source =
        "accessibleMemory = true\n"
        "values = [10, 20, 30]\n"
        "h = alloc(64)\n"
        "free(h)\n"
        "autofree y = alloc(32)\n"
        "print(values[1])\n"
        "free(y)\n";
    {
        raha_test::RunOutcome risk = raha_test::riskSource(source);
        CHECK(risk.ok);
        CHECK_EQ(risk.output,
                 "top level:\n"
                 "  line 3: alloc(64) risk=3 (low)\n"
                 "  line 4: free(h) risk=4 (low)\n"
                 "  line 5: autofree y = alloc(32) risk=4 (low)\n"
                 "  line 6: values[1] risk=1 (low)\n"
                 "  line 7: free(y) risk=4 (low)\n");
        CHECK_EQ(risk.output, raha_test::riskSource(source).output);
    }
    {
        raha_test::RunOutcome run = runMem(source);
        raha_test::expectOutputOnly(run, "20\n", __FILE__, __LINE__);
        CHECK_EQ(run.warnings, std::string());
    }

    const std::string cliSource =
        "h = alloc(16)\n"
        "free(h)\n"
        "autofree a = alloc(8)\n"
        "free(a)\n"
        "print(5)\n";
    {
        raha_test::RunOutcome r = analyzeMem(cliSource, false);
        raha_test::expectError(r, ErrorPhase::Analyze, 1,
                               "alloc/free require accessibleMemory = true", __FILE__,
                               __LINE__);
    }
    {
        raha_test::RunOutcome risk = raha_test::riskSource(cliSource, true);
        CHECK(risk.ok);
        CHECK_EQ(risk.output,
                 "top level:\n"
                 "  line 1: alloc(16) risk=3 (low)\n"
                 "  line 2: free(h) risk=4 (low)\n"
                 "  line 3: autofree a = alloc(8) risk=4 (low)\n"
                 "  line 4: free(a) risk=4 (low)\n");
    }
    {
        raha_test::RunOutcome run = runMem(cliSource, true);
        raha_test::expectOutputOnly(run, "5\n", __FILE__, __LINE__);
        CHECK_EQ(run.warnings, std::string());
    }
}

TEST_CASE(memory_risk_alloc_constant_is_low_and_parameter_is_boundary_and_high) {
    {
        raha_test::RunOutcome risk = raha_test::riskSource(
            "function make() {\n"
            "    h = alloc(64)\n"
            "    free(h)\n"
            "}\n",
            true);
        CHECK(risk.ok);
        CHECK_EQ(risk.output,
                 "function make():\n"
                 "  line 2: alloc(64) risk=3 (low)\n"
                 "  line 3: free(h) risk=4 (low)\n");
    }
    {
        raha_test::RunOutcome risk = raha_test::riskSource(
            "function make(int n) {\n"
            "    return alloc(n)\n"
            "}\n",
            true);
        CHECK(risk.ok);
        CHECK_EQ(risk.output,
                 "function make(n):\n"
                 "  line 2: alloc(n) risk=7 (boundary)\n");
    }
    {
        raha_test::RunOutcome risk = raha_test::riskSource(
            "function loop(int n) {\n"
            "    i = 0\n"
            "    while i < 2 {\n"
            "        alloc(n)\n"
            "        i = i + 1\n"
            "    }\n"
            "}\n"
            "\n"
            "function deep(int n) {\n"
            "    while true {\n"
            "        while true {\n"
            "            alloc(n)\n"
            "        }\n"
            "    }\n"
            "}\n",
            true);
        CHECK(risk.ok);
        CHECK_EQ(risk.output,
                 "function loop(n):\n"
                 "  line 4: alloc(n) risk=8 (boundary)\n"
                 "function deep(n):\n"
                 "  line 12: alloc(n) risk=9 (high)\n");
    }
}

TEST_CASE(memory_risk_free_and_autofree_scoring) {
    {
        raha_test::RunOutcome risk = raha_test::riskSource(
            "function release(Handle h) {\n"
            "    free(h)\n"
            "}\n",
            true);
        CHECK(risk.ok);
        CHECK_EQ(risk.output,
                 "function release(h):\n"
                 "  line 2: free(h) risk=4 (low)\n");
    }
    {
        raha_test::RunOutcome risk = raha_test::riskSource(
            "function scoped() {\n"
            "    autofree a = alloc(64)\n"
            "}\n",
            true);
        CHECK(risk.ok);
        CHECK_EQ(risk.output,
                 "function scoped():\n"
                 "  line 2: autofree a = alloc(64) risk=4 (low)\n");
    }
    {
        raha_test::RunOutcome risk = raha_test::riskSource(
            "function scoped(int n) {\n"
            "    autofree a = alloc(n)\n"
            "    free(a)\n"
            "}\n",
            true);
        CHECK(risk.ok);
        CHECK_EQ(risk.output,
                 "function scoped(n):\n"
                 "  line 2: autofree a = alloc(n) risk=8 (boundary)\n"
                 "  line 3: free(a) risk=4 (low)\n");
    }
}

TEST_CASE(memory_risk_nn_preserves_healthy_output_and_fatal_guards) {
    {
        const std::string healthy =
            "accessibleMemory = true\n"
            "h = alloc(8)\n"
            "autofree y = alloc(16)\n"
            "free(h)\n"
            "free(y)\n"
            "print(7)\n";
        raha_test::RunOutcome first = runMem(healthy);
        raha_test::expectOutputOnly(first, "7\n", __FILE__, __LINE__);
        CHECK_EQ(first.warnings, std::string());
        raha_test::RunOutcome risk = raha_test::riskSource(healthy);
        CHECK(risk.ok);
        CHECK_CONTAINS(risk.output, "alloc(8) risk=3 (low)");
        CHECK_CONTAINS(risk.output, "free(h) risk=4 (low)");
        raha_test::RunOutcome second = runMem(healthy);
        raha_test::expectOutputOnly(second, "7\n", __FILE__, __LINE__);
        CHECK_EQ(first.output, second.output);
        CHECK_EQ(first.warnings, second.warnings);
    }
    {
        const std::string outOfBounds =
            "accessibleMemory = true\n"
            "values = [1]\n"
            "print(values[3])\n";
        raha_test::RunOutcome risk = raha_test::riskSource(outOfBounds);
        CHECK(risk.ok);
        CHECK_CONTAINS(risk.output, "values[3] risk=9 (high)");
        raha_test::RunOutcome run = runMem(outOfBounds);
        raha_test::expectError(run, ErrorPhase::Guard, 3, "array index guard",
                               __FILE__, __LINE__);
    }
    {
        const std::string doubleFree =
            "accessibleMemory = true\n"
            "h = alloc(4)\n"
            "free(h)\n"
            "free(h)\n";
        raha_test::RunOutcome risk = raha_test::riskSource(doubleFree);
        CHECK(risk.ok);
        CHECK_CONTAINS(risk.output, "alloc(4) risk=3 (low)");
        CHECK_CONTAINS(risk.output, "free(h) risk=4 (low)");
        raha_test::RunOutcome run = runMem(doubleFree);
        raha_test::expectError(run, ErrorPhase::Guard, 4, "double free of handle",
                               __FILE__, __LINE__);
        CHECK_EQ(run.warnings, std::string());
    }
}
