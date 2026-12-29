#include "package_manager.hpp"

#include "cache.hpp"
#include "platform.hpp"
#include "risk_package.hpp"

#include <algorithm>
#include <cerrno>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace raha {

namespace {

namespace fs = std::filesystem;

constexpr std::uintmax_t kMaxManifestBytes = 64 * 1024;
constexpr std::uintmax_t kMaxFileBytes = 32 * 1024 * 1024;
constexpr std::uintmax_t kMaxArchiveBytes = 64 * 1024 * 1024;
constexpr std::uintmax_t kMaxHttpBytes = 80 * 1024 * 1024;
constexpr std::size_t kMaxArchiveFiles = 4096;
constexpr const char* kArchiveMagic = "RAHA-PKG 1";
constexpr const char* kRegistryIndexPath = "api/v1/index.json";
constexpr const char* kLockFileName = "raha.lock";
constexpr const char* kMirrorFileName = "raha.mirrors";
constexpr const char* kPackagesDirName = "raha_packages";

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

std::string toLower(const std::string& value) {
    std::string out = value;
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

bool isSafeToken(const std::string& value, bool allowPlus) {
    if (value.empty() || value.size() > 64) return false;
    for (unsigned char c : value) {
        const bool alphaNum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                              (c >= '0' && c <= '9');
        const bool extra = c == '_' || c == '-' || c == '.' || (allowPlus && c == '+');
        if (!alphaNum && !extra) return false;
    }
    if (value == "." || value == "..") return false;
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

bool isSafeRelativePath(const std::string& value) {
    if (value.empty() || value.size() > 512) return false;
    if (value.find('\\') != std::string::npos || value.find(':') != std::string::npos ||
        value.find('\0') != std::string::npos) {
        return false;
    }
    if (value.front() == '/') return false;
    fs::path path(value);
    if (path.is_absolute() || path.has_root_name() || path.has_root_directory()) return false;
    for (const auto& component : path) {
        const std::string part = component.generic_string();
        if (part.empty() || part == "." || part == "..") return false;
    }
    return fs::path(value).generic_string() == value;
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
    if (ec || size > maxBytes) {
        error = "file is too large or unreadable: " + path.string();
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

bool writeFileBytes(const fs::path& path, const std::string& bytes, std::string& error) {
    std::error_code ec;
    if (!path.parent_path().empty()) {
        fs::create_directories(path.parent_path(), ec);
        if (ec) {
            error = "cannot create directory: " + path.parent_path().string();
            return false;
        }
    }
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        error = "cannot open file for writing: " + path.string();
        return false;
    }
    out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    out.flush();
    if (!out) {
        error = "failed writing file: " + path.string();
        return false;
    }
    return true;
}

std::string joinUrl(const std::string& base, const std::string& relative) {
    std::string left = base;
    while (!left.empty() && left.back() == '/') left.pop_back();
    std::string right = relative;
    while (!right.empty() && right.front() == '/') right.erase(right.begin());
    return left + "/" + right;
}

// --- Small bounded JSON reader -------------------------------------------------

struct JsonValue {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    long long integer = 0;
    bool isInteger = false;
    std::string text;
    std::vector<JsonValue> array;
    std::map<std::string, JsonValue> object;

    const JsonValue* get(const std::string& key) const {
        if (type != Type::Object) return nullptr;
        auto it = object.find(key);
        return it == object.end() ? nullptr : &it->second;
    }
};

class JsonReader {
public:
    explicit JsonReader(const std::string& text) : text_(text) {}

    bool parse(JsonValue& out, std::string& error) {
        skipWs();
        if (!parseValue(out, 0, error)) return false;
        skipWs();
        if (pos_ != text_.size()) {
            error = "unexpected trailing JSON characters";
            return false;
        }
        return true;
    }

private:
    const std::string& text_;
    std::size_t pos_ = 0;

    char peek() const { return pos_ < text_.size() ? text_[pos_] : '\0'; }

    void skipWs() {
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++pos_;
            else break;
        }
    }

    bool consume(char c) {
        if (peek() != c) return false;
        ++pos_;
        return true;
    }

    bool parseValue(JsonValue& out, int depth, std::string& error) {
        if (depth > 32) {
            error = "JSON nesting is too deep";
            return false;
        }
        skipWs();
        const char c = peek();
        if (c == '{') return parseObject(out, depth + 1, error);
        if (c == '[') return parseArray(out, depth + 1, error);
        if (c == '"') {
            out.type = JsonValue::Type::String;
            return parseString(out.text, error);
        }
        if (c == 't' && text_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            out.type = JsonValue::Type::Bool;
            out.boolean = true;
            return true;
        }
        if (c == 'f' && text_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            out.type = JsonValue::Type::Bool;
            out.boolean = false;
            return true;
        }
        if (c == 'n' && text_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
            out.type = JsonValue::Type::Null;
            return true;
        }
        if (c == '-' || (c >= '0' && c <= '9')) return parseNumber(out, error);
        error = "invalid JSON value";
        return false;
    }

    bool parseString(std::string& out, std::string& error) {
        if (!consume('"')) {
            error = "expected JSON string";
            return false;
        }
        out.clear();
        while (pos_ < text_.size()) {
            const unsigned char c = static_cast<unsigned char>(text_[pos_++]);
            if (c == '"') return true;
            if (c < 0x20) {
                error = "control character in JSON string";
                return false;
            }
            if (c != '\\') {
                out.push_back(static_cast<char>(c));
                continue;
            }
            if (pos_ >= text_.size()) {
                error = "unterminated JSON escape";
                return false;
            }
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
                    if (pos_ + 4 > text_.size()) {
                        error = "incomplete unicode escape";
                        return false;
                    }
                    unsigned code = 0;
                    for (int i = 0; i < 4; ++i) {
                        const char h = text_[pos_++];
                        code <<= 4;
                        if (h >= '0' && h <= '9') code += static_cast<unsigned>(h - '0');
                        else if (h >= 'a' && h <= 'f') code += static_cast<unsigned>(h - 'a' + 10);
                        else if (h >= 'A' && h <= 'F') code += static_cast<unsigned>(h - 'A' + 10);
                        else {
                            error = "invalid unicode escape";
                            return false;
                        }
                    }
                    if (code <= 0x7f) {
                        out.push_back(static_cast<char>(code));
                    } else if (code <= 0x7ff) {
                        out.push_back(static_cast<char>(0xc0 | (code >> 6)));
                        out.push_back(static_cast<char>(0x80 | (code & 0x3f)));
                    } else {
                        out.push_back(static_cast<char>(0xe0 | (code >> 12)));
                        out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3f)));
                        out.push_back(static_cast<char>(0x80 | (code & 0x3f)));
                    }
                    break;
                }
                default:
                    error = "unknown JSON escape";
                    return false;
            }
        }
        error = "unterminated JSON string";
        return false;
    }

    bool parseNumber(JsonValue& out, std::string& error) {
        const std::size_t start = pos_;
        if (peek() == '-') ++pos_;
        if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') {
            error = "invalid JSON number";
            return false;
        }
        while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') ++pos_;
        bool floating = false;
        if (pos_ < text_.size() && text_[pos_] == '.') {
            floating = true;
            ++pos_;
            if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') {
                error = "invalid JSON number";
                return false;
            }
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') ++pos_;
        }
        if (pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E')) {
            floating = true;
            ++pos_;
            if (pos_ < text_.size() && (text_[pos_] == '+' || text_[pos_] == '-')) ++pos_;
            if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') {
                error = "invalid JSON number";
                return false;
            }
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') ++pos_;
        }
        const std::string token = text_.substr(start, pos_ - start);
        char* end = nullptr;
        errno = 0;
        const double value = std::strtod(token.c_str(), &end);
        if (errno != 0 || end == token.c_str() || *end != '\0' || !std::isfinite(value)) {
            error = "invalid JSON number";
            return false;
        }
        out.type = JsonValue::Type::Number;
        out.number = value;
        if (!floating) {
            try {
                std::size_t used = 0;
                const long long integer = std::stoll(token, &used, 10);
                if (used == token.size()) {
                    out.integer = integer;
                    out.isInteger = true;
                }
            } catch (...) {
                out.isInteger = false;
            }
        }
        return true;
    }

    bool parseArray(JsonValue& out, int depth, std::string& error) {
        consume('[');
        out.type = JsonValue::Type::Array;
        skipWs();
        if (consume(']')) return true;
        while (true) {
            JsonValue item;
            if (!parseValue(item, depth, error)) return false;
            out.array.push_back(std::move(item));
            skipWs();
            if (consume(']')) return true;
            if (!consume(',')) {
                error = "expected ',' or ']' in JSON array";
                return false;
            }
        }
    }

    bool parseObject(JsonValue& out, int depth, std::string& error) {
        consume('{');
        out.type = JsonValue::Type::Object;
        skipWs();
        if (consume('}')) return true;
        while (true) {
            skipWs();
            std::string key;
            if (!parseString(key, error)) return false;
            skipWs();
            if (!consume(':')) {
                error = "expected ':' in JSON object";
                return false;
            }
            JsonValue value;
            if (!parseValue(value, depth, error)) return false;
            if (out.object.find(key) != out.object.end()) {
                error = "duplicate JSON key '" + key + "'";
                return false;
            }
            out.object.emplace(key, std::move(value));
            skipWs();
            if (consume('}')) return true;
            if (!consume(',')) {
                error = "expected ',' or '}' in JSON object";
                return false;
            }
        }
    }
};

