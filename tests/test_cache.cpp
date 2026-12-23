#include "test_util.hpp"

#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

namespace {

raha::Program parseProgram(const std::string& source) {
    raha::Lexer lexer(source);
    std::vector<raha::Token> tokens = lexer.tokenize();
    raha::Parser parser(std::move(tokens));
    return parser.parseProgram();
}

std::string readBytes(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void writeBytes(const std::string& path, const std::string& data) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(data.data(), static_cast<std::streamsize>(data.size()));
}

struct PreparedAnalysis {
    std::vector<raha::FunctionPreconditions> preconditions;
    std::string riskReport;
    raha::CachedAnalysis analysis;
};

PreparedAnalysis prepareAnalysis(const raha::Program& program, bool guardsEnabled) {
    raha::Analyzer analyzer;
    analyzer.analyze(program, true);
    raha::PreconditionAnalyzer preconditionAnalyzer;
    PreparedAnalysis prepared;
    prepared.preconditions = preconditionAnalyzer.collect(program);
    raha::RiskAnalyzer riskAnalyzer;
    const raha::RiskAnalysisResult risk =
        riskAnalyzer.analyzeDetailed(program, prepared.preconditions);
    prepared.riskReport = risk.report;
    prepared.analysis =
        raha::buildCachedAnalysis(program, prepared.preconditions, risk, guardsEnabled);
    return prepared;
}

void checkSameRequirements(const raha::FunctionPreconditions& expected,
                           const raha::FunctionPreconditions& actual) {
    CHECK_EQ(actual.functionName, expected.functionName);
    CHECK_EQ(actual.parameters, expected.parameters);
    CHECK_EQ(actual.requirements.size(), expected.requirements.size());
    const std::size_t count =
        expected.requirements.size() < actual.requirements.size()
            ? expected.requirements.size()
            : actual.requirements.size();
    for (std::size_t i = 0; i < count; ++i) {
        const auto& a = expected.requirements[i];
        const auto& b = actual.requirements[i];
        CHECK_EQ(static_cast<int>(b.kind), static_cast<int>(a.kind));
        CHECK_EQ(b.text, a.text);
        CHECK_EQ(b.parameter, a.parameter);
        CHECK_EQ(static_cast<int>(b.upperKind), static_cast<int>(a.upperKind));
        CHECK_EQ(b.upperName, a.upperName);
        CHECK_EQ(b.upperLength, a.upperLength);
        CHECK_EQ(b.entryCheckable, a.entryCheckable);
        CHECK_EQ(b.expressionLine, a.expressionLine);
        CHECK_EQ(b.expressionCol, a.expressionCol);
        if (a.expression == nullptr) {
            CHECK(b.expression == nullptr);
        } else {
            CHECK(b.expression != nullptr);
            if (b.expression != nullptr) {
                CHECK_EQ(b.expression->line, b.expressionLine);
                CHECK_EQ(b.expression->col, b.expressionCol);
            }
        }
    }
}

void checkSameAnalysis(const PreparedAnalysis& expected, const raha::CachedAnalysis& actual) {
    CHECK_EQ(actual.riskReport, expected.riskReport);
    CHECK_EQ(actual.riskPoints.size(), expected.analysis.riskPoints.size());
    const std::size_t riskCount =
        expected.analysis.riskPoints.size() < actual.riskPoints.size()
            ? expected.analysis.riskPoints.size()
            : actual.riskPoints.size();
    for (std::size_t i = 0; i < riskCount; ++i) {
        const auto& a = expected.analysis.riskPoints[i];
        const auto& b = actual.riskPoints[i];
        CHECK_EQ(b.section, a.section);
        CHECK_EQ(static_cast<int>(b.kind), static_cast<int>(a.kind));
        CHECK_EQ(b.line, a.line);
        CHECK_EQ(b.col, a.col);
        CHECK_EQ(b.text, a.text);
        CHECK(b.features.values == a.features.values);
        CHECK_EQ(b.features.line, a.features.line);
        CHECK_EQ(b.features.col, a.features.col);
        CHECK_EQ(b.features.text, a.features.text);
        CHECK_EQ(b.heuristicScore, a.heuristicScore);
        CHECK_EQ(b.nnScore, a.nnScore);
        CHECK_EQ(b.finalScore, a.finalScore);
    }
    CHECK_EQ(actual.preconditions.size(), expected.preconditions.size());
    const std::size_t count = expected.preconditions.size() < actual.preconditions.size()
                                  ? expected.preconditions.size()
                                  : actual.preconditions.size();
    for (std::size_t i = 0; i < count; ++i) {
        checkSameRequirements(expected.preconditions[i], actual.preconditions[i]);
    }
    CHECK_EQ(actual.guardDecisions.size(), expected.analysis.guardDecisions.size());
    const std::size_t decisionCount =
        expected.analysis.guardDecisions.size() < actual.guardDecisions.size()
            ? expected.analysis.guardDecisions.size()
            : actual.guardDecisions.size();
    for (std::size_t i = 0; i < decisionCount; ++i) {
        const auto& a = expected.analysis.guardDecisions[i];
        const auto& b = actual.guardDecisions[i];
        CHECK_EQ(static_cast<int>(b.kind), static_cast<int>(a.kind));
        CHECK_EQ(b.functionName, a.functionName);
        CHECK_EQ(b.line, a.line);
        CHECK_EQ(b.col, a.col);
        CHECK_EQ(b.detail, a.detail);
    }
    CHECK_EQ(actual.memoryAnalysis.size(), expected.analysis.memoryAnalysis.size());
    const std::size_t memoryCount =
        expected.analysis.memoryAnalysis.size() < actual.memoryAnalysis.size()
            ? expected.analysis.memoryAnalysis.size()
            : actual.memoryAnalysis.size();
    for (std::size_t i = 0; i < memoryCount; ++i) {
        const auto& a = expected.analysis.memoryAnalysis[i];
        const auto& b = actual.memoryAnalysis[i];
        CHECK_EQ(static_cast<int>(b.kind), static_cast<int>(a.kind));
        CHECK_EQ(b.functionName, a.functionName);
        CHECK_EQ(b.line, a.line);
        CHECK_EQ(b.col, a.col);
        CHECK_EQ(b.variable, a.variable);
        CHECK_EQ(b.detail, a.detail);
    }
}

std::string cacheFileFor(const std::string& sourcePath, const std::string& source,
                         const raha::CacheConfig& config,
                         const raha::CacheKeyInputs& inputs = raha::CacheKeyInputs()) {
    return raha::cacheFilePath(sourcePath, raha::cacheKeyHex(source, config, inputs));
}

bool containsDecisionKind(const raha::CachedAnalysis& analysis, raha::GuardDecisionKind kind) {
    for (const auto& decision : analysis.guardDecisions) {
        if (decision.kind == kind) return true;
    }
    return false;
}

}

TEST_CASE(cache_sha256_known_vectors) {
    CHECK_EQ(raha::sha256Hex(""),
             "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK_EQ(raha::sha256Hex("abc"),
             "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK_EQ(raha::sha256Hex("The quick brown fox jumps over the lazy dog"),
             "d7a8fbb307d7809469ca9abcb0082e4f8d5651e46d3cdb762d02d0bf37c9e592");
}

