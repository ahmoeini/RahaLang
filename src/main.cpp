#include "analyzer.hpp"
#include "diagnostic.hpp"
#include "interpreter.hpp"
#include "lexer.hpp"
#include "parser.hpp"
#include "precondition.hpp"

#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#ifdef _WIN32
#include <windows.h>
#endif

namespace {

std::string readFile(const std::string& path, bool& ok) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        ok = false;
        return {};
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    ok = true;
    return ss.str();
}

}

int main(int argc, char** argv) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#endif
    std::string path;
    std::string cliStart;
    bool analyzeOnly = false;
    if (argc == 2) {
        path = argv[1];
    } else if (argc == 3 && std::string(argv[1]) != "--analyze" &&
               std::string(argv[2]) == "--analyze") {
        path = argv[1];
        analyzeOnly = true;
    } else if (argc == 4 && std::string(argv[1]) != "--start" &&
               std::string(argv[2]) == "--start" && argv[3][0] != '\0' &&
               argv[3][0] != '-') {
        path = argv[1];
        cliStart = argv[3];
    } else {
        std::cerr << "Usage: raha <file.rh> [--start <name>] [--analyze]\n";
        return 2;
    }
    bool ok = false;
    std::string source = readFile(path, ok);
    if (!ok) {
        std::cerr << "Error: cannot read file '" << path << "'\n";
        return 2;
    }
    try {
        raha::Lexer lexer(source);
        std::vector<raha::Token> tokens = lexer.tokenize();
        raha::Parser parser(std::move(tokens));
        raha::Program program = parser.parseProgram();
        raha::Analyzer analyzer;
        analyzer.analyze(program);
        if (analyzeOnly) {
            raha::PreconditionAnalyzer preconditionAnalyzer;
            std::cout << preconditionAnalyzer.analyze(program);
            return 0;
        }
        if (!cliStart.empty()) {
            analyzer.validateCliStartTarget(cliStart);
        }
        raha::Interpreter interpreter(std::cout);
        interpreter.run(program, cliStart);
    } catch (const raha::RahaError& error) {
        std::cerr << path << ": " << raha::formatError(error) << "\n";
        return 1;
    } catch (const std::exception& error) {
        std::cerr << "Internal interpreter error: " << error.what() << "\n";
        return 2;
    }
    return 0;
}
