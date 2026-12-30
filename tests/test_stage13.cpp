#include "test_util.hpp"

#include "data_collector.hpp"
#include "platform.hpp"
#include "stdlib.hpp"

#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace raha;
using raha_test::TempDirectory;

namespace {

raha_test::RunOutcome runS(const std::string& source, bool guards = true,
                           bool sysAccess = true) {
    return raha_test::runSource(source, {}, guards, false, false, true, false, sysAccess);
}

std::string escapeRaha(const std::string& text) {
    std::string out;
    for (char c : text) {
        if (c == '\\') out += "\\\\";
        else if (c == '"') out += "\\\"";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else out.push_back(c);
    }
    return out;
}

struct CollectOutcome {
    raha_test::RunOutcome run;
    std::string data;
};

CollectOutcome collectS(const std::string& source, const std::string& dataPath,
                        bool guards = true, bool sysAccess = true) {
    CollectOutcome result;
    std::ostringstream out;
    std::ostringstream warnings;
    std::unique_ptr<DataCollector> collector;
    try {
        Lexer lexer(source);
        std::vector<Token> tokens = lexer.tokenize();
        Parser parser(std::move(tokens));
        Program program = parser.parseProgram();
        injectStdlib(program);
        Analyzer analyzer;
        analyzer.analyze(program, true, false, sysAccess);
        PreconditionAnalyzer preconditionAnalyzer;
        const std::vector<FunctionPreconditions> preconditions =
            preconditionAnalyzer.collect(program);
        RiskAnalysisOptions riskOptions;
        riskOptions.warnings = &warnings;
        RiskAnalyzer riskAnalyzer;
        const RiskAnalysisResult risk =
            riskAnalyzer.analyzeDetailed(program, preconditions, riskOptions);
        collector = std::make_unique<DataCollector>(risk.points);
        std::string openError;
        if (!collector->open(dataPath, openError)) {
            result.run.hasError = true;
            result.run.message = openError;
            return result;
        }
        InterpreterOptions options;
        options.guardsEnabled = guards;
        options.warnings = &warnings;
        options.preconditions = &preconditions;
        options.sysAccess = sysAccess;
        options.dataCollector = collector.get();
        Interpreter interpreter(out, options);
        interpreter.run(program);
        result.run.exitCode = interpreter.exitCode();
        result.run.ok = true;
    } catch (const RahaError& error) {
        result.run.hasError = true;
        result.run.phase = error.phase();
        result.run.line = error.line();
        result.run.col = error.col();
        result.run.message = error.message();
    }
    result.run.output = out.str();
    result.run.warnings = warnings.str();
    if (collector) collector->close();
    std::ifstream in(dataPath, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    result.data = ss.str();
    return result;
}

std::vector<std::string> splitLines(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) lines.push_back(line);
    return lines;
}

bool riskPointHasKind(const RiskAnalysisResult& result, RiskPointKind kind) {
    for (const auto& point : result.points) {
        if (point.kind == kind) return true;
    }
    return false;
}

const RiskPointRecord* findRiskPoint(const RiskAnalysisResult& result, RiskPointKind kind) {
    for (const auto& point : result.points) {
        if (point.kind == kind) return &point;
    }
    return nullptr;
}

std::string jsonEscape(const std::string& value) {
    std::string out;
    for (char c : value) {
        if (c == '\\') out += "\\\\";
        else if (c == '"') out += "\\\"";
        else out.push_back(c);
    }
    return out;
}

Program parsePlain(const std::string& source) {
    Lexer lexer(source);
    Parser parser(lexer.tokenize());
    return parser.parseProgram();
}

}  // namespace

