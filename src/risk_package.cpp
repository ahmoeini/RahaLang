#include "risk_package.hpp"

#include "cache.hpp"
#include "risk.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <locale>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <system_error>
#include <utility>

namespace raha {

namespace {

namespace fs = std::filesystem;

constexpr std::uintmax_t kMaxManifestBytes = 64 * 1024;
constexpr std::uintmax_t kMaxDataBytes = 4 * 1024 * 1024;
constexpr std::uintmax_t kMaxModelBytes = 256 * 1024;
constexpr std::size_t kMaxSamples = 10000;
constexpr const char* kTrustFileName = "raha.trust";
constexpr const char* kManifestFileName = "raha.risk";

std::string trim(const std::string& value) {
    std::size_t begin = 0;
    std::size_t end = value.size();
    while (begin < end && (value[begin] == ' ' || value[begin] == '\t' ||
                           value[begin] == '\r' || value[begin] == '\n')) {
        ++begin;
    }
    while (end > begin && (value[end - 1] == ' ' || value[end - 1] == '\t' ||
                           value[end - 1] == '\r' || value[end - 1] == '\n')) {
        --end;
    }
    return value.substr(begin, end - begin);
}

bool readFileLimited(const fs::path& path, std::uintmax_t maxBytes, std::string& out,
                     std::string& error) {
    std::error_code ec;
    if (!fs::exists(path, ec) || ec) {
        error = "file not found: " + path.string();
        return false;
    }
    if (!fs::is_regular_file(path, ec) || ec) {
        error = "not a regular file: " + path.string();
        return false;
    }
    const std::uintmax_t size = fs::file_size(path, ec);
    if (ec) {
        error = "cannot read size of " + path.string();
        return false;
    }
    if (size > maxBytes) {
        error = "file is too large: " + path.string();
        return false;
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        error = "cannot open file: " + path.string();
        return false;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    if (in.bad()) {
        error = "cannot read file: " + path.string();
        return false;
    }
    out = buffer.str();
    return true;
}

bool isSafeToken(const std::string& value, bool allowPlus) {
    if (value.empty() || value.size() > 64) return false;
    for (unsigned char c : value) {
        const bool alphaNum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                              (c >= '0' && c <= '9');
        const bool extra = c == '_' || c == '-' || c == '.' || (allowPlus && c == '+');
        if (!alphaNum && !extra) return false;
    }
    return true;
}

bool isSafeRelativePath(const std::string& value) {
    if (value.empty()) return false;
    fs::path path(value);
    if (path.is_absolute() || path.has_root_name() || path.has_root_directory()) return false;
    for (const auto& component : path) {
        const std::string part = component.generic_string();
        if (part == ".." || part.empty() || part == ".") return false;
    }
    return true;
}

bool isHex64(const std::string& value) {
    if (value.size() != 64) return false;
    for (unsigned char c : value) {
        const bool digit = c >= '0' && c <= '9';
        const bool lower = c >= 'a' && c <= 'f';
        if (!digit && !lower) return false;
    }
    return true;
}

fs::path canonicalDirectory(const std::string& root, bool& ok) {
    std::error_code ec;
    fs::path path = fs::weakly_canonical(fs::path(root), ec);
    if (ec) {
        ok = false;
        return {};
    }
    if (!fs::is_directory(path, ec) || ec) {
        ok = false;
        return {};
    }
    ok = true;
    return path;
}

bool resolvePackageFile(const fs::path& root, const std::string& relative, fs::path& out,
                        std::string& error) {
    if (!isSafeRelativePath(relative)) {
        error = "unsafe package-relative path '" + relative + "'";
        return false;
    }
    std::error_code ec;
    fs::path candidate = fs::weakly_canonical(root / fs::path(relative), ec);
    if (ec) {
        error = "cannot resolve package file '" + relative + "'";
        return false;
    }
    fs::path rel = candidate.lexically_relative(root);
    if (rel.empty() || rel.begin()->generic_string() == ".." || rel.is_absolute()) {
        error = "package file escapes the package root: '" + relative + "'";
        return false;
    }
    out = candidate;
    return true;
}

bool parseManifest(const std::string& root, RiskPackageManifest& manifest, std::string& error) {
    bool ok = false;
    fs::path pkgRoot = canonicalDirectory(root, ok);
    if (!ok) {
        error = "package directory not found: " + root;
        return false;
    }
    std::string text;
    if (!readFileLimited(pkgRoot / kManifestFileName, kMaxManifestBytes, text, error)) {
        return false;
    }
    manifest = RiskPackageManifest();
    manifest.root = pkgRoot.generic_string();
    std::map<std::string, std::map<std::string, std::string>> sections;
    std::string section;
    std::istringstream lines(text);
    std::string rawLine;
    int lineNumber = 0;
    while (std::getline(lines, rawLine)) {
        ++lineNumber;
        std::string line = trim(rawLine);
        if (line.empty() || line[0] == '#' || line[0] == ';') continue;
        if (line.front() == '[') {
            if (line.back() != ']' || line.size() < 3) {
                error = "raha.risk:" + std::to_string(lineNumber) + ": invalid section header";
                return false;
            }
            section = trim(line.substr(1, line.size() - 2));
            if (section.empty()) {
                error = "raha.risk:" + std::to_string(lineNumber) + ": empty section name";
                return false;
            }
            if (section != "package" && section != "risk") {
                error = "raha.risk:" + std::to_string(lineNumber) +
                        ": unknown section '" + section + "'";
                return false;
            }
            continue;
        }
        const std::size_t equals = line.find('=');
        if (equals == std::string::npos || section.empty()) {
            error = "raha.risk:" + std::to_string(lineNumber) + ": expected key = value";
            return false;
        }
        const std::string key = trim(line.substr(0, equals));
        const std::string value = trim(line.substr(equals + 1));
        if (key.empty() || value.empty()) {
            error = "raha.risk:" + std::to_string(lineNumber) + ": empty key or value";
            return false;
        }
        const bool allowedKey =
            (section == "package" && (key == "name" || key == "version")) ||
            (section == "risk" && (key == "data" || key == "model"));
        if (!allowedKey) {
            error = "raha.risk:" + std::to_string(lineNumber) + ": unknown key '" + key +
                    "' in [" + section + "]";
            return false;
        }
        sections[section][key] = value;
    }
    auto packageIt = sections.find("package");
    if (packageIt == sections.end()) {
        error = "raha.risk: missing [package] section";
        return false;
    }
    auto nameIt = packageIt->second.find("name");
    auto versionIt = packageIt->second.find("version");
    if (nameIt == packageIt->second.end() || versionIt == packageIt->second.end()) {
        error = "raha.risk: [package] requires name and version";
        return false;
    }
    if (!isSafeToken(nameIt->second, false)) {
        error = "raha.risk: invalid package name";
        return false;
    }
    if (!isSafeToken(versionIt->second, true)) {
        error = "raha.risk: invalid package version";
        return false;
    }
    manifest.name = nameIt->second;
    manifest.version = versionIt->second;
    auto riskIt = sections.find("risk");
    if (riskIt != sections.end()) {
        auto dataIt = riskIt->second.find("data");
        auto modelIt = riskIt->second.find("model");
        if (dataIt != riskIt->second.end()) {
            if (dataIt->second == "none") {
                manifest.hasData = false;
            } else if (!isSafeRelativePath(dataIt->second)) {
                error = "raha.risk: data path must be package-relative";
                return false;
            } else {
                manifest.hasData = true;
                manifest.dataRelPath = dataIt->second;
            }
        }
        if (modelIt != riskIt->second.end()) {
            if (modelIt->second == "none") {
                manifest.hasModel = false;
            } else if (!isSafeRelativePath(modelIt->second)) {
                error = "raha.risk: model path must be package-relative";
                return false;
            } else {
                manifest.hasModel = true;
                manifest.modelRelPath = modelIt->second;
            }
        }
    }
    error.clear();
    return true;
}

std::string formatDouble(double value) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(17) << value;
    return out.str();
}

void appendHashField(std::string& out, const std::string& value) {
    out += std::to_string(value.size());
    out += ':';
    out += value;
    out += ';';
}

struct ParsedModel {
    RiskNnWeights weights;
    std::string package;
    std::string version;
    std::string sourceHash;
    std::string dataHash;
    int trainer = 0;
};

bool parseDoubleToken(const std::string& token, double& out) {
    if (token.empty()) return false;
    char* end = nullptr;
    errno = 0;
    const double value = std::strtod(token.c_str(), &end);
    if (errno != 0 || end == token.c_str() || *end != '\0') return false;
    if (!std::isfinite(value) || std::fabs(value) > 100000.0) return false;
    out = value;
    return true;
}

bool splitNumbers(const std::string& text, std::size_t expected, std::vector<double>& out) {
    std::istringstream in(text);
    out.clear();
    std::string token;
    while (in >> token) {
        double value = 0.0;
        if (!parseDoubleToken(token, value)) return false;
        out.push_back(value);
        if (out.size() > expected) return false;
    }
    return out.size() == expected;
}

bool parseModelText(const std::string& text, ParsedModel& model, std::string& error) {
    std::istringstream lines(text);
    std::string line;
    if (!std::getline(lines, line)) {
        error = "empty model file";
        return false;
    }
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line != "raha-risk-model 1") {
        error = "unsupported model header (expected 'raha-risk-model 1')";
        return false;
    }
    std::set<std::string> scalarSeen;
    std::set<std::string> vectorSeen;
    int inputWeightRows = 0;
    bool haveInput = false;
    bool haveHidden = false;
    bool haveOutputBias = false;
    bool haveHiddenBias = false;
    bool haveOutputWeights = false;
    int lineNumber = 1;
    while (std::getline(lines, line)) {
        ++lineNumber;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (trim(line).empty()) continue;
        const std::size_t equals = line.find('=');
        if (equals == std::string::npos) {
            error = "model:" + std::to_string(lineNumber) + ": expected key=value";
            return false;
        }
        const std::string key = trim(line.substr(0, equals));
        const std::string value = trim(line.substr(equals + 1));
        if (key == "input_weights") {
            if (inputWeightRows >= kRiskNnHiddenCount) {
                error = "model has too many input_weights rows";
                return false;
            }
            std::vector<double> values;
            if (!splitNumbers(value, kRiskNnInputCount, values)) {
                error = "invalid input_weights row";
                return false;
            }
            for (int i = 0; i < kRiskNnInputCount; ++i) {
                model.weights.inputWeights[static_cast<std::size_t>(inputWeightRows)]
                                          [static_cast<std::size_t>(i)] = values[static_cast<std::size_t>(i)];
            }
            ++inputWeightRows;
            continue;
        }
        if (key == "function_bias") {
            std::istringstream fields(value);
            std::string functionName;
            std::string biasText;
            std::string extra;
            if (!(fields >> functionName >> biasText) || (fields >> extra) ||
                functionName.empty() || functionName.find('=') != std::string::npos) {
                error = "invalid function_bias row";
                return false;
            }
            double bias = 0.0;
            if (!parseDoubleToken(biasText, bias) ||
                model.weights.functionBiases.find(functionName) !=
                    model.weights.functionBiases.end()) {
                error = "invalid or duplicate function_bias row";
                return false;
            }
            model.weights.functionBiases[functionName] = bias;
            continue;
        }
        if (key == "hidden_bias" || key == "output_weights") {
            if (!vectorSeen.insert(key).second) {
                error = "duplicate model key '" + key + "'";
                return false;
            }
            std::vector<double> values;
            if (!splitNumbers(value, kRiskNnHiddenCount, values)) {
                error = "invalid vector for model key '" + key + "'";
                return false;
            }
            for (int i = 0; i < kRiskNnHiddenCount; ++i) {
                if (key == "hidden_bias") {
                    model.weights.hiddenBiases[static_cast<std::size_t>(i)] =
                        values[static_cast<std::size_t>(i)];
                } else {
                    model.weights.outputWeights[static_cast<std::size_t>(i)] =
                        values[static_cast<std::size_t>(i)];
                }
            }
            if (key == "hidden_bias") haveHiddenBias = true;
            else haveOutputWeights = true;
            continue;
        }
        if (!scalarSeen.insert(key).second) {
            error = "duplicate model key '" + key + "'";
            return false;
        }
        if (key == "package") {
            model.package = value;
        } else if (key == "version") {
            model.version = value;
        } else if (key == "source_sha256") {
            model.sourceHash = value;
        } else if (key == "data_sha256") {
            model.dataHash = value;
        } else if (key == "trainer") {
            std::vector<double> parsed;
            if (!splitNumbers(value, 1, parsed)) {
                error = "invalid trainer version in model";
                return false;
            }
            model.trainer = static_cast<int>(parsed[0]);
        } else if (key == "input") {
            std::vector<double> parsed;
            if (!splitNumbers(value, 1, parsed)) {
                error = "invalid input count in model";
                return false;
            }
            if (static_cast<int>(parsed[0]) != kRiskNnInputCount) {
                error = "model input count must be 16";
                return false;
            }
            haveInput = true;
        } else if (key == "hidden") {
            std::vector<double> parsed;
            if (!splitNumbers(value, 1, parsed)) {
                error = "invalid hidden count in model";
                return false;
            }
            if (static_cast<int>(parsed[0]) != kRiskNnHiddenCount) {
                error = "model hidden count must be 16";
                return false;
            }
            haveHidden = true;
        } else if (key == "output_bias") {
            if (!parseDoubleToken(value, model.weights.outputBias)) {
                error = "invalid output_bias in model";
                return false;
            }
            haveOutputBias = true;
        } else {
            error = "unknown model key '" + key + "'";
            return false;
        }
    }
    if (!haveInput || !haveHidden || !haveOutputBias || !haveHiddenBias ||
        !haveOutputWeights || inputWeightRows != kRiskNnHiddenCount) {
        error = "model is missing required fields or weight rows";
        return false;
    }
    if (model.weights.functionBiases.empty()) {
        error = "package model does not cover any functions";
        return false;
    }
    if (model.trainer != kRiskPackageTrainerVersion) {
        error = "unsupported model trainer version";
        return false;
    }
    if (model.package.empty() || model.version.empty() || !isHex64(model.sourceHash) ||
        (model.dataHash != "-" && !isHex64(model.dataHash))) {
        error = "model metadata is incomplete or invalid";
        return false;
    }
    std::string reason;
    if (!validateRiskNnWeights(model.weights, reason)) {
        error = reason;
        return false;
    }
    error.clear();
    return true;
}

std::string modelText(const RiskPackageInfo& info, const RiskNnWeights& weights,
                      const std::string& dataHash) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "raha-risk-model 1\n";
    out << "package=" << info.manifest.name << "\n";
    out << "version=" << info.manifest.version << "\n";
    out << "source_sha256=" << info.sourceHash << "\n";
    out << "data_sha256=" << (dataHash.empty() ? "-" : dataHash) << "\n";
    out << "trainer=" << kRiskPackageTrainerVersion << "\n";
    out << "input=" << kRiskNnInputCount << "\n";
    out << "hidden=" << kRiskNnHiddenCount << "\n";
    out << "output_bias=" << formatDouble(weights.outputBias) << "\n";
    out << "hidden_bias=";
    for (std::size_t i = 0; i < weights.hiddenBiases.size(); ++i) {
        if (i != 0) out << ' ';
        out << formatDouble(weights.hiddenBiases[i]);
    }
    out << "\noutput_weights=";
    for (std::size_t i = 0; i < weights.outputWeights.size(); ++i) {
        if (i != 0) out << ' ';
        out << formatDouble(weights.outputWeights[i]);
    }
    out << "\n";
    for (const auto& row : weights.inputWeights) {
        out << "input_weights=";
        for (std::size_t i = 0; i < row.size(); ++i) {
            if (i != 0) out << ' ';
            out << formatDouble(row[i]);
        }
        out << "\n";
    }
    for (const auto& entry : weights.functionBiases) {
        out << "function_bias=" << entry.first << ' ' << formatDouble(entry.second) << "\n";
    }
    return out.str();
}

