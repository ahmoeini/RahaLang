#include "test_util.hpp"

#include "data_collector.hpp"

#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using namespace raha;
using raha_test::TempDirectory;

namespace {

struct CollectConfig {
    bool guardsEnabled = true;
    bool strict = false;
    bool accessibleMemory = false;
    bool gcEnabled = true;
    bool gcWarnOnly = false;
};

struct CollectResult {
    raha_test::RunOutcome run;
    bool openOk = false;
    std::string openError;
    bool writeOk = true;
    std::string writeError;
    std::string data;
};

std::string readTextFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

std::string readExample(const std::string& name) {
    return readTextFile(std::string(RAHA_EXAMPLES_DIR) + "/" + name);
}

std::vector<std::string> splitLines(const std::string& text) {
    std::vector<std::string> lines;
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) lines.push_back(line);
    return lines;
}

CollectResult collectSource(const std::string& source, const std::string& dataPath,
                            const CollectConfig& config = CollectConfig()) {
    CollectResult result;
    std::ostringstream out;
    std::ostringstream warnings;
    std::unique_ptr<DataCollector> collector;
    try {
        Lexer lexer(source);
        std::vector<Token> tokens = lexer.tokenize();
        Parser parser(std::move(tokens));
        Program program = parser.parseProgram();
        Analyzer analyzer;
        analyzer.analyze(program, true, config.accessibleMemory);
        PreconditionAnalyzer preconditionAnalyzer;
        const std::vector<FunctionPreconditions> preconditions =
            preconditionAnalyzer.collect(program);
        RiskAnalysisOptions riskOptions;
        riskOptions.warnings = &warnings;
        RiskAnalyzer riskAnalyzer;
        const RiskAnalysisResult risk =
            riskAnalyzer.analyzeDetailed(program, preconditions, riskOptions);
        collector = std::make_unique<DataCollector>(risk.points);
        if (!collector->open(dataPath, result.openError)) {
            result.openOk = false;
            return result;
        }
        result.openOk = true;
        InterpreterOptions options;
        options.guardsEnabled = config.guardsEnabled;
        options.strict = config.strict;
        options.warnings = &warnings;
        options.preconditions = &preconditions;
        options.gcEnabled = config.gcEnabled;
        options.gcWarnOnly = config.gcWarnOnly;
        options.dataCollector = collector.get();
        Interpreter interpreter(out, options);
        interpreter.run(program);
        result.run.ok = true;
        result.run.output = out.str();
    } catch (const RahaError& error) {
        result.run.hasError = true;
        result.run.phase = error.phase();
        result.run.line = error.line();
        result.run.col = error.col();
        result.run.message = error.message();
    }
    result.run.warnings = warnings.str();
    if (collector) {
        collector->close();
        result.writeOk = !collector->failed();
        result.writeError = collector->error();
    }
    result.data = readTextFile(dataPath);
    return result;
}

struct CollectCacheResult {
    CollectResult collect;
    bool cacheHit = false;
    bool cacheWritten = false;
};

CollectCacheResult collectWithCache(const std::string& sourcePath, const std::string& source,
                                    const std::string& dataPath, bool accessibleMemory = false) {
    CollectCacheResult result;
    std::ostringstream out;
    std::ostringstream warnings;
    std::unique_ptr<DataCollector> collector;
    try {
        Lexer lexer(source);
        std::vector<Token> tokens = lexer.tokenize();
        Parser parser(std::move(tokens));
        Program program = parser.parseProgram();
        CacheConfig cacheConfig;
        cacheConfig.accessibleMemory = accessibleMemory;
        RiskAnalysisOptions riskOptions;
        riskOptions.warnings = &warnings;
        RiskAnalyzer riskAnalyzer;
        std::vector<FunctionPreconditions> preconditions;
        RiskAnalysisResult risk;
        bool cacheHit = false;
        CacheLoadResult loaded = readCache(sourcePath, source, cacheConfig, program);
        if (loaded.status == CacheStatus::Hit) {
            preconditions = loaded.analysis.preconditions;
            risk = riskAnalyzer.analyzeWithCached(program, preconditions,
                                                  loaded.analysis.riskPoints, riskOptions);
            if (risk.cacheConsistent) cacheHit = true;
            else {
                preconditions.clear();
                risk = RiskAnalysisResult();
            }
        }
        if (!cacheHit) {
            Analyzer analyzer;
            analyzer.analyze(program, true, accessibleMemory);
            PreconditionAnalyzer preconditionAnalyzer;
            preconditions = preconditionAnalyzer.collect(program);
            risk = riskAnalyzer.analyzeDetailed(program, preconditions, riskOptions);
            CachedAnalysis analysis =
                buildCachedAnalysis(program, preconditions, risk, true);
            result.cacheWritten = writeCache(sourcePath, source, cacheConfig, analysis);
        }
        result.cacheHit = cacheHit;
        collector = std::make_unique<DataCollector>(risk.points);
        if (!collector->open(dataPath, result.collect.openError)) {
            result.collect.openOk = false;
            return result;
        }
        result.collect.openOk = true;
        InterpreterOptions options;
        options.warnings = &warnings;
        options.sourcePath = sourcePath;
        options.preconditions = &preconditions;
        options.dataCollector = collector.get();
        Interpreter interpreter(out, options);
        interpreter.run(program);
        result.collect.run.ok = true;
        result.collect.run.output = out.str();
    } catch (const RahaError& error) {
        result.collect.run.hasError = true;
        result.collect.run.phase = error.phase();
        result.collect.run.line = error.line();
        result.collect.run.col = error.col();
        result.collect.run.message = error.message();
    }
    result.collect.run.warnings = warnings.str();
    if (collector) {
        collector->close();
        result.collect.writeOk = !collector->failed();
        result.collect.writeError = collector->error();
    }
    result.collect.data = readTextFile(dataPath);
    return result;
}