TEST_CASE(cache_key_changes_with_content_version_thresholds_and_config) {
    const std::string source = "print(1)\n";
    raha::CacheConfig config;
    const raha::CacheKeyBytes base = raha::computeCacheKey(source, config);
    CHECK(base == raha::computeCacheKey(source, config));
    const std::string baseHex = raha::cacheKeyHex(source, config);
    CHECK_EQ(baseHex.size(), static_cast<std::size_t>(64));
    for (char c : baseHex) {
        CHECK((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'));
    }

    CHECK(base != raha::computeCacheKey("print(2)\n", config));

    raha::CacheConfig changed = config;
    changed.guardsEnabled = false;
    CHECK(base != raha::computeCacheKey(source, changed));
    changed = config;
    changed.strict = true;
    CHECK(base != raha::computeCacheKey(source, changed));
    changed = config;
    changed.startName = "main";
    CHECK(base != raha::computeCacheKey(source, changed));

    raha::CacheKeyInputs inputs;
    inputs.interpreterVersion = "raha-test-version";
    CHECK(base != raha::computeCacheKey(source, config, inputs));
    inputs = raha::CacheKeyInputs();
    inputs.heuristicVersion = 2;
    CHECK(base != raha::computeCacheKey(source, config, inputs));
    inputs = raha::CacheKeyInputs();
    inputs.nnVersion = 3;
    CHECK(base != raha::computeCacheKey(source, config, inputs));
    inputs = raha::CacheKeyInputs();
    inputs.boundaryThreshold = 8;
    CHECK(base != raha::computeCacheKey(source, config, inputs));
    inputs = raha::CacheKeyInputs();
    inputs.highThreshold = 10;
    CHECK(base != raha::computeCacheKey(source, config, inputs));
    inputs = raha::CacheKeyInputs();
    inputs.formatVersion = 5;
    CHECK(base != raha::computeCacheKey(source, config, inputs));
}

TEST_CASE(cache_binary_roundtrip_and_expression_rebinding) {
    raha_test::TempDirectory directory("cache_roundtrip");
    const std::string path = directory.file("sample.rh");
    const std::string source =
        "function get(array arr, int i) {\n"
        "    return arr[i]\n"
        "}\n"
        "\n"
        "function divide(x, y) {\n"
        "    return x / y\n"
        "}\n"
        "\n"
        "values = [1, 2, 3]\n"
        "print(get(values, 1))\n"
        "print(divide(6, 2))\n";
    raha::Program original = parseProgram(source);
    PreparedAnalysis prepared = prepareAnalysis(original, true);
    CHECK(!prepared.preconditions.empty());
    CHECK(prepared.riskReport.find("function get(arr, i):") != std::string::npos);
    CHECK(containsDecisionKind(prepared.analysis, raha::GuardDecisionKind::ArrayIndex));
    CHECK(containsDecisionKind(prepared.analysis, raha::GuardDecisionKind::Division));
    CHECK(containsDecisionKind(prepared.analysis, raha::GuardDecisionKind::Entry));

    raha::CacheConfig config;
    CHECK(raha::writeCache(path, source, config, prepared.analysis));
    const std::string cacheFile = cacheFileFor(path, source, config);
    CHECK(std::filesystem::exists(cacheFile));
    const std::string bytes = readBytes(cacheFile);
    CHECK(bytes.size() > static_cast<std::size_t>(84));
    CHECK_EQ(bytes.substr(0, 8), "RAHACACH");
    CHECK(bytes.find(directory.path.string()) == std::string::npos);
    CHECK(bytes.find("sample.rh") == std::string::npos);

    raha::Program fresh = parseProgram(source);
    raha::CacheLoadResult loaded = raha::readCache(path, source, config, fresh);
    CHECK(loaded.status == raha::CacheStatus::Hit);
    checkSameAnalysis(prepared, loaded.analysis);
    raha::RiskAnalyzer riskAnalyzer;
    CHECK_EQ(riskAnalyzer.analyze(fresh, loaded.analysis.preconditions), prepared.riskReport);

    PreparedAnalysis preparedNoGuards = prepareAnalysis(original, false);
    CHECK(preparedNoGuards.analysis.guardDecisions.empty());
    raha::CacheConfig noGuardsConfig;
    noGuardsConfig.guardsEnabled = false;
    CHECK(raha::writeCache(path, source, noGuardsConfig, preparedNoGuards.analysis));
    raha::Program freshNoGuards = parseProgram(source);
    raha::CacheLoadResult loadedNoGuards =
        raha::readCache(path, source, noGuardsConfig, freshNoGuards);
    CHECK(loadedNoGuards.status == raha::CacheStatus::Hit);
    CHECK(loadedNoGuards.analysis.guardDecisions.empty());
    checkSameAnalysis(preparedNoGuards, loadedNoGuards.analysis);
}

TEST_CASE(cache_corruption_and_stale_files_fall_back) {
    raha_test::TempDirectory directory("cache_corruption");
    const std::string path = directory.file("sample.rh");
    const std::string source =
        "function get(array arr, int i) {\n"
        "    return arr[i]\n"
        "}\n"
        "values = [4, 5, 6]\n"
        "print(get(values, 0))\n";
    raha::Program program = parseProgram(source);
    PreparedAnalysis prepared = prepareAnalysis(program, true);
    raha::CacheConfig config;
    CHECK(raha::writeCache(path, source, config, prepared.analysis));
    const std::string cacheFile = cacheFileFor(path, source, config);
    const std::string valid = readBytes(cacheFile);
    CHECK(valid.size() > 84);

    std::string corrupted = valid;
    corrupted[corrupted.size() - 1] = static_cast<char>(corrupted.back() ^ 0x5A);
    writeBytes(cacheFile, corrupted);
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh).status ==
              raha::CacheStatus::Invalid);
    }

    corrupted = valid;
    corrupted[0] = static_cast<char>(corrupted[0] ^ 0x01);
    writeBytes(cacheFile, corrupted);
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh).status ==
              raha::CacheStatus::Invalid);
    }

    corrupted = valid;
    corrupted[40] = static_cast<char>(corrupted[40] ^ 0x7F);
    writeBytes(cacheFile, corrupted);
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh).status ==
              raha::CacheStatus::Invalid);
    }

    writeBytes(cacheFile, valid.substr(0, valid.size() / 2));
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh).status ==
              raha::CacheStatus::Invalid);
    }

    writeBytes(cacheFile, valid + "x");
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh).status ==
              raha::CacheStatus::Invalid);
    }

    std::filesystem::remove(cacheFile);
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh).status ==
              raha::CacheStatus::Miss);
    }

    CHECK(raha::writeCache(path, source, config, prepared.analysis));
    const std::string differentSource =
        "function get(array arr, int i) {\n"
        "    return arr[i]\n"
        "}\n"
        "values = [9, 8]\n"
        "print(get(values, 0))\n";
    {
        raha::Program fresh = parseProgram(differentSource);
        CHECK(raha::readCache(path, differentSource, config, fresh).status ==
              raha::CacheStatus::Miss);
    }
    const std::string staleTarget = cacheFileFor(path, differentSource, config);
    writeBytes(staleTarget, readBytes(cacheFile));
    {
        raha::Program fresh = parseProgram(differentSource);
        CHECK(raha::readCache(path, differentSource, config, fresh).status ==
              raha::CacheStatus::Invalid);
    }
}

TEST_CASE(cache_config_version_and_path_handling) {
    raha_test::TempDirectory directory("cache_config");
    const std::string path = directory.file("sample.rh");
    const std::string source = "print(3)\n";
    raha::Program program = parseProgram(source);
    PreparedAnalysis prepared = prepareAnalysis(program, true);
    raha::CacheConfig config;
    CHECK(raha::writeCache(path, source, config, prepared.analysis));

    raha::CacheConfig changed = config;
    changed.guardsEnabled = false;
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, changed, fresh).status ==
              raha::CacheStatus::Miss);
    }
    changed = config;
    changed.strict = true;
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, changed, fresh).status ==
              raha::CacheStatus::Miss);
    }
    changed = config;
    changed.startName = "entry";
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, changed, fresh).status ==
              raha::CacheStatus::Miss);
    }

    raha::CacheKeyInputs inputs;
    inputs.interpreterVersion = "raha-other";
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh, inputs).status ==
              raha::CacheStatus::Miss);
    }
    inputs = raha::CacheKeyInputs();
    inputs.heuristicVersion = 2;
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh, inputs).status ==
              raha::CacheStatus::Miss);
    }
    inputs = raha::CacheKeyInputs();
    inputs.nnVersion = 3;
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh, inputs).status ==
              raha::CacheStatus::Miss);
    }
    inputs = raha::CacheKeyInputs();
    inputs.boundaryThreshold = 8;
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh, inputs).status ==
              raha::CacheStatus::Miss);
    }
    inputs = raha::CacheKeyInputs();
    inputs.highThreshold = 10;
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh, inputs).status ==
              raha::CacheStatus::Miss);
    }
    inputs = raha::CacheKeyInputs();
    inputs.formatVersion = 5;
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh, inputs).status ==
              raha::CacheStatus::Miss);
    }
    const std::string oldFile = cacheFileFor(path, source, config);
    const std::string newFile = cacheFileFor(path, source, config, inputs);
    writeBytes(newFile, readBytes(oldFile));
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh, inputs).status ==
              raha::CacheStatus::Invalid);
    }

    const std::string otherDirectory = directory.file("other");
    std::filesystem::create_directories(otherDirectory);
    const std::string otherPath = (std::filesystem::path(otherDirectory) / "moved.rh").string();
    std::filesystem::create_directories(raha::cacheDirectoryPath(otherPath));
    std::filesystem::copy_file(oldFile, cacheFileFor(otherPath, source, config));
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(otherPath, source, config, fresh).status ==
              raha::CacheStatus::Hit);
    }
}