class FlatJsonParser {
public:
    FlatJsonParser(const std::string& text, std::size_t lineNumber)
        : text_(text), lineNumber_(lineNumber) {}

    bool parseRecord(int& schemaOut, std::string& packageOut, std::string& versionOut,
                     std::string& functionOut, std::string& kindOut, int& labelOut,
                     bool& hasLabel, std::array<int, kRiskNnInputCount>& featuresOut,
                     bool& hasFeatures, std::string& error) {
        skipWs();
        if (!consume('{')) return fail("expected '{'", error);
        bool first = true;
        while (true) {
            skipWs();
            if (peek() == '}') {
                ++pos_;
                break;
            }
            if (!first && !consume(',')) return fail("expected ','", error);
            first = false;
            std::string key;
            if (!parseString(key, error)) return false;
            skipWs();
            if (!consume(':')) return fail("expected ':'", error);
            skipWs();
            if (key == "schema") {
                if (!parseInt(schemaOut, error)) return false;
            } else if (key == "package") {
                if (!parseString(packageOut, error)) return false;
            } else if (key == "version") {
                if (!parseString(versionOut, error)) return false;
            } else if (key == "function") {
                if (!parseString(functionOut, error)) return false;
            } else if (key == "kind") {
                if (!parseString(kindOut, error)) return false;
            } else if (key == "label") {
                if (!parseInt(labelOut, error)) return false;
                hasLabel = true;
            } else if (key == "features") {
                if (!parseIntArray(featuresOut, error)) return false;
                hasFeatures = true;
            } else {
                if (!skipValue(error)) return false;
            }
        }
        skipWs();
        if (pos_ != text_.size()) return fail("unexpected trailing characters", error);
        return true;
    }

private:
    const std::string& text_;
    std::size_t pos_ = 0;
    std::size_t lineNumber_ = 0;