const char* kAllKindsSource =
    "accessibleMemory = true\n"
    "function helper(int x) {\n"
    "    return x + 1\n"
    "}\n"
    "function demo(int n) {\n"
    "    values = [10, 20, 30]\n"
    "    i = n\n"
    "    print(values[i])\n"
    "    print(10 / n)\n"
    "    x = 7\n"
    "    p = &x\n"
    "    print(*p)\n"
    "    print(helper(n))\n"
    "    goto done\n"
    "label done:\n"
    "    h = alloc(n)\n"
    "    free(h)\n"
    "    autofree a = alloc(n)\n"
    "    free(a)\n"
    "}\n"
    "demo(2)\n";

}  // namespace

TEST_CASE(data_collector_jsonl_format_and_escaping) {
    TempDirectory dir("data_collector_escape");
    RiskPointRecord point;
    point.section = "function main()";
    point.kind = RiskPointKind::ArrayIndex;
    point.line = 5;
    point.col = 9;
    point.text = "arr[\"x\"]\\\t";
    point.features.values[kRiskFeatureArray] = 1;
    point.heuristicScore = 8;
    point.nnScore = 7;
    point.finalScore = 8;

    DataCollector collector({point});
    std::string error;
    const std::string path = dir.file("escape.jsonl");
    CHECK(collector.open(path, error));
    collector.beginRun();
    collector.pushPoint("main", RiskPointKind::ArrayIndex, 5, 9);
    collector.completePoint();
    collector.close();
    CHECK(!collector.failed());

    const std::string expected =
        R"({"line":5,"function":"main","point":"arr[\"x\"]\\\t","kind":"array","features":[1,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0],"heuristic":8,"nn":7,"final":8,"zone":"boundary","outcome":"none","effect":"none"})"
        "\n";
    CHECK_EQ(readTextFile(path), expected);
}

TEST_CASE(data_collector_collects_all_eight_kinds_in_execution_order) {
    TempDirectory dir("data_collector_all_kinds");
    const std::string path = dir.file("all.jsonl");
    CollectResult result = collectSource(kAllKindsSource, path);
    CHECK(result.openOk);
    CHECK(result.writeOk);
    raha_test::expectOutputOnly(result.run, "30\n5\n7\n3\n", __FILE__, __LINE__);
    CHECK_EQ(result.run.warnings, std::string());

    const std::vector<std::string> lines = splitLines(result.data);
    const char* expectedKinds[] = {"array", "division", "dereference", "call", "goto",
                                   "alloc", "free", "autofree", "free", "call"};
    CHECK_EQ(lines.size(), std::size_t(10));
    for (std::size_t i = 0; i < lines.size() && i < 10; ++i) {
        CHECK_CONTAINS(lines[i], std::string("\"kind\":\"") + expectedKinds[i] + "\"");
        CHECK_CONTAINS(lines[i], "\"outcome\":\"none\"");
        CHECK_CONTAINS(lines[i], "\"effect\":\"none\"");
        CHECK_CONTAINS(lines[i], "\"function\":");
        CHECK_CONTAINS(lines[i], "\"features\":[");
    }
    CHECK_CONTAINS(lines[0], "\"function\":\"demo\"");
    CHECK_CONTAINS(lines[9], "\"function\":null");
    CHECK_CONTAINS(lines[5], "\"line\":16");
    CHECK_CONTAINS(lines[7], "\"line\":18");
}