std::string jsonEscape(const std::string& value) {
    std::string out;
    for (unsigned char c : value) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    static const char* hex = "0123456789abcdef";
                    out += "\\u00";
                    out.push_back(hex[(c >> 4) & 0xf]);
                    out.push_back(hex[c & 0xf]);
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    return out;
}

bool jsonGetString(const JsonValue& obj, const std::string& key, std::string& out,
                   std::string& error, bool required = true) {
    const JsonValue* value = obj.get(key);
    if (value == nullptr) {
        if (!required) return true;
        error = "missing JSON field '" + key + "'";
        return false;
    }
    if (value->type != JsonValue::Type::String) {
        error = "JSON field '" + key + "' must be a string";
        return false;
    }
    out = value->text;
    return true;
}

bool jsonGetInteger(const JsonValue& obj, const std::string& key, long long& out,
                    std::string& error, bool required = true) {
    const JsonValue* value = obj.get(key);
    if (value == nullptr) {
        if (!required) return true;
        error = "missing JSON field '" + key + "'";
        return false;
    }
    if (value->type != JsonValue::Type::Number || !value->isInteger) {
        error = "JSON field '" + key + "' must be an integer";
        return false;
    }
    out = value->integer;
    return true;
}

bool jsonGetBool(const JsonValue& obj, const std::string& key, bool& out, bool defaultValue,
                 std::string& error) {
    const JsonValue* value = obj.get(key);
    if (value == nullptr) {
        out = defaultValue;
        return true;
    }
    if (value->type != JsonValue::Type::Bool) {
        error = "JSON field '" + key + "' must be a boolean";
        return false;
    }
    out = value->boolean;
    return true;
}

// --- Archive format ------------------------------------------------------------

struct ArchiveEntry {
    std::string path;
    std::string sha256;
    std::uintmax_t size = 0;
    std::size_t offset = 0;
};

bool parseArchive(const std::string& data, std::vector<ArchiveEntry>& entries,
                  std::string& error) {
    entries.clear();
    if (data.size() > kMaxArchiveBytes) {
        error = "package archive is too large";
        return false;
    }
    std::size_t pos = 0;
    auto nextLine = [&](std::string& line) -> bool {
        if (pos > data.size()) return false;
        const std::size_t nl = data.find('\n', pos);
        if (nl == std::string::npos) return false;
        line = data.substr(pos, nl - pos);
        pos = nl + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        return true;
    };
    std::string line;
    if (!nextLine(line) || line != kArchiveMagic) {
        error = "unsupported package archive header";
        return false;
    }
    if (!nextLine(line)) {
        error = "truncated package archive";
        return false;
    }
    if (line.rfind("files ", 0) != 0) {
        error = "package archive is missing file count";
        return false;
    }
    const std::string countText = line.substr(6);
    if (countText.empty()) {
        error = "invalid package archive file count";
        return false;
    }
    for (char c : countText) {
        if (c < '0' || c > '9') {
            error = "invalid package archive file count";
            return false;
        }
    }
    unsigned long long count = 0;
    try {
        count = std::stoull(countText);
    } catch (...) {
        error = "invalid package archive file count";
        return false;
    }
    if (count > kMaxArchiveFiles) {
        error = "package archive contains too many files";
        return false;
    }
    std::set<std::string> seenPaths;
    std::uintmax_t totalSize = 0;
    for (unsigned long long i = 0; i < count; ++i) {
        if (!nextLine(line)) {
            error = "truncated package archive entry";
            return false;
        }
        const std::size_t firstSpace = line.find(' ');
        const std::size_t secondSpace =
            firstSpace == std::string::npos ? std::string::npos
                                            : line.find(' ', firstSpace + 1);
        if (firstSpace == std::string::npos || secondSpace == std::string::npos) {
            error = "invalid package archive entry";
            return false;
        }
        ArchiveEntry entry;
        entry.sha256 = line.substr(0, firstSpace);
        const std::string sizeText = line.substr(firstSpace + 1, secondSpace - firstSpace - 1);
        entry.path = line.substr(secondSpace + 1);
        if (!isHex64(entry.sha256) || sizeText.empty() || !isSafeRelativePath(entry.path)) {
            error = "invalid or unsafe package archive entry";
            return false;
        }
        for (char c : sizeText) {
            if (c < '0' || c > '9') {
                error = "invalid package archive entry size";
                return false;
            }
        }
        try {
            entry.size = static_cast<std::uintmax_t>(std::stoull(sizeText));
        } catch (...) {
            error = "invalid package archive entry size";
            return false;
        }
        if (entry.size > kMaxFileBytes || !seenPaths.insert(entry.path).second) {
            error = "invalid or duplicate package archive entry";
            return false;
        }
        totalSize += entry.size;
        if (totalSize > kMaxArchiveBytes) {
            error = "package archive expands beyond the size limit";
            return false;
        }
        entries.push_back(std::move(entry));
    }
    if (!nextLine(line) || line != "data") {
        error = "package archive is missing payload marker";
        return false;
    }
    std::size_t offset = pos;
    for (auto& entry : entries) {
        if (entry.size > data.size() - offset) {
            error = "truncated package archive payload";
            return false;
        }
        entry.offset = offset;
        offset += static_cast<std::size_t>(entry.size);
    }
    if (offset != data.size()) {
        error = "package archive has trailing data";
        return false;
    }
    return true;
}

bool extractParsedArchive(const std::string& data, const std::vector<ArchiveEntry>& entries,
                          const std::string& destDir, std::string& error) {
    std::error_code ec;
    fs::path root = fs::path(destDir);
    fs::create_directories(root, ec);
    if (ec) {
        error = "cannot create extraction directory: " + root.string();
        return false;
    }
    root = fs::weakly_canonical(root, ec);
    if (ec) {
        error = "cannot resolve extraction directory: " + destDir;
        return false;
    }
    for (const auto& entry : entries) {
        const std::string payload = data.substr(entry.offset, static_cast<std::size_t>(entry.size));
        if (sha256Hex(payload) != entry.sha256) {
            error = "hash mismatch for archive file '" + entry.path + "'";
            return false;
        }
    }
    for (const auto& entry : entries) {
        const fs::path target = root / fs::path(entry.path);
        const fs::path normalized = target.lexically_normal();
        const fs::path rel = normalized.lexically_relative(root);
        if (rel.empty() || rel.is_absolute() || *rel.begin() == "..") {
            error = "archive file escapes extraction directory: '" + entry.path + "'";
            return false;
        }
        if (!target.parent_path().empty()) {
            fs::create_directories(target.parent_path(), ec);
            if (ec) {
                error = "cannot create directory for '" + entry.path + "'";
                return false;
            }
        }
        const std::string payload =
            data.substr(entry.offset, static_cast<std::size_t>(entry.size));
        if (!writeFileBytes(target, payload, error)) return false;
    }
    return true;
}

// --- Registry JSON -------------------------------------------------------------

bool parseRegistryEntry(const JsonValue& object, PackageRegistryEntry& entry,
                        std::string& error) {
    if (object.type != JsonValue::Type::Object) {
        error = "registry package entry must be an object";
        return false;
    }
    if (!jsonGetString(object, "name", entry.name, error) ||
        !jsonGetString(object, "version", entry.version, error) ||
        !jsonGetString(object, "rpkg", entry.rpkg, error) ||
        !jsonGetString(object, "sha256", entry.sha256, error)) {
        return false;
    }
    if (!jsonGetInteger(object, "size", entry.size, error)) return false;
    if (!jsonGetBool(object, "has_risk_data", entry.hasRiskData, false, error) ||
        !jsonGetBool(object, "has_risk_model", entry.hasRiskModel, false, error)) {
        return false;
    }
    if (!isSafeToken(entry.name, false) || !isSafeToken(entry.version, true) ||
        !isSafeRelativePath(entry.rpkg) || !isHex64(entry.sha256) || entry.size < 0 ||
        entry.size > static_cast<long long>(kMaxArchiveBytes)) {
        error = "registry package entry has invalid or unsafe fields";
        return false;
    }
    return true;
}