    bool fail(const std::string& message, std::string& error) const {
        error = "risk_data.jsonl:" + std::to_string(lineNumber_) + ": " + message;
        return false;
    }

    char peek() const { return pos_ < text_.size() ? text_[pos_] : '\0'; }

    void skipWs() {
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++pos_;
            else break;
        }
    }

    bool consume(char expected) {
        if (peek() != expected) return false;
        ++pos_;
        return true;
    }

    bool parseString(std::string& out, std::string& error) {
        skipWs();
        if (!consume('"')) return fail("expected string", error);
        out.clear();
        while (pos_ < text_.size()) {
            const char c = text_[pos_++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return fail("control character in string", error);
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (pos_ >= text_.size()) return fail("unterminated escape", error);
            const char esc = text_[pos_++];
            switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    if (pos_ + 4 > text_.size()) return fail("bad unicode escape", error);
                    int code = 0;
                    for (int i = 0; i < 4; ++i) {
                        const char h = text_[pos_++];
                        code <<= 4;
                        if (h >= '0' && h <= '9') code += h - '0';
                        else if (h >= 'a' && h <= 'f') code += h - 'a' + 10;
                        else if (h >= 'A' && h <= 'F') code += h - 'A' + 10;
                        else return fail("bad unicode escape", error);
                    }
                    if (code < 0x20 || code > 0x7e) return fail("unsupported unicode escape", error);
                    out.push_back(static_cast<char>(code));
                    break;
                }
                default: return fail("unknown escape sequence", error);
            }
        }
        return fail("unterminated string", error);
    }

    bool parseInt(int& out, std::string& error) {
        skipWs();
        const std::size_t start = pos_;
        if (peek() == '-') ++pos_;
        if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') {
            return fail("expected integer", error);
        }
        while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') ++pos_;
        const std::string token = text_.substr(start, pos_ - start);
        try {
            std::size_t used = 0;
            const long long value = std::stoll(token, &used, 10);
            if (used != token.size() || value < std::numeric_limits<int>::min() ||
                value > std::numeric_limits<int>::max()) {
                return fail("integer out of range", error);
            }
            out = static_cast<int>(value);
        } catch (...) {
            return fail("invalid integer", error);
        }
        return true;
    }

    bool parseIntArray(std::array<int, kRiskNnInputCount>& out, std::string& error) {
        skipWs();
        if (!consume('[')) return fail("features must be an array", error);
        int count = 0;
        while (true) {
            skipWs();
            if (peek() == ']') {
                ++pos_;
                break;
            }
            if (count > 0 && !consume(',')) return fail("expected ',' in features", error);
            int value = 0;
            if (!parseInt(value, error)) return false;
            if (count >= kRiskNnInputCount) return fail("features must contain 16 values", error);
            out[static_cast<std::size_t>(count++)] = value;
        }
        if (count != kRiskNnInputCount) return fail("features must contain 16 values", error);
        return true;
    }

    bool skipValue(std::string& error) {
        skipWs();
        const char c = peek();
        if (c == '"') {
            std::string ignored;
            return parseString(ignored, error);
        }
        if (c == '{' || c == '[') {
            const char close = c == '{' ? '}' : ']';
            ++pos_;
            bool first = true;
            while (true) {
                skipWs();
                if (peek() == close) {
                    ++pos_;
                    return true;
                }
                if (!first && !consume(',')) return fail("expected ',' in nested value", error);
                first = false;
                if (c == '{') {
                    std::string key;
                    if (!parseString(key, error)) return false;
                    skipWs();
                    if (!consume(':')) return fail("expected ':'", error);
                }
                if (!skipValue(error)) return false;
            }
        }
        const std::size_t start = pos_;
        while (pos_ < text_.size()) {
            const char ch = text_[pos_];
            if (ch == ',' || ch == '}' || ch == ']' || ch == ' ' || ch == '\t' ||
                ch == '\r' || ch == '\n') {
                break;
            }
            ++pos_;
        }
        if (pos_ == start) return fail("expected value", error);
        return true;
    }
};