TEST_CASE(data_collector_guard_effect_preserves_oob_error) {
    TempDirectory dir("data_collector_guard");
    const std::string source = readExample("61_collect_guard_oob.rh");
    const std::string guardPath = dir.file("guard.jsonl");
    CollectResult guard = collectSource(source, guardPath);
    CHECK(guard.openOk);
    CHECK(!guard.run.ok);
    CHECK(guard.run.hasError);
    raha_test::expectError(guard.run, ErrorPhase::Guard, 2,
                           "array index guard failed at top level: index 5 out of bounds",
                           __FILE__, __LINE__);
    const std::vector<std::string> guardLines = splitLines(guard.data);
    CHECK_EQ(guardLines.size(), std::size_t(1));
    if (!guardLines.empty()) {
        CHECK_CONTAINS(guardLines[0], "\"line\":2");
        CHECK_CONTAINS(guardLines[0], "\"function\":null");
        CHECK_CONTAINS(guardLines[0], "\"kind\":\"array\"");
        CHECK_CONTAINS(guardLines[0], "\"outcome\":\"guard\"");
        CHECK_CONTAINS(
            guardLines[0],
            "\"effect\":\"guard:array index guard failed at top level: index 5 out of bounds for array of length 3\"");
    }

    CollectConfig noGuards;
    noGuards.guardsEnabled = false;
    const std::string fatalPath = dir.file("fatal.jsonl");
    CollectResult fatal = collectSource(source, fatalPath, noGuards);
    CHECK(fatal.openOk);
    CHECK(!fatal.run.ok);
    raha_test::expectError(fatal.run, ErrorPhase::Runtime, 2,
                           "array index out of bounds: index 5 for length 3", __FILE__,
                           __LINE__);
    CHECK_CONTAINS(fatal.data, "\"outcome\":\"fatal\"");
    CHECK_CONTAINS(fatal.data,
                   "\"effect\":\"fatal:array index out of bounds: index 5 for length 3\"");
}

TEST_CASE(data_collector_free_guard_effect_preserves_double_free_error) {
    TempDirectory dir("data_collector_free_guard");
    const std::string source =
        "accessibleMemory = true\n"
        "h = alloc(8)\n"
        "free(h)\n"
        "free(h)\n";
    CollectResult result = collectSource(source, dir.file("free_guard.jsonl"));
    CHECK(result.openOk);
    CHECK(!result.run.ok);
    raha_test::expectError(result.run, ErrorPhase::Guard, 4,
                           "free guard failed at top level: double free of handle", __FILE__,
                           __LINE__);
    const std::vector<std::string> lines = splitLines(result.data);
    CHECK_EQ(lines.size(), std::size_t(3));
    if (lines.size() == 3) {
        CHECK_CONTAINS(lines[0], "\"kind\":\"alloc\"");
        CHECK_CONTAINS(lines[0], "\"outcome\":\"none\"");
        CHECK_CONTAINS(lines[1], "\"kind\":\"free\"");
        CHECK_CONTAINS(lines[1], "\"outcome\":\"none\"");
        CHECK_CONTAINS(lines[2], "\"kind\":\"free\"");
        CHECK_CONTAINS(lines[2], "\"line\":4");
        CHECK_CONTAINS(lines[2], "\"outcome\":\"guard\"");
        CHECK_CONTAINS(lines[2],
                       "\"effect\":\"guard:free guard failed at top level: double free of handle\"");
    }

    CollectConfig noGuards;
    noGuards.guardsEnabled = false;
    CollectResult unguarded = collectSource(source, dir.file("free_guard_no_guards.jsonl"), noGuards);
    CHECK(unguarded.openOk);
    CHECK(!unguarded.run.ok);
    raha_test::expectError(unguarded.run, ErrorPhase::Guard, 4,
                           "free guard failed at top level: double free of handle", __FILE__,
                           __LINE__);
    CHECK_EQ(unguarded.data, result.data);
}

