#pragma once

#include "ast.hpp"
#include "precondition.hpp"

#include <array>
#include <string>
#include <vector>

namespace raha {

constexpr int kRiskHeuristicVersion = 1;
constexpr int kRiskBoundaryThreshold = 7;
constexpr int kRiskHighThreshold = 9;
constexpr int kRiskFeatureCount = 13;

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

struct RiskFeatures {
    std::array<int, kRiskFeatureCount> values{};
    int line = 0;
    int col = 0;
    std::string text;
};

enum class RiskPointKind : int {
    ArrayIndex = 0,
    Division = 1,
    Dereference = 2,
    Call = 3,
    Goto = 4
};

struct RiskPointRecord {
    std::string section;
    RiskPointKind kind = RiskPointKind::ArrayIndex;
    int line = 0;
    int col = 0;
    std::string text;
    RiskFeatures features;
    int heuristicScore = 0;
    int finalScore = 0;
};

struct RiskAnalysisResult {
    std::string report;
    std::vector<RiskPointRecord> points;
    bool cacheConsistent = true;
};

class RiskAnalyzer {
public:
    std::string analyze(const Program& program) const;
    std::string analyze(const Program& program,
                        const std::vector<FunctionPreconditions>& preconditions) const;
    RiskAnalysisResult analyzeDetailed(const Program& program) const;
    RiskAnalysisResult analyzeDetailed(
        const Program& program, const std::vector<FunctionPreconditions>& preconditions) const;
    std::vector<RiskPointRecord> collectPoints(
        const Program& program,
        const std::vector<FunctionPreconditions>& preconditions) const;
    RiskAnalysisResult analyzeWithCached(
        const Program& program, const std::vector<FunctionPreconditions>& preconditions,
        const std::vector<RiskPointRecord>& cachedPoints) const;
};

int riskHeuristicScoreFromFeatures(const RiskFeatures& features);
const char* riskZoneName(int score);
const char* riskPointKindName(RiskPointKind kind);
std::string renderRiskReport(const std::vector<RiskPointRecord>& points);

}