std::string renderRegistryEntry(const PackageRegistryEntry& entry, const std::string& indent) {
    std::ostringstream out;
    out << indent << "{\n";
    out << indent << "  \"name\": \"" << jsonEscape(entry.name) << "\",\n";
    out << indent << "  \"version\": \"" << jsonEscape(entry.version) << "\",\n";
    out << indent << "  \"rpkg\": \"" << jsonEscape(entry.rpkg) << "\",\n";
    out << indent << "  \"sha256\": \"" << jsonEscape(entry.sha256) << "\",\n";
    out << indent << "  \"size\": " << entry.size << ",\n";
    out << indent << "  \"has_risk_data\": " << (entry.hasRiskData ? "true" : "false") << ",\n";
    out << indent << "  \"has_risk_model\": " << (entry.hasRiskModel ? "true" : "false") << "\n";
    out << indent << "}";
    return out.str();
}

std::map<std::string, std::vector<PackageRegistryEntry>> groupByName(
    const std::vector<PackageRegistryEntry>& entries) {
    std::map<std::string, std::vector<PackageRegistryEntry>> groups;
    for (const auto& entry : entries) groups[entry.name].push_back(entry);
    for (auto& group : groups) {
        std::sort(group.second.begin(), group.second.end(),
                  [](const PackageRegistryEntry& a, const PackageRegistryEntry& b) {
                      return a.version < b.version;
                  });
    }
    return groups;
}

bool writeRegistryIndexFiles(const fs::path& outDir, const PackageRegistryIndex& index,
                             std::string& error) {
    std::string rendered = renderPackageRegistryIndex(index);
    if (!writeFileBytes(outDir / fs::path(kRegistryIndexPath), rendered, error)) return false;
    const auto groups = groupByName(index.packages);
    for (const auto& group : groups) {
        PackageRegistryIndex single;
        single.name = index.name;
        single.packages = group.second;
        if (!writeFileBytes(outDir / "api" / "v1" / "packages" / (group.first + ".json"),
                            renderPackageRegistryIndex(single), error)) {
            return false;
        }
    }
    return true;
}

// --- Mirrors and lock file -----------------------------------------------------

struct MirrorEntry {
    std::string name;
    std::string url;
};

bool isHttpUrl(const std::string& url) {
    return url.rfind("http://", 0) == 0 && url.size() > std::string("http://").size();
}

bool loadMirrors(const std::string& projectDir, std::vector<MirrorEntry>& entries,
                 std::string& error) {
    entries.clear();
    const fs::path file = fs::path(projectDir) / kMirrorFileName;
    std::error_code ec;
    if (!fs::exists(file, ec) || ec) {
        error.clear();
        return true;
    }
    std::string text;
    if (!readFileLimited(file, 512 * 1024, text, error)) return false;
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
            if (stripped != "raha-mirrors 1") {
                error = "raha.mirrors: unsupported header";
                return false;
            }
            sawHeader = true;
            continue;
        }
        std::istringstream fields(stripped);
        MirrorEntry entry;
        std::string extra;
        if (!(fields >> entry.name >> entry.url) || (fields >> extra) ||
            !isSafeToken(entry.name, false) || !isHttpUrl(entry.url)) {
            error = "raha.mirrors:" + std::to_string(lineNumber) + ": invalid mirror entry";
            return false;
        }
        entries.push_back(std::move(entry));
    }
    if (!sawHeader && !trim(text).empty()) {
        error = "raha.mirrors: missing header";
        return false;
    }
    error.clear();
    return true;
}

bool saveMirrors(const std::string& projectDir, const std::vector<MirrorEntry>& entries,
                 std::string& error) {
    std::ostringstream out;
    out << "raha-mirrors 1\n";
    for (const auto& entry : entries) {
        out << entry.name << ' ' << entry.url << '\n';
    }
    return writeFileBytes(fs::path(projectDir) / kMirrorFileName, out.str(), error);
}

std::vector<std::string> defaultMirrors(const std::string& projectDir, std::string& error) {
    std::vector<std::string> urls;
    std::vector<MirrorEntry> entries;
    if (!loadMirrors(projectDir, entries, error)) return urls;
    for (const auto& entry : entries) urls.push_back(entry.url);
    if (!urls.empty()) return urls;
    const char* envMirrors = std::getenv("RAHA_MIRRORS");
    if (envMirrors != nullptr && trim(envMirrors) != "") {
        std::string text = envMirrors;
        for (char& c : text) {
            if (c == ',' || c == ';') c = ' ';
        }
        std::istringstream in(text);
        std::string token;
        while (in >> token) {
            if (isHttpUrl(token)) urls.push_back(token);
        }
    }
    if (!urls.empty()) return urls;
    const char* envRegistry = std::getenv("RAHA_REGISTRY_URL");
    if (envRegistry != nullptr && isHttpUrl(trim(envRegistry))) {
        urls.push_back(trim(envRegistry));
        return urls;
    }
    urls.push_back("http://127.0.0.1:8787");
    return urls;
}

struct LockedPackage {
    std::string name;
    std::string version;
    std::string sha256;
    std::string source;
    std::string path;
};

bool loadLockFile(const std::string& projectDir, std::vector<LockedPackage>& entries,
                  std::string& error) {
    entries.clear();
    const fs::path file = fs::path(projectDir) / kLockFileName;
    std::error_code ec;
    if (!fs::exists(file, ec) || ec) {
        error.clear();
        return true;
    }
    std::string text;
    if (!readFileLimited(file, 1024 * 1024, text, error)) return false;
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
            if (stripped != "raha-lock 1") {
                error = "raha.lock: unsupported header";
                return false;
            }
            sawHeader = true;
            continue;
        }
        std::istringstream fields(stripped);
        std::string tag;
        LockedPackage entry;
        std::string extra;
        if (!(fields >> tag >> entry.name >> entry.version >> entry.sha256 >> entry.source >>
              entry.path) ||
            (fields >> extra) || tag != "package") {
            error = "raha.lock:" + std::to_string(lineNumber) + ": invalid entry";
            return false;
        }
        if (!isSafeToken(entry.name, false) || !isSafeToken(entry.version, true) ||
            !isHex64(entry.sha256) || !isSafeRelativePath(entry.path)) {
            error = "raha.lock:" + std::to_string(lineNumber) + ": invalid fields";
            return false;
        }
        entries.push_back(std::move(entry));
    }
    if (!sawHeader && !trim(text).empty()) {
        error = "raha.lock: missing header";
        return false;
    }
    error.clear();
    return true;
}

bool saveLockFile(const std::string& projectDir, std::vector<LockedPackage> entries,
                  std::string& error) {
    std::sort(entries.begin(), entries.end(), [](const LockedPackage& a, const LockedPackage& b) {
        if (a.name != b.name) return a.name < b.name;
        return a.version < b.version;
    });
    std::ostringstream out;
    out << "raha-lock 1\n";
    for (const auto& entry : entries) {
        out << "package " << entry.name << ' ' << entry.version << ' ' << entry.sha256 << ' '
            << entry.source << ' ' << entry.path << '\n';
    }
    return writeFileBytes(fs::path(projectDir) / kLockFileName, out.str(), error);
}

void upsertLockEntry(const std::string& projectDir, const LockedPackage& entry,
                     std::string& error) {
    std::vector<LockedPackage> entries;
    if (!loadLockFile(projectDir, entries, error)) return;
    entries.erase(std::remove_if(entries.begin(), entries.end(),
                                 [&](const LockedPackage& existing) {
                                     return existing.name == entry.name;
                                 }),
                  entries.end());
    entries.push_back(entry);
    saveLockFile(projectDir, entries, error);
}

// --- Version comparison --------------------------------------------------------

int compareVersion(const std::string& left, const std::string& right) {
    auto split = [](const std::string& value) {
        std::vector<std::string> parts;
        std::string current;
        for (char c : value) {
            if (c == '.') {
                parts.push_back(current);
                current.clear();
            } else {
                current.push_back(c);
            }
        }
        parts.push_back(current);
        return parts;
    };
    const std::vector<std::string> a = split(left);
    const std::vector<std::string> b = split(right);
    const std::size_t count = std::max(a.size(), b.size());
    for (std::size_t i = 0; i < count; ++i) {
        const std::string av = i < a.size() ? a[i] : "0";
        const std::string bv = i < b.size() ? b[i] : "0";
        bool aDigits = !av.empty() && std::all_of(av.begin(), av.end(), [](char c) {
            return c >= '0' && c <= '9';
        });
        bool bDigits = !bv.empty() && std::all_of(bv.begin(), bv.end(), [](char c) {
            return c >= '0' && c <= '9';
        });
        if (aDigits && bDigits) {
            try {
                const long long an = std::stoll(av);
                const long long bn = std::stoll(bv);
                if (an != bn) return an < bn ? -1 : 1;
                continue;
            } catch (...) {
            }
        }
        if (av != bv) return av < bv ? -1 : 1;
    }
    return 0;
}

