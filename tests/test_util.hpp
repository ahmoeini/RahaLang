#pragma once

#include "analyzer.hpp"
#include "cache.hpp"
#include "diagnostic.hpp"
#include "imports.hpp"
#include "interpreter.hpp"
#include "lexer.hpp"
#include "parser.hpp"
#include "precondition.hpp"
#include "risk.hpp"
#include "stdlib.hpp"

#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace raha_test {

struct TestCase {
    const char* name;
    void (*fn)();
};

inline std::vector<TestCase>& registry() {
    static std::vector<TestCase> tests;
    return tests;
}

struct Registrar {
    Registrar(const char* name, void (*fn)()) { registry().push_back({name, fn}); }
};

inline int& failureCount() {
    static int count = 0;
    return count;
}

inline void reportFailure(const char* file, int line, const std::string& message) {
    ++failureCount();
    std::cerr << file << ":" << line << ": FAIL: " << message << "\n";
}

inline int runAll() {
    int failedTests = 0;
    for (const auto& tc : registry()) {
        int before = failureCount();
        try {
            tc.fn();
        } catch (const std::exception& e) {
            reportFailure("<test>", 0, std::string("unexpected exception in ") + tc.name + ": " + e.what());
        } catch (...) {
            reportFailure("<test>", 0, std::string("unknown exception in ") + tc.name);
        }
        if (failureCount() != before) {
            ++failedTests;
            std::cerr << "[FAILED] " << tc.name << "\n";
        }
    }
    std::cout << "Tests: " << registry().size() << " | failed tests: " << failedTests
              << " | failed checks: " << failureCount() << "\n";
    return failureCount() == 0 ? 0 : 1;
}

struct RunOutcome {
    bool ok = false;
    bool hasError = false;
    std::string output;
    std::string warnings;
    raha::ErrorPhase phase = raha::ErrorPhase::Syntax;
    int line = 0;
    int col = 0;
    int exitCode = 0;
    std::string message;
};

inline RunOutcome runSource(const std::string& source, const std::string& cliStart = {},
                            bool guardsEnabled = true, bool strict = false,
                            bool accessibleMemory = false, bool gcEnabled = true,
                            bool gcWarnOnly = false, bool sysAccess = false,
                            const std::string& sourcePath = {}) {
    RunOutcome result;
    std::ostringstream warnings;
    std::ostringstream out;
    try {
        raha::Program program = raha::parseProgramWithImports(source, sourcePath);
        raha::injectStdlib(program);
        raha::Analyzer analyzer;
        analyzer.analyze(program, true, accessibleMemory, sysAccess);
        if (!cliStart.empty()) analyzer.validateCliStartTarget(cliStart);
        raha::InterpreterOptions options;
        options.guardsEnabled = guardsEnabled;
        options.strict = strict;
        options.warnings = &warnings;
        options.gcEnabled = gcEnabled;
        options.gcWarnOnly = gcWarnOnly;
        options.sysAccess = sysAccess;
        raha::Interpreter interpreter(out, options);
        interpreter.run(program, cliStart);
        result.exitCode = interpreter.exitCode();
        result.ok = true;
    } catch (const raha::RahaError& error) {
        result.hasError = true;
        result.phase = error.phase();
        result.line = error.line();
        result.col = error.col();
        result.message = error.message();
    }
    result.output = out.str();
    result.warnings = warnings.str();
    return result;
}

inline RunOutcome runSourceNoGuards(const std::string& source,
                                    const std::string& cliStart = {}) {
    return runSource(source, cliStart, false);
}

inline RunOutcome runSourceStrict(const std::string& source,
                                  const std::string& cliStart = {},
                                  bool guardsEnabled = true) {
    return runSource(source, cliStart, guardsEnabled, true);
}

inline RunOutcome analyzeSource(const std::string& source, bool accessibleMemory = false,
                                bool sysAccess = false, const std::string& sourcePath = {}) {
    RunOutcome result;
    try {
        raha::Program program = raha::parseProgramWithImports(source, sourcePath);
        raha::injectStdlib(program);
        raha::Analyzer analyzer;
        analyzer.analyze(program, false, accessibleMemory, sysAccess);
        raha::PreconditionAnalyzer preconditionAnalyzer;
        result.output = preconditionAnalyzer.analyze(program);
        result.ok = true;
    } catch (const raha::RahaError& error) {
        result.hasError = true;
        result.phase = error.phase();
        result.line = error.line();
        result.col = error.col();
        result.message = error.message();
    }
    return result;
}