bool loadModelFile(const fs::path& root, const RiskPackageManifest& manifest,
                   const std::string& expectedSourceHash, const std::string& expectedDataHash,
                   bool dataDeclared, ParsedModel& model, std::string& error) {
    fs::path path;
    if (!resolvePackageFile(root, manifest.modelRelPath, path, error)) return false;
    std::string text;
    if (!readFileLimited(path, kMaxModelBytes, text, error)) return false;
    if (!parseModelText(text, model, error)) return false;
    if (model.package != manifest.name || model.version != manifest.version) {
        error = "model package identity does not match raha.risk";
        return false;
    }
    if (model.sourceHash != expectedSourceHash) {
        error = "model is stale: package source hash changed";
        return false;
    }
    if (dataDeclared && model.dataHash != expectedDataHash) {
        error = "model is stale: package data hash changed";
        return false;
    }
    error.clear();
    return true;
}

bool trustEntryMatches(const RiskTrustEntry& entry, const RiskPackageInfo& info) {
    return entry.name == info.manifest.name && entry.version == info.manifest.version &&
           entry.sourceHash == info.sourceHash &&
           entry.dataHash == (info.hasData ? info.dataHash : std::string("-")) &&
           entry.modelHash == info.modelHash;
}

std::string trustFilePath(const std::string& projectDir) {
    fs::path dir = projectDir.empty() ? fs::current_path() : fs::path(projectDir);
    return (dir / kTrustFileName).string();
}

double evaluateRaw(const RiskNnWeights& weights, const RiskFeatures& features) {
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
    double bias = 0.0;
    auto found = weights.functionBiases.find(features.text);
    if (found != weights.functionBiases.end()) bias = found->second;
    return output + bias;
}

}  // namespace

const RiskPackageInfo* RiskPackageContext::find(const std::string& root) const {
    auto it = byRoot.find(root);
    if (it == byRoot.end()) return nullptr;
    return &packages[it->second];
}

std::string findRiskPackageRoot(const std::string& sourcePath) {
    if (sourcePath.empty()) return {};
    std::error_code ec;
    fs::path current = fs::weakly_canonical(fs::path(sourcePath), ec);
    if (ec) return {};
    current = current.parent_path();
    while (!current.empty()) {
        if (fs::is_regular_file(current / kManifestFileName, ec) && !ec) {
            return current.generic_string();
        }
        ec.clear();
        fs::path parent = current.parent_path();
        if (parent == current) break;
        current = parent;
    }
    return {};
}

std::string riskPackageSourceHash(const std::string& root) {
    bool ok = false;
    fs::path pkgRoot = canonicalDirectory(root, ok);
    if (!ok) return {};
    std::vector<std::pair<std::string, fs::path>> files;
    std::error_code ec;
    fs::recursive_directory_iterator it(pkgRoot, fs::directory_options::skip_permission_denied, ec);
    fs::recursive_directory_iterator end;
    for (; !ec && it != end; it.increment(ec)) {
        if (it->is_directory(ec)) {
            if (it->path().filename().string() == ".raha_cache") it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(ec) || ec) continue;
        if (it->path().extension() != ".rh") continue;
        std::error_code relEc;
        const std::string relative = fs::relative(it->path(), pkgRoot, relEc).generic_string();
        if (relEc) continue;
        files.emplace_back(relative, it->path());
    }
    std::sort(files.begin(), files.end());
    std::string material;
    for (const auto& entry : files) {
        std::ifstream in(entry.second, std::ios::binary);
        if (!in) return {};
        std::ostringstream buffer;
        buffer << in.rdbuf();
        appendHashField(material, entry.first);
        appendHashField(material, buffer.str());
    }
    return sha256Hex(material);
}

std::map<std::string, PackageOrigin> discoverPackageOrigins(const Program& program) {
    std::map<std::string, PackageOrigin> origins;
    std::map<std::string, std::optional<RiskPackageManifest>> manifests;
    for (const auto& stmt : program.statements) {
        auto* fn = dynamic_cast<const FuncDeclStmt*>(stmt.get());
        if (fn == nullptr || fn->trustedStdlib || fn->sourcePath.empty()) continue;
        const std::string root = findRiskPackageRoot(fn->sourcePath);
        if (root.empty()) continue;
        auto found = manifests.find(root);
        if (found == manifests.end()) {
            RiskPackageManifest manifest;
            std::string error;
            const bool ok = parseManifest(root, manifest, error);
            found = manifests.emplace(root, ok ? std::optional<RiskPackageManifest>(manifest)
                                               : std::nullopt).first;
        }
        if (!found->second.has_value()) continue;
        const RiskPackageManifest& manifest = *found->second;
        PackageOrigin origin;
        origin.root = manifest.root;
        origin.name = manifest.name;
        origin.version = manifest.version;
        origins[fn->name] = origin;
    }
    return origins;
}