TEST_CASE(stage13_strings_full_byte_values) {
    auto r = runS(
        "s = \"hello\"\n"
        "print(s, len(s), s[0], s[4])\n"
        "print(s + \" world\", s == \"hello\", s != \"x\", s < \"world\", s >= \"hello\")\n"
        "string t = \"abc\"\n"
        "t += \"def\"\n"
        "print(t, t[3], len(t))\n"
        "fixed string f = \"xy\"\n"
        "f += \"z\"\n"
        "print(f)\n"
        "arr = [\"a\", \"bc\"]\n"
        "print(arr[1], len(arr), len(arr[1]))\n"
        "function join(string a, string b) {\n"
        "    return a + b\n"
        "}\n"
        "print(join(\"r\", \"aha\"))\n"
        "print(\"\\n\\r\\t\\\"\\\\\\'\\x41\\x00\\xff\")\n");
    // Verify the raw trailing bytes include NUL and 0xFF after the newline print.
    std::string expected = "hello 5 h o\n"
                           "hello world true true true true\n"
                           "abcdef d 6\n"
                           "xyz\n"
                           "bc 2 2\n"
                           "raha\n"
                           "\n\r\t\"\\'A";
    expected.push_back('\0');
    expected.push_back(static_cast<char>(0xff));
    expected.push_back('\n');
    if (!r.ok) {
        ::raha_test::reportFailure(__FILE__, __LINE__,
                                   std::string("string program failed: ") + r.message);
    }
    if (r.output != expected) {
        ::raha_test::reportFailure(__FILE__, __LINE__, "raw byte string output mismatch");
    }
}

TEST_CASE(stage13_string_errors_and_escapes) {
    ::raha_test::expectError(runS("x = \"abc\"\nif x {\n    print(1)\n}\n"),
                             ErrorPhase::Analyze, 2, "condition", __FILE__, __LINE__);
    ::raha_test::expectError(runS("x = \"a\" + 1\n"), ErrorPhase::Analyze, 1,
                             "cannot mix strings", __FILE__, __LINE__);
    ::raha_test::expectError(runS("x = \"abc\"\nprint(x[true])\n"), ErrorPhase::Analyze, 2,
                             "array or string index must be int", __FILE__, __LINE__);
    ::raha_test::expectError(runS("x = \"abc\"\nprint(x[5])\n"), ErrorPhase::Guard, 2,
                             "index 5 out of bounds", __FILE__, __LINE__);
    ::raha_test::expectError(runS("x = \"abc\"\nprint(x[-1])\n"), ErrorPhase::Guard, 2,
                             "index -1 out of bounds", __FILE__, __LINE__);
    ::raha_test::expectError(runS("x = \"abc\"\nwhile x {\n    print(1)\n}\n"),
                             ErrorPhase::Analyze, 2, "condition", __FILE__, __LINE__);
    ::raha_test::expectError(runS("x = \"a\\q\"\n"), ErrorPhase::Syntax, 1, "escape",
                             __FILE__, __LINE__);
    ::raha_test::expectError(runS("x = \"a\\x4\"\n"), ErrorPhase::Syntax, 1, "\\x escape",
                             __FILE__, __LINE__);
    ::raha_test::expectError(runS("x = \"unclosed\n"), ErrorPhase::Syntax, 1,
                             "unclosed string", __FILE__, __LINE__);
    ::raha_test::expectError(runS("string s = 1\n"), ErrorPhase::Analyze, 1,
                             "type mismatch", __FILE__, __LINE__);
    ::raha_test::expectError(runS("print(\"a\" < 2)\n"), ErrorPhase::Analyze, 1,
                             "string", __FILE__, __LINE__);
}

TEST_CASE(stage13_len_and_stdlib_user_shadowing) {
    auto lenShadow = runS(
        "function len(x) {\n"
        "    return 42\n"
        "}\n"
        "print(len(\"abc\"), len([1, 2, 3]))\n");
    ::raha_test::expectOutput(lenShadow, "42 42\n", __FILE__, __LINE__);

    auto varLen = runS("len = 7\nprint(len)\n");
    ::raha_test::expectOutput(varLen, "7\n", __FILE__, __LINE__);

    TempDirectory dir("stage13_shadow");
    std::string p = escapeRaha(dir.file("shadow.txt"));
    // A user-defined len returning 0 would break trusted read_file if stdlib used
    // the user's function instead of the built-in len.
    auto r = runS(
        "function len(x) {\n"
        "    return 0\n"
        "}\n"
        "function sys_open(a, b) {\n"
        "    return -1\n"
        "}\n"
        "function sys_read(a, b) {\n"
        "    return \"hijacked\"\n"
        "}\n"
        "function sys_close(a) {\n"
        "    return -1\n"
        "}\n"
        "print(sys_open(\"x\", \"r\"))\n"
        "print(write_file(\"" + p + "\", \"payload\"))\n"
        "print(read_file(\"" + p + "\"))\n");
    ::raha_test::expectOutput(r, "-1\ntrue\npayload\n", __FILE__, __LINE__);

    auto userRead = runS(
        "function read_file(path) {\n"
        "    return \"user\"\n"
        "}\n"
        "print(read_file(\"ignored\"))\n");
    ::raha_test::expectOutput(userRead, "user\n", __FILE__, __LINE__);
}

