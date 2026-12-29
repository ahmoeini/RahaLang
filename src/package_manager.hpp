#pragma once

#include <iosfwd>
#include <string>
#include <vector>

namespace raha {

constexpr int kPackageArchiveVersion = 1;
constexpr int kPackageRegistrySchema = 1;

struct PackageRegistryEntry {
    std::string name;
    std::string version;
    std::string rpkg;
    std::string sha256;
    long long size = 0;
    bool hasRiskData = false;
    bool hasRiskModel = false;
};

struct PackageRegistryIndex {
    std::string name;
    std::vector<PackageRegistryEntry> packages;
};

// Deterministic RAHA-PKG 1 archive writer/reader. The archive stores every
// regular file from the package directory (except .raha_cache) sorted by its
// package-relative path, with a SHA-256 hash and size for each file.
bool packPackageDirectory(const std::string& packageDir, const std::string& outPath,
                          std::string& archiveSha256, long long& archiveSize,
                          std::string& error);
bool extractPackageArchive(const std::string& archiveData, const std::string& destDir,
                           std::string& error);
bool extractPackageArchiveFile(const std::string& archivePath, const std::string& destDir,
                               std::string& error);

// Builds a static registry directory:
//   api/v1/index.json
//   api/v1/packages/<name>.json
//   packages/<name>/<version>/<name>-<version>.rpkg
bool buildPackageRegistry(const std::string& packagesRoot, const std::string& outDir,
                          const std::string& registryName,
                          std::vector<PackageRegistryEntry>& entries, std::string& error);

bool parsePackageRegistryIndex(const std::string& json, PackageRegistryIndex& index,
                               std::string& error);
std::string renderPackageRegistryIndex(const PackageRegistryIndex& index);

// Minimal HTTP/1.1 client used by install/update/search/mirror sync.
bool httpGet(const std::string& url, int& statusCode, std::string& body, std::string& error);

// Implements top-level package commands. `args[0]` is the command name
// (install, remove, list, search, info, update, mirror, pack, registry).
int runPackageCommand(const std::vector<std::string>& args, std::ostream& out,
                      std::ostream& err);

}  // namespace raha
