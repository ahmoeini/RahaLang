#include "risk_nn.hpp"

#include "risk_nn_weights.hpp"

#include <algorithm>
#include <cmath>

namespace raha {

namespace {

bool isBit(int value) {
    return value == 0 || value == 1;
}

}

bool validateRiskFeatures(const RiskFeatures& features, std::string& reason) {
    int typeCount = 0;
    const int typeIndexes[] = {
        kRiskFeatureArray, kRiskFeatureDivision, kRiskFeatureDereference,
        kRiskFeatureCall, kRiskFeatureGoto, kRiskFeatureAlloc,
        kRiskFeatureFree, kRiskFeatureAutofree};
    for (int index : typeIndexes) {
        if (!isBit(features.values[static_cast<std::size_t>(index)])) {
            reason = "type features must be 0 or 1";
            return false;
        }
        typeCount += features.values[static_cast<std::size_t>(index)];
    }
    if (typeCount != 1) {
        reason = "type features must be one-hot";
        return false;
    }
    const int bitIndexes[] = {
        kRiskFeatureFromInput, kRiskFeatureInLoop, kRiskFeatureInIf,
        kRiskFeatureKnownSafe, kRiskFeatureKnownUnsafe, kRiskFeatureDirectGuard,
        kRiskFeaturePrecondition};
    for (int index : bitIndexes) {
        if (!isBit(features.values[static_cast<std::size_t>(index)])) {
            reason = "feature flags must be 0 or 1";
            return false;
        }
    }
    const int loopDepth = features.values[static_cast<std::size_t>(kRiskFeatureLoopDepth)];
    if (loopDepth < 0 || loopDepth > 3) {
        reason = "loop depth must be between 0 and 3";
        return false;
    }
    const bool inLoop = features.values[static_cast<std::size_t>(kRiskFeatureInLoop)] == 1;
    if (inLoop != (loopDepth > 0)) {
        reason = "in-loop flag does not match loop depth";
        return false;
    }
    const bool knownSafe = features.values[static_cast<std::size_t>(kRiskFeatureKnownSafe)] == 1;
    const bool knownUnsafe =
        features.values[static_cast<std::size_t>(kRiskFeatureKnownUnsafe)] == 1;
    if (knownSafe && knownUnsafe) {
        reason = "known-safe and known-unsafe cannot both be set";
        return false;
    }
    reason.clear();
    return true;
}

bool validateRiskNnWeights(const RiskNnWeights& weights, std::string& reason) {
    for (const auto& row : weights.inputWeights) {
        for (double value : row) {
            if (!std::isfinite(value)) {
                reason = "neural network weights contain non-finite values";
                return false;
            }
        }
    }
    for (double value : weights.hiddenBiases) {
        if (!std::isfinite(value)) {
            reason = "neural network weights contain non-finite values";
            return false;
        }
    }
    for (double value : weights.outputWeights) {
        if (!std::isfinite(value)) {
            reason = "neural network weights contain non-finite values";
            return false;
        }
    }
    if (!std::isfinite(weights.outputBias)) {
        reason = "neural network weights contain non-finite values";
        return false;
    }
    for (const auto& entry : weights.functionBiases) {
        if (entry.first.empty() || !std::isfinite(entry.second) ||
            std::fabs(entry.second) > 100000.0) {
            reason = "neural network function bias is invalid";
            return false;
        }
    }
    reason.clear();
    return true;
}

RiskNnResult evaluateRiskNn(const RiskFeatures& features, const RiskNnWeights& weights) {
    RiskNnResult result;
    std::string reason;
    if (!validateRiskNnWeights(weights, reason)) {
        result.reason = reason;
        return result;
    }
    if (!validateRiskFeatures(features, reason)) {
        result.reason = "invalid neural network input: " + reason;
        return result;
    }
    double hidden[kRiskNnHiddenCount];
    for (int h = 0; h < kRiskNnHiddenCount; ++h) {
        double sum = weights.hiddenBiases[static_cast<std::size_t>(h)];
        for (int i = 0; i < kRiskNnInputCount; ++i) {
            sum += weights.inputWeights[static_cast<std::size_t>(h)]
                                        [static_cast<std::size_t>(i)] *
                   static_cast<double>(features.values[static_cast<std::size_t>(i)]);
        }
        hidden[h] = sum > 0.0 ? sum : 0.0;
    }
    double output = weights.outputBias;
    for (int h = 0; h < kRiskNnHiddenCount; ++h) {
        output += weights.outputWeights[static_cast<std::size_t>(h)] * hidden[h];
    }
    if (!std::isfinite(output)) {
        result.reason = "neural network output is not finite";
        return result;
    }
    long long rounded = static_cast<long long>(std::floor(output + 0.5));
    if (rounded < 1) rounded = 1;
    if (rounded > 10) rounded = 10;
    result.ok = true;
    result.score = static_cast<int>(rounded);
    return result;
}

RiskNnResult evaluateRiskNn(const RiskFeatures& features) {
    return evaluateRiskNn(features, embeddedRiskNnWeights());
}

RiskNnResult evaluateRiskNnForFunction(const RiskFeatures& features,
                                       const RiskNnWeights& weights,
                                       const std::string& functionName) {
    RiskNnResult result;
    auto bias = weights.functionBiases.find(functionName);
    if (bias == weights.functionBiases.end()) {
        result.reason = "function is not covered by the package model";
        return result;
    }
    std::string reason;
    if (!validateRiskNnWeights(weights, reason)) {
        result.reason = reason;
        return result;
    }
    if (!validateRiskFeatures(features, reason)) {
        result.reason = "invalid neural network input: " + reason;
        return result;
    }
    double hidden[kRiskNnHiddenCount];
    for (int h = 0; h < kRiskNnHiddenCount; ++h) {
        double sum = weights.hiddenBiases[static_cast<std::size_t>(h)];
        for (int i = 0; i < kRiskNnInputCount; ++i) {
            sum += weights.inputWeights[static_cast<std::size_t>(h)]
                                        [static_cast<std::size_t>(i)] *
                   static_cast<double>(features.values[static_cast<std::size_t>(i)]);
        }
        hidden[h] = sum > 0.0 ? sum : 0.0;
    }
    double output = weights.outputBias + bias->second;
    for (int h = 0; h < kRiskNnHiddenCount; ++h) {
        output += weights.outputWeights[static_cast<std::size_t>(h)] * hidden[h];
    }
    if (!std::isfinite(output)) {
        result.reason = "neural network output is not finite";
        return result;
    }
    long long rounded = static_cast<long long>(std::floor(output + 0.5));
    if (rounded < 1) rounded = 1;
    if (rounded > 10) rounded = 10;
    result.ok = true;
    result.score = static_cast<int>(rounded);
    return result;
}

}
