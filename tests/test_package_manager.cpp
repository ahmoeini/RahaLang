#include "test_util.hpp"

#include "cache.hpp"
#include "package_manager.hpp"
#include "platform.hpp"
#include "risk_package.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

using namespace raha;

namespace {

std::string readAll(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

int runPackageCmd(const std::vector<std::string>& args, std::string& outText,
                  std::string& errText) {
    std::ostringstream out;
    std::ostringstream err;
    const int code = runPackageCommand(args, out, err);
    outText = out.str();
    errText = err.str();
    return code;
}

std::string manifestText(const std::string& name, const std::string& version,
                         bool withRisk) {
    std::string text = "[package]\nname = " + name + "\nversion = " + version + "\n";
    if (withRisk) {
        text += "\n[risk]\ndata = risk_data.jsonl\nmodel = risk_model.txt\n";
    }
    return text;
}

std::string riskData(const std::string& name, const std::string& version,
                     const std::string& function) {
    std::ostringstream out;
    for (int i = 0; i < 4; ++i) {
        out << "{\"schema\":1,\"package\":\"" << name << "\",\"version\":\"" << version
            << "\",\"function\":\"" << function
            << "\",\"kind\":\"call\",\"features\":[0,0,0,1,0,0,0,0,0,0,0,0,0,0,0,0],"
               "\"label\":2}\n";
    }
    return out.str();
}

int pickFreePort() {
    platform::SysResult listener = platform::sysNetTcpListen("127.0.0.1", 0, 4);
    if (!listener.ok()) return 0;
    platform::SysResult port = platform::sysNetLocalPort(listener.value);
    platform::sysNetClose(listener.value);
    if (!port.ok()) return 0;
    return static_cast<int>(port.value);
}

std::string quote(const std::string& value) { return "\"" + value + "\""; }

bool waitForHealth(const std::string& baseUrl) {
    for (int i = 0; i < 40; ++i) {
        int status = 0;
        std::string body;
        std::string error;
        if (httpGet(baseUrl + "/health", status, body, error) && status == 200) {
            return body.find("\"ok\"") != std::string::npos;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    return false;
}

struct RawHttpReply {
    int status = 0;
    std::string headers;
    std::string body;
};

std::string lowerAscii(std::string value) {
    for (char& c : value) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return value;
}

std::string trimAscii(const std::string& value) {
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

bool rawHttp(int port, const std::string& method, const std::string& path,
             const std::vector<std::pair<std::string, std::string>>& headers,
             const std::string& body, RawHttpReply& reply) {
    reply = RawHttpReply();
    platform::SysResult connected = platform::sysNetTcpConnect("127.0.0.1", port, 5000);
    if (!connected.ok()) return false;
    const long long handle = connected.value;
    std::ostringstream request;
    request << method << " " << path << " HTTP/1.1\r\n";
    request << "Host: 127.0.0.1:" << port << "\r\n";
    request << "Connection: close\r\n";
    request << "Content-Length: " << body.size() << "\r\n";
    for (const auto& header : headers) {
        request << header.first << ": " << header.second << "\r\n";
    }
    request << "\r\n";
    request.write(body.data(), static_cast<std::streamsize>(body.size()));
    const std::string requestText = request.str();
    platform::SysResult sent = platform::sysNetTcpSend(handle, requestText, 5000);
    if (!sent.ok()) {
        platform::sysNetClose(handle);
        return false;
    }
    std::string response;
    while (response.size() <= 16u * 1024u * 1024u) {
        platform::TextResult chunk = platform::sysNetTcpRecv(handle, 65536, 5000);
        if (!chunk.ok()) {
            if (!response.empty() && chunk.status == platform::SystemStatus::Timeout) break;
            platform::sysNetClose(handle);
            return false;
        }
        if (chunk.value.empty()) break;
        response += chunk.value;
    }
    platform::sysNetClose(handle);
    const std::size_t headerEnd = response.find("\r\n\r\n");
    if (headerEnd == std::string::npos) return false;
    reply.headers = response.substr(0, headerEnd);
    reply.body = response.substr(headerEnd + 4);
    const std::size_t lineEnd = reply.headers.find("\r\n");
    const std::string statusLine =
        reply.headers.substr(0, lineEnd == std::string::npos ? reply.headers.size() : lineEnd);
    const std::size_t space = statusLine.find(' ');
    if (space == std::string::npos) return false;
    try {
        reply.status = std::stoi(statusLine.substr(space + 1));
    } catch (...) {
        return false;
    }
    std::size_t pos = lineEnd == std::string::npos ? reply.headers.size() : lineEnd + 2;
    while (pos < reply.headers.size()) {
        const std::size_t next = reply.headers.find("\r\n", pos);
        const std::string line = reply.headers.substr(
            pos, next == std::string::npos ? std::string::npos : next - pos);
        const std::size_t colon = line.find(':');
        if (colon != std::string::npos &&
            lowerAscii(trimAscii(line.substr(0, colon))) == "content-length") {
            try {
                const std::size_t length =
                    static_cast<std::size_t>(std::stoull(trimAscii(line.substr(colon + 1))));
                if (reply.body.size() >= length) reply.body.resize(length);
            } catch (...) {
            }
        }
        if (next == std::string::npos) break;
        pos = next + 2;
    }
    return true;
}

std::string sessionCookie(const RawHttpReply& reply) {
    const std::string lower = lowerAscii(reply.headers);
    const std::string marker = "set-cookie: raha_session=";
    const std::size_t start = lower.find(marker);
    if (start == std::string::npos) return "";
    const std::size_t valueStart = start + marker.size();
    std::size_t valueEnd = reply.headers.find(';', valueStart);
    if (valueEnd == std::string::npos) valueEnd = reply.headers.size();
    return "raha_session=" + reply.headers.substr(valueStart, valueEnd - valueStart);
}

struct EnvGuard {
    std::vector<std::pair<std::string, std::string>> saved;
    std::vector<bool> hadValue;

    void set(const std::string& name, const std::string& value) {
        const char* previous = std::getenv(name.c_str());
        saved.emplace_back(name, previous == nullptr ? std::string() : std::string(previous));
        hadValue.push_back(previous != nullptr);
        platform::sysSetEnv(name, value);
    }

    ~EnvGuard() {
        for (std::size_t i = 0; i < saved.size(); ++i) {
            platform::sysSetEnv(saved[i].first, hadValue[i] ? saved[i].second : std::string());
        }
    }
};

}  // namespace

TEST_CASE(package_archive_roundtrip_and_determinism) {
    raha_test::TempDirectory dir("pkg_archive");
    const std::filesystem::path pkg = dir.path / "demo";
    std::filesystem::create_directories(pkg / "src");
    dir.write("demo/raha.risk", manifestText("demo", "1.0.0", false));
    dir.write("demo/demo.rh", "function hello() { return 1 }\n");
    dir.write("demo/src/extra.txt", "extra payload\n");

    const std::string first = dir.file("first.rpkg");
    const std::string second = dir.file("second.rpkg");
    std::string error;
    std::string shaFirst;
    std::string shaSecond;
    long long sizeFirst = 0;
    long long sizeSecond = 0;
    CHECK(packPackageDirectory(pkg.string(), first, shaFirst, sizeFirst, error));
    CHECK(error.empty());
    CHECK(packPackageDirectory(pkg.string(), second, shaSecond, sizeSecond, error));
    CHECK_EQ(shaFirst, shaSecond);
    CHECK_EQ(sizeFirst, sizeSecond);
    CHECK_EQ(readAll(first), readAll(second));
    CHECK_EQ(shaFirst, sha256Hex(readAll(first)));

    const std::string extracted = dir.file("extracted");
    CHECK(extractPackageArchiveFile(first, extracted, error));
    CHECK_EQ(readAll(extracted + "/demo.rh"), std::string("function hello() { return 1 }\n"));
    CHECK_EQ(readAll(extracted + "/src/extra.txt"), std::string("extra payload\n"));

    // Tampered payload is rejected before any file is written.
    std::string archive = readAll(first);
    const std::size_t marker = archive.find("\ndata\n");
    CHECK(marker != std::string::npos);
    archive[marker + 6] = archive[marker + 6] == 'X' ? 'Y' : 'X';
    const std::string tamperedDir = dir.file("tampered");
    CHECK(!extractPackageArchive(archive, tamperedDir, error));
    CHECK(error.find("hash mismatch") != std::string::npos);
    CHECK(!std::filesystem::exists(std::filesystem::path(tamperedDir) / "demo.rh"));

    // Unsafe path traversal entries are rejected by the archive parser.
    const std::string payload = "A";
    const std::string malicious = "RAHA-PKG 1\nfiles 1\n" + sha256Hex(payload) +
                                  " 1 ../evil.txt\ndata\n" + payload;
    const std::string maliciousDir = dir.file("malicious");
    CHECK(!extractPackageArchive(malicious, maliciousDir, error));
    CHECK(error.find("unsafe") != std::string::npos);
    CHECK(!std::filesystem::exists(dir.path / "evil.txt"));
}

TEST_CASE(package_registry_build_and_parse) {
    raha_test::TempDirectory dir("pkg_registry");
    const std::filesystem::path packagesRoot = dir.path / "packages";
    std::filesystem::create_directories(packagesRoot / "demo" / "1.0.0");
    std::filesystem::create_directories(packagesRoot / "demo" / "1.2.0");
    dir.write("packages/demo/1.0.0/raha.risk", manifestText("demo", "1.0.0", false));
    dir.write("packages/demo/1.0.0/demo.rh", "function a() { return 1 }\n");
    dir.write("packages/demo/1.2.0/raha.risk", manifestText("demo", "1.2.0", true));
    dir.write("packages/demo/1.2.0/demo.rh", "function a() { return 2 }\n");
    dir.write("packages/demo/1.2.0/risk_data.jsonl", riskData("demo", "1.2.0", "a"));

    const std::string registryDir = dir.file("registry");
    std::vector<PackageRegistryEntry> entries;
    std::string error;
    CHECK(buildPackageRegistry(packagesRoot.string(), registryDir, "Test Registry", entries,
                               error));
    CHECK_EQ(entries.size(), static_cast<std::size_t>(2));
    CHECK_EQ(entries[0].version, std::string("1.0.0"));
    CHECK_EQ(entries[1].version, std::string("1.2.0"));
    CHECK(entries[1].hasRiskData);
    CHECK(entries[1].hasRiskModel);
    CHECK(std::filesystem::exists(std::filesystem::path(registryDir) / entries[1].rpkg));

    const std::string indexText = readAll(registryDir + "/api/v1/index.json");
    PackageRegistryIndex parsed;
    CHECK(parsePackageRegistryIndex(indexText, parsed, error));
    CHECK_EQ(parsed.name, std::string("Test Registry"));
    CHECK_EQ(parsed.packages.size(), static_cast<std::size_t>(2));
    CHECK_EQ(parsed.packages[1].sha256, entries[1].sha256);
    CHECK(std::filesystem::exists(registryDir + "/api/v1/packages/demo.json"));

    PackageRegistryIndex bad;
    CHECK(!parsePackageRegistryIndex("{\"schema\":99,\"packages\":[]}", bad, error));
    CHECK(!parsePackageRegistryIndex("not json", bad, error));
}

TEST_CASE(package_auto_train_on_install_helper) {
    raha_test::TempDirectory dir("pkg_auto_train");
    const std::filesystem::path pkg = dir.path / "demo";
    std::filesystem::create_directories(pkg);
    dir.write("demo/raha.risk", manifestText("demo", "0.1.0", true));
    dir.write("demo/demo.rh", "function a() { return 1 }\n");
    dir.write("demo/risk_data.jsonl", riskData("demo", "0.1.0", "a"));

    std::string message;
    std::string error;
    CHECK(autoTrainRiskPackage(pkg.string(), message, error));
    CHECK(error.empty());
    CHECK_CONTAINS(message, "Trained risk model for demo 0.1.0");
    CHECK(std::filesystem::exists(pkg / "risk_model.txt"));

    RiskPackageInfo info;
    CHECK(loadRiskPackageInfo(pkg.string(), info, error));
    CHECK(info.modelValid);
    CHECK(info.weights.functionBiases.find("a") != info.weights.functionBiases.end());

    // Data-only packages are inert and not trained by install.
    const std::filesystem::path dataOnly = dir.path / "dataonly";
    std::filesystem::create_directories(dataOnly);
    dir.write("dataonly/raha.risk",
              "[package]\nname = dataonly\nversion = 0.1.0\n[risk]\ndata = risk_data.jsonl\n");
    dir.write("dataonly/dataonly.rh", "function b() { return 1 }\n");
    dir.write("dataonly/risk_data.jsonl", riskData("dataonly", "0.1.0", "b"));
    message.clear();
    CHECK(autoTrainRiskPackage(dataOnly.string(), message, error));
    CHECK(message.empty());
    CHECK(!std::filesystem::exists(dataOnly / "risk_model.txt"));

    // Invalid data reports an error and leaves the package without trust.
    const std::filesystem::path broken = dir.path / "broken";
    std::filesystem::create_directories(broken);
    dir.write("broken/raha.risk", manifestText("broken", "0.1.0", true));
    dir.write("broken/broken.rh", "function c() { return 1 }\n");
    dir.write("broken/risk_data.jsonl", "{\"schema\":1}\n");
    CHECK(!autoTrainRiskPackage(broken.string(), message, error));
    CHECK(!error.empty());
    CHECK(!std::filesystem::exists(broken / "risk_model.txt"));
}

TEST_CASE(package_mirror_config_commands) {
    raha_test::TempDirectory dir("pkg_mirrors");
    std::string out;
    std::string err;
    CHECK_EQ(runPackageCmd({"mirror", "list", "--project", dir.path.string()}, out, err), 0);
    CHECK_CONTAINS(out, "No mirrors");

    CHECK_EQ(runPackageCmd({"mirror", "add", "http://127.0.0.1:8787", "--name", "local",
                            "--project", dir.path.string()},
                           out, err),
             0);
    CHECK_CONTAINS(out, "Added mirror local");
    CHECK_EQ(runPackageCmd({"mirror", "add", "https://example.invalid", "--project",
                            dir.path.string()},
                           out, err),
             2);
    CHECK_EQ(runPackageCmd({"mirror", "list", "--project", dir.path.string()}, out, err), 0);
    CHECK_CONTAINS(out, "local http://127.0.0.1:8787");

    CHECK_EQ(runPackageCmd({"mirror", "remove", "local", "--project", dir.path.string()}, out,
                           err),
             0);
    CHECK_EQ(runPackageCmd({"mirror", "list", "--project", dir.path.string()}, out, err), 0);
    CHECK_CONTAINS(out, "No mirrors");
    CHECK_EQ(runPackageCmd({"mirror", "remove", "missing", "--project", dir.path.string()}, out,
                           err),
             1);
}

TEST_CASE(package_registry_web_ui_and_mysql_publishing) {
    raha_test::TempDirectory dir("pkg_web_mysql");
    const std::string serverPath = RAHA_SERVER_PATH;
    const std::string rahaBin = RAHA_BIN_PATH;
    const int port = pickFreePort();
    CHECK(port > 0);
    if (port <= 0) return;
    // Build a small seed registry (one existing package).
    const std::filesystem::path seedRoot = dir.path / "seed_packages";
    std::filesystem::create_directories(seedRoot / "seed");
    dir.write("seed_packages/seed/raha.risk", manifestText("seed", "0.1.0", false));
    dir.write("seed_packages/seed/seed.rh", "function seed() {\n    return 1\n}\n");
    const std::string registryDir = dir.file("registry");
    std::vector<PackageRegistryEntry> entries;
    std::string error;
    CHECK(buildPackageRegistry(seedRoot.string(), registryDir, "Web Test Registry", entries,
                               error));

    // Build a unique package archive for upload.
    const std::string suffix = std::to_string(
        std::chrono::steady_clock::now().time_since_epoch().count() % 1000000000LL);
    const std::string packageName = "webtest" + suffix;
    const std::string alice = "alice_" + suffix;
    const std::string bob = "bob_" + suffix;
    const std::filesystem::path uploadPkg = dir.path / "upload_packages" / packageName;
    std::filesystem::create_directories(uploadPkg);
    dir.write("upload_packages/" + packageName + "/raha.risk",
              manifestText(packageName, "1.0.0", false));
    dir.write("upload_packages/" + packageName + "/main.rh",
              "function main() {\n    return 1\n}\n");
    const std::string archivePath = dir.file(packageName + ".rpkg");
    std::string archiveSha;
    long long archiveSize = 0;
    CHECK(packPackageDirectory(uploadPkg.string(), archivePath, archiveSha, archiveSize, error));
    const std::string archive = readAll(archivePath);

    const std::string log = dir.file("server_web.log");
    EnvGuard env;
    env.set("RAHA_PM_HOST", "127.0.0.1");
    env.set("RAHA_PM_PORT", std::to_string(port));
    env.set("RAHA_PM_REGISTRY", registryDir);
    env.set("RAHA_PM_WEBROOT", "");
    env.set("RAHA_PM_UI_DIR", (std::filesystem::path(serverPath).parent_path() / "web").string());
    env.set("RAHA_PM_DB_NAME", "raha_pm_test_suite");
    env.set("RAHA_PM_MAX_REQUESTS", "16");
    const std::string command =
        quote(rahaBin) + " " + quote(serverPath) + " --no-cache > " + quote(log) + " 2>&1";
    platform::SysResult spawned = platform::sysSpawn(command);
    CHECK(spawned.ok());

    RawHttpReply reply;
    bool up = false;
    for (int attempt = 0; attempt < 80 && !up; ++attempt) {
        if (rawHttp(port, "GET", "/api/v1/status", {}, "", reply) && reply.status == 200) {
            up = true;
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    CHECK(up);
    if (!up) return;
    const bool mysqlAvailable = reply.body.find("\"mysql_available\":true") != std::string::npos;
    if (!mysqlAvailable) {
        // Without a local MySQL server the registry stays read-only and still
        // serves health checks and the UI. Consume the remaining request budget
        // so the child exits cleanly.
        for (int i = 0; i < 15; ++i) {
            RawHttpReply dummy;
            CHECK(rawHttp(port, "GET", "/health", {}, "", dummy));
            CHECK_EQ(dummy.status, 200);
        }
        if (spawned.ok()) CHECK_EQ(platform::sysWait(spawned.value).value, 0);
        return;
    }

    // 2) The bundled English web UI and its assets are served at `/`.
    CHECK(rawHttp(port, "GET", "/", {}, "", reply));
    CHECK_EQ(reply.status, 200);
    CHECK_CONTAINS(reply.body, "Raha Package Registry");
    CHECK(rawHttp(port, "GET", "/app.js", {}, "", reply));
    CHECK_EQ(reply.status, 200);
    CHECK_CONTAINS(reply.body, "/api/v1/packages");

    // Register a publisher and read the session back.
    const std::vector<std::pair<std::string, std::string>> formHeaders = {
        {"Content-Type", "application/x-www-form-urlencoded"}};
    CHECK(rawHttp(port, "POST", "/api/v1/auth/register", formHeaders,
                  "username=" + alice + "&password=secret123", reply));
    CHECK_EQ(reply.status, 201);
    const std::string aliceCookie = sessionCookie(reply);
    CHECK(!aliceCookie.empty());
    CHECK(rawHttp(port, "GET", "/api/v1/auth/me", {{"Cookie", aliceCookie}}, "", reply));
    CHECK_EQ(reply.status, 200);
    CHECK_CONTAINS(reply.body, "\"authenticated\":true");
    CHECK_CONTAINS(reply.body, alice);

    CHECK(rawHttp(port, "GET", "/api/v1/index.json", {}, "", reply));
    CHECK_EQ(reply.status, 200);
    CHECK_CONTAINS(reply.body, "\"seed\"");

    // Upload the .rpkg archive as the signed-in user.
    CHECK(rawHttp(port, "POST", "/api/v1/packages",
                  {{"Content-Type", "application/octet-stream"}, {"Cookie", aliceCookie}},
                  archive, reply));
    CHECK_EQ(reply.status, 201);
    CHECK_CONTAINS(reply.body, packageName);
    CHECK_CONTAINS(reply.body, archiveSha);

    // The uploaded archive is immediately downloadable.
    const std::string rel = "/packages/" + packageName + "/1.0.0/" + packageName +
                            "-1.0.0.rpkg";
    CHECK(rawHttp(port, "GET", rel, {}, "", reply));
    CHECK_EQ(reply.status, 200);
    CHECK_EQ(reply.body, archive);

    // A second user cannot delete the first user's package version.
    CHECK(rawHttp(port, "POST", "/api/v1/auth/register", formHeaders,
                  "username=" + bob + "&password=secret456", reply));
    CHECK_EQ(reply.status, 201);
    const std::string bobCookie = sessionCookie(reply);
    CHECK(!bobCookie.empty());
    CHECK(rawHttp(port, "DELETE", "/api/v1/packages/" + packageName + "/1.0.0",
                  {{"Cookie", bobCookie}}, "", reply));
    CHECK_EQ(reply.status, 403);

    // The owner can delete it; index, package document and archive disappear.
    CHECK(rawHttp(port, "DELETE", "/api/v1/packages/" + packageName + "/1.0.0",
                  {{"Cookie", aliceCookie}}, "", reply));
    CHECK_EQ(reply.status, 200);
    CHECK(rawHttp(port, "GET", "/api/v1/packages/" + packageName + ".json", {}, "", reply));
    CHECK_EQ(reply.status, 404);
    CHECK(rawHttp(port, "GET", rel, {}, "", reply));
    CHECK_EQ(reply.status, 404);
    CHECK(rawHttp(port, "GET", "/api/v1/ownership", {}, "", reply));
    CHECK_EQ(reply.status, 200);
    CHECK(reply.body.find(packageName) == std::string::npos);

    // Logout clears the server-side session.
    CHECK(rawHttp(port, "POST", "/api/v1/auth/logout", {{"Cookie", aliceCookie}}, "", reply));
    CHECK_EQ(reply.status, 200);
    CHECK(rawHttp(port, "GET", "/api/v1/auth/me", {{"Cookie", aliceCookie}}, "", reply));
    CHECK_EQ(reply.status, 200);
    CHECK_CONTAINS(reply.body, "\"authenticated\":false");

    if (spawned.ok()) CHECK_EQ(platform::sysWait(spawned.value).value, 0);
}

TEST_CASE(package_install_and_mirror_against_raha_server) {
    raha_test::TempDirectory dir("pkg_server_integration");
    const std::filesystem::path packagesRoot = dir.path / "source_packages";
    std::filesystem::create_directories(packagesRoot / "demo");
    dir.write("source_packages/demo/raha.risk", manifestText("demo", "0.1.0", true));
    dir.write("source_packages/demo/demo.rh",
              "function add(int a, int b) {\n    return a + b\n}\n");
    dir.write("source_packages/demo/risk_data.jsonl", riskData("demo", "0.1.0", "add"));

    const std::string registryDir = dir.file("registry");
    std::vector<PackageRegistryEntry> entries;
    std::string error;
    CHECK(buildPackageRegistry(packagesRoot.string(), registryDir, "Integration Registry", entries,
                               error));
    CHECK_EQ(entries.size(), static_cast<std::size_t>(1));

    const std::string serverPath = RAHA_SERVER_PATH;
    const std::string rahaBin = RAHA_BIN_PATH;
    const int port = pickFreePort();
    CHECK(port > 0);
    if (port <= 0) return;
    const std::string baseUrl = "http://127.0.0.1:" + std::to_string(port);

    // 1) Health check (1 request) + install (index + archive = 2 requests).
    {
        const std::string log = dir.file("server_install.log");
        EnvGuard env;
        env.set("RAHA_PM_HOST", "127.0.0.1");
        env.set("RAHA_PM_PORT", std::to_string(port));
        env.set("RAHA_PM_REGISTRY", registryDir);
        env.set("RAHA_PM_WEBROOT", "");
        env.set("RAHA_PM_MAX_REQUESTS", "3");
        const std::string command =
            quote(rahaBin) + " " + quote(serverPath) + " > " + quote(log) + " 2>&1";
        platform::SysResult spawned = platform::sysSpawn(command);
        CHECK(spawned.ok());
        CHECK(waitForHealth(baseUrl));

        const std::string projectDir = dir.file("project");
        std::filesystem::create_directories(projectDir);
        std::string out;
        std::string err;
        const int installCode =
            runPackageCmd({"install", "demo", "--registry", baseUrl, "--project", projectDir}, out,
                          err);
        CHECK_EQ(installCode, 0);
        CHECK_CONTAINS(out, "Installed demo 0.1.0");
        CHECK_CONTAINS(out, "Trained risk model for demo 0.1.0");
        CHECK(err.empty());
        CHECK(std::filesystem::exists(std::filesystem::path(projectDir) / "raha_packages" /
                                      "demo" / "risk_model.txt"));
        CHECK(std::filesystem::exists(std::filesystem::path(projectDir) / "raha.lock"));
        CHECK(readAll(projectDir + "/raha.lock").find("package demo 0.1.0 ") !=
              std::string::npos);

        if (spawned.ok()) CHECK_EQ(platform::sysWait(spawned.value).value, 0);
        CHECK(readAll(log).find("GET /health") != std::string::npos);
        CHECK(readAll(log).find("GET /packages/demo/0.1.0/demo-0.1.0.rpkg") !=
              std::string::npos);
    }

    // 2) Mirror sync (index + archive = 2 requests).
    const std::string mirrorDir = dir.file("mirror");
    {
        const std::string log = dir.file("server_sync.log");
        EnvGuard env;
        env.set("RAHA_PM_HOST", "127.0.0.1");
        env.set("RAHA_PM_PORT", std::to_string(port));
        env.set("RAHA_PM_REGISTRY", registryDir);
        env.set("RAHA_PM_WEBROOT", "");
        env.set("RAHA_PM_MAX_REQUESTS", "2");
        const std::string command =
            quote(rahaBin) + " " + quote(serverPath) + " > " + quote(log) + " 2>&1";
        platform::SysResult spawned = platform::sysSpawn(command);
        CHECK(spawned.ok());
        std::string out;
        std::string err;
        int syncCode = 1;
        for (int attempt = 0; attempt < 40 && syncCode != 0; ++attempt) {
            out.clear();
            err.clear();
            syncCode =
                runPackageCmd({"mirror", "sync", baseUrl, "--out", mirrorDir}, out, err);
            if (syncCode != 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        }
        CHECK_EQ(syncCode, 0);
        CHECK_CONTAINS(out, "Synced 1 package(s)");
        CHECK(std::filesystem::exists(std::filesystem::path(mirrorDir) / "api/v1/index.json"));
        CHECK(std::filesystem::exists(std::filesystem::path(mirrorDir) /
                                      "packages/demo/0.1.0/demo-0.1.0.rpkg"));
        if (spawned.ok()) CHECK_EQ(platform::sysWait(spawned.value).value, 0);
    }

    // 3) Serve the mirror directory itself and install from it (2 requests).
    {
        const std::string log = dir.file("server_mirror.log");
        EnvGuard env;
        env.set("RAHA_PM_HOST", "127.0.0.1");
        env.set("RAHA_PM_PORT", std::to_string(port));
        env.set("RAHA_PM_REGISTRY", mirrorDir);
        env.set("RAHA_PM_WEBROOT", "");
        env.set("RAHA_PM_MAX_REQUESTS", "2");
        const std::string command =
            quote(rahaBin) + " " + quote(serverPath) + " > " + quote(log) + " 2>&1";
        platform::SysResult spawned = platform::sysSpawn(command);
        CHECK(spawned.ok());
        const std::string projectDir = dir.file("project_from_mirror");
        std::filesystem::create_directories(projectDir);
        // Wait until the mirror server has bound the port by retrying install.
        std::string out;
        std::string err;
        int installCode = 1;
        for (int attempt = 0; attempt < 40 && installCode != 0; ++attempt) {
            out.clear();
            err.clear();
            installCode = runPackageCmd(
                {"install", "demo@0.1.0", "--registry", baseUrl, "--project", projectDir}, out,
                err);
            if (installCode != 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        }
        CHECK_EQ(installCode, 0);
        CHECK(std::filesystem::exists(std::filesystem::path(projectDir) / "raha_packages" /
                                      "demo" / "risk_model.txt"));
        // Remove command cleans both lock entry and files.
        CHECK_EQ(runPackageCmd({"remove", "demo", "--project", projectDir}, out, err), 0);
        CHECK(!std::filesystem::exists(std::filesystem::path(projectDir) / "raha_packages" /
                                       "demo"));
        CHECK_EQ(runPackageCmd({"list", "--project", projectDir}, out, err), 0);
        CHECK_CONTAINS(out, "No packages installed");
        if (spawned.ok()) CHECK_EQ(platform::sysWait(spawned.value).value, 0);
    }
}
