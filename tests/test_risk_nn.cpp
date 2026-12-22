#include "test_util.hpp"

#include <cmath>
#include <limits>
#include <sstream>
#include <string>

namespace {

raha::RiskFeatures makeFeatures(raha::RiskPointKind kind, bool knownSafe = false,
                                bool knownUnsafe = false, int loopDepth = 0,
                                bool inIf = false, bool fromInput = false,
                                bool directGuard = false, bool precondition = false,
                                int line = 1) {
    raha::RiskFeatures features;
    int featureIndex = static_cast<int>(kind);
    if (kind == raha::RiskPointKind::Alloc) featureIndex = raha::kRiskFeatureAlloc;
    if (kind == raha::RiskPointKind::Free) featureIndex = raha::kRiskFeatureFree;
    if (kind == raha::RiskPointKind::Autofree) featureIndex = raha::kRiskFeatureAutofree;
    features.values[static_cast<std::size_t>(featureIndex)] = 1;
    features.values[raha::kRiskFeatureFromInput] = fromInput ? 1 : 0;
    features.values[raha::kRiskFeatureInLoop] = loopDepth > 0 ? 1 : 0;
    features.values[raha::kRiskFeatureLoopDepth] = loopDepth;
    features.values[raha::kRiskFeatureInIf] = inIf ? 1 : 0;
    features.values[raha::kRiskFeatureKnownSafe] = knownSafe ? 1 : 0;
    features.values[raha::kRiskFeatureKnownUnsafe] = knownUnsafe ? 1 : 0;
    features.values[raha::kRiskFeatureDirectGuard] = directGuard ? 1 : 0;
    features.values[raha::kRiskFeaturePrecondition] = precondition ? 1 : 0;
    features.line = line;
    features.col = 1;
    features.text = "point";
    return features;
}

raha::RiskNnWeights constantModel(double outputBias) {
    raha::RiskNnWeights weights;
    weights.outputBias = outputBias;
    return weights;
}

}