TEST_CASE(cache_clear_removes_directory) {
    raha_test::TempDirectory directory("cache_clear");
    const std::string path = directory.file("sample.rh");
    const std::string source = "print(1)\n";
    raha::Program program = parseProgram(source);
    PreparedAnalysis prepared = prepareAnalysis(program, true);
    raha::CacheConfig config;
    CHECK(raha::writeCache(path, source, config, prepared.analysis));
    const std::string cacheDirectory = raha::cacheDirectoryPath(path);
    CHECK(std::filesystem::exists(cacheDirectory));
    CHECK(raha::clearCache(path));
    CHECK(!std::filesystem::exists(cacheDirectory));
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh).status ==
              raha::CacheStatus::Miss);
    }
    CHECK(raha::clearCache(path));
}

TEST_CASE(cache_healthy_behavior_matches_without_cache) {
    raha_test::TempDirectory directory("cache_healthy");
    const std::string path = directory.file("healthy.rh");
    const std::string source =
        "function get(array arr, int i) {\n"
        "    return arr[i]\n"
        "}\n"
        "\n"
        "function divide(x, y) {\n"
        "    return x / y\n"
        "}\n"
        "\n"
        "values = [10, 20, 30]\n"
        "print(get(values, 1))\n"
        "print(divide(20, 4))\n";
    raha_test::RunOutcome baseline = raha_test::runSource(source);
    raha_test::expectOutput(baseline, "20\n5\n", __FILE__, __LINE__);

    raha_test::CachedRunResult first = raha_test::runSourceWithCache(path, source);
    raha_test::expectOutput(first.run, "20\n5\n", __FILE__, __LINE__);
    CHECK(first.cacheStatus == raha::CacheStatus::Miss);
    CHECK(!first.cacheHit);
    CHECK(first.cacheWritten);
    const std::string cacheFile = cacheFileFor(path, source, raha::CacheConfig());
    CHECK(std::filesystem::exists(cacheFile));
    const std::string firstBytes = readBytes(cacheFile);

    raha_test::CachedRunResult second = raha_test::runSourceWithCache(path, source);
    raha_test::expectOutput(second.run, "20\n5\n", __FILE__, __LINE__);
    CHECK(second.cacheStatus == raha::CacheStatus::Hit);
    CHECK(second.cacheHit);
    CHECK(!second.cacheWritten);
    CHECK_EQ(second.run.output, first.run.output);
    CHECK_EQ(second.run.warnings, first.run.warnings);
    CHECK_EQ(readBytes(cacheFile), firstBytes);

    raha_test::CachedRunResult noCache =
        raha_test::runSourceWithCache(path, source, true, false, {}, true);
    raha_test::expectOutput(noCache.run, "20\n5\n", __FILE__, __LINE__);
    CHECK(!noCache.cacheHit);
    CHECK(!noCache.cacheWritten);
    CHECK_EQ(noCache.run.output, first.run.output);
    CHECK_EQ(noCache.run.warnings, first.run.warnings);
    CHECK_EQ(readBytes(cacheFile), firstBytes);

    std::string corrupted = firstBytes;
    corrupted[corrupted.size() - 1] = static_cast<char>(corrupted.back() ^ 0x33);
    writeBytes(cacheFile, corrupted);
    raha_test::CachedRunResult noCacheCorrupt =
        raha_test::runSourceWithCache(path, source, true, false, {}, true);
    raha_test::expectOutput(noCacheCorrupt.run, "20\n5\n", __FILE__, __LINE__);
    CHECK(!noCacheCorrupt.cacheHit);
    CHECK(!noCacheCorrupt.cacheWritten);
    CHECK_EQ(readBytes(cacheFile), corrupted);

    raha_test::CachedRunResult repaired = raha_test::runSourceWithCache(path, source);
    raha_test::expectOutput(repaired.run, "20\n5\n", __FILE__, __LINE__);
    CHECK(repaired.cacheStatus == raha::CacheStatus::Invalid);
    CHECK(!repaired.cacheHit);
    CHECK(repaired.cacheWritten);
    CHECK_EQ(readBytes(cacheFile), firstBytes);

    raha_test::CachedRunResult afterRepair = raha_test::runSourceWithCache(path, source);
    raha_test::expectOutput(afterRepair.run, "20\n5\n", __FILE__, __LINE__);
    CHECK(afterRepair.cacheStatus == raha::CacheStatus::Hit);
    CHECK(afterRepair.cacheHit);

    raha_test::TempDirectory secondDirectory("cache_healthy_second");
    const std::string secondPath = secondDirectory.file("healthy.rh");
    raha_test::CachedRunResult deterministic =
        raha_test::runSourceWithCache(secondPath, source);
    raha_test::expectOutput(deterministic.run, "20\n5\n", __FILE__, __LINE__);
    CHECK(deterministic.cacheWritten);
    CHECK_EQ(readBytes(cacheFileFor(secondPath, source, raha::CacheConfig())), firstBytes);
}

TEST_CASE(cache_stale_source_and_config_changes_reanalyze) {
    raha_test::TempDirectory directory("cache_stale");
    const std::string path = directory.file("program.rh");
    const std::string source =
        "function doubleValue(int x) {\n"
        "    return x * 2\n"
        "}\n"
        "print(doubleValue(4))\n";
    raha_test::CachedRunResult first = raha_test::runSourceWithCache(path, source);
    raha_test::expectOutput(first.run, "8\n", __FILE__, __LINE__);
    CHECK(first.cacheStatus == raha::CacheStatus::Miss);
    CHECK(first.cacheWritten);
    raha_test::CachedRunResult second = raha_test::runSourceWithCache(path, source);
    CHECK(second.cacheStatus == raha::CacheStatus::Hit);
    raha_test::expectOutput(second.run, "8\n", __FILE__, __LINE__);

    const std::string changedSource =
        "function doubleValue(int x) {\n"
        "    return x * 2\n"
        "}\n"
        "print(doubleValue(5))\n";
    raha_test::CachedRunResult changed =
        raha_test::runSourceWithCache(path, changedSource);
    raha_test::expectOutput(changed.run, "10\n", __FILE__, __LINE__);
    CHECK(changed.cacheStatus == raha::CacheStatus::Miss);
    CHECK(!changed.cacheHit);
    CHECK(changed.cacheWritten);
    raha_test::CachedRunResult changedAgain =
        raha_test::runSourceWithCache(path, changedSource);
    CHECK(changedAgain.cacheStatus == raha::CacheStatus::Hit);
    raha_test::expectOutput(changedAgain.run, "10\n", __FILE__, __LINE__);

    raha_test::CachedRunResult noGuards =
        raha_test::runSourceWithCache(path, changedSource, false);
    raha_test::expectOutput(noGuards.run, "10\n", __FILE__, __LINE__);
    CHECK(noGuards.cacheStatus == raha::CacheStatus::Miss);
    CHECK(noGuards.cacheWritten);
    raha_test::CachedRunResult noGuardsAgain =
        raha_test::runSourceWithCache(path, changedSource, false);
    CHECK(noGuardsAgain.cacheStatus == raha::CacheStatus::Hit);
    raha_test::expectOutput(noGuardsAgain.run, "10\n", __FILE__, __LINE__);

    raha_test::CachedRunResult strictRun =
        raha_test::runSourceWithCache(path, changedSource, true, true);
    raha_test::expectOutput(strictRun.run, "10\n", __FILE__, __LINE__);
    CHECK(strictRun.cacheStatus == raha::CacheStatus::Miss);
    CHECK(strictRun.cacheWritten);
    raha_test::CachedRunResult strictAgain =
        raha_test::runSourceWithCache(path, changedSource, true, true);
    CHECK(strictAgain.cacheStatus == raha::CacheStatus::Hit);
    raha_test::expectOutput(strictAgain.run, "10\n", __FILE__, __LINE__);

    raha_test::CachedRunResult normalAgain =
        raha_test::runSourceWithCache(path, changedSource);
    CHECK(normalAgain.cacheStatus == raha::CacheStatus::Hit);
    raha_test::expectOutput(normalAgain.run, "10\n", __FILE__, __LINE__);
}