// --- HTTP client ---------------------------------------------------------------

bool parseHttpUrl(const std::string& url, std::string& host, long long& port,
                  std::string& path, std::string& error) {
    if (!isHttpUrl(url)) {
        error = "only http:// registry URLs are supported";
        return false;
    }
    const std::string rest = url.substr(7);
    const std::size_t slash = rest.find('/');
    const std::string authority = slash == std::string::npos ? rest : rest.substr(0, slash);
    path = slash == std::string::npos ? "/" : rest.substr(slash);
    if (authority.empty() || authority.find('@') != std::string::npos) {
        error = "invalid registry URL";
        return false;
    }
    port = 80;
    if (!authority.empty() && authority.front() == '[') {
        error = "IPv6 registry URLs are not supported; use a hostname or IPv4 address";
        return false;
    }
    const std::size_t colon = authority.rfind(':');
    if (colon != std::string::npos) {
        host = authority.substr(0, colon);
        const std::string portText = authority.substr(colon + 1);
        if (portText.empty()) {
            error = "invalid registry port";
            return false;
        }
        for (char c : portText) {
            if (c < '0' || c > '9') {
                error = "invalid registry port";
                return false;
            }
        }
        try {
            port = std::stoll(portText);
        } catch (...) {
            error = "invalid registry port";
            return false;
        }
        if (port < 1 || port > 65535) {
            error = "registry port must be between 1 and 65535";
            return false;
        }
    } else {
        host = authority;
    }
    if (host.empty()) {
        error = "invalid registry URL host";
        return false;
    }
    return true;
}

bool httpRequest(const std::string& method, const std::string& url, int& statusCode,
                 std::string& body, std::string& error) {
    statusCode = 0;
    body.clear();
    std::string host;
    long long port = 80;
    std::string path;
    if (!parseHttpUrl(url, host, port, path, error)) return false;
    platform::SysResult connected = platform::sysNetTcpConnect(host, port, 5000);
    if (!connected.ok()) {
        error = "cannot connect to " + host + ":" + std::to_string(port);
        return false;
    }
    const long long handle = connected.value;
    std::ostringstream request;
    request << method << " " << path << " HTTP/1.1\r\n";
    request << "Host: " << host;
    if (port != 80) request << ":" << port;
    request << "\r\nConnection: close\r\nUser-Agent: RahaPM/1\r\n\r\n";
    const std::string requestText = request.str();
    platform::SysResult sent = platform::sysNetTcpSend(handle, requestText, 5000);
    if (!sent.ok()) {
        platform::sysNetClose(handle);
        error = "failed to send HTTP request to " + host;
        return false;
    }
    std::string response;
    while (response.size() <= kMaxHttpBytes) {
        platform::TextResult chunk = platform::sysNetTcpRecv(handle, 65536, 5000);
        if (!chunk.ok()) {
            if (!response.empty() && chunk.status == platform::SystemStatus::Timeout) break;
            platform::sysNetClose(handle);
            error = "failed to read HTTP response from " + host;
            return false;
        }
        if (chunk.value.empty()) break;
        response += chunk.value;
    }
    platform::sysNetClose(handle);
    if (response.size() > kMaxHttpBytes) {
        error = "HTTP response is too large";
        return false;
    }
    const std::size_t headerEnd = response.find("\r\n\r\n");
    if (headerEnd == std::string::npos) {
        error = "malformed HTTP response";
        return false;
    }
    const std::string headers = response.substr(0, headerEnd);
    std::string payload = response.substr(headerEnd + 4);
    const std::size_t firstLineEnd = headers.find("\r\n");
    const std::string statusLine = headers.substr(0, firstLineEnd);
    if (statusLine.rfind("HTTP/", 0) != 0) {
        error = "malformed HTTP status line";
        return false;
    }
    const std::size_t space = statusLine.find(' ');
    if (space == std::string::npos) {
        error = "malformed HTTP status line";
        return false;
    }
    std::size_t codeEnd = space + 1;
    while (codeEnd < statusLine.size() && statusLine[codeEnd] >= '0' &&
           statusLine[codeEnd] <= '9') {
        ++codeEnd;
    }
    if (codeEnd == space + 1) {
        error = "malformed HTTP status code";
        return false;
    }
    try {
        statusCode = std::stoi(statusLine.substr(space + 1, codeEnd - space - 1));
    } catch (...) {
        error = "malformed HTTP status code";
        return false;
    }
    // Honor Content-Length when present.
    std::size_t lineStart = firstLineEnd == std::string::npos ? headers.size() : firstLineEnd + 2;
    long long contentLength = -1;
    while (lineStart < headers.size()) {
        const std::size_t lineEnd = headers.find("\r\n", lineStart);
        const std::string line = headers.substr(
            lineStart, lineEnd == std::string::npos ? std::string::npos : lineEnd - lineStart);
        const std::size_t colon = line.find(':');
        if (colon != std::string::npos &&
            toLower(trim(line.substr(0, colon))) == "content-length") {
            const std::string value = trim(line.substr(colon + 1));
            try {
                contentLength = std::stoll(value);
            } catch (...) {
                contentLength = -1;
            }
        }
        if (lineEnd == std::string::npos) break;
        lineStart = lineEnd + 2;
    }
    if (contentLength >= 0) {
        if (static_cast<unsigned long long>(contentLength) > kMaxHttpBytes ||
            payload.size() < static_cast<std::size_t>(contentLength)) {
            error = "truncated HTTP response body";
            return false;
        }
        payload.resize(static_cast<std::size_t>(contentLength));
    }
    body = std::move(payload);
    return true;
}

bool fetchIndexFromMirror(const std::string& base, PackageRegistryIndex& index,
                          std::string& error) {
    int status = 0;
    std::string body;
    if (!httpGet(joinUrl(base, "/api/v1/index.json"), status, body, error)) return false;
    if (status != 200) {
        error = "registry returned HTTP " + std::to_string(status);
        return false;
    }
    return parsePackageRegistryIndex(body, index, error);
}

bool fetchFirstIndex(const std::string& projectDir, const std::string& explicitRegistry,
                     PackageRegistryIndex& index, std::string& workingBase, std::string& error) {
    std::string configError;
    std::vector<std::string> mirrors;
    if (!explicitRegistry.empty()) {
        mirrors.push_back(explicitRegistry);
    } else {
        mirrors = defaultMirrors(projectDir, configError);
        if (!configError.empty()) {
            error = configError;
            return false;
        }
    }
    std::string lastError;
    for (const auto& mirror : mirrors) {
        PackageRegistryIndex candidate;
        std::string mirrorError;
        if (fetchIndexFromMirror(mirror, candidate, mirrorError)) {
            index = std::move(candidate);
            workingBase = mirror;
            error.clear();
            return true;
        }
        if (!lastError.empty()) lastError += "; ";
        lastError += mirror + ": " + mirrorError;
    }
    error = lastError.empty() ? "no package mirrors configured" : lastError;
    return false;
}

const PackageRegistryEntry* selectEntry(const PackageRegistryIndex& index,
                                        const std::string& name, const std::string& version) {
    const PackageRegistryEntry* best = nullptr;
    for (const auto& entry : index.packages) {
        if (entry.name != name) continue;
        if (!version.empty()) {
            if (entry.version == version) return &entry;
            continue;
        }
        if (best == nullptr || compareVersion(best->version, entry.version) < 0) {
            best = &entry;
        }
    }
    return best;
}

// --- Install / remove / update -------------------------------------------------

struct InstallOutcome {
    bool ok = false;
    std::string error;
    std::string installedVersion;
    std::string riskMessage;
    std::string riskWarning;
};