inline RunOutcome riskSource(const std::string& source, bool accessibleMemory = false,
                             bool sysAccess = false, const std::string& sourcePath = {}) {
    RunOutcome result;
    try {
        raha::Program program = raha::parseProgramWithImports(source, sourcePath);
        raha::injectStdlib(program);
        raha::Analyzer analyzer;
        analyzer.analyze(program, true, accessibleMemory, sysAccess);
        raha::RiskAnalyzer riskAnalyzer;
        result.output = riskAnalyzer.analyze(program);
        result.ok = true;
    } catch (const raha::RahaError& error) {
        result.hasError = true;
        result.phase = error.phase();
        result.line = error.line();
        result.col = error.col();
        result.message = error.message();
    }
    return result;
}

struct DetailedRiskOutcome {
    RunOutcome run;
    raha::RiskAnalysisResult analysis;
};

inline DetailedRiskOutcome runRiskDetailed(
    const std::string& source, raha::RiskDebugMode debug = raha::RiskDebugMode::None,
    const raha::RiskNnWeights* weights = nullptr, bool accessibleMemory = false,
    bool sysAccess = false, const std::string& sourcePath = {}) {
    DetailedRiskOutcome result;
    std::ostringstream warnings;
    try {
        raha::Program program = raha::parseProgramWithImports(source, sourcePath);
        raha::injectStdlib(program);
        raha::Analyzer analyzer;
        analyzer.analyze(program, true, accessibleMemory, sysAccess);
        raha::PreconditionAnalyzer preconditionAnalyzer;
        const std::vector<raha::FunctionPreconditions> preconditions =
            preconditionAnalyzer.collect(program);
        raha::RiskAnalysisOptions options;
        options.debug = debug;
        options.weights = weights;
        options.warnings = &warnings;
        raha::RiskAnalyzer riskAnalyzer;
        result.analysis = riskAnalyzer.analyzeDetailed(program, preconditions, options);
        result.run.output = result.analysis.report;
        result.run.ok = true;
    } catch (const raha::RahaError& error) {
        result.run.hasError = true;
        result.run.phase = error.phase();
        result.run.line = error.line();
        result.run.col = error.col();
        result.run.message = error.message();
    }
    result.run.warnings = warnings.str();
    return result;
}

struct CachedRunResult {
    RunOutcome run;
    raha::CacheStatus cacheStatus = raha::CacheStatus::Miss;
    bool cacheHit = false;
    bool cacheWritten = false;
    raha::RiskAnalysisResult risk;
};

struct TempDirectory {
    std::filesystem::path path;

    explicit TempDirectory(const std::string& name) {
        path = std::filesystem::temp_directory_path() / ("raha_test_" + name);
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
        std::filesystem::create_directories(path, ec);
    }

    TempDirectory(const TempDirectory&) = delete;
    TempDirectory& operator=(const TempDirectory&) = delete;

    ~TempDirectory() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }

    std::string file(const std::string& name) const {
        return (path / name).string();
    }

    std::string write(const std::string& name, const std::string& content) const {
        const std::filesystem::path target = path / name;
        std::error_code ec;
        std::filesystem::create_directories(target.parent_path(), ec);
        std::ofstream out(target, std::ios::binary | std::ios::trunc);
        out.write(content.data(), static_cast<std::streamsize>(content.size()));
        out.close();
        return target.string();
    }
};

