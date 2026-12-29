#include "test_util.hpp"

#include "package_manager.hpp"
#include "platform.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>

using namespace raha;

namespace {

std::string readAllText(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

std::string quoteArg(const std::string& value) { return "\"" + value + "\""; }

int pickFreePort() {
    platform::SysResult listener = platform::sysNetTcpListen("127.0.0.1", 0, 4);
    if (!listener.ok()) return 0;
    platform::SysResult port = platform::sysNetLocalPort(listener.value);
    platform::sysNetClose(listener.value);
    if (!port.ok()) return 0;
    return static_cast<int>(port.value);
}

}  // namespace

TEST_CASE(framework_web_real_http_server) {
    const std::string rahaBin = RAHA_BIN_PATH;
    const std::string serverPath = std::string(RAHA_FRAMEWORKS_DIR) + "/web/tests/http_server.rh";
    const std::string fixtures = std::string(RAHA_FRAMEWORKS_DIR) + "/web/tests/fixtures";
    const int port = pickFreePort();
    CHECK(port > 0);
    if (port <= 0) return;

    raha_test::TempDirectory dir("framework_web_http");
    const std::string log = dir.file("server.log");
    const std::string baseUrl = "http://127.0.0.1:" + std::to_string(port);
    const std::string command =
        quoteArg(rahaBin) + " " + quoteArg(serverPath) + " --no-cache -- " +
        std::to_string(port) + " 3 " + quoteArg(fixtures) + " > " + quoteArg(log) + " 2>&1";
    platform::SysResult spawned = platform::sysSpawn(command);
    CHECK(spawned.ok());

    int status = 0;
    std::string body;
    std::string error;
    bool reached = false;
    for (int attempt = 0; attempt < 80 && !reached; ++attempt) {
        if (httpGet(baseUrl + "/hello?name=Raha", status, body, error) && status == 200) {
            reached = true;
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
    }
    CHECK(reached);
    CHECK_EQ(status, 200);
    CHECK_CONTAINS(body, "\"framework\":\"raha.web\"");
    CHECK_CONTAINS(body, "\"name\":\"Raha\"");

    status = 0;
    body.clear();
    error.clear();
    CHECK(httpGet(baseUrl + "/static/hello.txt", status, body, error));
    CHECK_EQ(status, 200);
    CHECK_CONTAINS(body, "hello from raha.web static files");

    status = 0;
    body.clear();
    error.clear();
    CHECK(httpGet(baseUrl + "/missing", status, body, error));
    CHECK_EQ(status, 404);
    CHECK_CONTAINS(body, "Not Found");

    if (spawned.ok()) {
        platform::SysResult waited = platform::sysWait(spawned.value);
        CHECK(waited.ok());
        CHECK_EQ(waited.value, 0);
    }
    const std::string logText = readAllText(log);
    CHECK(logText.find("error") == std::string::npos);
}

TEST_CASE(framework_cli_separator_arguments) {
    const std::string rahaBin = RAHA_BIN_PATH;
    raha_test::TempDirectory dir("framework_cli_args");
    const std::string script =
        dir.write("args.rh", "print(command_args())\nprint(len(command_args()))\n");

    {
        const std::string log = dir.file("args.log");
        const std::string command = quoteArg(rahaBin) + " " + quoteArg(script) +
                                    " --no-cache -- alpha \"two words\" > " + quoteArg(log) +
                                    " 2>&1";
        platform::SysResult spawned = platform::sysSpawn(command);
        CHECK(spawned.ok());
        if (spawned.ok()) {
            platform::SysResult waited = platform::sysWait(spawned.value);
            CHECK(waited.ok());
            CHECK_EQ(waited.value, 0);
        }
        const std::string text = readAllText(log);
        CHECK_CONTAINS(text, "[alpha, two words]");
        CHECK_CONTAINS(text, "\n2");
    }

    {
        const std::string log = dir.file("analyze_args.log");
        const std::string command = quoteArg(rahaBin) + " " + quoteArg(script) +
                                    " --analyze -- alpha > " + quoteArg(log) + " 2>&1";
        platform::SysResult spawned = platform::sysSpawn(command);
        CHECK(spawned.ok());
        if (spawned.ok()) {
            platform::SysResult waited = platform::sysWait(spawned.value);
            CHECK(waited.ok());
            CHECK_EQ(waited.value, 2);
        }
        CHECK_CONTAINS(readAllText(log), "Usage: raha");
    }
}