TEST_CASE(cache_start_configuration_is_isolated) {
    raha_test::TempDirectory directory("cache_start");
    const std::string path = directory.file("start.rh");
    const std::string source =
        "function runMe() {\n"
        "    print(7)\n"
        "}\n";
    raha_test::CachedRunResult withStart =
        raha_test::runSourceWithCache(path, source, true, false, "runMe");
    raha_test::expectOutput(withStart.run, "7\n", __FILE__, __LINE__);
    CHECK(withStart.cacheStatus == raha::CacheStatus::Miss);
    CHECK(withStart.cacheWritten);
    raha_test::CachedRunResult withStartAgain =
        raha_test::runSourceWithCache(path, source, true, false, "runMe");
    CHECK(withStartAgain.cacheStatus == raha::CacheStatus::Hit);
    raha_test::expectOutput(withStartAgain.run, "7\n", __FILE__, __LINE__);

    raha_test::CachedRunResult withoutStart =
        raha_test::runSourceWithCache(path, source);
    raha_test::expectOutput(withoutStart.run, "", __FILE__, __LINE__);
    CHECK(withoutStart.cacheStatus == raha::CacheStatus::Miss);
    CHECK(withoutStart.cacheWritten);
    raha_test::CachedRunResult withoutStartAgain =
        raha_test::runSourceWithCache(path, source);
    CHECK(withoutStartAgain.cacheStatus == raha::CacheStatus::Hit);
    raha_test::expectOutput(withoutStartAgain.run, "", __FILE__, __LINE__);

    raha_test::CachedRunResult withStartCached =
        raha_test::runSourceWithCache(path, source, true, false, "runMe");
    CHECK(withStartCached.cacheStatus == raha::CacheStatus::Hit);
    raha_test::expectOutput(withStartCached.run, "7\n", __FILE__, __LINE__);

    raha_test::CachedRunResult badStart =
        raha_test::runSourceWithCache(path, source, true, false, "missing");
    raha_test::expectError(badStart.run, raha::ErrorPhase::Analyze, 1,
                           "start target 'missing' is not defined", __FILE__, __LINE__);
    CHECK(!badStart.cacheHit);
    CHECK(!badStart.cacheWritten);
}

TEST_CASE(cache_recovery_and_strict_behavior_preserved) {
    raha_test::TempDirectory directory("cache_recovery");
    const std::string path = directory.file("recover.rh");
    const std::string source = "print(missing)\n";
    raha_test::CachedRunResult first = raha_test::runSourceWithCache(path, source);
    raha_test::expectOutputOnly(first.run, "0\n", __FILE__, __LINE__);
    CHECK_CONTAINS(first.run.warnings, "[recover]");
    CHECK(first.cacheWritten);
    CHECK(first.cacheStatus == raha::CacheStatus::Miss);
    raha_test::CachedRunResult second = raha_test::runSourceWithCache(path, source);
    raha_test::expectOutputOnly(second.run, "0\n", __FILE__, __LINE__);
    CHECK_CONTAINS(second.run.warnings, "[recover]");
    CHECK(second.cacheStatus == raha::CacheStatus::Hit);
    CHECK_EQ(second.run.warnings, first.run.warnings);

    raha_test::CachedRunResult strictFirst =
        raha_test::runSourceWithCache(path, source, true, true);
    raha_test::expectError(strictFirst.run, raha::ErrorPhase::Strict, 1,
                           "undefined variable 'missing'", __FILE__, __LINE__);
    CHECK(strictFirst.cacheWritten);
    CHECK(strictFirst.cacheStatus == raha::CacheStatus::Miss);
    raha_test::CachedRunResult strictSecond =
        raha_test::runSourceWithCache(path, source, true, true);
    raha_test::expectError(strictSecond.run, raha::ErrorPhase::Strict, 1,
                           "undefined variable 'missing'", __FILE__, __LINE__);
    CHECK(strictSecond.cacheStatus == raha::CacheStatus::Hit);

    raha_test::CachedRunResult normalAgain = raha_test::runSourceWithCache(path, source);
    raha_test::expectOutputOnly(normalAgain.run, "0\n", __FILE__, __LINE__);
    CHECK(normalAgain.cacheStatus == raha::CacheStatus::Hit);
}

TEST_CASE(cache_fatal_guard_and_runtime_errors_repeat) {
    raha_test::TempDirectory directory("cache_fatal");
    const std::string path = directory.file("oob.rh");
    const std::string source =
        "values = [1, 2]\n"
        "print(values[5])\n";

    raha_test::CachedRunResult first = raha_test::runSourceWithCache(path, source);
    raha_test::expectError(first.run, raha::ErrorPhase::Guard, 2, "array index guard",
                           __FILE__, __LINE__);
    CHECK(first.cacheWritten);
    CHECK(first.cacheStatus == raha::CacheStatus::Miss);
    raha_test::CachedRunResult second = raha_test::runSourceWithCache(path, source);
    raha_test::expectError(second.run, raha::ErrorPhase::Guard, 2, "array index guard",
                           __FILE__, __LINE__);
    CHECK(second.cacheStatus == raha::CacheStatus::Hit);
    CHECK(!second.cacheWritten);
    CHECK_EQ(second.run.message, first.run.message);
    CHECK_EQ(second.run.line, first.run.line);
    CHECK_EQ(second.run.output, first.run.output);

    raha_test::CachedRunResult noGuardsFirst =
        raha_test::runSourceWithCache(path, source, false);
    raha_test::expectError(noGuardsFirst.run, raha::ErrorPhase::Runtime, 2,
                           "out of bounds", __FILE__, __LINE__);
    CHECK(noGuardsFirst.cacheWritten);
    CHECK(noGuardsFirst.cacheStatus == raha::CacheStatus::Miss);
    raha_test::CachedRunResult noGuardsSecond =
        raha_test::runSourceWithCache(path, source, false);
    raha_test::expectError(noGuardsSecond.run, raha::ErrorPhase::Runtime, 2,
                           "out of bounds", __FILE__, __LINE__);
    CHECK(noGuardsSecond.cacheStatus == raha::CacheStatus::Hit);
    CHECK_EQ(noGuardsSecond.run.message, noGuardsFirst.run.message);
}

TEST_CASE(cache_structural_errors_are_not_cached) {
    raha_test::TempDirectory directory("cache_structural");
    const std::string path = directory.file("broken.rh");
    const std::string source =
        "x := 1\n"
        "x := 2\n";
    raha_test::CachedRunResult first = raha_test::runSourceWithCache(path, source);
    raha_test::expectError(first.run, raha::ErrorPhase::Analyze, 2, "redefinition",
                           __FILE__, __LINE__);
    CHECK(!first.cacheHit);
    CHECK(!first.cacheWritten);
    CHECK(!std::filesystem::exists(raha::cacheDirectoryPath(path)));
    raha_test::CachedRunResult second = raha_test::runSourceWithCache(path, source);
    raha_test::expectError(second.run, raha::ErrorPhase::Analyze, 2, "redefinition",
                           __FILE__, __LINE__);
    CHECK(!second.cacheHit);
    CHECK(!second.cacheWritten);
    CHECK(!std::filesystem::exists(raha::cacheDirectoryPath(path)));
}

