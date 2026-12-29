#pragma once

#include <array>
#include <map>
#include <string>

namespace raha {

constexpr int kRiskNnVersion = 2;
constexpr int kRiskNnInputCount = 16;
constexpr int kRiskNnHiddenCount = 16;

constexpr int kRiskFeatureArray = 0;
constexpr int kRiskFeatureDivision = 1;
constexpr int kRiskFeatureDereference = 2;
constexpr int kRiskFeatureCall = 3;
constexpr int kRiskFeatureGoto = 4;
constexpr int kRiskFeatureFromInput = 5;
constexpr int kRiskFeatureInLoop = 6;
constexpr int kRiskFeatureLoopDepth = 7;
constexpr int kRiskFeatureInIf = 8;
constexpr int kRiskFeatureKnownSafe = 9;
constexpr int kRiskFeatureKnownUnsafe = 10;
constexpr int kRiskFeatureDirectGuard = 11;
constexpr int kRiskFeaturePrecondition = 12;
constexpr int kRiskFeatureAlloc = 13;
constexpr int kRiskFeatureFree = 14;
constexpr int kRiskFeatureAutofree = 15;

struct RiskFeatures {
    std::array<int, kRiskNnInputCount> values{};
    int line = 0;
    int col = 0;
    std::string text;
};

struct RiskNnWeights {
    std::array<std::array<double, kRiskNnInputCount>, kRiskNnHiddenCount> inputWeights{};
    std::array<double, kRiskNnHiddenCount> hiddenBiases{};
    std::array<double, kRiskNnHiddenCount> outputWeights{};
    double outputBias = 0.0;
    // Package models learn one bias per covered function. Empty for the
    // global model. A package model applies only to listed functions.
    std::map<std::string, double> functionBiases;
};

struct RiskNnResult {
    bool ok = false;
    int score = 0;
    std::string reason;
};

const RiskNnWeights& embeddedRiskNnWeights();
bool validateRiskFeatures(const RiskFeatures& features, std::string& reason);
bool validateRiskNnWeights(const RiskNnWeights& weights, std::string& reason);
RiskNnResult evaluateRiskNn(const RiskFeatures& features);
RiskNnResult evaluateRiskNn(const RiskFeatures& features, const RiskNnWeights& weights);
// Evaluates a package model for a specific callee. Returns ok=false when the
// function has no learned bias entry, so uncovered functions are never lowered.
RiskNnResult evaluateRiskNnForFunction(const RiskFeatures& features,
                                       const RiskNnWeights& weights,
                                       const std::string& functionName);

}