TEST_CASE(stage13_sys_builtins_healthy) {
    TempDirectory dir("stage13_sys");
    std::string p = escapeRaha(dir.file("data.txt"));
    auto r = runS(
        "p = \"" + p + "\"\n"
        "print(file_exists(p), file_size(p))\n"
        "h = sys_open(p, \"w\")\n"
        "print(h >= 0, sys_write(h, \"ab\\x00cd\"))\n"
        "print(sys_close(h))\n"
        "print(file_exists(p), file_size(p))\n"
        "h2 = sys_open(p, \"a\")\n"
        "print(sys_write(h2, \"!\"), sys_close(h2))\n"
        "h3 = sys_open(p, \"r\")\n"
        "a = sys_read(h3, 2)\n"
        "b = sys_read(h3, 100)\n"
        "c = sys_read(h3, 10)\n"
        "print(len(a), len(b), len(c))\n"
        "print(a == \"ab\", b == \"\\x00cd!\", c == \"\")\n"
        "sys_close(h3)\n"
        "print(sys_get_env(\"RAHA_STAGE13_MISSING_VAR\"))\n"
        "print(sys_set_env(\"RAHA_STAGE13_VAR\", \"value\"))\n"
        "print(sys_get_env(\"RAHA_STAGE13_VAR\") == \"value\")\n"
        "print(sys_sleep(1), sys_time() > 0)\n"
        "print(run_command(\"cmd /C exit 0\"))\n"
        "ph = start_process(\"cmd /C exit 5\")\n"
        "print(ph > 0, wait_process(ph))\n");
    ::raha_test::expectOutput(r,
                              "false -1\n"
                              "true 5\n"
                              "0\n"
                              "true 5\n"
                              "1 0\n"
                              "2 4 0\n"
                              "true true true\n"
                              "\n"
                              "0\n"
                              "true\n"
                              "0 true\n"
                              "0\n"
                              "true 5\n",
                              __FILE__, __LINE__);
}

TEST_CASE(stage13_sys_guards_and_no_guards_sentinels) {
    TempDirectory dir("stage13_guard");
    std::string p = escapeRaha(dir.file("g.txt"));
    struct Case {
        std::string src;
        std::string guardNeedle;
        std::string noGuardOutput;
    };
    std::vector<Case> cases = {
        {"print(sys_open(\"\", \"r\"))\n", "invalid path", "-1\n"},
        {"print(sys_open(\"a\\0b\", \"r\"))\n", "invalid path", "-1\n"},
        {"print(sys_open(\"" + p + "\", \"z\"))\n", "invalid mode", "-1\n"},
        {"print(sys_read(99, 1))\n", "invalid or unknown file handle", "\n"},
        {"print(sys_write(99, \"x\"))\n", "invalid or unknown file handle", "-1\n"},
        {"print(sys_close(99))\n", "invalid or unknown file handle", "-1\n"},
        {"h = sys_open(\"" + p + "\", \"w\")\nprint(sys_read(h, -1))\n",
         "read size must be between", "\n"},
        {"h = sys_open(\"" + p + "\", \"w\")\nprint(sys_read(h, 67108865))\n",
         "read size must be between", "\n"},
        {"print(sys_file_exists(\"a\\0b\"))\n", "invalid path", "false\n"},
        {"print(sys_file_size(\"\"))\n", "invalid path", "-1\n"},
        {"print(sys_mkdir(\"\"))\n", "invalid path", "-1\n"},
        {"print(sys_remove(\"a\\0b\"))\n", "invalid path", "-1\n"},
        {"print(sys_wait(99))\n", "invalid or unknown process handle", "-1\n"},
        {"print(sys_sleep(-1))\n", "sleep duration must be between", "-1\n"},
        {"print(sys_get_env(\"A=B\"))\n", "invalid environment variable name", "\n"},
        {"print(sys_set_env(\"\", \"v\"))\n", "invalid environment variable name", "-1\n"},
        {"print(sys_exec(\"echo hi\\0tail\"))\n", "invalid command", "-1\n"},
        {"print(run_command(\"rm -rf /\"))\n", "dangerous command", "-1\n"},
        {"print(sys_spawn(\"shutdown /s\"))\n", "dangerous command", "-1\n"},
    };
    for (const auto& c : cases) {
        auto guarded = runS(c.src);
        ::raha_test::expectError(guarded, ErrorPhase::Guard, -1, "guard failed", __FILE__,
                                 __LINE__);
        CHECK_CONTAINS(guarded.message, c.guardNeedle);
        auto unguarded = runS(c.src, false);
        ::raha_test::expectOutput(unguarded, c.noGuardOutput, __FILE__, __LINE__);
    }
    // Non-guard sentinel failures: missing files and EOF.
    auto missing = runS(
        "p = \"" + escapeRaha(dir.file("missing.txt")) + "\"\n"
        "print(sys_open(p, \"r\"), sys_file_size(p), sys_file_exists(p))\n"
        "print(read_file(p))\n"
        "print(sys_close(sys_open(p, \"r\")))\n");
    // sys_close(-1) is a guard because the handle is unknown.
    ::raha_test::expectError(missing, ErrorPhase::Guard, 4,
                             "invalid or unknown file handle", __FILE__, __LINE__);
    auto missing2 = runS(
        "p = \"" + escapeRaha(dir.file("missing.txt")) + "\"\n"
        "print(sys_open(p, \"r\"), sys_file_size(p), sys_file_exists(p))\n"
        "print(read_file(p))\n");
    ::raha_test::expectOutput(missing2, "-1 -1 false\n\n", __FILE__, __LINE__);
}