TEST_CASE(data_collector_leak_uses_separate_records) {
    TempDirectory dir("data_collector_leak");
    const std::string source = readExample("47_memory_leak.rh");
    CollectResult normal = collectSource(source, dir.file("normal.jsonl"));
    CHECK(normal.openOk);
    CHECK(normal.run.ok);
    raha_test::expectOutputOnly(normal.run, "1\n", __FILE__, __LINE__);
    CHECK_CONTAINS(normal.run.warnings, "[leak] line 2: allocated 1024 bytes");
    const std::vector<std::string> lines = splitLines(normal.data);
    CHECK_EQ(lines.size(), std::size_t(4));
    if (lines.size() == 4) {
        CHECK_CONTAINS(lines[0], "\"kind\":\"alloc\"");
        CHECK_CONTAINS(lines[0], "\"outcome\":\"none\"");
        CHECK_CONTAINS(lines[1], "\"kind\":\"autofree\"");
        CHECK_CONTAINS(lines[1], "\"outcome\":\"none\"");
        CHECK_CONTAINS(lines[2], "\"kind\":\"alloc\"");
        CHECK_CONTAINS(lines[2], "\"outcome\":\"leak\"");
        CHECK_CONTAINS(lines[2], "\"effect\":\"leak:1024 bytes\"");
        CHECK_CONTAINS(lines[3], "\"kind\":\"autofree\"");
        CHECK_CONTAINS(lines[3], "\"outcome\":\"leak\"");
        CHECK_CONTAINS(lines[3], "\"effect\":\"leak:512 bytes\"");
    }

    CollectConfig noGc;
    noGc.gcEnabled = false;
    CollectResult noGcResult = collectSource(source, dir.file("no_gc.jsonl"), noGc);
    CHECK(noGcResult.run.ok);
    CHECK_EQ(noGcResult.run.warnings, std::string());
    CHECK_EQ(noGcResult.data, normal.data);

    CollectConfig warnOnly;
    warnOnly.gcWarnOnly = true;
    CollectResult warnOnlyResult = collectSource(source, dir.file("warn_only.jsonl"), warnOnly);
    CHECK(warnOnlyResult.run.ok);
    CHECK_EQ(warnOnlyResult.run.warnings, normal.run.warnings);
    CHECK_EQ(warnOnlyResult.data, normal.data);

    const std::string fatalSource =
        "accessibleMemory = true\n"
        "h = alloc(64)\n"
        "values = [1, 2, 3]\n"
        "print(values[5])\n";
    CollectResult fatalResult = collectSource(fatalSource, dir.file("fatal_no_leak.jsonl"));
    CHECK(!fatalResult.run.ok);
    raha_test::expectError(fatalResult.run, ErrorPhase::Guard, 4,
                           "array index guard failed at top level: index 5 out of bounds",
                           __FILE__, __LINE__);
    const std::vector<std::string> fatalLines = splitLines(fatalResult.data);
    CHECK_EQ(fatalLines.size(), std::size_t(2));
    if (fatalLines.size() == 2) {
        CHECK_CONTAINS(fatalLines[0], "\"kind\":\"alloc\"");
        CHECK_CONTAINS(fatalLines[0], "\"outcome\":\"none\"");
        CHECK_CONTAINS(fatalLines[1], "\"kind\":\"array\"");
        CHECK_CONTAINS(fatalLines[1], "\"outcome\":\"guard\"");
    }
    CHECK(fatalResult.data.find("\"outcome\":\"leak\"") == std::string::npos);
}

TEST_CASE(data_collector_recover_effect_and_strict_fatal) {
    TempDirectory dir("data_collector_recover");
    const std::string source = readExample("63_collect_recover.rh");
    CollectResult result = collectSource(source, dir.file("recover.jsonl"));
    CHECK(result.openOk);
    CHECK(result.run.ok);
    raha_test::expectOutputOnly(result.run, "10\n", __FILE__, __LINE__);
    CHECK_CONTAINS(result.run.warnings, "[recover]");
    const std::vector<std::string> lines = splitLines(result.data);
    CHECK_EQ(lines.size(), std::size_t(1));
    if (!lines.empty()) {
        CHECK_CONTAINS(lines[0], "\"kind\":\"array\"");
        CHECK_CONTAINS(lines[0], "\"outcome\":\"recover\"");
        CHECK_CONTAINS(lines[0], "\"effect\":\"recover:undefined variable 'missing'\"");
    }

    CollectConfig strict;
    strict.strict = true;
    CollectResult strictResult = collectSource(source, dir.file("strict.jsonl"), strict);
    CHECK(!strictResult.run.ok);
    raha_test::expectError(strictResult.run, ErrorPhase::Strict, 2,
                           "undefined variable 'missing'", __FILE__, __LINE__);
    CHECK_CONTAINS(strictResult.data, "\"outcome\":\"fatal\"");
    CHECK_CONTAINS(strictResult.data, "\"effect\":\"fatal:undefined variable 'missing'\"");
}

