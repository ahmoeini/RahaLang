#include "test_util.hpp"

#include <string>

using namespace raha;

namespace {

raha_test::RunOutcome runNet(const std::string& body, bool guards = true,
                             bool sysAccess = false) {
    return raha_test::runSource("import net\n" + body, {}, guards, false, false, true, false,
                                sysAccess);
}

}  // namespace

TEST_CASE(stage16_net_module_gating_and_validation) {
    auto denied = raha_test::analyzeSource("import net\nh = sys_net_tcp_listen(\"127.0.0.1\", 0, 4)\n");
    CHECK(denied.hasError);
    CHECK_CONTAINS(denied.message, "requires sysAccess = true or --sys-access");

    auto allowed = raha_test::analyzeSource(
        "import net\nh = sys_net_tcp_listen(\"127.0.0.1\", 0, 4)\n", false, true);
    CHECK(!allowed.hasError);

    auto wrapper = raha_test::analyzeSource(
        "import net\nh = tcp_listen(\"127.0.0.1\", 0, 4)\nprint(h)\n");
    CHECK(!wrapper.hasError);

    auto wrongArgs = raha_test::analyzeSource("import net\nsys_net_tcp_connect(\"a\", 1)\n",
                                              false, true);
    CHECK(wrongArgs.hasError);
    CHECK_CONTAINS(wrongArgs.message, "built-in sys_net_tcp_connect expects 3 arguments");

    auto wrongType = raha_test::analyzeSource(
        "import net\nsys_net_tcp_connect(1, \"x\", 0)\n", false, true);
    CHECK(wrongType.hasError);
    CHECK_CONTAINS(wrongType.message, "argument 1 of sys_net_tcp_connect must be string");

    auto recvOk = raha_test::analyzeSource(
        "import net\nimport gui\nprint(len(tcp_recv(1, 10, 0)))\n");
    CHECK(!recvOk.hasError);

    auto recvType = raha_test::analyzeSource(
        "import net\nprint(sys_net_tcp_recv(1, \"x\", 0))\n", false, true);
    CHECK(recvType.hasError);
    CHECK_CONTAINS(recvType.message, "argument 2 of sys_net_tcp_recv must be int");

    // Without sysAccess, the raw builtin is rejected, but the import itself is valid.
    auto importOnly = raha_test::runSource("import net\nprint(1)\n");
    CHECK(!importOnly.hasError);
    CHECK_EQ(importOnly.output, std::string("1\n"));
}

TEST_CASE(stage16_invalid_handles_guarded) {
    const char* sources[] = {
        "tcp_accept(5, 0)\n",
        "tcp_send(5, \"x\", 0)\n",
        "tcp_recv(5, 16, 0)\n",
        "tcp_shutdown(5)\n",
        "net_wait(5, 0, 1)\n",
        "udp_send(5, \"127.0.0.1\", 9, \"x\")\n",
        "udp_recv(5, 16, 0)\n",
        "net_local_port(5)\n",
        "net_close(5)\n",
        "net_last_peer_ip(5)\n",
        "net_last_peer_port(5)\n",
        "tcp_accept(-1, 0)\n",
    };
    for (const char* source : sources) {
        auto r = runNet(source);
        CHECK(r.hasError);
        CHECK_EQ(r.phase, ErrorPhase::Guard);
        CHECK_CONTAINS(r.message, "invalid or unknown socket handle");
    }

    auto badHost = runNet("print(tcp_connect(\"\", 80, 0))\n");
    CHECK(badHost.hasError);
    CHECK_EQ(badHost.phase, ErrorPhase::Guard);
    CHECK_CONTAINS(badHost.message, "invalid host");

    auto badPort = runNet("print(tcp_connect(\"127.0.0.1\", 0, 0))\n");
    CHECK(badPort.hasError);
    CHECK_EQ(badPort.phase, ErrorPhase::Guard);
    CHECK_CONTAINS(badPort.message, "port must be between 1 and 65535");

    auto badTimeout = runNet("print(tcp_connect(\"127.0.0.1\", 80, -2))\n");
    CHECK(badTimeout.hasError);
    CHECK_EQ(badTimeout.phase, ErrorPhase::Guard);
    CHECK_CONTAINS(badTimeout.message, "timeout must be between -1 and 3600000");

    auto badBytes = runNet("h = tcp_listen(\"127.0.0.1\", 0, 4)\nprint(tcp_recv(h, 0, 0))\n");
    CHECK(badBytes.hasError);
    CHECK_EQ(badBytes.phase, ErrorPhase::Guard);
    CHECK_CONTAINS(badBytes.message, "byte count must be between");

    auto badBacklog = runNet("print(tcp_listen(\"127.0.0.1\", 0, 0))\n");
    CHECK(badBacklog.hasError);
    CHECK_EQ(badBacklog.phase, ErrorPhase::Guard);
    CHECK_CONTAINS(badBacklog.message, "backlog must be between 1 and 1000");

    auto badMode = runNet("h = tcp_listen(\"127.0.0.1\", 0, 4)\nprint(net_wait(h, 0, 9))\n");
    CHECK(badMode.hasError);
    CHECK_EQ(badMode.phase, ErrorPhase::Guard);
    CHECK_CONTAINS(badMode.message, "wait mode must be");
}