TEST_CASE(stage13_sys_exit_flushes_and_sets_code) {
    auto r = runS(
        "print(\"before\")\n"
        "sys_exit(7)\n"
        "print(\"after\")\n");
    ::raha_test::expectOutput(r, "before\n", __FILE__, __LINE__);
    CHECK_EQ(r.exitCode, 7);
    auto zero = runS("sys_exit(0)\n");
    CHECK(zero.ok);
    CHECK_EQ(zero.exitCode, 0);
    auto neg = runS("sys_exit(-3)\n");
    CHECK(neg.ok);
    CHECK_EQ(neg.exitCode, -3);
    // sys_exit still runs leak cleanup.
    auto leak = raha_test::runSource(
        "accessibleMemory = true\n"
        "h = alloc(8)\n"
        "sys_exit(4)\n",
        {}, true, false, true, true, false, true);
    CHECK(leak.ok);
    CHECK_EQ(leak.exitCode, 4);
    CHECK_CONTAINS(leak.warnings, "[leak]");
}

TEST_CASE(stage13_sys_access_gating) {
    auto denied = runS("print(sys_time())\n", true, false);
    ::raha_test::expectError(denied, ErrorPhase::Analyze, 1, "sysAccess = true or --sys-access",
                             __FILE__, __LINE__);
    auto cliAllowed = runS("print(sys_time() > 0)\n", true, true);
    ::raha_test::expectOutput(cliAllowed, "true\n", __FILE__, __LINE__);
    auto sourceAllowed = runS("sysAccess = true\nprint(sys_time() > 0)\n", true, false);
    ::raha_test::expectOutput(sourceAllowed, "true\n", __FILE__, __LINE__);
    auto sourceFalse = runS("sysAccess = false\nprint(sys_time() > 0)\n", true, true);
    ::raha_test::expectOutput(sourceFalse, "true\n", __FILE__, __LINE__);
    auto sourceFalseDenied = runS("sysAccess = false\nprint(sys_time())\n", true, false);
    ::raha_test::expectError(sourceFalseDenied, ErrorPhase::Analyze, 2,
                             "sysAccess = true or --sys-access", __FILE__, __LINE__);
    // User-defined sys_* takes precedence in user code without sys access.
    auto userSys = runS("function sys_time() {\n    return 9\n}\nprint(sys_time())\n", true,
                        false);
    ::raha_test::expectOutput(userSys, "9\n", __FILE__, __LINE__);
    // Interpreter enforces gating even when analysis is bypassed.
    bool sawRuntimeError = false;
    try {
        Lexer lexer("print(sys_time())\n");
        Parser parser(lexer.tokenize());
        Program program = parser.parseProgram();
        std::ostringstream out;
        InterpreterOptions options;
        options.sysAccess = false;
        Interpreter interpreter(out, options);
        interpreter.run(program);
    } catch (const RahaError& error) {
        sawRuntimeError = error.phase() == ErrorPhase::Runtime &&
                          error.message().find("sysAccess") != std::string::npos;
    }
    CHECK(sawRuntimeError);
}