InstallOutcome installPackageInternal(const std::string& name, const std::string& version,
                                      const std::string& projectDir,
                                      const std::string& explicitRegistry) {
    InstallOutcome outcome;
    if (!isSafeToken(name, false)) {
        outcome.error = "invalid package name '" + name + "'";
        return outcome;
    }
    if (!version.empty() && !isSafeToken(version, true)) {
        outcome.error = "invalid package version '" + version + "'";
        return outcome;
    }
    std::string mirrorError;
    std::vector<std::string> mirrors;
    if (!explicitRegistry.empty()) {
        mirrors.push_back(explicitRegistry);
    } else {
        mirrors = defaultMirrors(projectDir, mirrorError);
        if (!mirrorError.empty()) {
            outcome.error = mirrorError;
            return outcome;
        }
    }
    std::string lastError;
    for (const auto& mirror : mirrors) {
        PackageRegistryIndex index;
        std::string error;
        if (!fetchIndexFromMirror(mirror, index, error)) {
            if (!lastError.empty()) lastError += "; ";
            lastError += mirror + ": " + error;
            continue;
        }
        const PackageRegistryEntry* entry = selectEntry(index, name, version);
        if (entry == nullptr) {
            if (!lastError.empty()) lastError += "; ";
            lastError += mirror + ": package '" + name +
                         (version.empty() ? "" : "@" + version) + "' not found";
            continue;
        }
        int status = 0;
        std::string archive;
        if (!httpGet(joinUrl(mirror, entry->rpkg), status, archive, error) || status != 200) {
            if (status != 200 && error.empty()) error = "HTTP " + std::to_string(status);
            if (!lastError.empty()) lastError += "; ";
            lastError += mirror + ": cannot download package: " + error;
            continue;
        }
        if (entry->size > 0 && static_cast<long long>(archive.size()) != entry->size) {
            if (!lastError.empty()) lastError += "; ";
            lastError += mirror + ": package size mismatch";
            continue;
        }
        if (sha256Hex(archive) != entry->sha256) {
            if (!lastError.empty()) lastError += "; ";
            lastError += mirror + ": package SHA-256 mismatch";
            continue;
        }
        std::vector<ArchiveEntry> files;
        if (!parseArchive(archive, files, error)) {
            if (!lastError.empty()) lastError += "; ";
            lastError += mirror + ": " + error;
            continue;
        }
        const fs::path packagesDir = fs::path(projectDir) / kPackagesDirName;
        const fs::path tempDir = packagesDir / (".tmp-" + name);
        const fs::path targetDir = packagesDir / name;
        std::error_code ec;
        fs::create_directories(packagesDir, ec);
        if (ec) {
            outcome.error = "cannot create packages directory: " + packagesDir.string();
            return outcome;
        }
        fs::remove_all(tempDir, ec);
        ec.clear();
        if (!extractParsedArchive(archive, files, tempDir.string(), error)) {
            fs::remove_all(tempDir, ec);
            if (!lastError.empty()) lastError += "; ";
            lastError += mirror + ": " + error;
            continue;
        }
        RiskPackageInfo info;
        if (!loadRiskPackageInfo(tempDir.string(), info, error)) {
            fs::remove_all(tempDir, ec);
            if (!lastError.empty()) lastError += "; ";
            lastError += mirror + ": installed package manifest is invalid: " + error;
            continue;
        }
        if (info.manifest.name != entry->name || info.manifest.version != entry->version) {
            fs::remove_all(tempDir, ec);
            if (!lastError.empty()) lastError += "; ";
            lastError += mirror + ": package manifest does not match registry entry";
            continue;
        }
        fs::remove_all(targetDir, ec);
        ec.clear();
        fs::rename(tempDir, targetDir, ec);
        if (ec) {
            fs::remove_all(tempDir, ec);
            outcome.error = "cannot install package into " + targetDir.string();
            return outcome;
        }
        LockedPackage locked;
        locked.name = entry->name;
        locked.version = entry->version;
        locked.sha256 = entry->sha256;
        locked.source = mirror;
        locked.path = std::string(kPackagesDirName) + "/" + entry->name;
        std::string lockError;
        upsertLockEntry(projectDir, locked, lockError);
        if (!lockError.empty()) {
            outcome.riskWarning = "installed package but failed to update raha.lock: " + lockError;
        }
        std::string riskMessage;
        std::string riskError;
        if (!autoTrainRiskPackage(targetDir.string(), riskMessage, riskError)) {
            outcome.riskWarning = "risk model was not trained: " + riskError;
        } else if (!riskMessage.empty()) {
            outcome.riskMessage = riskMessage;
        }
        outcome.ok = true;
        outcome.installedVersion = entry->version;
        return outcome;
    }
    outcome.error = lastError.empty() ? "no package mirrors configured" : lastError;
    return outcome;
}

bool parsePackageSpec(const std::string& spec, std::string& name, std::string& version,
                      std::string& error) {
    const std::size_t at = spec.find('@');
    if (at == std::string::npos) {
        name = spec;
        version.clear();
    } else {
        name = spec.substr(0, at);
        version = spec.substr(at + 1);
        if (version.empty()) {
            error = "missing version after '@'";
            return false;
        }
    }
    if (!isSafeToken(name, false)) {
        error = "invalid package name '" + name + "'";
        return false;
    }
    if (!version.empty() && !isSafeToken(version, true)) {
        error = "invalid package version '" + version + "'";
        return false;
    }
    return true;
}

bool nextOptionValue(const std::vector<std::string>& args, std::size_t& i, const std::string& arg,
                     const std::string& option, std::string& out, bool& matched,
                     std::string& error) {
    matched = false;
    error.clear();
    const std::string prefix = option + "=";
    if (arg == option) {
        if (i + 1 >= args.size()) {
            error = "option " + option + " requires a value";
            return false;
        }
        out = args[++i];
        matched = true;
        return true;
    }
    if (arg.rfind(prefix, 0) == 0) {
        out = arg.substr(prefix.size());
        if (out.empty()) {
            error = "option " + option + " requires a value";
            return false;
        }
        matched = true;
        return true;
    }
    return true;
}

int commandInstall(const std::vector<std::string>& args, std::ostream& out, std::ostream& err) {
    std::string project = fs::current_path().string();
    std::string registry;
    std::vector<std::string> positional;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        std::string value;
        bool matched = false;
        std::string parseError;
        if (!nextOptionValue(args, i, arg, "--project", value, matched, parseError)) {
            err << "Error: " << parseError << "\n";
            return 2;
        }
        if (matched) {
            project = value;
            continue;
        }
        if (!nextOptionValue(args, i, arg, "--registry", value, matched, parseError)) {
            err << "Error: " << parseError << "\n";
            return 2;
        }
        if (matched) {
            registry = value;
            continue;
        }
        if (!arg.empty() && arg[0] == '-') {
            err << "Error: unknown option '" << arg << "'\n";
            return 2;
        }
        positional.push_back(arg);
    }
    if (positional.size() != 1) {
        err << "Usage: raha install <name>[@<version>] [--registry <url>] [--project <dir>]\n";
        return 2;
    }
    std::string name;
    std::string version;
    std::string specError;
    if (!parsePackageSpec(positional[0], name, version, specError)) {
        err << "Error: " << specError << "\n";
        return 2;
    }
    InstallOutcome result = installPackageInternal(name, version, project, registry);
    if (!result.ok) {
        err << "Error: package installation failed: " << result.error << "\n";
        return 1;
    }
    out << "Installed " << name << " " << result.installedVersion << " -> "
        << (fs::path(project) / kPackagesDirName / name).string() << "\n";
    if (!result.riskMessage.empty()) out << "[risk] " << result.riskMessage << "\n";
    if (!result.riskWarning.empty()) err << "[risk] warning: " << result.riskWarning << "\n";
    return 0;
}

int commandRemove(const std::vector<std::string>& args, std::ostream& out, std::ostream& err) {
    std::string project = fs::current_path().string();
    std::vector<std::string> positional;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        std::string value;
        bool matched = false;
        std::string parseError;
        if (!nextOptionValue(args, i, arg, "--project", value, matched, parseError)) {
            err << "Error: " << parseError << "\n";
            return 2;
        }
        if (matched) {
            project = value;
            continue;
        }
        if (!arg.empty() && arg[0] == '-') {
            err << "Error: unknown option '" << arg << "'\n";
            return 2;
        }
        positional.push_back(arg);
    }
    if (positional.size() != 1 || !isSafeToken(positional[0], false)) {
        err << "Usage: raha remove <name> [--project <dir>]\n";
        return 2;
    }
    const std::string& name = positional[0];
    std::vector<LockedPackage> entries;
    std::string error;
    if (!loadLockFile(project, entries, error)) {
        err << "Error: " << error << "\n";
        return 1;
    }
    const std::size_t before = entries.size();
    entries.erase(std::remove_if(entries.begin(), entries.end(),
                                 [&](const LockedPackage& entry) { return entry.name == name; }),
                  entries.end());
    if (entries.size() == before) {
        err << "Error: package '" << name << "' is not installed\n";
        return 1;
    }
    if (!saveLockFile(project, entries, error)) {
        err << "Error: " << error << "\n";
        return 1;
    }
    std::error_code ec;
    fs::remove_all(fs::path(project) / kPackagesDirName / name, ec);
    if (ec) {
        err << "Error: cannot remove installed files: " << ec.message() << "\n";
        return 1;
    }
    out << "Removed " << name << "\n";
    return 0;
}