bool loadRiskPackageInfo(const std::string& root, RiskPackageInfo& info, std::string& error) {
    info = RiskPackageInfo();
    if (!parseManifest(root, info.manifest, error)) return false;
    const fs::path pkgRoot(info.manifest.root);
    info.sourceHash = riskPackageSourceHash(info.manifest.root);
    if (info.sourceHash.empty()) {
        error = "cannot hash package sources";
        return false;
    }
    info.hasData = info.manifest.hasData;
    info.hasModel = info.manifest.hasModel;
    if (info.manifest.hasData) {
        info.dataValid = false;
        std::vector<RiskDataSample> samples;
        std::string dataError;
        if (readRiskDataset(info.manifest, samples, info.dataHash, dataError)) {
            info.dataValid = true;
            info.sampleCount = static_cast<int>(samples.size());
        } else {
            info.dataError = dataError;
            if (info.dataError.empty()) info.dataError = "invalid risk dataset";
        }
    }
    if (info.manifest.hasModel) {
        fs::path modelPath;
        std::string pathError;
        if (!resolvePackageFile(pkgRoot, info.manifest.modelRelPath, modelPath, pathError)) {
            info.modelError = pathError;
        } else {
            std::string modelTextRaw;
            std::string readError;
            if (!readFileLimited(modelPath, kMaxModelBytes, modelTextRaw, readError)) {
                info.modelError = readError;
            } else {
                info.modelHash = sha256Hex(modelTextRaw);
                ParsedModel model;
                std::string parseError;
                if (loadModelFile(pkgRoot, info.manifest, info.sourceHash, info.dataHash,
                                  info.manifest.hasData, model, parseError)) {
                    info.modelValid = true;
                    info.weights = model.weights;
                    info.modelSourceHash = model.sourceHash;
                    info.modelDataHash = model.dataHash;
                } else {
                    info.modelError = parseError;
                }
            }
        }
    }
    error.clear();
    return true;
}

RiskPackageContext loadRiskPackageContext(const Program& program, const std::string& projectDir,
                                          std::ostream* warnings) {
    RiskPackageContext context;
    std::set<std::string> roots;
    for (const auto& stmt : program.statements) {
        auto* fn = dynamic_cast<const FuncDeclStmt*>(stmt.get());
        if (fn == nullptr || fn->trustedStdlib || fn->sourcePath.empty()) continue;
        const std::string root = findRiskPackageRoot(fn->sourcePath);
        if (!root.empty()) roots.insert(root);
    }
    std::vector<RiskTrustEntry> trustEntries;
    {
        std::string trustError;
        if (!loadRiskTrustFile(projectDir, trustEntries, trustError) && warnings != nullptr) {
            *warnings << "[risk-package] " << trustError << "; trust ignored\n";
        }
    }
    for (const std::string& root : roots) {
        RiskPackageInfo info;
        std::string error;
        if (!loadRiskPackageInfo(root, info, error)) {
            if (warnings != nullptr) {
                *warnings << "[risk-package] " << root << ": " << error << "; package ignored\n";
            }
            continue;
        }
        if (info.manifest.hasData && !info.dataValid && warnings != nullptr) {
            *warnings << "[risk-package] " << info.manifest.name << ": "
                      << info.dataError << "; data ignored\n";
        }
        if (info.manifest.hasModel && !info.modelValid && warnings != nullptr) {
            *warnings << "[risk-package] " << info.manifest.name << ": "
                      << info.modelError << "; model ignored\n";
        }
        if (info.modelValid) {
            for (const auto& entry : trustEntries) {
                if (trustEntryMatches(entry, info)) {
                    info.trusted = true;
                    break;
                }
            }
        }
        context.byRoot[info.manifest.root] = context.packages.size();
        context.packages.push_back(std::move(info));
    }
    std::string material;
    for (const auto& info : context.packages) {
        if (!info.hasData && !info.hasModel) continue;
        appendHashField(material, info.manifest.name);
        appendHashField(material, info.manifest.version);
        appendHashField(material, info.sourceHash);
        appendHashField(material, info.hasData ? info.dataHash : "-");
        appendHashField(material, info.hasModel ? info.modelHash : "-");
        appendHashField(material, info.modelValid ? "1" : "0");
        appendHashField(material, info.trusted ? "1" : "0");
    }
    if (!material.empty()) context.fingerprint = sha256Hex(material);
    return context;
}

bool readRiskDataset(const RiskPackageManifest& manifest, std::vector<RiskDataSample>& samples,
                     std::string& dataHash, std::string& error) {
    samples.clear();
    dataHash.clear();
    bool ok = false;
    fs::path pkgRoot = canonicalDirectory(manifest.root, ok);
    if (!ok) {
        error = "package directory not found";
        return false;
    }
    fs::path path;
    if (!resolvePackageFile(pkgRoot, manifest.dataRelPath, path, error)) return false;
    std::string text;
    if (!readFileLimited(path, kMaxDataBytes, text, error)) return false;
    dataHash = sha256Hex(text);
    std::istringstream lines(text);
    std::string line;
    int lineNumber = 0;
    while (std::getline(lines, line)) {
        ++lineNumber;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string stripped = trim(line);
        if (stripped.empty() || stripped[0] == '#') continue;
        if (samples.size() >= kMaxSamples) {
            error = "risk dataset has too many samples";
            return false;
        }
        FlatJsonParser parser(stripped, static_cast<std::size_t>(lineNumber));
        int schema = 0;
        std::string package;
        std::string version;
        std::string function;
        std::string kind;
        int label = 0;
        bool hasLabel = false;
        std::array<int, kRiskNnInputCount> features{};
        bool hasFeatures = false;
        std::string parseError;
        if (!parser.parseRecord(schema, package, version, function, kind, label, hasLabel,
                                features, hasFeatures, parseError)) {
            error = parseError;
            return false;
        }
        auto fail = [&](const std::string& message) {
            error = "risk_data.jsonl:" + std::to_string(lineNumber) + ": " + message;
            return false;
        };
        if (schema != kRiskPackageDataSchema) return fail("unsupported schema version");
        if (package != manifest.name || version != manifest.version) {
            return fail("package/version does not match raha.risk");
        }
        if (!hasLabel) return fail("missing explicit label");
        if (label < 1 || label > 10) return fail("label must be between 1 and 10");
        if (!hasFeatures) return fail("missing features");
        if (function.empty()) return fail("missing function name");
        if (kind != "call") return fail("package risk samples must have kind 'call'");
        RiskDataSample sample;
        sample.label = label;
        sample.function = function;
        sample.kind = kind;
        for (int i = 0; i < kRiskNnInputCount; ++i) {
            sample.features.values[static_cast<std::size_t>(i)] =
                features[static_cast<std::size_t>(i)];
        }
        sample.features.line = lineNumber;
        sample.features.col = 1;
        sample.features.text = function;
        std::string reason;
        if (!validateRiskFeatures(sample.features, reason)) return fail("invalid features: " + reason);
        if (sample.features.values[kRiskFeatureCall] != 1) {
            return fail("package risk samples must describe call points");
        }
        samples.push_back(std::move(sample));
    }
    if (samples.empty()) {
        error = "risk dataset contains no samples";
        return false;
    }
    error.clear();
    return true;
}