TEST_CASE(cache_stage8_nn_evaluates_only_high_risk_points_on_hit) {
    raha_test::TempDirectory directory("cache_nn_scope");
    const std::string path = directory.file("mix.rh");
    const std::string source =
        "values = [10, 20, 30]\n"
        "\n"
        "function pick(array arr, int i) {\n"
        "    return arr[i]\n"
        "}\n"
        "\n"
        "print(pick(values, 1))\n"
        "print(6 / 2)\n";
    raha_test::RunOutcome baseline = raha_test::runSource(source);
    raha_test::expectOutput(baseline, "20\n3\n", __FILE__, __LINE__);

    raha_test::CachedRunResult first = raha_test::runSourceWithCache(path, source);
    raha_test::expectOutput(first.run, "20\n3\n", __FILE__, __LINE__);
    CHECK(first.cacheStatus == raha::CacheStatus::Miss);
    CHECK(!first.cacheHit);
    CHECK(first.cacheWritten);
    CHECK_EQ(first.risk.nnEvaluated, 3);
    CHECK_EQ(first.risk.nnSkippedCached, 0);
    CHECK_EQ(first.risk.fallbackCount, 0);
    CHECK_CONTAINS(first.risk.report, "risk=7 (boundary)");
    CHECK_CONTAINS(first.risk.report, "risk=3 (low)");
    CHECK_CONTAINS(first.risk.report, "risk=1 (low)");

    raha_test::CachedRunResult second = raha_test::runSourceWithCache(path, source);
    raha_test::expectOutput(second.run, "20\n3\n", __FILE__, __LINE__);
    CHECK(second.cacheStatus == raha::CacheStatus::Hit);
    CHECK(second.cacheHit);
    CHECK(!second.cacheWritten);
    CHECK_EQ(second.risk.nnEvaluated, 1);
    CHECK_EQ(second.risk.nnSkippedCached, 2);
    CHECK_EQ(second.risk.fallbackCount, 0);
    CHECK_EQ(second.run.output, baseline.output);
    CHECK_EQ(second.run.warnings, baseline.warnings);

    raha_test::CachedRunResult noCache =
        raha_test::runSourceWithCache(path, source, true, false, {}, true);
    raha_test::expectOutput(noCache.run, "20\n3\n", __FILE__, __LINE__);
    CHECK(!noCache.cacheHit);
    CHECK(!noCache.cacheWritten);
    CHECK_EQ(noCache.risk.nnEvaluated, 3);
    CHECK_EQ(noCache.risk.nnSkippedCached, 0);
    CHECK_EQ(noCache.risk.fallbackCount, 0);

    const std::string changedSource = source + "print(1 + 1)\n";
    raha_test::CachedRunResult changed =
        raha_test::runSourceWithCache(path, changedSource);
    raha_test::expectOutput(changed.run, "20\n3\n2\n", __FILE__, __LINE__);
    CHECK(changed.cacheStatus == raha::CacheStatus::Miss);
    CHECK(!changed.cacheHit);
    CHECK(changed.cacheWritten);
    CHECK_EQ(changed.risk.nnEvaluated, 3);
    CHECK_EQ(changed.risk.nnSkippedCached, 0);

    raha_test::CachedRunResult changedAgain =
        raha_test::runSourceWithCache(path, changedSource);
    raha_test::expectOutput(changedAgain.run, "20\n3\n2\n", __FILE__, __LINE__);
    CHECK(changedAgain.cacheStatus == raha::CacheStatus::Hit);
    CHECK_EQ(changedAgain.risk.nnEvaluated, 1);
    CHECK_EQ(changedAgain.risk.nnSkippedCached, 2);

    const std::string cacheFile = cacheFileFor(path, changedSource, raha::CacheConfig());
    std::string bytes = readBytes(cacheFile);
    CHECK(!bytes.empty());
    if (!bytes.empty()) {
        bytes.back() = static_cast<char>(bytes.back() ^ 0x27);
        writeBytes(cacheFile, bytes);
    }
    raha_test::CachedRunResult corrupt =
        raha_test::runSourceWithCache(path, changedSource);
    raha_test::expectOutput(corrupt.run, "20\n3\n2\n", __FILE__, __LINE__);
    CHECK(corrupt.cacheStatus == raha::CacheStatus::Invalid);
    CHECK(!corrupt.cacheHit);
    CHECK(corrupt.cacheWritten);
    CHECK_EQ(corrupt.risk.nnEvaluated, 3);
    CHECK_EQ(corrupt.risk.nnSkippedCached, 0);

    raha_test::CachedRunResult repaired =
        raha_test::runSourceWithCache(path, changedSource);
    raha_test::expectOutput(repaired.run, "20\n3\n2\n", __FILE__, __LINE__);
    CHECK(repaired.cacheStatus == raha::CacheStatus::Hit);
    CHECK_EQ(repaired.risk.nnEvaluated, 1);
    CHECK_EQ(repaired.risk.nnSkippedCached, 2);
}

TEST_CASE(cache_stage8_nn_fallback_is_not_cached) {
    raha_test::TempDirectory directory("cache_nn_fallback");
    const std::string path = directory.file("fallback.rh");
    const std::string source =
        "values = [10, 20, 30]\n"
        "\n"
        "function pick(array arr, int i) {\n"
        "    return arr[i]\n"
        "}\n"
        "\n"
        "print(pick(values, 1))\n"
        "print(6 / 2)\n";
    raha::RiskNnWeights invalid = raha::embeddedRiskNnWeights();
    invalid.outputBias = std::numeric_limits<double>::infinity();

    raha_test::CachedRunResult fallbackMiss =
        raha_test::runSourceWithCache(path, source, true, false, {}, false,
                                      raha::CacheKeyInputs(), &invalid);
    raha_test::expectOutputOnly(fallbackMiss.run, "20\n3\n", __FILE__, __LINE__);
    CHECK(fallbackMiss.cacheStatus == raha::CacheStatus::Miss);
    CHECK(!fallbackMiss.cacheHit);
    CHECK(!fallbackMiss.cacheWritten);
    CHECK_EQ(fallbackMiss.risk.nnEvaluated, 0);
    CHECK_EQ(fallbackMiss.risk.nnSkippedCached, 0);
    CHECK_EQ(fallbackMiss.risk.fallbackCount, 1);
    CHECK_CONTAINS(fallbackMiss.run.warnings, "[nn-fallback] line 0:");
    CHECK_CONTAINS(fallbackMiss.run.warnings, "heuristic used");
    CHECK(!std::filesystem::exists(raha::cacheDirectoryPath(path)));

    raha_test::CachedRunResult validFirst = raha_test::runSourceWithCache(path, source);
    raha_test::expectOutput(validFirst.run, "20\n3\n", __FILE__, __LINE__);
    CHECK(validFirst.cacheStatus == raha::CacheStatus::Miss);
    CHECK(validFirst.cacheWritten);
    CHECK_EQ(validFirst.risk.nnEvaluated, 3);
    const std::string cacheFile = cacheFileFor(path, source, raha::CacheConfig());
    const std::string validBytes = readBytes(cacheFile);
    CHECK(!validBytes.empty());

    raha_test::CachedRunResult fallbackHit =
        raha_test::runSourceWithCache(path, source, true, false, {}, false,
                                      raha::CacheKeyInputs(), &invalid);
    raha_test::expectOutputOnly(fallbackHit.run, "20\n3\n", __FILE__, __LINE__);
    CHECK(fallbackHit.cacheStatus == raha::CacheStatus::Hit);
    CHECK(fallbackHit.cacheHit);
    CHECK(!fallbackHit.cacheWritten);
    CHECK_EQ(fallbackHit.risk.nnEvaluated, 0);
    CHECK_EQ(fallbackHit.risk.fallbackCount, 1);
    CHECK_CONTAINS(fallbackHit.run.warnings, "[nn-fallback] line 0:");
    CHECK_CONTAINS(fallbackHit.run.warnings, "heuristic used");
    CHECK_EQ(readBytes(cacheFile), validBytes);

    raha_test::CachedRunResult validAgain = raha_test::runSourceWithCache(path, source);
    raha_test::expectOutput(validAgain.run, "20\n3\n", __FILE__, __LINE__);
    CHECK(validAgain.cacheStatus == raha::CacheStatus::Hit);
    CHECK_EQ(validAgain.risk.nnEvaluated, 1);
    CHECK_EQ(validAgain.risk.nnSkippedCached, 2);
    CHECK_EQ(readBytes(cacheFile), validBytes);
}

