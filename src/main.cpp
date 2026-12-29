#include "analyzer.hpp"
#include "cache.hpp"
#include "data_collector.hpp"
#include "diagnostic.hpp"
#include "imports.hpp"
#include "interpreter.hpp"
#include "lexer.hpp"
#include "package_manager.hpp"
#include "parser.hpp"
#include "platform.hpp"
#include "precondition.hpp"
#include "risk.hpp"
#include "risk_package.hpp"
#include "stdlib.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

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
    raha::platform::initializeConsole();
    std::string path;
    std::string cliStart;
    bool analyzeOnly = false;
    bool riskOnly = false;
    bool noGuards = false;
    bool strictMode = false;
    bool hasStart = false;
    bool noCache = false;
    bool clearCache = false;
    bool accessibleMemory = false;
    bool sysAccess = false;
    bool noGc = false;
    bool gcWarnOnly = false;
    bool collectData = false;
    bool dataOutSet = false;
    std::string dataOut = "raha_data.jsonl";
    bool riskDebugSet = false;
    raha::RiskDebugMode riskDebugMode = raha::RiskDebugMode::None;
    std::vector<std::string> scriptArgs;
    bool sawScriptArgSeparator = false;
    const std::string usage =
        "Usage: raha <file.rh> [--start <name>] [--no-guards] [--strict] [--no-cache] [--accessibleMemory] [--sys-access] [--no-gc | --gc-warn-only] [--collect-data [--data-out=<path>]] [-- <program-args...>] | raha <file.rh> --clear-cache | raha <file.rh> --analyze [--accessibleMemory] [--sys-access] | raha <file.rh> --risk [--accessibleMemory] [--sys-access] [--risk-debug=nn|heuristic|both] | raha risk train|validate|info|trust|untrust <package-dir> [--project <dir>] | raha install <name>[@<version>] [--registry <url>] | raha remove <name> | raha list | raha search [<query>] | raha info <name> | raha update [<name>] | raha mirror add|remove|list|sync ... | raha pack <package-dir> | raha registry build <packages-root> --out <dir> [--name <name>]\n";
    if (argc < 2) {
        std::cerr << usage;
        return 2;
    }
    if (std::string(argv[1]) == "risk") {
        std::vector<std::string> riskArgs;
        for (int i = 2; i < argc; ++i) riskArgs.emplace_back(argv[i]);
        return raha::runRiskCommand(riskArgs, std::cout, std::cerr);
    }
    {
        const std::string first = argv[1];
        const bool packageCommand =
            first == "install" || first == "remove" || first == "list" || first == "search" ||
            first == "info" || first == "update" || first == "mirror" || first == "pack" ||
            first == "registry";
        if (packageCommand) {
            std::vector<std::string> packageArgs;
            for (int i = 1; i < argc; ++i) packageArgs.emplace_back(argv[i]);
            return raha::runPackageCommand(packageArgs, std::cout, std::cerr);
        }
    }
    path = argv[1];
    for (int i = 2; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--") {
            sawScriptArgSeparator = true;
            for (int j = i + 1; j < argc; ++j) scriptArgs.emplace_back(argv[j]);
            break;
        }
        if (arg == "--analyze") {
            if (analyzeOnly) {
                std::cerr << usage;
                return 2;
            }
            analyzeOnly = true;
        } else if (arg == "--risk") {
            if (riskOnly) {
                std::cerr << usage;
                return 2;
            }
            riskOnly = true;
        } else if (arg == "--no-guards") {
            if (noGuards) {
                std::cerr << usage;
                return 2;
            }
            noGuards = true;
        } else if (arg == "--strict") {
            if (strictMode) {
                std::cerr << usage;
                return 2;
            }
            strictMode = true;
        } else if (arg == "--no-cache") {
            if (noCache) {
                std::cerr << usage;
                return 2;
            }
            noCache = true;
        } else if (arg == "--clear-cache") {
            if (clearCache) {
                std::cerr << usage;
                return 2;
            }
            clearCache = true;
        } else if (arg == "--accessibleMemory") {
            if (accessibleMemory) {
                std::cerr << usage;
                return 2;
            }
            accessibleMemory = true;
        } else if (arg == "--sys-access") {
            if (sysAccess) {
                std::cerr << usage;
                return 2;
            }
            sysAccess = true;
        } else if (arg == "--no-gc") {
            if (noGc) {
                std::cerr << usage;
                return 2;
            }
            noGc = true;
        } else if (arg == "--gc-warn-only") {
            if (gcWarnOnly) {
                std::cerr << usage;
                return 2;
            }
            gcWarnOnly = true;
        } else if (arg == "--collect-data") {
            if (collectData) {
                std::cerr << usage;
                return 2;
            }
            collectData = true;
        } else if (arg.rfind("--data-out", 0) == 0) {
            if (dataOutSet || arg.rfind("--data-out=", 0) != 0) {
                std::cerr << usage;
                return 2;
            }
            const std::string value = arg.substr(std::string("--data-out=").size());
            if (value.empty()) {
                std::cerr << usage;
                return 2;
            }
            dataOut = value;
            dataOutSet = true;
        } else if (arg == "--start") {
            if (hasStart || i + 1 >= argc || argv[i + 1][0] == '\0' ||
                (argv[i + 1][0] == '-' && argv[i + 1][1] == '-')) {
                std::cerr << usage;
                return 2;
            }
            cliStart = argv[++i];
            hasStart = true;
        } else if (arg.rfind("--risk-debug", 0) == 0) {
            if (riskDebugSet || arg.rfind("--risk-debug=", 0) != 0) {
                std::cerr << usage;
                return 2;
            }
            const std::string value = arg.substr(std::string("--risk-debug=").size());
            if (value == "nn") {
                riskDebugMode = raha::RiskDebugMode::Nn;
            } else if (value == "heuristic") {
                riskDebugMode = raha::RiskDebugMode::Heuristic;
            } else if (value == "both") {
                riskDebugMode = raha::RiskDebugMode::Both;
            } else {
                std::cerr << usage;
                return 2;
            }
            riskDebugSet = true;
        } else {
            std::cerr << usage;
            return 2;
        }
    }
    if (noGc && gcWarnOnly) {
        std::cerr << usage;
        return 2;
    }
    if (dataOutSet && !collectData) {
        std::cerr << usage;
        return 2;
    }
    if (collectData && (analyzeOnly || riskOnly || clearCache)) {
        std::cerr << usage;
        return 2;
    }
    if (analyzeOnly && (noGuards || hasStart || strictMode || noCache || clearCache ||
                        noGc || gcWarnOnly)) {
        std::cerr << usage;
        return 2;
    }
    if (riskOnly && (analyzeOnly || noGuards || hasStart || strictMode || noCache ||
                     clearCache || noGc || gcWarnOnly)) {
        std::cerr << usage;
        return 2;
    }
    if (riskDebugSet && !riskOnly) {
        std::cerr << usage;
        return 2;
    }
    if (clearCache && (noGuards || hasStart || strictMode || noCache || analyzeOnly ||
                       riskOnly || accessibleMemory || sysAccess || noGc || gcWarnOnly)) {
        std::cerr << usage;
        return 2;
    }
    if (sawScriptArgSeparator && (analyzeOnly || riskOnly || clearCache)) {
        std::cerr << usage;
        return 2;
    }
    if (clearCache) {
        return raha::clearCache(path) ? 0 : 1;
    }
    bool ok = false;
    std::string source = readFile(path, ok);
    if (!ok) {
        std::cerr << "Error: cannot read file '" << path << "'\n";
        return 2;
    }
    std::unique_ptr<raha::DataCollector> collector;
    int exitCode = 0;
    int programExitCode = 0;
    try {
        bool usedFileImports = false;
        raha::Program program = raha::parseProgramWithImports(source, path, &usedFileImports);
        if (usedFileImports) noCache = true;
        raha::injectStdlib(program);
        std::string projectDir = std::filesystem::path(path).parent_path().string();
        if (projectDir.empty()) projectDir = ".";
        const raha::RiskPackageContext packageContext =
            raha::loadRiskPackageContext(program, projectDir, &std::cerr);
        if (analyzeOnly) {
            raha::Analyzer analyzer;
            analyzer.analyze(program, false, accessibleMemory, sysAccess);
            raha::PreconditionAnalyzer preconditionAnalyzer;
            std::cout << preconditionAnalyzer.analyze(program);
            return 0;
        }
        if (riskOnly) {
            raha::Analyzer analyzer;
            analyzer.analyze(program, true, accessibleMemory, sysAccess);
            raha::PreconditionAnalyzer preconditionAnalyzer;
            const std::vector<raha::FunctionPreconditions> preconditions =
                preconditionAnalyzer.collect(program);
            raha::RiskAnalysisOptions riskOptions;
            riskOptions.debug = riskDebugMode;
            riskOptions.warnings = &std::cerr;
            riskOptions.packages = &packageContext;
            raha::RiskAnalyzer riskAnalyzer;
            const raha::RiskAnalysisResult risk =
                riskAnalyzer.analyzeDetailed(program, preconditions, riskOptions);
            std::cout << risk.report;
            return 0;
        }
        raha::CacheConfig cacheConfig;
        cacheConfig.guardsEnabled = !noGuards;
        cacheConfig.strict = strictMode;
        cacheConfig.startName = cliStart;
        cacheConfig.accessibleMemory = accessibleMemory;
        cacheConfig.sysAccess = sysAccess || raha::programRequestsSysAccess(program);
        raha::RiskAnalysisOptions riskOptions;
        riskOptions.warnings = &std::cerr;
        riskOptions.packages = &packageContext;
        raha::CacheKeyInputs cacheInputs;
        cacheInputs.packageFingerprint = packageContext.fingerprint;
        raha::RiskAnalyzer riskAnalyzer;
        raha::RiskAnalysisResult risk;
        bool cacheHit = false;
        raha::CacheLoadResult loaded;
        std::vector<raha::FunctionPreconditions> preconditions;
        if (!noCache) {
            loaded = raha::readCache(path, source, cacheConfig, program, cacheInputs);
            if (loaded.status == raha::CacheStatus::Hit) {
                preconditions = loaded.analysis.preconditions;
                risk = riskAnalyzer.analyzeWithCached(
                    program, preconditions, loaded.analysis.riskPoints, riskOptions);
                if (risk.cacheConsistent) {
                    cacheHit = true;
                } else {
                    preconditions.clear();
                    risk = raha::RiskAnalysisResult();
                }
            }
        }
        if (!cacheHit) {
            raha::Analyzer analyzer;
            analyzer.analyze(program, true, accessibleMemory, sysAccess);
            if (!cliStart.empty()) {
                analyzer.validateCliStartTarget(cliStart);
            }
            raha::PreconditionAnalyzer preconditionAnalyzer;
            preconditions = preconditionAnalyzer.collect(program);
            risk = riskAnalyzer.analyzeDetailed(program, preconditions, riskOptions);
            if (!noCache && risk.fallbackCount == 0) {
                raha::CachedAnalysis analysis =
                    raha::buildCachedAnalysis(program, preconditions, risk, !noGuards);
                raha::writeCache(path, source, cacheConfig, analysis, cacheInputs);
            }
        }
        if (collectData) {
            collector = std::make_unique<raha::DataCollector>(risk.points);
            std::string dataError;
            if (!collector->open(dataOut, dataError)) {
                std::cerr << "Error: " << dataError << "\n";
                return 1;
            }
        }
        raha::InterpreterOptions options;
        options.guardsEnabled = !noGuards;
        options.strict = strictMode;
        options.warnings = &std::cerr;
        options.sourcePath = path;
        options.preconditions = &preconditions;
        options.gcEnabled = !noGc;
        options.gcWarnOnly = gcWarnOnly;
        options.sysAccess = sysAccess;
        options.dataCollector = collector.get();
        options.scriptArgs = scriptArgs;
        raha::Interpreter interpreter(std::cout, options);
        interpreter.run(program, cliStart);
        programExitCode = interpreter.exitCode();
    } catch (const raha::RahaError& error) {
        std::cerr << path << ": " << raha::formatError(error) << "\n";
        exitCode = 1;
    } catch (const std::exception& error) {
        std::cerr << "Internal interpreter error: " << error.what() << "\n";
        exitCode = 2;
    }
    if (exitCode == 0) exitCode = programExitCode;
    if (collector) {
        collector->close();
        if (collector->failed()) {
            std::cerr << "Error: " << collector->error() << "\n";
            exitCode = 1;
        }
    }
    return exitCode;
}