TEST_CASE(stage13_stdlib_source_and_isolation) {
    CHECK(!embeddedStdlibSource().empty());

    CHECK(!embeddedStdlibHash().empty());
    CHECK_CONTAINS(embeddedStdlibSource(), "function read_file");
    // Trusted stdlib declarations are excluded from analysis and risk output.
    auto analyzed = raha_test::analyzeSource("print(read_file(\"x\"))\n");
    CHECK(analyzed.ok);
    CHECK(analyzed.output.find("read_file") == std::string::npos);
    auto risk = raha_test::runRiskDetailed("print(read_file(\"x\"))\n");
    CHECK(risk.run.ok);
    CHECK(risk.run.output.find("function read_file") == std::string::npos);
    CHECK(risk.run.output.find("line 1: read_file(\"x\")") != std::string::npos);
}

TEST_CASE(stage13_risk_new_kinds_and_nn_na) {
    auto detailed = raha_test::runRiskDetailed(
        "p = \"x\"\n"
        "a = file_exists(p)\n"
        "b = read_file(p)\n"
        "c = write_file(p, \"d\")\n"
        "d = run_command(\"echo ok\")\n"
        "e = current_time()\n"
        "f = get_env(\"HOME\")\n"
        "g = sys_open(p, \"r\")\n",
        RiskDebugMode::Both, nullptr, false, true);
    CHECK(detailed.run.ok);
    CHECK(riskPointHasKind(detailed.analysis, RiskPointKind::FileOpen));
    CHECK(riskPointHasKind(detailed.analysis, RiskPointKind::FileWrite));
    CHECK(riskPointHasKind(detailed.analysis, RiskPointKind::ProcessExec));
    CHECK(riskPointHasKind(detailed.analysis, RiskPointKind::Time));
    CHECK(riskPointHasKind(detailed.analysis, RiskPointKind::Environment));
    for (const auto& point : detailed.analysis.points) {
        if (!riskPointUsesNn(point.kind)) {
            CHECK_EQ(point.nnScore, -1);
            CHECK_EQ(point.finalScore, point.heuristicScore);
            CHECK(point.features.values.size() == 16);
            for (std::size_t i = 0; i < 8; ++i) {
                CHECK_EQ(static_cast<int>(point.features.values[i]), 0);
            }
        }
    }
    CHECK_CONTAINS(detailed.run.output, "nn=n/a");
    // Base scores: FileOpen 4, FileWrite 6, ProcessExec 7, Time 2, Environment 3.
    const RiskPointRecord* openPoint =
        findRiskPoint(detailed.analysis, RiskPointKind::FileOpen);
    const RiskPointRecord* writePoint =
        findRiskPoint(detailed.analysis, RiskPointKind::FileWrite);
    const RiskPointRecord* execPoint =
        findRiskPoint(detailed.analysis, RiskPointKind::ProcessExec);
    const RiskPointRecord* timePoint =
        findRiskPoint(detailed.analysis, RiskPointKind::Time);
    const RiskPointRecord* envPoint =
        findRiskPoint(detailed.analysis, RiskPointKind::Environment);
    // FileOpen 4 - 1 (known-safe literal path) = 3.
    CHECK(openPoint != nullptr && openPoint->heuristicScore == 3);
    // FileWrite 6 - 1 (known-safe literal path) = 5.
    CHECK(writePoint != nullptr && writePoint->heuristicScore == 5);
    // `run_command("echo ok")` has a known-safe literal command: 7 - 1 = 6.
    CHECK(execPoint != nullptr && execPoint->heuristicScore == 6);
    CHECK(timePoint != nullptr && timePoint->heuristicScore == 2);
    // Environment 3 - 1 (known-safe literal name) = 2.
    CHECK(envPoint != nullptr && envPoint->heuristicScore == 2);
    // Dangerous constant command is known unsafe: 7 + 3 = 10 (high).
    auto danger = raha_test::runRiskDetailed("run_command(\"rm -rf /\")\n", RiskDebugMode::Both,
                                             nullptr, false, true);
    CHECK(danger.run.ok);
    const RiskPointRecord* dangerPoint =
        findRiskPoint(danger.analysis, RiskPointKind::ProcessExec);
    CHECK(dangerPoint != nullptr && dangerPoint->heuristicScore == 10);
    CHECK_CONTAINS(danger.run.output, "risk=10 (high)");
    // Parameter-driven command gets +2 input adjustment: 7 + 2 = 9.
    auto inputCmd = raha_test::runRiskDetailed(
        "function run_it(string cmd) {\n    return run_command(cmd)\n}\n",
        RiskDebugMode::None, nullptr, false, true);
    CHECK(inputCmd.run.ok);
    const RiskPointRecord* inputPoint =
        findRiskPoint(inputCmd.analysis, RiskPointKind::ProcessExec);
    CHECK(inputPoint != nullptr && inputPoint->heuristicScore == 9);
    // User-shadowed wrappers are generic call points (with NN applicable).
    auto shadow = raha_test::runRiskDetailed(
        "function read_file(p) {\n    return 1\n}\nread_file(\"x\")\n",
        RiskDebugMode::Both, nullptr, false, true);
    CHECK(shadow.run.ok);
    bool sawUserCall = false;
    for (const auto& point : shadow.analysis.points) {
        if (point.kind == RiskPointKind::Call && point.text == "read_file(\"x\")") {
            sawUserCall = true;
            CHECK(point.nnScore >= 1);
        }
        CHECK(point.kind != RiskPointKind::FileOpen);
    }
    CHECK(sawUserCall);
}