TEST_CASE(stage16_no_guards_sentinels) {
    auto r = runNet(
        "print(tcp_accept(5, 0))\n"
        "print(tcp_send(5, \"x\", 0))\n"
        "print(len(tcp_recv(5, 16, 0)))\n"
        "print(tcp_shutdown(5))\n"
        "print(net_wait(5, 0, 1))\n"
        "print(udp_send(5, \"127.0.0.1\", 9, \"x\"))\n"
        "print(len(udp_recv(5, 16, 0)))\n"
        "print(net_local_port(5))\n"
        "print(net_close(5))\n"
        "print(len(net_last_peer_ip(5)))\n"
        "print(net_last_peer_port(5))\n"
        "print(tcp_connect(\"127.0.0.1\", 0, 0))\n"
        "print(tcp_listen(\"127.0.0.1\", -1, 4))\n"
        "print(len(net_resolve(\"\")))\n"
        "h = udp_bind(\"127.0.0.1\", 0)\n"
        "print(udp_recv(h, 16, 0) == \"\")\n"
        "print(net_close(h))\n",
        false);
    CHECK(!r.hasError);
    CHECK_EQ(r.output,
             std::string("-1\n-1\n0\n-1\n-1\n-1\n0\n-1\n-1\n0\n-1\n-1\n-1\n0\ntrue\n0\n"));
}

TEST_CASE(stage16_tcp_loopback_roundtrip) {
    auto r = runNet(
        "server = tcp_listen(\"127.0.0.1\", 0, 4)\n"
        "if server < 0 {\n"
        "    print(\"listen-failed\")\n"
        "} else {\n"
        "    port = net_local_port(server)\n"
        "    if port <= 0 {\n"
        "        print(\"port-failed\")\n"
        "    } else {\n"
        "        client = tcp_connect(\"127.0.0.1\", port, 2000)\n"
        "        accepted = tcp_accept(server, 2000)\n"
        "        if client < 0 or accepted < 0 {\n"
        "            print(\"connect-failed\")\n"
        "        } else {\n"
        "            sent = tcp_send(client, \"hello-tcp\", 2000)\n"
        "            got = tcp_recv(accepted, 64, 2000)\n"
        "            print(sent)\n"
        "            print(got)\n"
        "            tcp_send(accepted, \"ok\", 2000)\n"
        "            print(tcp_recv(client, 64, 2000))\n"
        "            print(net_wait(accepted, 0, net_wait_read()))\n"
        "            tcp_shutdown(client)\n"
        "            print(tcp_recv(accepted, 64, 2000) == \"\")\n"
        "            print(net_close(client))\n"
        "            print(net_close(accepted))\n"
        "        }\n"
        "        print(net_close(server))\n"
        "    }\n"
        "}\n");
    CHECK(!r.hasError);
    CHECK(r.output.find("failed") == std::string::npos);
    CHECK_EQ(r.output, std::string("9\nhello-tcp\nok\n0\ntrue\n0\n0\n0\n"));
}