bool trainRiskModel(const std::vector<RiskDataSample>& samples, RiskNnWeights& weights,
                    std::string& error) {
    if (samples.size() < 4) {
        error = "at least 4 labeled samples are required to train a package model";
        return false;
    }
    if (samples.size() > kMaxSamples) {
        error = "too many samples to train a package model";
        return false;
    }
    weights = RiskNnWeights();
    std::uint32_t state = 0x52414841u;
    auto random = [&]() {
        state = state * 1664525u + 1013904223u;
        return static_cast<double>((state >> 8) & 0x00FFFFFFu) / static_cast<double>(0x01000000u);
    };
    for (auto& row : weights.inputWeights) {
        for (double& value : row) value = (random() * 2.0 - 1.0) * 0.35;
    }
    for (double& value : weights.hiddenBiases) value = 0.05;
    for (double& value : weights.outputWeights) value = (random() * 2.0 - 1.0) * 0.35;
    double mean = 0.0;
    std::map<std::string, double> functionSums;
    std::map<std::string, int> functionCounts;
    for (const auto& sample : samples) {
        if (sample.function.empty()) {
            error = "every package sample must name its function";
            return false;
        }
        mean += static_cast<double>(sample.label);
        functionSums[sample.function] += static_cast<double>(sample.label);
        functionCounts[sample.function] += 1;
    }
    mean /= static_cast<double>(samples.size());
    weights.outputBias = mean;
    for (const auto& entry : functionSums) {
        const double functionMean =
            entry.second / static_cast<double>(functionCounts[entry.first]);
        weights.functionBiases[entry.first] = functionMean - mean;
    }

    RiskNnWeights velocity;
    const double learningRate = 0.02;
    const double momentum = 0.9;
    const int epochs = 1200;
    const int hiddenCount = kRiskNnHiddenCount;
    const int inputCount = kRiskNnInputCount;

    for (int epoch = 0; epoch < epochs; ++epoch) {
        RiskNnWeights grad;
        for (const auto& sample : samples) {
            double hidden[kRiskNnHiddenCount];
            for (int h = 0; h < hiddenCount; ++h) {
                double sum = weights.hiddenBiases[static_cast<std::size_t>(h)];
                for (int i = 0; i < inputCount; ++i) {
                    sum += weights.inputWeights[static_cast<std::size_t>(h)]
                                                [static_cast<std::size_t>(i)] *
                           static_cast<double>(
                               sample.features.values[static_cast<std::size_t>(i)]);
                }
                hidden[h] = sum > 0.0 ? sum : 0.0;
            }
            double output = weights.outputBias;
            for (int h = 0; h < hiddenCount; ++h) {
                output += weights.outputWeights[static_cast<std::size_t>(h)] * hidden[h];
            }
            const double errorValue =
                output + weights.functionBiases[sample.function] -
                static_cast<double>(sample.label);
            grad.outputBias += errorValue;
            grad.functionBiases[sample.function] += errorValue;
            for (int h = 0; h < hiddenCount; ++h) {
                grad.outputWeights[static_cast<std::size_t>(h)] +=
                    errorValue * hidden[h];
                if (hidden[h] <= 0.0) continue;
                const double hiddenError =
                    errorValue * weights.outputWeights[static_cast<std::size_t>(h)];
                grad.hiddenBiases[static_cast<std::size_t>(h)] += hiddenError;
                for (int i = 0; i < inputCount; ++i) {
                    const int input = sample.features.values[static_cast<std::size_t>(i)];
                    if (input == 0) continue;
                    grad.inputWeights[static_cast<std::size_t>(h)]
                                     [static_cast<std::size_t>(i)] +=
                        hiddenError * static_cast<double>(input);
                }
            }
        }
        const double scale = learningRate / static_cast<double>(samples.size());
        auto step = [&](double& value, double& vel, double gradient) {
            vel = momentum * vel - scale * gradient;
            value += vel;
        };
        step(weights.outputBias, velocity.outputBias, grad.outputBias);
        for (const auto& entry : weights.functionBiases) {
            step(weights.functionBiases[entry.first], velocity.functionBiases[entry.first],
                 grad.functionBiases[entry.first]);
        }
        for (int h = 0; h < hiddenCount; ++h) {
            const std::size_t hs = static_cast<std::size_t>(h);
            step(weights.outputWeights[hs], velocity.outputWeights[hs], grad.outputWeights[hs]);
            step(weights.hiddenBiases[hs], velocity.hiddenBiases[hs], grad.hiddenBiases[hs]);
            for (int i = 0; i < inputCount; ++i) {
                const std::size_t is = static_cast<std::size_t>(i);
                step(weights.inputWeights[hs][is], velocity.inputWeights[hs][is],
                     grad.inputWeights[hs][is]);
            }
        }
    }
    std::string reason;
    if (!validateRiskNnWeights(weights, reason)) {
        error = "training produced invalid weights: " + reason;
        return false;
    }
    // Make sure the trained network never produces a non-finite value on a
    // valid sample before accepting it.
    for (const auto& sample : samples) {
        RiskFeatures features = sample.features;
        features.text = sample.function;
        if (!std::isfinite(evaluateRaw(weights, features))) {
            error = "training produced non-finite outputs";
            return false;
        }
    }
    error.clear();
    return true;
}

bool writeRiskModelFile(const RiskPackageInfo& info, const RiskNnWeights& weights,
                        const std::string& dataHash, const std::string& path,
                        std::string& error) {
    const std::string text = modelText(info, weights, dataHash);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        error = "cannot write model file '" + path + "'";
        return false;
    }
    out.write(text.data(), static_cast<std::streamsize>(text.size()));
    out.flush();
    if (!out) {
        error = "failed writing model file '" + path + "'";
        return false;
    }
    error.clear();
    return true;
}

bool loadRiskTrustFile(const std::string& projectDir, std::vector<RiskTrustEntry>& entries,
                       std::string& error) {
    entries.clear();
    const fs::path path(trustFilePath(projectDir));
    std::error_code ec;
    if (!fs::exists(path, ec) || ec) {
        error.clear();
        return true;
    }
    std::string text;
    if (!readFileLimited(path, 1024 * 1024, text, error)) return false;
    std::istringstream lines(text);
    std::string line;
    int lineNumber = 0;
    bool sawHeader = false;
    while (std::getline(lines, line)) {
        ++lineNumber;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string stripped = trim(line);
        if (stripped.empty() || stripped[0] == '#') continue;
        if (!sawHeader) {
            if (stripped != "raha-trust 1") {
                error = "raha.trust: unsupported header";
                return false;
            }
            sawHeader = true;
            continue;
        }
        std::istringstream fields(stripped);
        std::string tag;
        RiskTrustEntry entry;
        if (!(fields >> tag >> entry.name >> entry.version >> entry.sourceHash >>
              entry.dataHash >> entry.modelHash) || tag != "trust") {
            error = "raha.trust:" + std::to_string(lineNumber) + ": invalid entry";
            return false;
        }
        std::string extra;
        if (fields >> extra) {
            error = "raha.trust:" + std::to_string(lineNumber) + ": trailing data";
            return false;
        }
        if (!isSafeToken(entry.name, false) || !isSafeToken(entry.version, true) ||
            !isHex64(entry.sourceHash) || !isHex64(entry.modelHash) ||
            (entry.dataHash != "-" && !isHex64(entry.dataHash))) {
            error = "raha.trust:" + std::to_string(lineNumber) + ": invalid trust fingerprint";
            return false;
        }
        entries.push_back(std::move(entry));
    }
    error.clear();
    return true;
}