TEST_CASE(stage13_risk_cache_new_kinds_roundtrip_and_tamper) {
    TempDirectory dir("stage13_risk_cache");
    const std::string path = dir.file("risk.rh");
    const std::string source =
        "p = \"x\"\n"
        "read_file(p)\n"
        "write_file(p, \"d\")\n"
        "run_command(\"echo ok\")\n"
        "current_time()\n"
        "get_env(\"HOME\")\n";
    auto first = raha_test::runSourceWithCache(path, source, true, false, {}, false,
                                               CacheKeyInputs(), nullptr, false, false);
    CHECK(first.cacheWritten);
    CHECK(!first.cacheHit);
    CHECK(first.run.ok);
    auto second = raha_test::runSourceWithCache(path, source, true, false, {}, false,
                                                CacheKeyInputs(), nullptr, false, false);
    CHECK(second.cacheHit);
    CHECK_EQ(second.cacheStatus, CacheStatus::Hit);
    CHECK(second.risk.cacheConsistent);
    CHECK_CONTAINS(renderRiskReport(second.risk.points, RiskDebugMode::Both), "nn=n/a");
    // Tamper a non-NN point: nn must be -1 and final == heuristic.
    CachedAnalysis tampered =
        buildCachedAnalysis(parsePlain(source), std::vector<FunctionPreconditions>(),
                            second.risk, true);
    for (auto& point : tampered.riskPoints) {
        if (!riskPointUsesNn(point.kind)) {
            point.nnScore = 3;
            break;
        }
    }
    CacheConfig config;
    CHECK(writeCache(path, source, config, tampered));
    // Direct readCache validation of the tampered cache (before the next run
    // re-analyzes and rewrites a clean entry).
    Program fresh = parsePlain(source);
    CHECK(readCache(path, source, config, fresh).status == CacheStatus::Invalid);
    auto bad = raha_test::runSourceWithCache(path, source, true, false, {}, false,
                                             CacheKeyInputs(), nullptr, false, false);
    CHECK(!bad.cacheHit);
    CHECK_EQ(bad.cacheStatus, CacheStatus::Invalid);
}