TEST_CASE(stage16_tcp_binary_and_accept_timeout) {
    auto r = runNet(
        "server = tcp_listen(\"127.0.0.1\", 0, 4)\n"
        "port = net_local_port(server)\n"
        "print(tcp_accept(server, 0))\n"
        "client = tcp_connect(\"127.0.0.1\", port, 2000)\n"
        "accepted = tcp_accept(server, 2000)\n"
        "data = \"A\\x00B\\xffC\"\n"
        "print(tcp_send(client, data, 2000))\n"
        "got = tcp_recv(accepted, 64, 2000)\n"
        "print(len(got))\n"
        "print(got == data)\n"
        "print(net_close(client))\n"
        "print(net_close(accepted))\n"
        "print(net_close(server))\n");
    CHECK(!r.hasError);
    CHECK_EQ(r.output, std::string("-1\n5\n5\ntrue\n0\n0\n0\n"));
}

TEST_CASE(stage16_udp_loopback_roundtrip) {
    auto r = runNet(
        "receiver = udp_bind(\"127.0.0.1\", 0)\n"
        "sender = udp_bind(\"127.0.0.1\", 0)\n"
        "if receiver < 0 or sender < 0 {\n"
        "    print(\"bind-failed\")\n"
        "} else {\n"
        "    port = net_local_port(receiver)\n"
        "    print(udp_send(sender, \"127.0.0.1\", port, \"ping\\x00udp\"))\n"
        "    got = udp_recv(receiver, 64, 2000)\n"
        "    print(len(got))\n"
        "    print(got == \"ping\\x00udp\")\n"
        "    print(net_last_peer_ip(receiver))\n"
        "    print(net_last_peer_port(receiver) == net_local_port(sender))\n"
        "    print(udp_recv(receiver, 64, 0) == \"\")\n"
        "    print(net_close(sender))\n"
        "    print(net_close(receiver))\n"
        "}\n");
    CHECK(!r.hasError);
    CHECK(r.output.find("failed") == std::string::npos);
    CHECK_EQ(r.output, std::string("8\n8\ntrue\n127.0.0.1\ntrue\ntrue\n0\n0\n"));
}

TEST_CASE(stage16_resolve_and_connection_refused) {
    auto resolved = runNet("print(net_resolve(\"127.0.0.1\"))\n");
    CHECK(!resolved.hasError);
    CHECK_EQ(resolved.output, std::string("127.0.0.1\n"));

    auto missing = runNet("print(len(net_resolve(\"raha.invalid.hostname.example\")))\n");
    CHECK(!missing.hasError);
    CHECK_EQ(missing.output, std::string("0\n"));

    // Port 9 on loopback is normally closed; a refused connection returns -1
    // rather than a guard failure.
    auto refused = runNet(
        "server = tcp_listen(\"127.0.0.1\", 0, 4)\n"
        "port = net_local_port(server)\n"
        "net_close(server)\n"
        "print(tcp_connect(\"127.0.0.1\", port, 1000))\n");
    CHECK(!refused.hasError);
    CHECK_EQ(refused.output, std::string("-1\n"));
}

TEST_CASE(stage16_net_cleanup_on_exit) {
    auto r = runNet(
        "a = tcp_listen(\"127.0.0.1\", 0, 4)\n"
        "b = udp_bind(\"127.0.0.1\", 0)\n"
        "print(a >= 0 and b >= 0)\n");
    CHECK(!r.hasError);
    CHECK_EQ(r.output, std::string("true\n"));
}
