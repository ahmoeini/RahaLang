#include "test_util.hpp"

#include "risk_package.hpp"

#include <array>
#include <filesystem>
#include <sstream>
#include <string>
#include <vector>

using namespace raha;

namespace {

std::string callSample(const std::string& package, const std::string& version,
                       const std::string& function, int label) {
    std::array<int, kRiskNnInputCount> features{};
    features[static_cast<std::size_t>(kRiskFeatureCall)] = 1;
    std::ostringstream out;
    out << "{\"schema\":1,\"package\":\"" << package << "\",\"version\":\"" << version
        << "\",\"function\":\"" << function << "\",\"kind\":\"call\",\"features\":[";
    for (std::size_t i = 0; i < features.size(); ++i) {
        if (i != 0) out << ',';
        out << features[i];
    }
    out << "],\"label\":" << label << "}\n";
    return out.str();
}

std::string readAll(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

int runCmd(const std::vector<std::string>& args, std::string& outText, std::string& errText) {
    std::ostringstream out;
    std::ostringstream err;
    const int code = runRiskCommand(args, out, err);
    outText = out.str();
    errText = err.str();
    return code;
}

const RiskPointRecord* findPoint(const RiskAnalysisResult& result, const std::string& text) {
    for (const auto& point : result.points) {
        if (point.text == text) return &point;
    }
    return nullptr;
}

std::string manifest(const std::string& name, const std::string& version,
                     const std::string& extraRisk = {}) {
    std::string text = "[package]\nname = " + name + "\nversion = " + version + "\n";
    if (!extraRisk.empty()) {
        text += "\n[risk]\n" + extraRisk;
    }
    return text;
}

std::string makePackageDir(const std::string& root, const std::string& dirName) {
    const std::string packageDir = (std::filesystem::path(root) / dirName).string();
    std::filesystem::create_directories(packageDir);
    return packageDir;
}

}  // namespace

TEST_CASE(risk_package_optional_and_data_only_are_inert) {
    raha_test::TempDirectory dir("risk_pkg_optional");
    const std::string pkg = dir.file("math");
    std::filesystem::create_directories(pkg);
    std::filesystem::path pkgPath(pkg);

    // No risk metadata at all: valid, no warning, no behavior change.
    {
        std::ofstream(pkgPath / "raha.risk")
            << manifest("math", "0.1.0");
        std::ofstream(pkgPath / "math.rh")
            << "function safe_add(int a, int b) {\n"
               "    return a + b\n"
               "}\n";
    }
    const std::string source =
        "import \"math/math.rh\"\n"
        "x = safe_add(2, 3)\n";
    const std::string mainPath = dir.write("main.rh", source);
    const auto noMeta = raha_test::runRiskDetailed(
        source, RiskDebugMode::None, nullptr, false, false, mainPath);
    CHECK(noMeta.run.ok);
    CHECK(noMeta.run.warnings.empty());
    CHECK_CONTAINS(noMeta.run.output, "safe_add(2, 3) risk=4 (low)");
    CHECK_CONTAINS(noMeta.run.output, "[pkg math@0.1.0 no-model]");

    // Data-only package: valid and inert until someone trains a model. Labels
    // deliberately disagree with the heuristic; nothing changes without a model.
    {
        std::ofstream(pkgPath / "raha.risk")
            << manifest("math", "0.1.0", "data = risk_data.jsonl\n");
        std::ofstream(pkgPath / "risk_data.jsonl")
            << callSample("math", "0.1.0", "safe_add", 1)
            << callSample("math", "0.1.0", "safe_add", 1)
            << callSample("math", "0.1.0", "safe_add", 1)
            << callSample("math", "0.1.0", "safe_add", 1);
    }
    const auto dataOnly = raha_test::runRiskDetailed(
        source, RiskDebugMode::None, nullptr, false, false, mainPath);
    CHECK(dataOnly.run.ok);
    CHECK(dataOnly.run.warnings.empty());
    CHECK_CONTAINS(dataOnly.run.output, "safe_add(2, 3) risk=4 (low)");
    CHECK_CONTAINS(dataOnly.run.output, "no-model");

    // A manifest that ignores optional risk metadata remains valid.
    const auto validateMeta = raha_test::riskSource(source, false, false, mainPath);
    CHECK(validateMeta.ok);
    CHECK(validateMeta.warnings.empty());
}

TEST_CASE(risk_package_train_trust_and_scope) {
    raha_test::TempDirectory dir("risk_pkg_trust");
    const std::string pkg = makePackageDir(dir.path.string(), "math");
    std::string mainPath;
    const std::filesystem::path pkgPath(pkg);

    std::ofstream(pkgPath / "raha.risk")
        << manifest("math", "0.1.0",
                    "data = risk_data.jsonl\nmodel = risk_model.txt\n");
    const std::string packageSource =
        "function safe_add(int a, int b) {\n"
        "    return a + b\n"
        "}\n"
        "\n"
        "function peek(array arr, int i) {\n"
        "    return arr[i]\n"
        "}\n";
    std::ofstream(pkgPath / "math.rh") << packageSource;
    std::string data;
    for (int i = 0; i < 5; ++i) {
        data += callSample("math", "0.1.0", "safe_add", 2);
        data += callSample("math", "0.1.0", "peek", 2);
    }
    std::ofstream(pkgPath / "risk_data.jsonl") << data;

    std::string out;
    std::string err;
    CHECK_EQ(runCmd({"train", pkg}, out, err), 0);
    CHECK_CONTAINS(out, "Trained risk model for math 0.1.0");
    CHECK(err.empty());

    const std::string modelFirst = readAll((pkgPath / "risk_model.txt").string());
    CHECK(!modelFirst.empty());
    CHECK_EQ(runCmd({"train", pkg}, out, err), 0);
    CHECK_EQ(readAll((pkgPath / "risk_model.txt").string()), modelFirst);

    CHECK_EQ(runCmd({"validate", pkg}, out, err), 0);
    CHECK_CONTAINS(out, "Data: valid (10 samples");
    CHECK_CONTAINS(out, "Model: valid");
    CHECK_CONTAINS(out, "Trust: untrusted");

    CHECK_EQ(runCmd({"info", pkg}, out, err), 0);
    CHECK_CONTAINS(out, "Data: risk_data.jsonl");
    CHECK_CONTAINS(out, "Model covers functions: peek safe_add");

    const std::string source =
        "import \"math/math.rh\"\n"
        "x = safe_add(2, 3)\n"
        "y = peek([1, 2], 0)\n";
    mainPath = dir.write("main.rh", source);

    // Untrusted: the package model may only raise risk.
    const auto untrusted = raha_test::runRiskDetailed(
        source, RiskDebugMode::Both, nullptr, false, false, mainPath);
    CHECK(untrusted.run.ok);
    CHECK(untrusted.run.warnings.empty());
    const RiskPointRecord* untrustedAdd =
        findPoint(untrusted.analysis, "safe_add(2, 3)");
    CHECK(untrustedAdd != nullptr);
    if (untrustedAdd != nullptr) {
        CHECK_EQ(untrustedAdd->heuristicScore, 4);
        CHECK_EQ(untrustedAdd->packageScore, 2);
        CHECK(!untrustedAdd->packageTrusted);
        CHECK_EQ(untrustedAdd->finalScore, 4);
        CHECK_EQ(untrustedAdd->packageName, std::string("math"));
        CHECK_EQ(untrustedAdd->packageFunction, std::string("safe_add"));
    }
    const RiskPointRecord* insidePeek =
        findPoint(untrusted.analysis, "arr[i]");
    CHECK(insidePeek != nullptr);
    if (insidePeek != nullptr) {
        CHECK_EQ(insidePeek->kind, RiskPointKind::ArrayIndex);
        CHECK(insidePeek->packageName.empty());
    }

    // Explicit trust is required before a package model can lower a score.
    CHECK_EQ(runCmd({"trust", pkg, "--project", dir.path.string()}, out, err), 0);
    const auto trusted = raha_test::runRiskDetailed(
        source, RiskDebugMode::Both, nullptr, false, false, mainPath);
    CHECK(trusted.run.ok);
    CHECK(trusted.run.warnings.empty());
    const RiskPointRecord* trustedAdd =
        findPoint(trusted.analysis, "safe_add(2, 3)");
    CHECK(trustedAdd != nullptr);
    if (trustedAdd != nullptr) {
        CHECK(trustedAdd->packageTrusted);
        CHECK_EQ(trustedAdd->finalScore, 2);
    }
    // Trust lowers Call points resolving into the package, not other risk
    // kinds inside package code.
    const RiskPointRecord* trustedInside =
        findPoint(trusted.analysis, "arr[i]");
    CHECK(trustedInside != nullptr);
    if (trustedInside != nullptr) {
        CHECK_EQ(trustedInside->kind, RiskPointKind::ArrayIndex);
        CHECK_EQ(trustedInside->finalScore, 7);
    }

    // Changing package source invalidates trust automatically and makes the
    // packaged model stale; without a valid model the old heuristic applies.
    std::ofstream(pkgPath / "math.rh", std::ios::app) << "\n// changed\n";
    const auto stale = raha_test::runRiskDetailed(
        source, RiskDebugMode::Both, nullptr, false, false, mainPath);
    CHECK(stale.run.ok);
    CHECK_CONTAINS(stale.run.warnings, "stale");
    const RiskPointRecord* staleAdd = findPoint(stale.analysis, "safe_add(2, 3)");
    CHECK(staleAdd != nullptr);
    if (staleAdd != nullptr) {
        CHECK_EQ(staleAdd->packageScore, -1);
        CHECK(!staleAdd->packageTrusted);
        CHECK_EQ(staleAdd->finalScore, staleAdd->heuristicScore);
    }
}

TEST_CASE(risk_package_untrusted_raise_manifest_and_invalid_model) {
    raha_test::TempDirectory dir("risk_pkg_raise");
    const std::filesystem::path pkgPath =
        std::filesystem::path(dir.path) / "unsafe";
    std::filesystem::create_directories(pkgPath);
    std::ofstream(pkgPath / "raha.risk")
        << manifest("unsafe", "1.0.0",
                    "data = risk_data.jsonl\nmodel = risk_model.txt\n");
    std::ofstream(pkgPath / "unsafe.rh")
        << "function scary(int a) {\n"
           "    return a + 1\n"
           "}\n";
    std::string data;
    for (int i = 0; i < 8; ++i) {
        data += callSample("unsafe", "1.0.0", "scary", 9);
    }
    std::ofstream(pkgPath / "risk_data.jsonl") << data;
    std::string out;
    std::string err;
    CHECK_EQ(runCmd({"train", pkgPath.string()}, out, err), 0);

    const std::string source =
        "import \"unsafe/unsafe.rh\"\n"
        "x = scary(1)\n";
    const std::string mainPath = dir.write("main.rh", source);
    const auto untrusted = raha_test::runRiskDetailed(
        source, RiskDebugMode::None, nullptr, false, false, mainPath);
    CHECK(untrusted.run.warnings.empty());
    const RiskPointRecord* point = findPoint(untrusted.analysis, "scary(1)");
    CHECK(point != nullptr);
    if (point != nullptr) {
        CHECK_EQ(point->packageScore, 9);
        CHECK_EQ(point->finalScore, 9);
    }

    // Corrupt model: warn and ignore it, package and non-package behavior stay valid.
    std::ofstream(pkgPath / "risk_model.txt", std::ios::trunc) << "not a model\n";
    const auto invalid = raha_test::runRiskDetailed(
        source, RiskDebugMode::None, nullptr, false, false, mainPath);
    CHECK(invalid.run.ok);
    CHECK_CONTAINS(invalid.run.warnings, "model ignored");
    const RiskPointRecord* ignored = findPoint(invalid.analysis, "scary(1)");
    CHECK(ignored != nullptr);
    if (ignored != nullptr) {
        CHECK_EQ(ignored->packageScore, -1);
        CHECK_EQ(ignored->finalScore, ignored->heuristicScore);
    }
    CHECK_EQ(runCmd({"trust", pkgPath.string(), "--project", dir.path.string()}, out, err),
             1);
    CHECK_CONTAINS(err, "invalid model");

    // A package cannot declare its own trust in the manifest.
    std::ofstream(pkgPath / "raha.risk", std::ios::trunc)
        << manifest("unsafe", "1.0.0", "model = risk_model.txt\ntrusted = true\n");
    CHECK_EQ(runCmd({"validate", pkgPath.string()}, out, err), 1);
    CHECK_CONTAINS(err, "unknown key 'trusted'");
    const auto selfTrust = raha_test::runRiskDetailed(
        source, RiskDebugMode::None, nullptr, false, false, mainPath);
    CHECK(selfTrust.run.ok);
    CHECK_CONTAINS(selfTrust.run.warnings, "package ignored");
    CHECK(!selfTrust.run.output.empty());
}

TEST_CASE(risk_package_data_validation_and_deterministic_trainer) {
    raha_test::TempDirectory dir("risk_pkg_data");
    const std::filesystem::path pkgPath =
        std::filesystem::path(dir.path) / "pkg";
    std::filesystem::create_directories(pkgPath);
    std::ofstream(pkgPath / "raha.risk")
        << manifest("pkg", "1.0.0", "data = risk_data.jsonl\nmodel = model.txt\n");
    std::ofstream(pkgPath / "pkg.rh")
        << "function f(int a) {\n"
           "    return a\n"
           "}\n";

    // Explicit labels are required; absence of a guard is not a safe label.
    std::ofstream(pkgPath / "risk_data.jsonl")
        << "{\"schema\":1,\"package\":\"pkg\",\"version\":\"1.0.0\","
           "\"function\":\"f\",\"kind\":\"call\","
           "\"features\":[0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0]}\n";
    std::string out;
    std::string err;
    CHECK_EQ(runCmd({"validate", pkgPath.string()}, out, err), 1);
    CHECK_CONTAINS(out, "missing explicit label");

    // Wrong feature count is rejected.
    std::ofstream(pkgPath / "risk_data.jsonl", std::ios::trunc)
        << "{\"schema\":1,\"package\":\"pkg\",\"version\":\"1.0.0\","
           "\"function\":\"f\",\"kind\":\"call\","
           "\"features\":[0,0,0,1],\"label\":2}\n";
    CHECK_EQ(runCmd({"validate", pkgPath.string()}, out, err), 1);
    CHECK_CONTAINS(out, "features must contain 16 values");

    // Deterministic training: same data produces byte-identical weights.
    std::ofstream(pkgPath / "risk_data.jsonl", std::ios::trunc)
        << callSample("pkg", "1.0.0", "f", 2) << callSample("pkg", "1.0.0", "f", 2)
        << callSample("pkg", "1.0.0", "f", 8) << callSample("pkg", "1.0.0", "f", 8);
    RiskPackageInfo info;
    std::string error;
    CHECK(loadRiskPackageInfo(pkgPath.string(), info, error));
    std::vector<RiskDataSample> samples;
    std::string dataHash;
    CHECK(readRiskDataset(info.manifest, samples, dataHash, error));
    RiskNnWeights first;
    RiskNnWeights second;
    CHECK(trainRiskModel(samples, first, error));
    CHECK(trainRiskModel(samples, second, error));
    const std::string modelA = (pkgPath / "model_a.txt").string();
    const std::string modelB = (pkgPath / "model_b.txt").string();
    CHECK(writeRiskModelFile(info, first, dataHash, modelA, error));
    CHECK(writeRiskModelFile(info, second, dataHash, modelB, error));
    CHECK_EQ(readAll(modelA), readAll(modelB));
    CHECK_EQ(runCmd({"train", pkgPath.string()}, out, err), 0);
    CHECK_EQ(readAll((pkgPath / "model.txt").string()), readAll(modelA));
    CHECK_EQ(runCmd({"untrust", pkgPath.string(), "--project", dir.path.string()}, out, err),
             0);
}

TEST_CASE(risk_package_cache_accounts_for_packages_and_trust) {
    raha_test::TempDirectory dir("risk_pkg_cache");
    const std::filesystem::path pkgPath =
        std::filesystem::path(dir.path) / "math";
    std::filesystem::create_directories(pkgPath);
    std::ofstream(pkgPath / "raha.risk")
        << manifest("math", "0.1.0",
                    "data = risk_data.jsonl\nmodel = risk_model.txt\n");
    std::ofstream(pkgPath / "math.rh")
        << "function safe_add(int a, int b) {\n"
           "    return a + b\n"
           "}\n";
    std::string data;
    for (int i = 0; i < 6; ++i) data += callSample("math", "0.1.0", "safe_add", 2);
    std::ofstream(pkgPath / "risk_data.jsonl") << data;
    std::string out;
    std::string err;
    CHECK_EQ(runCmd({"train", pkgPath.string()}, out, err), 0);

    const std::string source =
        "import \"math/math.rh\"\n"
        "x = safe_add(2, 3)\n";
    const std::string mainPath = dir.write("main.rh", source);
    Program program = parseProgramWithImports(source, mainPath);
    injectStdlib(program);
    Analyzer analyzer;
    analyzer.analyze(program, true);
    PreconditionAnalyzer preconditionAnalyzer;
    const auto preconditions = preconditionAnalyzer.collect(program);
    const RiskPackageContext context =
        loadRiskPackageContext(program, dir.path.string(), nullptr);
    CHECK(!context.fingerprint.empty());
    RiskAnalysisOptions options;
    options.packages = &context;
    RiskAnalyzer riskAnalyzer;
    const RiskAnalysisResult first = riskAnalyzer.analyzeDetailed(program, preconditions, options);
    const RiskPointRecord* point = findPoint(first, "safe_add(2, 3)");
    CHECK(point != nullptr);
    if (point != nullptr) {
        CHECK(!point->packageRoot.empty());
        CHECK_EQ(point->packageScore, 2);
    }

    CacheConfig config;
    CacheKeyInputs inputs;
    inputs.packageFingerprint = context.fingerprint;
    CachedAnalysis prepared = buildCachedAnalysis(program, preconditions, first, true);
    CHECK(writeCache(mainPath, source, config, prepared, inputs));
    CacheLoadResult hit = readCache(mainPath, source, config, program, inputs);
    CHECK(hit.status == CacheStatus::Hit);
    RiskAnalysisResult cachedRisk = riskAnalyzer.analyzeWithCached(
        program, hit.analysis.preconditions, hit.analysis.riskPoints, options);
    CHECK(cachedRisk.cacheConsistent);
    CHECK_EQ(cachedRisk.report, first.report);

    // Trust changes the package fingerprint and therefore the cache key.
    CHECK_EQ(runCmd({"trust", pkgPath.string(), "--project", dir.path.string()}, out, err), 0);
    const RiskPackageContext trustedContext =
        loadRiskPackageContext(program, dir.path.string(), nullptr);
    CHECK(trustedContext.fingerprint != context.fingerprint);
    CacheKeyInputs trustedInputs = inputs;
    trustedInputs.packageFingerprint = trustedContext.fingerprint;
    CHECK(readCache(mainPath, source, config, program, trustedInputs).status ==
          CacheStatus::Miss);

    CacheKeyInputs changedVersion = inputs;
    changedVersion.packageVersion = kRiskPackageVersion + 1;
    CHECK(computeCacheKey(source, config, inputs) !=
          computeCacheKey(source, config, changedVersion));
}