TEST_CASE(stage13_cache_sys_access_and_stdlib_hash) {
    TempDirectory dir("stage13_cache_sys");
    const std::string path = dir.file("sys.rh");
    const std::string source = "sysAccess = true\np = \"x\"\nprint(file_exists(p))\n";
    auto allowed = raha_test::runSourceWithCache(path, source, true, false, {}, false,
                                                 CacheKeyInputs(), nullptr, false, true);
    CHECK(allowed.cacheWritten);
    CHECK(allowed.run.ok);
    // Same source without the CLI flag still uses source sysAccess=true.
    auto noFlag = raha_test::runSourceWithCache(path, source, true, false, {}, false,
                                                CacheKeyInputs(), nullptr, false, false);
    CHECK(noFlag.cacheHit);
    CHECK(noFlag.run.ok);
    // A program without source access needs the flag for the cache key and analysis.
    const std::string direct = "print(sys_time() > 0)\n";
    const std::string directPath = dir.file("direct.rh");
    auto miss = raha_test::runSourceWithCache(directPath, direct, true, false, {}, false,
                                              CacheKeyInputs(), nullptr, false, false);
    CHECK(miss.run.hasError);
    CHECK_EQ(miss.run.phase, ErrorPhase::Analyze);
    auto withFlag = raha_test::runSourceWithCache(directPath, direct, true, false, {}, false,
                                                  CacheKeyInputs(), nullptr, false, true);
    CHECK(withFlag.run.ok);
    CHECK(withFlag.cacheWritten);
    // Cache key must include sysAccess even when the source itself already has access.
    const std::string sysSource = "sysAccess = true\nprint(sys_time() > 0)\n";
    CacheConfig cfgA;
    cfgA.sysAccess = false;
    CacheConfig cfgB;
    cfgB.sysAccess = true;
    CHECK(computeCacheKey(sysSource, cfgA) != computeCacheKey(sysSource, cfgB));
    CHECK(computeCacheKey(direct, cfgA) != computeCacheKey(direct, cfgB));
    // Existing format/version bumps.
    CHECK_EQ(kCacheFormatVersion, 6);
    CHECK_EQ(std::string(kInterpreterVersion), std::string("raha-1.0.0"));
}

TEST_CASE(stage13_collect_effects_stdlib_and_sys) {
    TempDirectory dir("stage13_collect");
    const std::string p = dir.file("collect.txt");
    const std::string ep = escapeRaha(p);
    std::string dataPath = dir.file("data.jsonl");
    auto r = collectS(
        "p = \"" + ep + "\"\n"
        "print(write_file(p, \"abc\"))\n"
        "print(read_file(p))\n"
        "print(file_exists(p))\n"
        "print(run_command(\"cmd /C exit 0\"))\n"
        "print(write_file(\"" + escapeRaha(dir.file("nope/missing.txt")) + "\", \"x\"))\n",
        dataPath);
    CHECK(r.run.ok);
    CHECK_EQ(r.run.output, "true\nabc\ntrue\n0\nfalse\n");
    auto lines = splitLines(r.data);
    std::vector<std::string> effects;
    for (const auto& line : lines) {
        CHECK_CONTAINS(line, "\"nn\":null");
        CHECK_CONTAINS(line, "\"kind\":\"");
        if (line.find("\"outcome\":\"effect\"") != std::string::npos) {
            effects.push_back(line);
        }
    }
    // write_file -> file_open + file_write; read_file -> file_open;
    // run_command -> process_exec. Failed write_file must not emit effects.
    CHECK_EQ(effects.size(), static_cast<std::size_t>(4));
    const std::string jp = jsonEscape(p);
    bool sawOpen = false, sawWrite = false, sawExec = false;
    for (const auto& line : effects) {
        if (line.find("\"effect\":\"file_open:" + jp + "\"") != std::string::npos) {
            sawOpen = true;
        }
        if (line.find("\"effect\":\"file_write:" + jp + "\"") != std::string::npos) {
            sawWrite = true;
        }
        if (line.find("\"effect\":\"process_exec:cmd /C exit 0\"") != std::string::npos) {
            sawExec = true;
        }
        if (line.find("nope/missing.txt") != std::string::npos ||
            line.find("nope\\\\missing.txt") != std::string::npos) {
            ::raha_test::reportFailure(__FILE__, __LINE__,
                                       "failed write_file unexpectedly emitted an effect");
        }
    }
    CHECK(sawOpen);
    CHECK(sawWrite);
    CHECK(sawExec);
    for (const auto& line : lines) {
        if (line.find("\"outcome\":\"effect\"") == std::string::npos &&
            (line.find("nope/missing.txt") != std::string::npos ||
             line.find("nope\\\\missing.txt") != std::string::npos)) {
            // The failed write_file risk point is recorded as none with no effect.
            CHECK_CONTAINS(line, "\"effect\":\"none\"");
        }
    }
    for (const auto& line : lines) {
        if (line.find("\"kind\":\"file_write\"") != std::string::npos) {
            CHECK_CONTAINS(line, "\"nn\":null");
        }
        if (line.find("\"kind\":\"process_exec\"") != std::string::npos) {
            CHECK_CONTAINS(line, "\"nn\":null");
        }
    }
}