inline CachedRunResult runSourceWithCache(
    const std::string& sourcePath, const std::string& source, bool guardsEnabled = true,
    bool strict = false, const std::string& cliStart = {}, bool noCache = false,
    const raha::CacheKeyInputs& keyInputs = raha::CacheKeyInputs(),
    const raha::RiskNnWeights* riskWeights = nullptr, bool accessibleMemory = false,
    bool sysAccess = false) {
    CachedRunResult result;
    std::ostringstream warnings;
    std::ostringstream out;
    try {
        raha::Program program = raha::parseProgramWithImports(source);
        raha::injectStdlib(program);
        raha::CacheConfig config;
        config.guardsEnabled = guardsEnabled;
        config.strict = strict;
        config.startName = cliStart;
        config.accessibleMemory = accessibleMemory;
        config.sysAccess = sysAccess || raha::programRequestsSysAccess(program);
        std::vector<raha::FunctionPreconditions> preconditions;
        raha::RiskAnalysisOptions riskOptions;
        riskOptions.warnings = &warnings;
        riskOptions.weights = riskWeights;
        raha::RiskAnalyzer riskAnalyzer;
        if (!noCache) {
            raha::CacheLoadResult loaded =
                raha::readCache(sourcePath, source, config, program, keyInputs);
            result.cacheStatus = loaded.status;
            if (loaded.status == raha::CacheStatus::Hit) {
                preconditions = loaded.analysis.preconditions;
                result.risk = riskAnalyzer.analyzeWithCached(
                    program, preconditions, loaded.analysis.riskPoints, riskOptions);
                if (result.risk.cacheConsistent) {
                    result.cacheHit = true;
                } else {
                    result.cacheStatus = raha::CacheStatus::Invalid;
                    preconditions.clear();
                    result.risk = raha::RiskAnalysisResult();
                }
            }
        }
        if (!result.cacheHit) {
            raha::Analyzer analyzer;
            analyzer.analyze(program, true, accessibleMemory, sysAccess);
            if (!cliStart.empty()) analyzer.validateCliStartTarget(cliStart);
            raha::PreconditionAnalyzer preconditionAnalyzer;
            preconditions = preconditionAnalyzer.collect(program);
            result.risk = riskAnalyzer.analyzeDetailed(program, preconditions, riskOptions);
            if (!noCache && result.risk.fallbackCount == 0) {
                raha::CachedAnalysis analysis = raha::buildCachedAnalysis(
                    program, preconditions, result.risk, guardsEnabled);
                result.cacheWritten =
                    raha::writeCache(sourcePath, source, config, analysis, keyInputs);
            }
        }
        raha::InterpreterOptions options;
        options.guardsEnabled = guardsEnabled;
        options.strict = strict;
        options.warnings = &warnings;
        options.sourcePath = sourcePath;
        options.preconditions = &preconditions;
        options.sysAccess = sysAccess;
        raha::Interpreter interpreter(out, options);
        interpreter.run(program, cliStart);
        result.run.exitCode = interpreter.exitCode();
        result.run.ok = true;
    } catch (const raha::RahaError& error) {
        result.run.hasError = true;
        result.run.phase = error.phase();
        result.run.line = error.line();
        result.run.col = error.col();
        result.run.message = error.message();
    }
    result.run.output = out.str();
    result.run.warnings = warnings.str();
    return result;
}

inline std::string compileDump(const std::string& source) {
    raha::Lexer lexer(source);
    std::vector<raha::Token> tokens = lexer.tokenize();
    raha::Parser parser(std::move(tokens));
    raha::Program program = parser.parseProgram();
    return program.dump();
}

inline void expectError(const RunOutcome& result, raha::ErrorPhase phase, int line,
                        const std::string& substr, const char* file, int fileLine) {
    if (result.ok) {
        reportFailure(file, fileLine, "expected an error, but the program ran successfully");
        return;
    }
    if (!result.hasError) {
        reportFailure(file, fileLine, "RahaError was not thrown");
        return;
    }
    if (result.phase != phase) {
        reportFailure(file, fileLine,
                      std::string("wrong error phase: ") + raha::phaseName(result.phase));
    }
    if (line >= 0 && result.line != line) {
        reportFailure(file, fileLine,
                      "wrong line number: " + std::to_string(result.line) + " instead of " +
                          std::to_string(line));
    }
    if (result.message.find(substr) == std::string::npos) {
        reportFailure(file, fileLine,
                      "error message does not contain '" + substr + "': " + result.message);
    }
}

inline void expectOutputOnly(const RunOutcome& result, const std::string& expected,
                             const char* file, int fileLine) {
    if (!result.ok) {
        reportFailure(file, fileLine,
                      "program execution failed: [" +
                          std::string(raha::phaseName(result.phase)) + "] line " +
                          std::to_string(result.line) + ": " + result.message);
        return;
    }
    if (result.output != expected) {
        reportFailure(file, fileLine,
                      "wrong output.\n--- expected ---\n" + expected +
                          "--- got ---\n" + result.output);
    }
}