TEST_CASE(data_collector_does_not_change_healthy_output_or_warnings) {
    TempDirectory dir("data_collector_healthy");
    const std::string source = readExample("60_collect_healthy.rh");
    CollectResult collected = collectSource(source, dir.file("healthy.jsonl"));
    CHECK(collected.openOk);
    raha_test::RunOutcome plain = raha_test::runSource(source);
    CHECK(plain.ok);
    CHECK(collected.run.ok);
    CHECK_EQ(collected.run.output, plain.output);
    CHECK_EQ(collected.run.warnings, plain.warnings);
    raha_test::expectOutputOnly(collected.run, "20\n", __FILE__, __LINE__);
    const std::vector<std::string> lines = splitLines(collected.data);
    CHECK_EQ(lines.size(), std::size_t(1));
    if (!lines.empty()) {
        CHECK_CONTAINS(lines[0], "\"kind\":\"array\"");
        CHECK_CONTAINS(lines[0], "\"outcome\":\"none\"");
        CHECK_CONTAINS(lines[0], "\"effect\":\"none\"");
    }
}

TEST_CASE(data_collector_is_deterministic_across_runs) {
    TempDirectory dir("data_collector_determinism");
    CollectResult first = collectSource(kAllKindsSource, dir.file("first.jsonl"));
    CollectResult second = collectSource(kAllKindsSource, dir.file("second.jsonl"));
    CHECK(first.run.ok);
    CHECK(second.run.ok);
    CHECK(!first.data.empty());
    CHECK_EQ(first.data, second.data);
    CHECK_EQ(first.run.output, second.run.output);
    CHECK_EQ(first.run.warnings, second.run.warnings);
}

TEST_CASE(data_collector_cache_miss_and_hit_produce_same_data) {
    TempDirectory dir("data_collector_cache");
    const std::string source = readExample("60_collect_healthy.rh");
    const std::string sourcePath = dir.file("cached.rh");
    std::ofstream out(sourcePath, std::ios::binary);
    out << source;
    out.close();

    const std::string missPath = dir.file("miss.jsonl");
    CollectCacheResult miss = collectWithCache(sourcePath, source, missPath);
    CHECK(miss.collect.openOk);
    CHECK(miss.cacheWritten);
    CHECK(!miss.cacheHit);
    CHECK(miss.collect.run.ok);
    CHECK(!miss.collect.data.empty());

    const std::string hitPath = dir.file("hit.jsonl");
    CollectCacheResult hit = collectWithCache(sourcePath, source, hitPath);
    CHECK(hit.collect.openOk);
    CHECK(hit.cacheHit);
    CHECK(!hit.cacheWritten);
    CHECK(hit.collect.run.ok);
    CHECK_EQ(hit.collect.run.output, miss.collect.run.output);
    CHECK_EQ(hit.collect.run.warnings, miss.collect.run.warnings);
    CHECK_EQ(hit.collect.data, miss.collect.data);
}

TEST_CASE(data_collector_unwritable_path_and_version_unchanged) {
    TempDirectory dir("data_collector_unwritable");
    RiskPointRecord point;
    point.section = "top level";
    point.kind = RiskPointKind::ArrayIndex;
    point.line = 1;
    point.col = 1;
    point.text = "values[0]";
    point.features.values[kRiskFeatureArray] = 1;
    point.heuristicScore = 1;
    point.nnScore = 1;
    point.finalScore = 1;
    DataCollector collector({point});
    std::string error;
    const std::string missingParent = (dir.path / "missing_dir" / "data.jsonl").string();
    CHECK(!collector.open(missingParent, error));
    CHECK(collector.failed());
    CHECK_CONTAINS(error, "cannot open data file");
    CHECK_CONTAINS(error, missingParent);
    std::string writeError;
    DataCollector nestedCollector({point});
    CHECK(nestedCollector.open(dir.file("ok.jsonl"), writeError));
    nestedCollector.beginRun();
    nestedCollector.pushPoint("", RiskPointKind::ArrayIndex, 1, 1);
    nestedCollector.completePoint();
    nestedCollector.close();
    CHECK(!nestedCollector.failed());
    CHECK_EQ(kRiskNnVersion, 2);
}