bool saveRiskTrustFile(const std::string& projectDir, const std::vector<RiskTrustEntry>& entries,
                       std::string& error) {
    std::vector<RiskTrustEntry> sorted = entries;
    std::sort(sorted.begin(), sorted.end(), [](const RiskTrustEntry& a, const RiskTrustEntry& b) {
        if (a.name != b.name) return a.name < b.name;
        if (a.version != b.version) return a.version < b.version;
        if (a.sourceHash != b.sourceHash) return a.sourceHash < b.sourceHash;
        if (a.dataHash != b.dataHash) return a.dataHash < b.dataHash;
        return a.modelHash < b.modelHash;
    });
    std::ostringstream out;
    out << "raha-trust 1\n";
    for (const auto& entry : sorted) {
        out << "trust " << entry.name << ' ' << entry.version << ' ' << entry.sourceHash << ' '
            << entry.dataHash << ' ' << entry.modelHash << '\n';
    }
    const fs::path path(trustFilePath(projectDir));
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        error = "cannot write trust file '" + path.string() + "'";
        return false;
    }
    const std::string text = out.str();
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    file.flush();
    if (!file) {
        error = "failed writing trust file '" + path.string() + "'";
        return false;
    }
    error.clear();
    return true;
}

bool autoTrainRiskPackage(const std::string& packageRoot, std::string& message,
                          std::string& error) {
    message.clear();
    error.clear();
    RiskPackageInfo info;
    if (!loadRiskPackageInfo(packageRoot, info, error)) return false;
    if (!info.manifest.hasData || !info.manifest.hasModel) return true;
    std::vector<RiskDataSample> samples;
    std::string dataHash;
    if (!readRiskDataset(info.manifest, samples, dataHash, error)) return false;
    RiskNnWeights weights;
    if (!trainRiskModel(samples, weights, error)) return false;
    fs::path modelPath;
    if (!resolvePackageFile(fs::path(info.manifest.root), info.manifest.modelRelPath, modelPath,
                            error)) {
        return false;
    }
    if (!writeRiskModelFile(info, weights, dataHash, modelPath.string(), error)) return false;
    std::ostringstream summary;
    summary << "Trained risk model for " << info.manifest.name << " " << info.manifest.version
            << " from " << samples.size() << " samples -> " << info.manifest.modelRelPath;
    message = summary.str();
    return true;
}