int commandList(const std::vector<std::string>& args, std::ostream& out, std::ostream& err) {
    std::string project = fs::current_path().string();
    for (std::size_t i = 0; i < args.size(); ++i) {
        std::string value;
        bool matched = false;
        std::string parseError;
        if (!nextOptionValue(args, i, args[i], "--project", value, matched, parseError)) {
            err << "Error: " << parseError << "\n";
            return 2;
        }
        if (matched) {
            project = value;
            continue;
        }
        err << "Usage: raha list [--project <dir>]\n";
        return 2;
    }
    std::vector<LockedPackage> entries;
    std::string error;
    if (!loadLockFile(project, entries, error)) {
        err << "Error: " << error << "\n";
        return 1;
    }
    if (entries.empty()) {
        out << "No packages installed.\n";
        return 0;
    }
    for (const auto& entry : entries) {
        std::error_code ec;
        const bool present = fs::is_directory(fs::path(project) / entry.path, ec) && !ec;
        out << entry.name << " " << entry.version << " " << entry.path;
        if (!present) out << " (missing)";
        out << "\n";
    }
    return 0;
}

int commandSearch(const std::vector<std::string>& args, std::ostream& out, std::ostream& err) {
    std::string project = fs::current_path().string();
    std::string registry;
    std::vector<std::string> positional;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        std::string value;
        bool matched = false;
        std::string parseError;
        if (!nextOptionValue(args, i, arg, "--project", value, matched, parseError)) {
            err << "Error: " << parseError << "\n";
            return 2;
        }
        if (matched) {
            project = value;
            continue;
        }
        if (!nextOptionValue(args, i, arg, "--registry", value, matched, parseError)) {
            err << "Error: " << parseError << "\n";
            return 2;
        }
        if (matched) {
            registry = value;
            continue;
        }
        if (!arg.empty() && arg[0] == '-') {
            err << "Error: unknown option '" << arg << "'\n";
            return 2;
        }
        positional.push_back(arg);
    }
    if (positional.size() > 1) {
        err << "Usage: raha search [<query>] [--registry <url>] [--project <dir>]\n";
        return 2;
    }
    const std::string query = positional.empty() ? "" : toLower(positional[0]);
    PackageRegistryIndex index;
    std::string base;
    std::string error;
    if (!fetchFirstIndex(project, registry, index, base, error)) {
        err << "Error: " << error << "\n";
        return 1;
    }
    int shown = 0;
    std::set<std::string> seen;
    for (const auto& entry : index.packages) {
        const std::string nameLower = toLower(entry.name);
        if (!query.empty() && nameLower.find(query) == std::string::npos) continue;
        out << entry.name << " " << entry.version << "\n";
        seen.insert(entry.name);
        ++shown;
    }
    if (shown == 0) out << "No packages found.\n";
    return 0;
}

int commandInfo(const std::vector<std::string>& args, std::ostream& out, std::ostream& err) {
    std::string project = fs::current_path().string();
    std::string registry;
    std::vector<std::string> positional;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        std::string value;
        bool matched = false;
        std::string parseError;
        if (!nextOptionValue(args, i, arg, "--project", value, matched, parseError)) {
            err << "Error: " << parseError << "\n";
            return 2;
        }
        if (matched) {
            project = value;
            continue;
        }
        if (!nextOptionValue(args, i, arg, "--registry", value, matched, parseError)) {
            err << "Error: " << parseError << "\n";
            return 2;
        }
        if (matched) {
            registry = value;
            continue;
        }
        if (!arg.empty() && arg[0] == '-') {
            err << "Error: unknown option '" << arg << "'\n";
            return 2;
        }
        positional.push_back(arg);
    }
    if (positional.size() != 1 || !isSafeToken(positional[0], false)) {
        err << "Usage: raha info <name> [--registry <url>] [--project <dir>]\n";
        return 2;
    }
    PackageRegistryIndex index;
    std::string base;
    std::string error;
    if (!fetchFirstIndex(project, registry, index, base, error)) {
        err << "Error: " << error << "\n";
        return 1;
    }
    int shown = 0;
    for (const auto& entry : index.packages) {
        if (entry.name != positional[0]) continue;
        out << "Package: " << entry.name << " " << entry.version << "\n";
        out << "Archive: " << entry.rpkg << "\n";
        out << "SHA-256: " << entry.sha256 << "\n";
        out << "Size: " << entry.size << "\n";
        out << "Risk data: " << (entry.hasRiskData ? "yes" : "no") << "\n";
        out << "Risk model: " << (entry.hasRiskModel ? "yes" : "no") << "\n";
        ++shown;
    }
    if (shown == 0) {
        err << "Error: package '" << positional[0] << "' was not found in " << base << "\n";
        return 1;
    }
    return 0;
}

int commandUpdate(const std::vector<std::string>& args, std::ostream& out, std::ostream& err) {
    std::string project = fs::current_path().string();
    std::string registry;
    std::vector<std::string> positional;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        std::string value;
        bool matched = false;
        std::string parseError;
        if (!nextOptionValue(args, i, arg, "--project", value, matched, parseError)) {
            err << "Error: " << parseError << "\n";
            return 2;
        }
        if (matched) {
            project = value;
            continue;
        }
        if (!nextOptionValue(args, i, arg, "--registry", value, matched, parseError)) {
            err << "Error: " << parseError << "\n";
            return 2;
        }
        if (matched) {
            registry = value;
            continue;
        }
        if (!arg.empty() && arg[0] == '-') {
            err << "Error: unknown option '" << arg << "'\n";
            return 2;
        }
        positional.push_back(arg);
    }
    if (positional.size() > 1) {
        err << "Usage: raha update [<name>] [--registry <url>] [--project <dir>]\n";
        return 2;
    }
    std::vector<std::string> names;
    if (!positional.empty()) {
        if (!isSafeToken(positional[0], false)) {
            err << "Error: invalid package name\n";
            return 2;
        }
        names.push_back(positional[0]);
    } else {
        std::vector<LockedPackage> entries;
        std::string error;
        if (!loadLockFile(project, entries, error)) {
            err << "Error: " << error << "\n";
            return 1;
        }
        for (const auto& entry : entries) names.push_back(entry.name);
        if (names.empty()) {
            out << "No packages installed.\n";
            return 0;
        }
    }
    int result = 0;
    for (const auto& name : names) {
        InstallOutcome installed = installPackageInternal(name, "", project, registry);
        if (!installed.ok) {
            err << "Error: update of '" << name << "' failed: " << installed.error << "\n";
            result = 1;
            continue;
        }
        out << "Updated " << name << " " << installed.installedVersion << "\n";
        if (!installed.riskMessage.empty()) out << "[risk] " << installed.riskMessage << "\n";
        if (!installed.riskWarning.empty()) {
            err << "[risk] warning: " << installed.riskWarning << "\n";
        }
    }
    return result;
}

int commandPack(const std::vector<std::string>& args, std::ostream& out, std::ostream& err) {
    std::string outPath;
    std::vector<std::string> positional;
    for (std::size_t i = 0; i < args.size(); ++i) {
        const std::string& arg = args[i];
        std::string value;
        bool matched = false;
        std::string parseError;
        if (!nextOptionValue(args, i, arg, "--out", value, matched, parseError)) {
            err << "Error: " << parseError << "\n";
            return 2;
        }
        if (matched) {
            outPath = value;
            continue;
        }
        if (!arg.empty() && arg[0] == '-') {
            err << "Error: unknown option '" << arg << "'\n";
            return 2;
        }
        positional.push_back(arg);
    }
    if (positional.size() != 1) {
        err << "Usage: raha pack <package-dir> [--out <file.rpkg>]\n";
        return 2;
    }
    RiskPackageInfo info;
    std::string error;
    if (!loadRiskPackageInfo(positional[0], info, error)) {
        err << "Error: " << error << "\n";
        return 1;
    }
    if (outPath.empty()) {
        outPath = info.manifest.name + "-" + info.manifest.version + ".rpkg";
    }
    std::string archiveSha;
    long long archiveSize = 0;
    if (!packPackageDirectory(positional[0], outPath, archiveSha, archiveSize, error)) {
        err << "Error: " << error << "\n";
        return 1;
    }
    out << "Packed " << info.manifest.name << " " << info.manifest.version << " -> " << outPath
        << " (" << archiveSize << " bytes, sha256 " << archiveSha << ")\n";
    return 0;
}

