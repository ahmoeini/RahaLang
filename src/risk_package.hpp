#pragma once

#include "ast.hpp"
#include "risk_nn.hpp"

#include <iosfwd>
#include <map>
#include <string>
#include <vector>

namespace raha {

constexpr int kRiskPackageDataSchema = 1;
constexpr int kRiskPackageTrainerVersion = 1;

// Identifies a package declaration used by risk attribution.
struct PackageOrigin {
    std::string root;
    std::string name;
    std::string version;
};

struct RiskDataSample {
    RiskFeatures features;
    int label = 0;
    std::string function;
    std::string kind;
};

struct RiskPackageManifest {
    std::string root;
    std::string name;
    std::string version;
    std::string dataRelPath;
    std::string modelRelPath;
    bool hasData = false;
    bool hasModel = false;
};

struct RiskPackageInfo {
    RiskPackageManifest manifest;
    std::string sourceHash;
    bool hasData = false;
    bool dataValid = false;
    std::string dataHash;
    std::string dataError;
    int sampleCount = 0;
    bool hasModel = false;
    bool modelValid = false;
    std::string modelHash;
    std::string modelError;
    std::string modelSourceHash;
    std::string modelDataHash;
    bool trusted = false;
    RiskNnWeights weights;
};

struct RiskPackageContext {
    std::vector<RiskPackageInfo> packages;
    std::map<std::string, std::size_t> byRoot;
    std::string fingerprint;

    const RiskPackageInfo* find(const std::string& root) const;
};

struct RiskTrustEntry {
    std::string name;
    std::string version;
    std::string sourceHash;
    std::string dataHash;
    std::string modelHash;
};

// Canonical package root for an imported source file, or empty when the file
// does not live inside a directory containing `raha.risk`.
std::string findRiskPackageRoot(const std::string& sourcePath);

// Maps every imported package function name to its package origin. The main
// program and injected stdlib functions are never attributed to a package.
std::map<std::string, PackageOrigin> discoverPackageOrigins(const Program& program);

std::string riskPackageSourceHash(const std::string& root);

bool loadRiskPackageInfo(const std::string& root, RiskPackageInfo& info, std::string& error);
RiskPackageContext loadRiskPackageContext(const Program& program, const std::string& projectDir,
                                          std::ostream* warnings);

bool readRiskDataset(const RiskPackageManifest& manifest, std::vector<RiskDataSample>& samples,
                     std::string& dataHash, std::string& error);
bool trainRiskModel(const std::vector<RiskDataSample>& samples, RiskNnWeights& weights,
                    std::string& error);
bool writeRiskModelFile(const RiskPackageInfo& info, const RiskNnWeights& weights,
                        const std::string& dataHash, const std::string& path,
                        std::string& error);

bool loadRiskTrustFile(const std::string& projectDir, std::vector<RiskTrustEntry>& entries,
                       std::string& error);
bool saveRiskTrustFile(const std::string& projectDir,
                       const std::vector<RiskTrustEntry>& entries, std::string& error);

// Runs the same deterministic training as `raha risk train` for a package that
// declares both risk data and a model. Packages without both are left untouched
// (message stays empty). Failures are reported through error without creating
// trust or modifying unrelated packages.
bool autoTrainRiskPackage(const std::string& packageRoot, std::string& message,
                          std::string& error);

// Implements `raha risk train|validate|trust|untrust ...`.
int runRiskCommand(const std::vector<std::string>& args, std::ostream& out, std::ostream& err);

}  // namespace raha
