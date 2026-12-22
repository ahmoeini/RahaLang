#pragma once

#include "analyzer.hpp"
#include "diagnostic.hpp"
#include "interpreter.hpp"
#include "lexer.hpp"
#include "parser.hpp"
#include "precondition.hpp"
#include "risk.hpp"

#include <exception>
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
    std::string message;
};

inline RunOutcome runSource(const std::string& source, const std::string& cliStart = {},
                            bool guardsEnabled = true, bool strict = false) {
    RunOutcome result;
    std::ostringstream warnings;
    try {
        raha::Lexer lexer(source);
        std::vector<raha::Token> tokens = lexer.tokenize();
        raha::Parser parser(std::move(tokens));
        raha::Program program = parser.parseProgram();
        raha::Analyzer analyzer;
        analyzer.analyze(program, true);
        if (!cliStart.empty()) analyzer.validateCliStartTarget(cliStart);
        std::ostringstream out;
        raha::InterpreterOptions options;
        options.guardsEnabled = guardsEnabled;
        options.strict = strict;
        options.warnings = &warnings;
        raha::Interpreter interpreter(out, options);
        interpreter.run(program, cliStart);
        result.ok = true;
        result.output = out.str();
    } catch (const raha::RahaError& error) {
        result.hasError = true;
        result.phase = error.phase();
        result.line = error.line();
        result.col = error.col();
        result.message = error.message();
    }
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

inline RunOutcome analyzeSource(const std::string& source) {
    RunOutcome result;
    try {
        raha::Lexer lexer(source);
        std::vector<raha::Token> tokens = lexer.tokenize();
        raha::Parser parser(std::move(tokens));
        raha::Program program = parser.parseProgram();
        raha::Analyzer analyzer;
        analyzer.analyze(program);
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

inline RunOutcome riskSource(const std::string& source) {
    RunOutcome result;
    try {
        raha::Lexer lexer(source);
        std::vector<raha::Token> tokens = lexer.tokenize();
        raha::Parser parser(std::move(tokens));
        raha::Program program = parser.parseProgram();
        raha::Analyzer analyzer;
        analyzer.analyze(program, true);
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
