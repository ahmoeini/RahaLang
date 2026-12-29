#pragma once

#include "analyzer.hpp"
#include "ast.hpp"
#include "precondition.hpp"
#include "risk.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace raha {

constexpr int kCacheFormatVersion = 6;
constexpr int kRiskPackageVersion = 1;
constexpr const char* kInterpreterVersion = "raha-0.11.0";

using CacheKeyBytes = std::array<std::uint8_t, 32>;

struct CacheConfig {
    bool guardsEnabled = true;
    bool strict = false;
    std::string startName;
    bool accessibleMemory = false;
    bool sysAccess = false;
};

struct CacheKeyInputs {
    std::string interpreterVersion = kInterpreterVersion;
    int heuristicVersion = kRiskHeuristicVersion;
    int nnVersion = kRiskNnVersion;
    int boundaryThreshold = kRiskBoundaryThreshold;
    int highThreshold = kRiskHighThreshold;
    int formatVersion = kCacheFormatVersion;
    // Hash of package sources, data, models and trust state. Empty when the
    // program has no risk package metadata.
    std::string packageFingerprint;
    int packageVersion = kRiskPackageVersion;
};

enum class GuardDecisionKind : std::uint8_t {
    Entry = 0,
    ArrayIndex = 1,
    Division = 2,
    Modulo = 3,
    Dereference = 4
};

struct GuardDecision {
    GuardDecisionKind kind = GuardDecisionKind::Entry;
    std::string functionName;
    int line = 0;
    int col = 0;
    std::string detail;
};

struct CachedAnalysis {
    CacheKeyBytes sourceHash{};
    std::vector<FunctionPreconditions> preconditions;
    std::string riskReport;
    std::vector<RiskPointRecord> riskPoints;
    std::vector<GuardDecision> guardDecisions;
    std::vector<MemoryAnalysisRecord> memoryAnalysis;
};

enum class CacheStatus { Hit, Miss, Invalid };

struct CacheLoadResult {
    CacheStatus status = CacheStatus::Miss;
    CachedAnalysis analysis;
};

std::string sha256Hex(const std::string& data);
CacheKeyBytes computeCacheKey(const std::string& source, const CacheConfig& config,
                              const CacheKeyInputs& inputs = CacheKeyInputs());
std::string cacheKeyHex(const std::string& source, const CacheConfig& config,
                        const CacheKeyInputs& inputs = CacheKeyInputs());
std::string cacheDirectoryPath(const std::string& sourcePath);
std::string cacheFilePath(const std::string& sourcePath, const std::string& keyHex);
CachedAnalysis buildCachedAnalysis(const Program& program,
                                   const std::vector<FunctionPreconditions>& preconditions,
                                   const RiskAnalysisResult& risk, bool guardsEnabled);
bool writeCache(const std::string& sourcePath, const std::string& source,
                const CacheConfig& config, const CachedAnalysis& analysis,
                const CacheKeyInputs& inputs = CacheKeyInputs());
CacheLoadResult readCache(const std::string& sourcePath, const std::string& source,
                          const CacheConfig& config, const Program& program,
                          const CacheKeyInputs& inputs = CacheKeyInputs());
bool clearCache(const std::string& sourcePath);

}