TEST_CASE(risk_nn_embedded_model_matches_heuristic_for_all_valid_features) {
    std::string reason;
    CHECK(raha::validateRiskNnWeights(raha::embeddedRiskNnWeights(), reason));
    CHECK(reason.empty());
    int checked = 0;
    for (int kind = 0; kind < 8; ++kind) {
        for (int fromInput = 0; fromInput < 2; ++fromInput) {
            for (int loopDepth = 0; loopDepth < 4; ++loopDepth) {
                for (int inIf = 0; inIf < 2; ++inIf) {
                    for (int knownSafe = 0; knownSafe < 2; ++knownSafe) {
                        for (int knownUnsafe = 0; knownUnsafe < 2; ++knownUnsafe) {
                            if (knownSafe && knownUnsafe) continue;
                            for (int directGuard = 0; directGuard < 2; ++directGuard) {
                                for (int precondition = 0; precondition < 2; ++precondition) {
                                    raha::RiskFeatures features =
                                        makeFeatures(static_cast<raha::RiskPointKind>(kind),
                                                     knownSafe == 1, knownUnsafe == 1,
                                                     loopDepth, inIf == 1,
                                                     fromInput == 1, directGuard == 1,
                                                     precondition == 1);
                                    raha::RiskNnResult first = raha::evaluateRiskNn(features);
                                    CHECK(first.ok);
                                    CHECK_EQ(first.score,
                                             raha::riskHeuristicScoreFromFeatures(features));
                                    raha::RiskNnResult second = raha::evaluateRiskNn(features);
                                    CHECK_EQ(first.score, second.score);
                                    ++checked;
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    CHECK_EQ(checked, 1536);
}

TEST_CASE(risk_nn_feature_validation_rejects_invalid_vectors) {
    std::string reason;
    raha::RiskFeatures noType;
    CHECK(!raha::validateRiskFeatures(noType, reason));
    CHECK_CONTAINS(reason, "one-hot");

    raha::RiskFeatures bothTypes = makeFeatures(raha::RiskPointKind::ArrayIndex);
    bothTypes.values[raha::kRiskFeatureDivision] = 1;
    CHECK(!raha::validateRiskFeatures(bothTypes, reason));

    raha::RiskFeatures mixedMemoryType = makeFeatures(raha::RiskPointKind::Alloc);
    mixedMemoryType.values[raha::kRiskFeatureGoto] = 1;
    CHECK(!raha::validateRiskFeatures(mixedMemoryType, reason));
    CHECK_CONTAINS(reason, "one-hot");

    raha::RiskFeatures noKind = makeFeatures(raha::RiskPointKind::ArrayIndex);
    noKind.values[raha::kRiskFeatureArray] = 0;
    CHECK(!raha::validateRiskFeatures(noKind, reason));
    CHECK_CONTAINS(reason, "one-hot");

    raha::RiskFeatures badMemoryBit = makeFeatures(raha::RiskPointKind::Free);
    badMemoryBit.values[raha::kRiskFeatureFree] = 2;
    CHECK(!raha::validateRiskFeatures(badMemoryBit, reason));
    CHECK_CONTAINS(reason, "0 or 1");

    raha::RiskFeatures bothHazards =
        makeFeatures(raha::RiskPointKind::ArrayIndex, true, true);
    CHECK(!raha::validateRiskFeatures(bothHazards, reason));
    CHECK_CONTAINS(reason, "known-safe");

    raha::RiskFeatures badDepth =
        makeFeatures(raha::RiskPointKind::ArrayIndex, false, false, 3);
    badDepth.values[raha::kRiskFeatureLoopDepth] = 4;
    CHECK(!raha::validateRiskFeatures(badDepth, reason));
    CHECK_CONTAINS(reason, "loop depth");

    raha::RiskFeatures badLoopFlag =
        makeFeatures(raha::RiskPointKind::ArrayIndex, false, false, 2);
    badLoopFlag.values[raha::kRiskFeatureInLoop] = 0;
    CHECK(!raha::validateRiskFeatures(badLoopFlag, reason));
    CHECK_CONTAINS(reason, "in-loop");

    raha::RiskFeatures badBit = makeFeatures(raha::RiskPointKind::ArrayIndex);
    badBit.values[raha::kRiskFeatureFromInput] = 2;
    CHECK(!raha::validateRiskFeatures(badBit, reason));
    CHECK_CONTAINS(reason, "0 or 1");
}

TEST_CASE(risk_nn_invalid_input_falls_back_with_warning) {
    raha::RiskFeatures features =
        makeFeatures(raha::RiskPointKind::ArrayIndex, true, true, 0, false, false,
                     false, false, 3);
    std::ostringstream warnings;
    bool fallback = false;
    int nnScore = 0;
    const int finalScore = raha::combineRiskScores(
        features, 8, raha::embeddedRiskNnWeights(), &warnings, &nnScore, &fallback);
    CHECK(fallback);
    CHECK_EQ(finalScore, 8);
    CHECK_EQ(nnScore, 8);
    const std::string text = warnings.str();
    CHECK_CONTAINS(text, "[nn-fallback] line 3:");
    CHECK_CONTAINS(text, "invalid neural network input");
    CHECK_CONTAINS(text, "heuristic used");
}

TEST_CASE(risk_nn_invalid_weights_fall_back_with_warning) {
    raha::RiskNnWeights weights = raha::embeddedRiskNnWeights();
    weights.inputWeights[0][0] = std::nan("");
    std::string reason;
    CHECK(!raha::validateRiskNnWeights(weights, reason));
    CHECK_CONTAINS(reason, "non-finite");

    raha_test::DetailedRiskOutcome result = raha_test::runRiskDetailed(
        "function get(array arr, int i) {\n"
        "    return arr[i]\n"
        "}\n",
        raha::RiskDebugMode::None, &weights);
    CHECK(result.run.ok);
    CHECK_EQ(result.analysis.fallbackCount, 1);
    CHECK_EQ(result.analysis.nnEvaluated, 0);
    CHECK_CONTAINS(result.run.warnings, "[nn-fallback] line 0:");
    CHECK_CONTAINS(result.run.warnings, "heuristic used");
    CHECK_CONTAINS(result.run.output, "risk=7 (boundary)");
}

TEST_CASE(risk_nn_non_finite_output_falls_back) {
    raha::RiskNnWeights weights = raha::embeddedRiskNnWeights();
    for (auto& row : weights.inputWeights) row.fill(0.0);
    weights.hiddenBiases.fill(0.0);
    weights.hiddenBiases[0] = std::numeric_limits<double>::max();
    weights.outputWeights.fill(0.0);
    weights.outputWeights[0] = std::numeric_limits<double>::max();
    weights.outputBias = 0.0;
    std::string reason;
    CHECK(raha::validateRiskNnWeights(weights, reason));

    raha::RiskFeatures features = makeFeatures(raha::RiskPointKind::ArrayIndex);
    raha::RiskNnResult nn = raha::evaluateRiskNn(features, weights);
    CHECK(!nn.ok);
    CHECK_CONTAINS(nn.reason, "not finite");

    std::ostringstream warnings;
    bool fallback = false;
    int nnScore = 0;
    const int finalScore =
        raha::combineRiskScores(features, 6, weights, &warnings, &nnScore, &fallback);
    CHECK(fallback);
    CHECK_EQ(finalScore, 6);
    CHECK_EQ(nnScore, 6);
    CHECK_CONTAINS(warnings.str(), "[nn-fallback] line 1:");
    CHECK_CONTAINS(warnings.str(), "heuristic used");
}

TEST_CASE(risk_nn_combination_is_conservative_maximum) {
    raha::RiskFeatures features = makeFeatures(raha::RiskPointKind::ArrayIndex);
    const raha::RiskNnWeights high = constantModel(10.0);
    const raha::RiskNnWeights low = constantModel(0.0);
    int nnScore = 0;
    CHECK_EQ(raha::combineRiskScores(features, 3, high, nullptr, &nnScore, nullptr), 10);
    CHECK_EQ(nnScore, 10);
    CHECK_EQ(raha::combineRiskScores(features, 9, low, nullptr, &nnScore, nullptr), 9);
    CHECK_EQ(nnScore, 1);
    CHECK_EQ(raha::riskFinalScore(1, 10), 10);
    CHECK_EQ(raha::riskFinalScore(10, 1), 10);
    CHECK_EQ(raha::riskFinalScore(7, 7), 7);
}

TEST_CASE(risk_nn_debug_modes_are_deterministic) {
    const std::string source =
        "values = [10, 20, 30]\n"
        "function pick(array arr, int i) {\n"
        "    return arr[i]\n"
        "}\n"
        "print(pick(values, 1))\n"
        "print(6 / 2)\n";
    raha_test::DetailedRiskOutcome normal =
        raha_test::runRiskDetailed(source, raha::RiskDebugMode::None);
    raha_test::DetailedRiskOutcome normalAgain =
        raha_test::runRiskDetailed(source, raha::RiskDebugMode::None);
    CHECK(normal.run.ok);
    CHECK_EQ(normal.run.output, normalAgain.run.output);
    CHECK(normal.run.warnings.empty());
    CHECK_CONTAINS(normal.run.output, "risk=7 (boundary)");

    raha_test::DetailedRiskOutcome nn =
        raha_test::runRiskDetailed(source, raha::RiskDebugMode::Nn);
    CHECK_CONTAINS(nn.run.output, "nn=7 (boundary)");
    CHECK(nn.run.output.find("risk=") == std::string::npos);

    raha_test::DetailedRiskOutcome heuristic =
        raha_test::runRiskDetailed(source, raha::RiskDebugMode::Heuristic);
    CHECK_CONTAINS(heuristic.run.output, "heuristic=7 (boundary)");
    CHECK(heuristic.run.output.find("risk=") == std::string::npos);

    raha_test::DetailedRiskOutcome both =
        raha_test::runRiskDetailed(source, raha::RiskDebugMode::Both);
    CHECK_CONTAINS(both.run.output, "risk=7 (boundary)");
    CHECK_CONTAINS(both.run.output, "heuristic=7 (boundary)");
    CHECK_CONTAINS(both.run.output, "nn=7 (boundary)");
    CHECK_EQ(both.run.output, raha_test::runRiskDetailed(source, raha::RiskDebugMode::Both).run.output);
}

TEST_CASE(risk_nn_memory_points_debug_and_max_combination) {
    raha::RiskFeatures riskyAlloc =
        makeFeatures(raha::RiskPointKind::Alloc, false, false, 0, false, true);
    CHECK_EQ(raha::riskHeuristicScoreFromFeatures(riskyAlloc), 7);
    CHECK_EQ(raha::evaluateRiskNn(riskyAlloc).score, 7);

    raha::RiskFeatures constantAlloc =
        makeFeatures(raha::RiskPointKind::Alloc, true, false);
    CHECK_EQ(raha::riskHeuristicScoreFromFeatures(constantAlloc), 3);
    CHECK_EQ(raha::evaluateRiskNn(constantAlloc).score, 3);

    raha::RiskFeatures freePoint =
        makeFeatures(raha::RiskPointKind::Free);
    CHECK_EQ(raha::riskHeuristicScoreFromFeatures(freePoint), 4);
    CHECK_EQ(raha::evaluateRiskNn(freePoint).score, 4);

    raha::RiskFeatures autofreePoint =
        makeFeatures(raha::RiskPointKind::Autofree, true, false);
    CHECK_EQ(raha::riskHeuristicScoreFromFeatures(autofreePoint), 4);
    CHECK_EQ(raha::evaluateRiskNn(autofreePoint).score, 4);

    raha::RiskFeatures deepAlloc =
        makeFeatures(raha::RiskPointKind::Alloc, false, false, 2, false, true);
    CHECK_EQ(raha::riskHeuristicScoreFromFeatures(deepAlloc), 9);
    CHECK_EQ(raha::evaluateRiskNn(deepAlloc).score, 9);

    const raha::RiskNnWeights high = constantModel(10.0);
    const raha::RiskNnWeights low = constantModel(0.0);
    int nnScore = 0;
    CHECK_EQ(raha::combineRiskScores(constantAlloc, 3, high, nullptr, &nnScore, nullptr), 10);
    CHECK_EQ(nnScore, 10);
    CHECK_EQ(raha::combineRiskScores(deepAlloc, 9, low, nullptr, &nnScore, nullptr), 9);
    CHECK_EQ(nnScore, 1);

    const std::string source =
        "accessibleMemory = true\n"
        "function f(int n) {\n"
        "    h = alloc(n)\n"
        "    free(h)\n"
        "}\n"
        "function g() {\n"
        "    autofree a = alloc(64)\n"
        "    free(a)\n"
        "}\n";
    raha_test::DetailedRiskOutcome both =
        raha_test::runRiskDetailed(source, raha::RiskDebugMode::Both, nullptr, true);
    CHECK(both.run.ok);
    CHECK(both.run.warnings.empty());
    CHECK_CONTAINS(both.run.output,
                   "line 3: alloc(n) risk=7 (boundary) heuristic=7 (boundary) nn=7 (boundary)");
    CHECK_CONTAINS(both.run.output,
                   "line 4: free(h) risk=4 (low) heuristic=4 (low) nn=4 (low)");
    CHECK_CONTAINS(both.run.output,
                   "line 7: autofree a = alloc(64) risk=4 (low) heuristic=4 (low) nn=4 (low)");
    CHECK_CONTAINS(both.run.output,
                   "line 8: free(a) risk=4 (low) heuristic=4 (low) nn=4 (low)");
    CHECK_EQ(both.run.output,
             raha_test::runRiskDetailed(source, raha::RiskDebugMode::Both, nullptr, true)
                 .run.output);

    raha_test::DetailedRiskOutcome nn =
        raha_test::runRiskDetailed(source, raha::RiskDebugMode::Nn, nullptr, true);
    CHECK_CONTAINS(nn.run.output, "line 3: alloc(n) nn=7 (boundary)");
    CHECK(nn.run.output.find("risk=") == std::string::npos);
    raha_test::DetailedRiskOutcome heuristic = raha_test::runRiskDetailed(
        source, raha::RiskDebugMode::Heuristic, nullptr, true);
    CHECK_CONTAINS(heuristic.run.output, "line 3: alloc(n) heuristic=7 (boundary)");
    CHECK(heuristic.run.output.find("risk=") == std::string::npos);
}

TEST_CASE(risk_nn_does_not_change_healthy_execution_or_guards) {
    const std::string healthy =
        "values = [1, 2, 3]\n"
        "print(values[1])\n";
    raha_test::RunOutcome baseline = raha_test::runSource(healthy);
    raha_test::expectOutput(baseline, "2\n", __FILE__, __LINE__);
    raha_test::RunOutcome repeated = raha_test::runSource(healthy);
    raha_test::expectOutput(repeated, "2\n", __FILE__, __LINE__);
    CHECK_EQ(baseline.output, repeated.output);
    CHECK_EQ(baseline.warnings, repeated.warnings);

    const std::string guarded =
        "values = [1]\n"
        "print(values[3])\n";
    raha_test::RunOutcome first = raha_test::runSource(guarded);
    raha_test::expectError(first, raha::ErrorPhase::Guard, 2, "array index guard",
                           __FILE__, __LINE__);
    raha_test::RunOutcome second = raha_test::runSource(guarded);
    raha_test::expectError(second, raha::ErrorPhase::Guard, 2, "array index guard",
                           __FILE__, __LINE__);
    CHECK_EQ(first.message, second.message);
}