inline void expectOutput(const RunOutcome& result, const std::string& expected,
                         const char* file, int fileLine) {
    expectOutputOnly(result, expected, file, fileLine);
    if (result.ok && !result.warnings.empty()) {
        reportFailure(file, fileLine,
                      "unexpected recovery warnings:\n" + result.warnings);
    }
}

}

#define TEST_CASE(name)                                                           \
    static void name();                                                           \
    static ::raha_test::Registrar reg_##name(#name, name);                        \
    static void name()

#define CHECK(cond)                                                               \
    do {                                                                          \
        if (!(cond)) ::raha_test::reportFailure(__FILE__, __LINE__, "CHECK: " #cond); \
    } while (0)

#define CHECK_EQ(actual, expected)                                                \
    do {                                                                          \
        const auto& a_ = (actual);                                                \
        const auto& b_ = (expected);                                              \
        if (!(a_ == b_)) {                                                        \
            std::ostringstream os_;                                               \
            os_ << "CHECK_EQ: " #actual " == " #expected;                         \
            ::raha_test::reportFailure(__FILE__, __LINE__, os_.str());            \
        }                                                                         \
    } while (0)

#define CHECK_CONTAINS(text, needle)                                              \
    do {                                                                          \
        const std::string t_ = (text);                                            \
        const std::string n_ = (needle);                                          \
        if (t_.find(n_) == std::string::npos) {                                   \
            ::raha_test::reportFailure(__FILE__, __LINE__,                        \
                                       "CHECK_CONTAINS: '" + n_ + "' not found"); \
        }                                                                         \
    } while (0)

#define EXPECT_OK(src)                                                            \
    do {                                                                          \
        auto r_ = ::raha_test::runSource(src);                                    \
        if (!r_.ok) {                                                             \
            ::raha_test::reportFailure(__FILE__, __LINE__,                        \
                std::string("expected successful execution: [") +                         \
                    raha::phaseName(r_.phase) + "] line " + std::to_string(r_.line) + \
                    ": " + r_.message);                                           \
        }                                                                         \
    } while (0)

#define EXPECT_OUTPUT(src, expected)                                              \
    do {                                                                          \
        auto r_ = ::raha_test::runSource(src);                                    \
        ::raha_test::expectOutput(r_, (expected), __FILE__, __LINE__);            \
    } while (0)

#define EXPECT_ERROR(src, phase, line, substr)                                    \
    do {                                                                          \
        auto r_ = ::raha_test::runSource(src);                                    \
        ::raha_test::expectError(r_, (phase), (line), (substr), __FILE__, __LINE__); \
    } while (0)

#define EXPECT_OUTPUT_NO_GUARDS(src, expected)                                    \
    do {                                                                          \
        auto r_ = ::raha_test::runSourceNoGuards(src);                            \
        ::raha_test::expectOutput(r_, (expected), __FILE__, __LINE__);            \
    } while (0)

#define EXPECT_ERROR_NO_GUARDS(src, phase, line, substr)                          \
    do {                                                                          \
        auto r_ = ::raha_test::runSourceNoGuards(src);                            \
        ::raha_test::expectError(r_, (phase), (line), (substr), __FILE__, __LINE__); \
    } while (0)

#define EXPECT_ANALYZE_ERROR(src, phase, line, substr)                            \
    do {                                                                          \
        auto r_ = ::raha_test::analyzeSource(src);                                \
        ::raha_test::expectError(r_, (phase), (line), (substr), __FILE__, __LINE__); \
    } while (0)

#define EXPECT_STRICT_ERROR(src, line, substr)                                    \
    do {                                                                          \
        auto r_ = ::raha_test::runSourceStrict(src);                              \
        ::raha_test::expectError(r_, raha::ErrorPhase::Strict, (line), (substr),  \
                                 __FILE__, __LINE__);                             \
    } while (0)

#define EXPECT_RECOVERY_OUTPUT(src, expected, warningNeedle)                      \
    do {                                                                          \
        auto r_ = ::raha_test::runSource(src);                                    \
        ::raha_test::expectOutputOnly(r_, (expected), __FILE__, __LINE__);        \
        CHECK_CONTAINS(r_.warnings, "[recover]");                                 \
        CHECK_CONTAINS(r_.warnings, (warningNeedle));                             \
    } while (0)