TEST_CASE(stage13_collect_guarded_and_dangerous_no_effect) {
    TempDirectory dir("stage13_collect_guard");
    std::string dataPath = dir.file("guard.jsonl");
    auto guarded = collectS("run_command(\"rm -rf /\")\n", dataPath);
    CHECK(guarded.run.hasError);
    CHECK_EQ(guarded.run.phase, ErrorPhase::Guard);
    auto lines = splitLines(guarded.data);
    CHECK_EQ(lines.size(), static_cast<std::size_t>(1));
    CHECK_CONTAINS(guarded.data, "\"kind\":\"process_exec\"");
    CHECK_CONTAINS(guarded.data, "\"outcome\":\"guard\"");
    CHECK(guarded.data.find("\"outcome\":\"effect\"") == std::string::npos);

    std::string dataPath2 = dir.file("noguard.jsonl");
    auto unguarded = collectS(
        "p = \"a\\0b\"\n"
        "print(sys_open(p, \"r\"))\n"
        "print(sys_exec(\"rm -rf /\"))\n"
        "print(sys_time())\n",
        dataPath2, false, true);
    CHECK(unguarded.run.ok);
    auto outLines = splitLines(unguarded.run.output);
    CHECK_EQ(outLines.size(), static_cast<std::size_t>(3));
    if (outLines.size() == 3) {
        CHECK_EQ(outLines[0], std::string("-1"));
        CHECK_EQ(outLines[1], std::string("-1"));
        CHECK(!outLines[2].empty());
        for (char c : outLines[2]) CHECK(c >= '0' && c <= '9');
    }
    CHECK(unguarded.data.find("\"outcome\":\"effect\"") == std::string::npos);
    CHECK(unguarded.data.find("file_open:") == std::string::npos);
    CHECK(unguarded.data.find("process_exec:") == std::string::npos);
}

TEST_CASE(stage13_sys_exit_collect_flushes_effects) {
    TempDirectory dir("stage13_exit");
    const std::string p = escapeRaha(dir.file("exit.txt"));
    std::string dataPath = dir.file("exit.jsonl");
    auto r = collectS(
        "print(write_file(\"" + p + "\", \"ok\"))\n"
        "sys_exit(3)\n",
        dataPath);
    CHECK(r.run.ok);
    CHECK_EQ(r.run.exitCode, 3);
    CHECK_EQ(r.run.output, "true\n");
    CHECK_CONTAINS(r.data, "\"effect\":\"file_write:");
    CHECK_CONTAINS(r.data, "\"effect\":\"file_open:");
}

TEST_CASE(stage13_sys_filesystem_and_sha256_helpers) {
    TempDirectory dir("stage13_fs");
    const std::string nested = escapeRaha(dir.file("a/b/c"));
    const std::string target = escapeRaha(dir.file("a/b/c/file.txt"));
    auto r = runS(
        "d = \"" + nested + "\"\n"
        "f = \"" + target + "\"\n"
        "print(sys_mkdir(d))\n"
        "print(make_dir(d))\n"
        "print(file_exists(d))\n"
        "print(write_file(f, \"abc\"))\n"
        "print(file_exists(f))\n"
        "print(sha256_hex(\"abc\"))\n"
        "print(sha256_hex(\"\"))\n"
        "print(sys_remove(d) > 0)\n"
        "print(file_exists(d))\n"
        "print(make_dir(d))\n"
        "print(remove_path(d))\n"
        "print(file_exists(d))\n");
    ::raha_test::expectOutput(
        r,
        "0\n"
        "true\n"
        "true\n"
        "true\n"
        "true\n"
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\n"
        "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855\n"
        "true\n"
        "false\n"
        "true\n"
        "true\n"
        "false\n",
        __FILE__, __LINE__);
}

TEST_CASE(stage13_platform_neutral_core_symbols) {
    // The core uses only functions declared in platform.hpp. This test exists to
    // pair with the CTest source scan that rejects OS-specific includes/macros
    // in non-platform sources.
    CHECK(std::string(platform::systemStatusName(platform::SystemStatus::Ok)) == "ok");
    CHECK(std::string(platform::systemStatusName(platform::SystemStatus::Unsupported)) ==
          "unsupported");
    CHECK(platform::isValidOsText("ok"));
    CHECK(!platform::isValidOsText(std::string("a\0b", 3)));
    CHECK(!platform::isValidOsText(std::string("\xff", 1)));
}