TEST_CASE(cache_stage8_nn_fatal_error_repeats) {
    raha_test::TempDirectory directory("cache_nn_fatal");
    const std::string path = directory.file("fatal.rh");
    const std::string source =
        "values = [1, 2]\n"
        "index = 5\n"
        "print(values[index])\n";
    raha_test::CachedRunResult first = raha_test::runSourceWithCache(path, source);
    raha_test::expectError(first.run, raha::ErrorPhase::Guard, 3,
                           "array index guard", __FILE__, __LINE__);
    CHECK(first.cacheStatus == raha::CacheStatus::Miss);
    CHECK(first.cacheWritten);
    CHECK_EQ(first.risk.nnEvaluated, 1);
    CHECK_EQ(first.risk.fallbackCount, 0);
    CHECK_CONTAINS(first.risk.report, "risk=7 (boundary)");

    raha_test::CachedRunResult second = raha_test::runSourceWithCache(path, source);
    raha_test::expectError(second.run, raha::ErrorPhase::Guard, 3,
                           "array index guard", __FILE__, __LINE__);
    CHECK(second.cacheStatus == raha::CacheStatus::Hit);
    CHECK(second.cacheHit);
    CHECK(!second.cacheWritten);
    CHECK_EQ(second.risk.nnEvaluated, 1);
    CHECK_EQ(second.run.message, first.run.message);
    CHECK_EQ(second.run.line, first.run.line);
    CHECK_EQ(second.run.output, first.run.output);
}

TEST_CASE(cache_stage8_tampered_risk_records_are_rejected) {
    raha_test::TempDirectory directory("cache_risk_tamper");
    const std::string path = directory.file("tamper.rh");
    const std::string source =
        "values = [10, 20, 30]\n"
        "print(values[1])\n";
    raha::Program program = parseProgram(source);
    PreparedAnalysis prepared = prepareAnalysis(program, true);
    CHECK(prepared.analysis.riskPoints.size() == 1);
    if (prepared.analysis.riskPoints.empty()) return;
    raha::CacheConfig config;

    raha::CachedAnalysis changedFinal = prepared.analysis;
    changedFinal.riskPoints[0].finalScore =
        changedFinal.riskPoints[0].finalScore == 1 ? 2 : 1;
    CHECK(raha::writeCache(path, source, config, changedFinal));
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh).status ==
              raha::CacheStatus::Invalid);
    }

    raha::CachedAnalysis changedFeatures = prepared.analysis;
    changedFeatures.riskPoints[0].features.values[raha::kRiskFeatureFromInput] = 2;
    CHECK(raha::writeCache(path, source, config, changedFeatures));
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh).status ==
              raha::CacheStatus::Invalid);
    }

    raha::CachedAnalysis changedReport = prepared.analysis;
    changedReport.riskReport += "tampered\n";
    CHECK(raha::writeCache(path, source, config, changedReport));
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh).status ==
              raha::CacheStatus::Invalid);
    }

    CHECK(raha::writeCache(path, source, config, prepared.analysis));
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh).status ==
              raha::CacheStatus::Hit);
    }
}

TEST_CASE(cache_stage9_memory_analysis_roundtrip_and_config) {
    CHECK_EQ(raha::kCacheFormatVersion, 4);
    CHECK_EQ(std::string(raha::kInterpreterVersion), std::string("raha-0.10.0"));

    raha_test::TempDirectory directory("cache_memory_records");
    const std::string path = directory.file("memory.rh");
    const std::string source =
        "accessibleMemory = true\n"
        "h = alloc(16)\n"
        "function f() {\n"
        "    autofree a = alloc(32)\n"
        "    free(a)\n"
        "}\n"
        "f()\n"
        "free(h)\n";
    raha::Program program = parseProgram(source);
    PreparedAnalysis prepared = prepareAnalysis(program, true);
    CHECK_EQ(prepared.analysis.memoryAnalysis.size(), static_cast<std::size_t>(5));
    if (prepared.analysis.memoryAnalysis.size() == 5) {
        CHECK(prepared.analysis.memoryAnalysis[0].kind == raha::MemoryAnalysisKind::Alloc);
        CHECK_EQ(static_cast<int>(prepared.analysis.memoryAnalysis[1].kind),
                 static_cast<int>(raha::MemoryAnalysisKind::Autofree));
        CHECK_EQ(prepared.analysis.memoryAnalysis[1].variable, std::string("a"));
        CHECK_EQ(static_cast<int>(prepared.analysis.memoryAnalysis[4].kind),
                 static_cast<int>(raha::MemoryAnalysisKind::Free));
    }
    raha::CacheConfig config;
    config.accessibleMemory = false;
    CHECK(raha::writeCache(path, source, config, prepared.analysis));
    const std::string cacheFile = cacheFileFor(path, source, config);
    const std::string bytes = readBytes(cacheFile);
    CHECK(bytes.size() > 84);
    if (bytes.size() >= 12) {
        const unsigned char f0 = static_cast<unsigned char>(bytes[8]);
        const unsigned char f1 = static_cast<unsigned char>(bytes[9]);
        const unsigned char f2 = static_cast<unsigned char>(bytes[10]);
        const unsigned char f3 = static_cast<unsigned char>(bytes[11]);
        CHECK_EQ(static_cast<int>(f0), 4);
        CHECK_EQ(static_cast<int>(f1), 0);
        CHECK_EQ(static_cast<int>(f2), 0);
        CHECK_EQ(static_cast<int>(f3), 0);
    }
    {
        raha::Program fresh = parseProgram(source);
        raha::CacheLoadResult loaded = raha::readCache(path, source, config, fresh);
        CHECK(loaded.status == raha::CacheStatus::Hit);
        checkSameAnalysis(prepared, loaded.analysis);
    }

    raha::CachedAnalysis changedDetail = prepared.analysis;
    if (!changedDetail.memoryAnalysis.empty()) {
        changedDetail.memoryAnalysis[0].detail = "tampered";
    }
    CHECK(raha::writeCache(path, source, config, changedDetail));
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh).status ==
              raha::CacheStatus::Invalid);
    }

    raha::CachedAnalysis changedLine = prepared.analysis;
    if (!changedLine.memoryAnalysis.empty()) {
        changedLine.memoryAnalysis[0].line += 1;
    }
    CHECK(raha::writeCache(path, source, config, changedLine));
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh).status ==
              raha::CacheStatus::Invalid);
    }

    raha::CachedAnalysis missing = prepared.analysis;
    missing.memoryAnalysis.pop_back();
    CHECK(raha::writeCache(path, source, config, missing));
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh).status ==
              raha::CacheStatus::Invalid);
    }

    CHECK(raha::writeCache(path, source, config, prepared.analysis));
    raha::CacheKeyInputs oldInputs;
    oldInputs.formatVersion = 2;
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh, oldInputs).status ==
              raha::CacheStatus::Miss);
    }
    const std::string oldKeyFile = cacheFileFor(path, source, config, oldInputs);
    writeBytes(oldKeyFile, readBytes(cacheFile));
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh, oldInputs).status ==
              raha::CacheStatus::Invalid);
    }

    const std::string cliSource =
        "h = alloc(16)\n"
        "autofree a = alloc(8)\n"
        "free(a)\n"
        "free(h)\n"
        "print(5)\n";
    raha::Program cliProgram = parseProgram(cliSource);
    raha::Analyzer analyzer;
    analyzer.analyze(cliProgram, true, true);
    raha::PreconditionAnalyzer preconditionAnalyzer;
    const std::vector<raha::FunctionPreconditions> preconditions =
        preconditionAnalyzer.collect(cliProgram);
    raha::RiskAnalyzer riskAnalyzer;
    const raha::RiskAnalysisResult risk =
        riskAnalyzer.analyzeDetailed(cliProgram, preconditions);
    raha::CachedAnalysis cliAnalysis =
        raha::buildCachedAnalysis(cliProgram, preconditions, risk, true);
    CHECK_EQ(cliAnalysis.memoryAnalysis.size(), static_cast<std::size_t>(5));
    raha::CacheConfig cliConfig;
    cliConfig.accessibleMemory = true;
    raha::CacheConfig nonCliConfig;
    CHECK(raha::computeCacheKey(cliSource, cliConfig) !=
          raha::computeCacheKey(cliSource, nonCliConfig));
    CHECK(raha::writeCache(path, cliSource, cliConfig, cliAnalysis));
    {
        raha::Program fresh = parseProgram(cliSource);
        CHECK(raha::readCache(path, cliSource, nonCliConfig, fresh).status ==
              raha::CacheStatus::Miss);
    }
    {
        raha::Program fresh = parseProgram(cliSource);
        CHECK(raha::readCache(path, cliSource, cliConfig, fresh).status ==
              raha::CacheStatus::Hit);
    }
    raha::CachedAnalysis cliChanged = cliAnalysis;
    if (!cliChanged.memoryAnalysis.empty()) {
        cliChanged.memoryAnalysis[0].col += 1;
    }
    CHECK(raha::writeCache(path, cliSource, cliConfig, cliChanged));
    {
        raha::Program fresh = parseProgram(cliSource);
        CHECK(raha::readCache(path, cliSource, cliConfig, fresh).status ==
              raha::CacheStatus::Invalid);
    }
}