int runRiskCommand(const std::vector<std::string>& args, std::ostream& out, std::ostream& err) {
    const std::string usage =
        "Usage: raha risk train <package-dir> | raha risk validate <package-dir> | "
        "raha risk info <package-dir> | "
        "raha risk trust <package-dir> [--project <dir>] | "
        "raha risk untrust <package-dir> [--project <dir>]\n";
    if (args.empty()) {
        err << usage;
        return 2;
    }
    const std::string& command = args[0];
    if (command != "train" && command != "validate" && command != "info" &&
        command != "trust" && command != "untrust") {
        err << "Error: unknown risk command '" << command << "'\n" << usage;
        return 2;
    }
    std::string packageDir;
    std::string projectDir;
    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string& arg = args[i];
        if (arg == "--project") {
            if (i + 1 >= args.size() || projectDir.size() > 0) {
                err << usage;
                return 2;
            }
            projectDir = args[++i];
        } else if (arg.rfind("--project=", 0) == 0) {
            if (!projectDir.empty()) {
                err << usage;
                return 2;
            }
            projectDir = arg.substr(std::string("--project=").size());
        } else if (!arg.empty() && arg[0] == '-') {
            err << usage;
            return 2;
        } else if (packageDir.empty()) {
            packageDir = arg;
        } else {
            err << usage;
            return 2;
        }
    }
    if (packageDir.empty()) {
        err << usage;
        return 2;
    }
    if (projectDir.empty()) projectDir = fs::current_path().string();
    if ((command == "train" || command == "validate" || command == "info") &&
        args.size() > 2) {
        for (std::size_t i = 1; i < args.size(); ++i) {
            if (args[i].rfind("--project", 0) == 0) {
                err << "Error: --project is only valid for trust/untrust\n";
                return 2;
            }
        }
    }

    RiskPackageInfo info;
    std::string error;
    if (!loadRiskPackageInfo(packageDir, info, error)) {
        err << "Error: " << error << "\n";
        return 1;
    }
    const fs::path pkgRoot(info.manifest.root);

    if (command == "train") {
        if (!info.manifest.hasData) {
            err << "Error: package '" << info.manifest.name
                << "' does not declare a risk data file\n";
            return 1;
        }
        std::vector<RiskDataSample> samples;
        std::string dataHash;
        if (!readRiskDataset(info.manifest, samples, dataHash, error)) {
            err << "Error: " << error << "\n";
            return 1;
        }
        RiskNnWeights weights;
        if (!trainRiskModel(samples, weights, error)) {
            err << "Error: " << error << "\n";
            return 1;
        }
        if (!info.manifest.hasModel) {
            err << "Error: package '" << info.manifest.name
                << "' does not declare a model file ([risk] model = ...)\n";
            return 1;
        }
        fs::path modelPath;
        if (!resolvePackageFile(pkgRoot, info.manifest.modelRelPath, modelPath, error)) {
            err << "Error: " << error << "\n";
            return 1;
        }
        if (!writeRiskModelFile(info, weights, dataHash, modelPath.string(), error)) {
            err << "Error: " << error << "\n";
            return 1;
        }
        out << "Trained risk model for " << info.manifest.name << " " << info.manifest.version
            << " from " << samples.size() << " samples -> " << info.manifest.modelRelPath << "\n";
        return 0;
    }

    if (command == "info") {
        out << "Package: " << info.manifest.name << " " << info.manifest.version << "\n";
        out << "Root: " << info.manifest.root << "\n";
        out << "Source SHA-256: " << info.sourceHash << "\n";
        if (!info.manifest.hasData) {
            out << "Data: not declared\n";
        } else if (info.dataValid) {
            out << "Data: " << info.manifest.dataRelPath << " (" << info.sampleCount
                << " samples, sha256 " << info.dataHash << ")\n";
        } else {
            out << "Data: " << info.manifest.dataRelPath << " INVALID ("
                << info.dataError << ")\n";
        }
        if (!info.manifest.hasModel) {
            out << "Model: not declared\n";
        } else if (info.modelValid) {
            out << "Model: " << info.manifest.modelRelPath << " (sha256 "
                << info.modelHash << ")\n";
            out << "Model covers functions:";
            for (const auto& entry : info.weights.functionBiases) {
                out << ' ' << entry.first;
            }
            out << "\n";
        } else {
            out << "Model: " << info.manifest.modelRelPath << " INVALID ("
                << info.modelError << ")\n";
        }
        std::vector<RiskTrustEntry> trustEntries;
        std::string trustError;
        bool trusted = false;
        if (loadRiskTrustFile(projectDir, trustEntries, trustError)) {
            for (const auto& entry : trustEntries) {
                if (trustEntryMatches(entry, info)) {
                    trusted = true;
                    break;
                }
            }
        } else {
            out << "Trust: unreadable (" << trustError << ")\n";
        }
        if (info.modelValid && trustError.empty()) {
            out << "Trust: " << (trusted ? "trusted" : "untrusted") << "\n";
        }
        return 0;
    }

    if (command == "validate") {
        out << "Package: " << info.manifest.name << " " << info.manifest.version << "\n";
        out << "Source SHA-256: " << info.sourceHash << "\n";
        bool failed = false;
        if (info.manifest.hasData) {
            if (info.dataValid) {
                out << "Data: valid (" << info.sampleCount << " samples, sha256 "
                    << info.dataHash << ")\n";
            } else {
                failed = true;
                out << "Data: INVALID (" << info.dataError << ")\n";
            }
        } else {
            out << "Data: not declared (optional)\n";
        }
        if (info.manifest.hasModel) {
            if (info.modelValid) {
                out << "Model: valid (sha256 " << info.modelHash << ")\n";
                std::vector<RiskTrustEntry> trustEntries;
                std::string trustError;
                bool trusted = false;
                if (loadRiskTrustFile(projectDir, trustEntries, trustError)) {
                    for (const auto& entry : trustEntries) {
                        if (trustEntryMatches(entry, info)) {
                            trusted = true;
                            break;
                        }
                    }
                }
                out << "Trust: " << (trusted ? "trusted" : "untrusted") << "\n";
                if (info.dataValid) {
                    std::vector<RiskDataSample> samples;
                    std::string dataHash;
                    std::string dataError;
                    if (readRiskDataset(info.manifest, samples, dataHash, dataError)) {
                        double absoluteError = 0.0;
                        int unsafeMin = 11;
                        int unsafeCount = 0;
                        int unsafeBelowBoundary = 0;
                        int unsafeBelowHigh = 0;
                        for (const auto& sample : samples) {
                            const double raw = evaluateRaw(info.weights, sample.features);
                            absoluteError += std::fabs(raw - static_cast<double>(sample.label));
                            RiskNnResult result = evaluateRiskNn(sample.features, info.weights);
                            const int score = result.ok ? result.score : 1;
                            if (sample.label >= kRiskBoundaryThreshold) {
                                ++unsafeCount;
                                unsafeMin = std::min(unsafeMin, score);
                                if (sample.label >= kRiskBoundaryThreshold &&
                                    score < kRiskBoundaryThreshold) {
                                    ++unsafeBelowBoundary;
                                }
                                if (sample.label >= kRiskHighThreshold &&
                                    score < kRiskHighThreshold) {
                                    ++unsafeBelowHigh;
                                }
                            }
                        }
                        out << "Fit: MAE=" << formatDouble(absoluteError /
                                                                 static_cast<double>(samples.size()))
                            << " sampled_unsafe=" << unsafeCount;
                        if (unsafeCount > 0) {
                            out << " min_score=" << unsafeMin
                                << " below_boundary=" << unsafeBelowBoundary
                                << " below_high=" << unsafeBelowHigh;
                        }
                        out << "\n";
                    }
                }
            } else {
                failed = true;
                out << "Model: INVALID (" << info.modelError << ")\n";
            }
        } else {
            out << "Model: not declared (optional)\n";
        }
        if (!info.manifest.hasData && !info.manifest.hasModel) {
            out << "Risk metadata is optional; nothing to validate.\n";
        }
        return failed ? 1 : 0;
    }

    if (command == "trust") {
        if (!info.manifest.hasModel) {
            err << "Error: package '" << info.manifest.name
                << "' does not declare a risk model\n";
            return 1;
        }
        if (!info.modelValid) {
            err << "Error: cannot trust an invalid model: " << info.modelError << "\n";
            return 1;
        }
        if (info.manifest.hasData && !info.dataValid) {
            err << "Error: cannot trust a package with invalid declared data: "
                << info.dataError << "\n";
            return 1;
        }
        std::vector<RiskTrustEntry> entries;
        if (!loadRiskTrustFile(projectDir, entries, error)) {
            err << "Error: " << error << "\n";
            return 1;
        }
        RiskTrustEntry entry;
        entry.name = info.manifest.name;
        entry.version = info.manifest.version;
        entry.sourceHash = info.sourceHash;
        entry.dataHash = info.manifest.hasData ? info.dataHash : "-";
        entry.modelHash = info.modelHash;
        entries.erase(std::remove_if(entries.begin(), entries.end(),
                                     [&](const RiskTrustEntry& existing) {
                                         return existing.name == entry.name &&
                                                existing.version == entry.version;
                                     }),
                      entries.end());
        entries.push_back(entry);
        if (!saveRiskTrustFile(projectDir, entries, error)) {
            err << "Error: " << error << "\n";
            return 1;
        }
        out << "Trusted " << entry.name << " " << entry.version << " (model "
            << entry.modelHash << ").\n";
        return 0;
    }

    // untrust
    std::vector<RiskTrustEntry> entries;
    if (!loadRiskTrustFile(projectDir, entries, error)) {
        err << "Error: " << error << "\n";
        return 1;
    }
    const std::size_t before = entries.size();
    entries.erase(std::remove_if(entries.begin(), entries.end(),
                                 [&](const RiskTrustEntry& existing) {
                                     return existing.name == info.manifest.name &&
                                            existing.version == info.manifest.version;
                                 }),
                  entries.end());
    if (entries.size() == before) {
        out << "No trust entry for " << info.manifest.name << " " << info.manifest.version
            << ".\n";
        return 0;
    }
    if (!saveRiskTrustFile(projectDir, entries, error)) {
        err << "Error: " << error << "\n";
        return 1;
    }
    out << "Removed trust for " << info.manifest.name << " " << info.manifest.version << ".\n";
    return 0;
}

}  // namespace raha