int commandRegistry(const std::vector<std::string>& args, std::ostream& out, std::ostream& err) {
    if (args.empty() || args[0] != "build") {
        err << "Usage: raha registry build <packages-root> --out <registry-dir> [--name <name>]\n";
        return 2;
    }
    std::string outDir = "registry";
    std::string registryName = "Raha Registry";
    std::vector<std::string> positional;
    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string& arg = args[i];
        std::string value;
        bool matched = false;
        std::string parseError;
        if (!nextOptionValue(args, i, arg, "--out", value, matched, parseError)) {
            err << "Error: " << parseError << "\n";
            return 2;
        }
        if (matched) {
            outDir = value;
            continue;
        }
        if (!nextOptionValue(args, i, arg, "--name", value, matched, parseError)) {
            err << "Error: " << parseError << "\n";
            return 2;
        }
        if (matched) {
            registryName = value;
            continue;
        }
        if (!arg.empty() && arg[0] == '-') {
            err << "Error: unknown option '" << arg << "'\n";
            return 2;
        }
        positional.push_back(arg);
    }
    if (positional.size() != 1) {
        err << "Usage: raha registry build <packages-root> --out <registry-dir> [--name <name>]\n";
        return 2;
    }
    std::vector<PackageRegistryEntry> entries;
    std::string error;
    if (!buildPackageRegistry(positional[0], outDir, registryName, entries, error)) {
        err << "Error: " << error << "\n";
        return 1;
    }
    out << "Built registry with " << entries.size() << " package(s) -> " << outDir << "\n";
    return 0;
}

int commandMirror(const std::vector<std::string>& args, std::ostream& out, std::ostream& err) {
    if (args.empty()) {
        err << "Usage: raha mirror add <url> [--name <name>] [--project <dir>] | "
               "raha mirror remove <name|url> [--project <dir>] | "
               "raha mirror list [--project <dir>] | "
               "raha mirror sync <url|name> [--out <dir>] [--project <dir>]\n";
        return 2;
    }
    const std::string sub = args[0];
    std::string project = fs::current_path().string();
    std::string name;
    std::string outDir = "registry-mirror";
    std::vector<std::string> positional;
    for (std::size_t i = 1; i < args.size(); ++i) {
        const std::string& arg = args[i];
        std::string value;
        bool matched = false;
        std::string parseError;
        if (!nextOptionValue(args, i, arg, "--project", value, matched, parseError)) {
            err << "Error: " << parseError << "\n";
            return 2;
        }
        if (matched) {
            project = value;
            continue;
        }
        if (!nextOptionValue(args, i, arg, "--name", value, matched, parseError)) {
            err << "Error: " << parseError << "\n";
            return 2;
        }
        if (matched) {
            name = value;
            continue;
        }
        if (!nextOptionValue(args, i, arg, "--out", value, matched, parseError)) {
            err << "Error: " << parseError << "\n";
            return 2;
        }
        if (matched) {
            outDir = value;
            continue;
        }
        if (!arg.empty() && arg[0] == '-') {
            err << "Error: unknown option '" << arg << "'\n";
            return 2;
        }
        positional.push_back(arg);
    }
    if (sub == "list") {
        if (!positional.empty() || !name.empty()) {
            err << "Usage: raha mirror list [--project <dir>]\n";
            return 2;
        }
        std::vector<MirrorEntry> entries;
        std::string error;
        if (!loadMirrors(project, entries, error)) {
            err << "Error: " << error << "\n";
            return 1;
        }
        if (entries.empty()) {
            out << "No mirrors configured.\n";
            return 0;
        }
        for (const auto& entry : entries) out << entry.name << " " << entry.url << "\n";
        return 0;
    }
    if (sub == "add") {
        if (positional.size() != 1 || !isHttpUrl(positional[0])) {
            err << "Usage: raha mirror add <http://url> [--name <name>] [--project <dir>]\n";
            return 2;
        }
        if (name.empty()) name = "mirror";
        if (!isSafeToken(name, false)) {
            err << "Error: invalid mirror name\n";
            return 2;
        }
        std::vector<MirrorEntry> entries;
        std::string error;
        if (!loadMirrors(project, entries, error)) {
            err << "Error: " << error << "\n";
            return 1;
        }
        const std::string url = positional[0];
        entries.erase(std::remove_if(entries.begin(), entries.end(),
                                     [&](const MirrorEntry& entry) {
                                         return entry.name == name || entry.url == url;
                                     }),
                      entries.end());
        entries.push_back({name, url});
        if (!saveMirrors(project, entries, error)) {
            err << "Error: " << error << "\n";
            return 1;
        }
        out << "Added mirror " << name << " " << url << "\n";
        return 0;
    }
    if (sub == "remove") {
        if (positional.size() != 1) {
            err << "Usage: raha mirror remove <name|url> [--project <dir>]\n";
            return 2;
        }
        std::vector<MirrorEntry> entries;
        std::string error;
        if (!loadMirrors(project, entries, error)) {
            err << "Error: " << error << "\n";
            return 1;
        }
        const std::string key = positional[0];
        const std::size_t before = entries.size();
        entries.erase(std::remove_if(entries.begin(), entries.end(),
                                     [&](const MirrorEntry& entry) {
                                         return entry.name == key || entry.url == key;
                                     }),
                      entries.end());
        if (entries.size() == before) {
            err << "Error: mirror '" << key << "' was not found\n";
            return 1;
        }
        if (!saveMirrors(project, entries, error)) {
            err << "Error: " << error << "\n";
            return 1;
        }
        out << "Removed mirror " << key << "\n";
        return 0;
    }
    if (sub == "sync") {
        if (positional.size() != 1 || !name.empty()) {
            err << "Usage: raha mirror sync <url|name> [--out <dir>] [--project <dir>]\n";
            return 2;
        }
        std::string source = positional[0];
        if (!isHttpUrl(source)) {
            std::vector<MirrorEntry> entries;
            std::string error;
            if (!loadMirrors(project, entries, error)) {
                err << "Error: " << error << "\n";
                return 1;
            }
            bool found = false;
            for (const auto& entry : entries) {
                if (entry.name == source) {
                    source = entry.url;
                    found = true;
                    break;
                }
            }
            if (!found) {
                err << "Error: mirror '" << source << "' was not found\n";
                return 1;
            }
        }
        PackageRegistryIndex index;
        std::string error;
        if (!fetchIndexFromMirror(source, index, error)) {
            err << "Error: " << error << "\n";
            return 1;
        }
        const fs::path outPath(outDir);
        std::error_code ec;
        fs::create_directories(outPath, ec);
        if (ec) {
            err << "Error: cannot create mirror directory: " << outDir << "\n";
            return 1;
        }
        if (!writeRegistryIndexFiles(outPath, index, error)) {
            err << "Error: " << error << "\n";
            return 1;
        }
        int synced = 0;
        for (const auto& entry : index.packages) {
            int status = 0;
            std::string archive;
            if (!httpGet(joinUrl(source, entry.rpkg), status, archive, error) || status != 200) {
                err << "Error: failed downloading " << entry.rpkg << ": "
                    << (error.empty() ? "HTTP " + std::to_string(status) : error) << "\n";
                return 1;
            }
            if (entry.size > 0 && static_cast<long long>(archive.size()) != entry.size) {
                err << "Error: size mismatch for " << entry.rpkg << "\n";
                return 1;
            }
            if (sha256Hex(archive) != entry.sha256) {
                err << "Error: SHA-256 mismatch for " << entry.rpkg << "\n";
                return 1;
            }
            if (!writeFileBytes(outPath / fs::path(entry.rpkg), archive, error)) {
                err << "Error: " << error << "\n";
                return 1;
            }
            ++synced;
        }
        out << "Synced " << synced << " package(s) from " << source << " -> " << outDir << "\n";
        return 0;
    }
    err << "Error: unknown mirror command '" << sub << "'\n";
    return 2;
}

}  // namespace

// --- Public API ----------------------------------------------------------------

bool parsePackageRegistryIndex(const std::string& json, PackageRegistryIndex& index,
                               std::string& error) {
    index = PackageRegistryIndex();
    if (json.size() > 16 * 1024 * 1024) {
        error = "registry index is too large";
        return false;
    }
    JsonValue root;
    JsonReader reader(json);
    if (!reader.parse(root, error)) return false;
    if (root.type != JsonValue::Type::Object) {
        error = "registry index must be a JSON object";
        return false;
    }
    long long schema = 0;
    if (!jsonGetInteger(root, "schema", schema, error)) return false;
    if (schema != kPackageRegistrySchema) {
        error = "unsupported registry schema version";
        return false;
    }
    if (!jsonGetString(root, "registry", index.name, error, false)) return false;
    const JsonValue* packages = root.get("packages");
    if (packages == nullptr || packages->type != JsonValue::Type::Array) {
        error = "registry index is missing the packages array";
        return false;
    }
    std::set<std::string> seen;
    for (const auto& item : packages->array) {
        PackageRegistryEntry entry;
        if (!parseRegistryEntry(item, entry, error)) return false;
        const std::string key = entry.name + "@" + entry.version;
        if (!seen.insert(key).second) {
            error = "duplicate package in registry index: " + key;
            return false;
        }
        index.packages.push_back(std::move(entry));
    }
    error.clear();
    return true;
}