TEST_CASE(cache_stage10_memory_risk_records_roundtrip_and_tamper) {
    CHECK_EQ(raha::kCacheFormatVersion, 4);
    CHECK_EQ(std::string(raha::kInterpreterVersion), std::string("raha-0.10.0"));
    CHECK_EQ(raha::kRiskNnVersion, 2);

    raha_test::TempDirectory directory("cache_memory_risk");
    const std::string path = directory.file("memory_risk.rh");
    const std::string source =
        "accessibleMemory = true\n"
        "h = alloc(16)\n"
        "free(h)\n"
        "autofree a = alloc(8)\n"
        "free(a)\n"
        "function make(int n) {\n"
        "    return alloc(n)\n"
        "}\n";
    raha::Program program = parseProgram(source);
    PreparedAnalysis prepared = prepareAnalysis(program, true);
    CHECK_EQ(prepared.analysis.riskPoints.size(), static_cast<std::size_t>(5));
    if (prepared.analysis.riskPoints.size() == 5) {
        CHECK(prepared.analysis.riskPoints[0].kind == raha::RiskPointKind::Alloc);
        CHECK(prepared.analysis.riskPoints[1].kind == raha::RiskPointKind::Free);
        CHECK(prepared.analysis.riskPoints[2].kind == raha::RiskPointKind::Autofree);
        CHECK(prepared.analysis.riskPoints[3].kind == raha::RiskPointKind::Free);
        CHECK(prepared.analysis.riskPoints[4].kind == raha::RiskPointKind::Alloc);
        CHECK_EQ(prepared.analysis.riskPoints[0].finalScore, 3);
        CHECK_EQ(prepared.analysis.riskPoints[1].finalScore, 4);
        CHECK_EQ(prepared.analysis.riskPoints[2].finalScore, 4);
        CHECK_EQ(prepared.analysis.riskPoints[3].finalScore, 4);
        CHECK_EQ(prepared.analysis.riskPoints[4].finalScore, 7);
    }
    CHECK_CONTAINS(prepared.riskReport, "alloc(16) risk=3 (low)");
    CHECK_CONTAINS(prepared.riskReport, "free(h) risk=4 (low)");
    CHECK_CONTAINS(prepared.riskReport, "autofree a = alloc(8) risk=4 (low)");
    CHECK_CONTAINS(prepared.riskReport, "alloc(n) risk=7 (boundary)");

    raha::CacheConfig config;
    CHECK(raha::writeCache(path, source, config, prepared.analysis));
    {
        raha::Program fresh = parseProgram(source);
        raha::CacheLoadResult loaded = raha::readCache(path, source, config, fresh);
        CHECK(loaded.status == raha::CacheStatus::Hit);
        checkSameAnalysis(prepared, loaded.analysis);
        raha::RiskAnalyzer riskAnalyzer;
        raha::RiskAnalysisResult cachedRisk = riskAnalyzer.analyzeWithCached(
            fresh, loaded.analysis.preconditions, loaded.analysis.riskPoints);
        CHECK(cachedRisk.cacheConsistent);
        CHECK_EQ(cachedRisk.nnEvaluated, 1);
        CHECK_EQ(cachedRisk.nnSkippedCached, 4);
        CHECK_EQ(cachedRisk.fallbackCount, 0);
        CHECK_EQ(cachedRisk.report, prepared.riskReport);
    }

    raha::CachedAnalysis tamperedFeature = prepared.analysis;
    if (!tamperedFeature.riskPoints.empty()) {
        tamperedFeature.riskPoints[0].features.values[raha::kRiskFeatureKnownSafe] =
            tamperedFeature.riskPoints[0].features.values[raha::kRiskFeatureKnownSafe] == 1 ? 0 : 1;
    }
    CHECK(raha::writeCache(path, source, config, tamperedFeature));
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh).status ==
              raha::CacheStatus::Invalid);
    }

    raha::CachedAnalysis tamperedKind = prepared.analysis;
    if (!tamperedKind.riskPoints.empty()) {
        tamperedKind.riskPoints[0].kind = raha::RiskPointKind::Free;
    }
    CHECK(raha::writeCache(path, source, config, tamperedKind));
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh).status ==
              raha::CacheStatus::Invalid);
    }

    raha::CachedAnalysis tamperedAutofree = prepared.analysis;
    for (auto& point : tamperedAutofree.riskPoints) {
        if (point.kind == raha::RiskPointKind::Autofree) {
            point.features.values[raha::kRiskFeatureFromInput] = 1;
        }
    }
    CHECK(raha::writeCache(path, source, config, tamperedAutofree));
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh).status ==
              raha::CacheStatus::Invalid);
    }

    CHECK(raha::writeCache(path, source, config, prepared.analysis));
    {
        raha::Program fresh = parseProgram(source);
        CHECK(raha::readCache(path, source, config, fresh).status ==
              raha::CacheStatus::Hit);
    }
}

