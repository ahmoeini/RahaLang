#pragma once

#include "ast.hpp"
#include "precondition.hpp"
#include "risk_nn.hpp"

#include <iosfwd>
#include <string>
#include <vector>

namespace raha {

constexpr int kRiskHeuristicVersion = 1;
constexpr int kRiskBoundaryThreshold = 7;
constexpr int kRiskHighThreshold = 9;

enum class RiskPointKind : int {
    ArrayIndex = 0,
    Division = 1,
    Dereference = 2,
    Call = 3,
    Goto = 4,
    Alloc = 5,
    Free = 6,
    Autofree = 7,
    FileOpen = 8,
    FileWrite = 9,
    ProcessExec = 10,
    Time = 11,
    Environment = 12
};

enum class RiskDebugMode { None, Nn, Heuristic, Both };

struct RiskPointRecord {
    std::string section;
    RiskPointKind kind = RiskPointKind::ArrayIndex;
    int line = 0;
    int col = 0;
    std::string text;
    RiskFeatures features;
    int heuristicScore = 0;
    int nnScore = 0;
    int finalScore = 0;
    // Package attribution for Call points that resolve to a package function.
    std::string packageName;
    std::string packageVersion;
    std::string packageRoot;
    std::string packageFunction;
    int packageScore = -1;
    bool packageTrusted = false;
};

struct RiskAnalysisResult {
    std::string report;
    std::vector<RiskPointRecord> points;
    int nnEvaluated = 0;
    int nnSkippedCached = 0;
    int fallbackCount = 0;
    bool cacheConsistent = true;
};

struct RiskPackageContext;

struct RiskAnalysisOptions {
    RiskDebugMode debug = RiskDebugMode::None;
    const RiskNnWeights* weights = nullptr;
    std::ostream* warnings = nullptr;
    // When null, package metadata is discovered from Program::mainSourcePath.
    const RiskPackageContext* packages = nullptr;
};

class RiskAnalyzer {
public:
    std::string analyze(const Program& program) const;
    std::string analyze(const Program& program,
                        const std::vector<FunctionPreconditions>& preconditions) const;
    RiskAnalysisResult analyzeDetailed(const Program& program,
                                       const RiskAnalysisOptions& options = {}) const;
    RiskAnalysisResult analyzeDetailed(
        const Program& program, const std::vector<FunctionPreconditions>& preconditions,
        const RiskAnalysisOptions& options = {}) const;
    std::vector<RiskPointRecord> collectPoints(
        const Program& program,
        const std::vector<FunctionPreconditions>& preconditions) const;
    RiskAnalysisResult analyzeWithCached(
        const Program& program, const std::vector<FunctionPreconditions>& preconditions,
        const std::vector<RiskPointRecord>& cachedPoints,
        const RiskAnalysisOptions& options = {}) const;
};

int riskHeuristicScoreFromFeatures(const RiskFeatures& features);
int riskHeuristicScoreForKind(RiskPointKind kind, const RiskFeatures& features);
int riskFinalScore(int heuristicScore, int nnScore);
// Untrusted package models can only raise the score. A trusted model for a
// package Call point replaces the heuristic/global score and may lower it.
int riskPackageFinalScore(int heuristicScore, int nnScore, int packageScore,
                          bool packageTrusted);
const char* riskZoneName(int score);
const char* riskPointKindName(RiskPointKind kind);
bool riskPointUsesNn(RiskPointKind kind);
bool riskKindForBuiltinCallee(const std::string& callee, RiskPointKind& kind);
bool riskKindForStdlibCallee(const std::string& callee, RiskPointKind& kind);
bool isDangerousCommand(const std::string& command, std::string& reason);
std::string renderRiskReport(const std::vector<RiskPointRecord>& points,
                             RiskDebugMode debug = RiskDebugMode::None);
int combineRiskScores(const RiskFeatures& features, int heuristicScore,
                      const RiskNnWeights& weights, std::ostream* warnings,
                      int* nnScoreOut = nullptr, bool* fallbackOut = nullptr);
void emitRiskNnFallback(std::ostream& out, int line, const std::string& reason);

}