std::string renderPackageRegistryIndex(const PackageRegistryIndex& index) {
    std::ostringstream out;
    out << "{\n";
    out << "  \"schema\": " << kPackageRegistrySchema << ",\n";
    if (!index.name.empty()) {
        out << "  \"registry\": \"" << jsonEscape(index.name) << "\",\n";
    }
    out << "  \"packages\": [";
    for (std::size_t i = 0; i < index.packages.size(); ++i) {
        if (i != 0) out << ",";
        out << "\n" << renderRegistryEntry(index.packages[i], "    ");
    }
    if (!index.packages.empty()) out << "\n  ";
    out << "]\n";
    out << "}\n";
    return out.str();
}

bool httpGet(const std::string& url, int& statusCode, std::string& body, std::string& error) {
    return httpRequest("GET", url, statusCode, body, error);
}

bool packPackageDirectory(const std::string& packageDir, const std::string& outPath,
                          std::string& archiveSha256, long long& archiveSize,
                          std::string& error) {
    archiveSha256.clear();
    archiveSize = 0;
    RiskPackageInfo info;
    if (!loadRiskPackageInfo(packageDir, info, error)) return false;
    std::error_code ec;
    fs::path root = fs::weakly_canonical(fs::path(packageDir), ec);
    if (ec || !fs::is_directory(root, ec) || ec) {
        error = "package directory not found: " + packageDir;
        return false;
    }
    fs::path outCanonical;
    if (!outPath.empty()) {
        outCanonical = fs::weakly_canonical(fs::path(outPath), ec);
        if (ec) outCanonical.clear();
    }
    struct FileEntry {
        std::string relative;
        fs::path path;
        std::uintmax_t size = 0;
        std::string sha256;
    };
    std::vector<FileEntry> files;
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
    fs::recursive_directory_iterator end;
    for (; !ec && it != end; it.increment(ec)) {
        if (it->is_directory(ec)) {
            if (it->path().filename().string() == ".raha_cache") it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(ec) || ec) continue;
        if (!outCanonical.empty()) {
            std::error_code eqEc;
            if (fs::equivalent(it->path(), outCanonical, eqEc) && !eqEc) continue;
        }
        const fs::path rel = fs::relative(it->path(), root, ec);
        if (ec) {
            error = "cannot compute package-relative path";
            return false;
        }
        const std::string relative = rel.generic_string();
        if (!isSafeRelativePath(relative)) {
            error = "unsafe file path in package: '" + relative + "'";
            return false;
        }
        FileEntry entry;
        entry.relative = relative;
        entry.path = it->path();
        files.push_back(std::move(entry));
    }
    if (ec) {
        error = "failed while scanning package directory";
        return false;
    }
    if (files.empty()) {
        error = "package directory contains no files";
        return false;
    }
    if (files.size() > kMaxArchiveFiles) {
        error = "package contains too many files";
        return false;
    }
    std::sort(files.begin(), files.end(), [](const FileEntry& a, const FileEntry& b) {
        return a.relative < b.relative;
    });
    std::ostringstream archive;
    std::ostringstream header;
    header << kArchiveMagic << "\n";
    header << "files " << files.size() << "\n";
    std::uintmax_t total = 0;
    for (auto& entry : files) {
        std::string contents;
        if (!readFileLimited(entry.path, kMaxFileBytes, contents, error)) return false;
        entry.size = contents.size();
        entry.sha256 = sha256Hex(contents);
        total += entry.size;
        if (total > kMaxArchiveBytes) {
            error = "package is too large";
            return false;
        }
        header << entry.sha256 << " " << entry.size << " " << entry.relative << "\n";
        archive.write(contents.data(), static_cast<std::streamsize>(contents.size()));
    }
    header << "data\n";
    const std::string headerText = header.str();
    const std::string payload = archive.str();
    std::string result = headerText + payload;
    if (!writeFileBytes(fs::path(outPath), result, error)) return false;
    archiveSha256 = sha256Hex(result);
    archiveSize = static_cast<long long>(result.size());
    error.clear();
    return true;
}

bool extractPackageArchive(const std::string& archiveData, const std::string& destDir,
                           std::string& error) {
    std::vector<ArchiveEntry> entries;
    if (!parseArchive(archiveData, entries, error)) return false;
    return extractParsedArchive(archiveData, entries, destDir, error);
}

bool extractPackageArchiveFile(const std::string& archivePath, const std::string& destDir,
                               std::string& error) {
    std::string data;
    if (!readFileLimited(fs::path(archivePath), kMaxArchiveBytes, data, error)) return false;
    return extractPackageArchive(data, destDir, error);
}

bool buildPackageRegistry(const std::string& packagesRoot, const std::string& outDir,
                          const std::string& registryName,
                          std::vector<PackageRegistryEntry>& entries, std::string& error) {
    entries.clear();
    std::error_code ec;
    const fs::path root = fs::weakly_canonical(fs::path(packagesRoot), ec);
    if (ec || !fs::is_directory(root, ec) || ec) {
        error = "packages directory not found: " + packagesRoot;
        return false;
    }
    std::vector<fs::path> packageDirs;
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
    fs::recursive_directory_iterator end;
    for (; !ec && it != end; it.increment(ec)) {
        if (!it->is_directory(ec)) continue;
        if (it->path().filename().string() == ".raha_cache") {
            it.disable_recursion_pending();
            continue;
        }
        if (fs::is_regular_file(it->path() / "raha.risk", ec) && !ec) {
            packageDirs.push_back(it->path());
            it.disable_recursion_pending();
        }
    }
    if (ec) {
        error = "failed while scanning packages directory";
        return false;
    }
    std::vector<PackageRegistryEntry> built;
    for (const auto& dir : packageDirs) {
        RiskPackageInfo info;
        if (!loadRiskPackageInfo(dir.string(), info, error)) return false;
        PackageRegistryEntry entry;
        entry.name = info.manifest.name;
        entry.version = info.manifest.version;
        entry.rpkg = "packages/" + entry.name + "/" + entry.version + "/" + entry.name + "-" +
                     entry.version + ".rpkg";
        entry.hasRiskData = info.manifest.hasData;
        entry.hasRiskModel = info.manifest.hasModel;
        const fs::path outFile = fs::path(outDir) / fs::path(entry.rpkg);
        if (!packPackageDirectory(dir.string(), outFile.string(), entry.sha256, entry.size,
                                  error)) {
            return false;
        }
        for (const auto& existing : built) {
            if (existing.name == entry.name && existing.version == entry.version) {
                error = "duplicate package name/version in registry: " + entry.name + "@" +
                        entry.version;
                return false;
            }
        }
        built.push_back(std::move(entry));
    }
    std::sort(built.begin(), built.end(),
              [](const PackageRegistryEntry& a, const PackageRegistryEntry& b) {
                  if (a.name != b.name) return a.name < b.name;
                  if (a.version != b.version) return compareVersion(a.version, b.version) < 0;
                  return false;
              });
    PackageRegistryIndex index;
    index.name = registryName;
    index.packages = built;
    if (!writeRegistryIndexFiles(fs::path(outDir), index, error)) return false;
    entries = std::move(built);
    error.clear();
    return true;
}

int runPackageCommand(const std::vector<std::string>& args, std::ostream& out,
                      std::ostream& err) {
    if (args.empty()) {
        err << "Error: missing package command\n";
        return 2;
    }
    const std::string& command = args[0];
    const std::vector<std::string> rest(args.begin() + 1, args.end());
    if (command == "install") return commandInstall(rest, out, err);
    if (command == "remove") return commandRemove(rest, out, err);
    if (command == "list") return commandList(rest, out, err);
    if (command == "search") return commandSearch(rest, out, err);
    if (command == "info") return commandInfo(rest, out, err);
    if (command == "update") return commandUpdate(rest, out, err);
    if (command == "pack") return commandPack(rest, out, err);
    if (command == "registry") return commandRegistry(rest, out, err);
    if (command == "mirror") return commandMirror(rest, out, err);
    err << "Error: unknown package command '" << command << "'\n";
    return 2;
}

}  // namespace raha