TEST_CASE(cache_stage9_cleanup_and_cli_access_preserved_on_hit) {
    raha_test::TempDirectory directory("cache_memory_runtime");
    const std::string path = directory.file("leak.rh");
    const std::string source =
        "h = alloc(1024)\n"
        "autofree y = alloc(512)\n"
        "print(1)\n";
    const std::string expectedWarnings =
        "[leak] line 1: allocated 1024 bytes (variable 'h'), never freed; freed by cleanup\n"
        "[leak] line 2: autofree variable 'y' (512 bytes) was not freed; freed by cleanup\n";
    raha_test::RunOutcome baseline =
        raha_test::runSource(source, {}, true, false, true);
    raha_test::expectOutputOnly(baseline, "1\n", __FILE__, __LINE__);
    CHECK_EQ(baseline.warnings, expectedWarnings);

    raha_test::CachedRunResult first =
        raha_test::runSourceWithCache(path, source, true, false, {}, false,
                                      raha::CacheKeyInputs(), nullptr, true);
    raha_test::expectOutputOnly(first.run, "1\n", __FILE__, __LINE__);
    CHECK_EQ(first.run.warnings, expectedWarnings);
    CHECK(first.cacheStatus == raha::CacheStatus::Miss);
    CHECK(first.cacheWritten);
    CHECK(!first.cacheHit);

    raha_test::CachedRunResult second =
        raha_test::runSourceWithCache(path, source, true, false, {}, false,
                                      raha::CacheKeyInputs(), nullptr, true);
    raha_test::expectOutputOnly(second.run, "1\n", __FILE__, __LINE__);
    CHECK_EQ(second.run.warnings, expectedWarnings);
    CHECK(second.cacheStatus == raha::CacheStatus::Hit);
    CHECK(second.cacheHit);
    CHECK(!second.cacheWritten);

    raha::CacheConfig cliConfig;
    cliConfig.accessibleMemory = true;
    const std::string cacheFile = cacheFileFor(path, source, cliConfig);
    std::string bytes = readBytes(cacheFile);
    CHECK(!bytes.empty());
    if (!bytes.empty()) {
        bytes.back() = static_cast<char>(bytes.back() ^ 0x11);
        writeBytes(cacheFile, bytes);
    }
    raha_test::CachedRunResult corrupt =
        raha_test::runSourceWithCache(path, source, true, false, {}, false,
                                      raha::CacheKeyInputs(), nullptr, true);
    raha_test::expectOutputOnly(corrupt.run, "1\n", __FILE__, __LINE__);
    CHECK_EQ(corrupt.run.warnings, expectedWarnings);
    CHECK(corrupt.cacheStatus == raha::CacheStatus::Invalid);
    CHECK(!corrupt.cacheHit);
    CHECK(corrupt.cacheWritten);

    raha_test::CachedRunResult repaired =
        raha_test::runSourceWithCache(path, source, true, false, {}, false,
                                      raha::CacheKeyInputs(), nullptr, true);
    raha_test::expectOutputOnly(repaired.run, "1\n", __FILE__, __LINE__);
    CHECK_EQ(repaired.run.warnings, expectedWarnings);
    CHECK(repaired.cacheStatus == raha::CacheStatus::Hit);
    CHECK(repaired.cacheHit);

    const std::string fatalPath = directory.file("bad_free.rh");
    const std::string fatalSource =
        "accessibleMemory = true\n"
        "h = alloc(4)\n"
        "free(h)\n"
        "free(h)\n";
    raha_test::CachedRunResult fatalFirst =
        raha_test::runSourceWithCache(fatalPath, fatalSource);
    raha_test::expectError(fatalFirst.run, raha::ErrorPhase::Guard, 4,
                           "double free of handle", __FILE__, __LINE__);
    CHECK_EQ(fatalFirst.run.warnings, std::string());
    CHECK(fatalFirst.cacheWritten);
    CHECK(fatalFirst.cacheStatus == raha::CacheStatus::Miss);
    raha_test::CachedRunResult fatalSecond =
        raha_test::runSourceWithCache(fatalPath, fatalSource);
    raha_test::expectError(fatalSecond.run, raha::ErrorPhase::Guard, 4,
                           "double free of handle", __FILE__, __LINE__);
    CHECK_EQ(fatalSecond.run.warnings, std::string());
    CHECK(fatalSecond.cacheStatus == raha::CacheStatus::Hit);
    CHECK(!fatalSecond.cacheWritten);
}

TEST_CASE(cache_entry_guard_uses_rebound_precondition_expression) {
    raha_test::TempDirectory directory("cache_entry_guard");
    const std::string path = directory.file("entry.rh");
    const std::string source =
        "function get(array arr, int i) {\n"
        "    return arr[i]\n"
        "}\n"
        "values = [10, 20]\n"
        "print(get(values, 5))\n";
    raha_test::CachedRunResult first = raha_test::runSourceWithCache(path, source);
    raha_test::expectError(first.run, raha::ErrorPhase::Guard, 5,
                           "precondition guard failed at entry to function 'get'",
                           __FILE__, __LINE__);
    CHECK(first.cacheWritten);
    CHECK(first.cacheStatus == raha::CacheStatus::Miss);
    raha_test::CachedRunResult second = raha_test::runSourceWithCache(path, source);
    raha_test::expectError(second.run, raha::ErrorPhase::Guard, 5,
                           "precondition guard failed at entry to function 'get'",
                           __FILE__, __LINE__);
    CHECK(second.cacheStatus == raha::CacheStatus::Hit);
    CHECK(!second.cacheWritten);
    CHECK_EQ(second.run.message, first.run.message);
    CHECK_EQ(second.run.line, first.run.line);
}

TEST_CASE(cache_stage12_slot_fallback_and_partial_output) {
    raha_test::TempDirectory directory("cache_stage12");
    const std::string path = directory.file("slots.rh");
    const std::string source =
        "x = 1\n"
        "shared sharedTotal = 0\n"
        "function combine(int a, int b) {\n"
        "    total = a + b\n"
        "    if true {\n"
        "        total = total + x\n"
        "        k := total * 2\n"
        "        return k\n"
        "    }\n"
        "    return 0\n"
        "}\n"
        "for i = 0; i < 4; i = i + 1 {\n"
        "    sharedTotal = sharedTotal + i\n"
        "}\n"
        "ptr px = &x\n"
        "*px = 4\n"
        "print(combine(2, 3), combine(1, 1), sharedTotal)\n";
    raha_test::RunOutcome baseline = raha_test::runSource(source);
    raha_test::expectOutput(baseline, "18 12 6\n", __FILE__, __LINE__);

    raha_test::CachedRunResult first = raha_test::runSourceWithCache(path, source);
    raha_test::expectOutput(first.run, "18 12 6\n", __FILE__, __LINE__);
    CHECK(first.cacheStatus == raha::CacheStatus::Miss);
    CHECK(first.cacheWritten);
    CHECK(!first.cacheHit);
    CHECK_EQ(first.run.output, baseline.output);

    raha_test::CachedRunResult second = raha_test::runSourceWithCache(path, source);
    raha_test::expectOutput(second.run, "18 12 6\n", __FILE__, __LINE__);
    CHECK(second.cacheStatus == raha::CacheStatus::Hit);
    CHECK(second.cacheHit);
    CHECK(!second.cacheWritten);
    CHECK_EQ(second.run.output, baseline.output);

    raha_test::CachedRunResult noCache =
        raha_test::runSourceWithCache(path, source, true, false, {}, true);
    raha_test::expectOutput(noCache.run, "18 12 6\n", __FILE__, __LINE__);
    CHECK(!noCache.cacheHit);
    CHECK(!noCache.cacheWritten);
    CHECK_EQ(noCache.run.output, baseline.output);

    const std::string fatalPath = directory.file("fatal_slots.rh");
    const std::string fatal =
        "function failAfter() {\n"
        "    return 1 / 0\n"
        "}\n"
        "i = 0\n"
        "while i < 3 {\n"
        "    print(i)\n"
        "    i = i + 1\n"
        "}\n"
        "print(9, failAfter())\n";
    raha_test::CachedRunResult fatalFirst = raha_test::runSourceWithCache(fatalPath, fatal);
    raha_test::expectError(fatalFirst.run, raha::ErrorPhase::Guard, 2,
                           "division guard failed", __FILE__, __LINE__);
    CHECK_EQ(fatalFirst.run.output, std::string("0\n1\n2\n9"));
    CHECK(fatalFirst.cacheStatus == raha::CacheStatus::Miss);
    CHECK(fatalFirst.cacheWritten);

    raha_test::CachedRunResult fatalSecond = raha_test::runSourceWithCache(fatalPath, fatal);
    raha_test::expectError(fatalSecond.run, raha::ErrorPhase::Guard, 2,
                           "division guard failed", __FILE__, __LINE__);
    CHECK_EQ(fatalSecond.run.output, fatalFirst.run.output);
    CHECK_EQ(fatalSecond.run.message, fatalFirst.run.message);
    CHECK(fatalSecond.cacheStatus == raha::CacheStatus::Hit);
    CHECK(fatalSecond.cacheHit);
    CHECK(!fatalSecond.cacheWritten);
}
