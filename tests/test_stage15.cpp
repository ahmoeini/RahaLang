#include "test_util.hpp"

#include <fstream>
#include <string>

using namespace raha;

namespace {

void writeTextFile(const std::string& path, const std::string& content) {
    std::ofstream out(path, std::ios::binary);
    out << content;
}

raha_test::RunOutcome runS(const std::string& source, bool guards = true,
                           bool sysAccess = true) {
    return raha_test::runSource(source, {}, guards, false, false, true, false, sysAccess);
}

}  // namespace

TEST_CASE(stage15_file_import_basic) {
    raha_test::TempDirectory dir("stage15_import");
    writeTextFile(dir.file("lib.rh"), "function add_one(int x) {\n    return x + 1\n}\n");
    const std::string mainPath = dir.file("main.rh");
    auto r = raha_test::runSource("import \"lib.rh\"\nprint(add_one(41))\n", {}, true, false,
                                  false, true, false, false, mainPath);
    CHECK(!r.hasError);
    CHECK_EQ(r.output, std::string("42\n"));

    auto analyzed = raha_test::analyzeSource("import \"lib.rh\"\nprint(add_one(1))\n", false,
                                             false, mainPath);
    CHECK(!analyzed.hasError);
}

TEST_CASE(stage15_file_import_nested_and_dedup) {
    raha_test::TempDirectory dir("stage15_nested");
    std::filesystem::create_directories(dir.path / "lib");
    writeTextFile(dir.file("lib/b.rh"), "function value() {\n    return 7\n}\n");
    writeTextFile(dir.file("lib/a.rh"), "import \"b.rh\"\nfunction twice() {\n    return value() * 2\n}\n");
    const std::string mainPath = dir.file("main.rh");
    auto r = raha_test::runSource(
        "import \"lib/a.rh\"\nimport \"lib/a.rh\"\nprint(value())\nprint(twice())\n", {}, true,
        false, false, true, false, false, mainPath);
    CHECK(!r.hasError);
    CHECK_EQ(r.output, std::string("7\n14\n"));
}

TEST_CASE(stage15_file_import_errors) {
    raha_test::TempDirectory dir("stage15_errors");
    writeTextFile(dir.file("a.rh"), "import \"b.rh\"\n");
    writeTextFile(dir.file("b.rh"), "import \"a.rh\"\n");
    const std::string mainPath = dir.file("main.rh");

    auto circular = raha_test::runSource("import \"a.rh\"\n", {}, true, false, false, true,
                                         false, false, mainPath);
    CHECK(circular.hasError);
    CHECK_EQ(circular.phase, ErrorPhase::Syntax);
    CHECK_CONTAINS(circular.message, "circular import");

    auto missing = raha_test::runSource("import \"nope.rh\"\n", {}, true, false, false, true,
                                        false, false, mainPath);
    CHECK(missing.hasError);
    CHECK_EQ(missing.phase, ErrorPhase::Syntax);
    CHECK_CONTAINS(missing.message, "cannot import file");

    writeTextFile(dir.file("grant.rh"), "sysAccess = true\n");
    auto grant = raha_test::runSource("import \"grant.rh\"\n", {}, true, false, false, true,
                                      false, false, mainPath);
    CHECK(grant.hasError);
    CHECK_EQ(grant.phase, ErrorPhase::Syntax);
    CHECK_CONTAINS(grant.message, "sysAccess is only allowed in the main program file");

    writeTextFile(dir.file("syslib.rh"),
                  "function peek_env(string name) {\n    return sys_get_env(name)\n}\n");
    auto sysCall = raha_test::runSource("import \"syslib.rh\"\nprint(peek_env(\"PATH\"))\n", {},
                                        true, false, false, true, false, false, mainPath);
    CHECK(sysCall.hasError);
    CHECK_EQ(sysCall.phase, ErrorPhase::Analyze);
    CHECK_CONTAINS(sysCall.message, "requires sysAccess = true or --sys-access");

    auto nestedImport = raha_test::runSource(
        "function f() {\n    import \"a.rh\"\n}\n", {}, true, false, false, true, false, false,
        mainPath);
    CHECK(nestedImport.hasError);
    CHECK_EQ(nestedImport.phase, ErrorPhase::Analyze);
}

TEST_CASE(stage15_builtin_modules) {
    auto stdOnly = raha_test::runSource("import std\nprint(1)\n");
    CHECK(!stdOnly.hasError);
    CHECK_EQ(stdOnly.output, std::string("1\n"));

    auto guiOnly = raha_test::runSource("import gui\nprint(event_quit())\n");
    CHECK(!guiOnly.hasError);
    CHECK_EQ(guiOnly.output, std::string("1\n"));

    auto unknown = raha_test::runSource("import bogus\n");
    CHECK(unknown.hasError);
    CHECK_EQ(unknown.phase, ErrorPhase::Analyze);
    CHECK_CONTAINS(unknown.message, "unknown built-in module");

    auto net = raha_test::runSource("import net\nprint(net_wait_read())\n");
    CHECK(!net.hasError);
    CHECK_EQ(net.output, std::string("1\n"));

    auto netWithoutImport = raha_test::runSource(
        "print(tcp_connect(\"127.0.0.1\", 1, 0))\n");
    CHECK(netWithoutImport.hasError);
    CHECK_EQ(netWithoutImport.phase, ErrorPhase::Analyze);
    CHECK_CONTAINS(netWithoutImport.message, "not defined");

    CHECK_CONTAINS(embeddedNetModuleSource(), "function tcp_connect");
    CHECK(!embeddedNetModuleHash().empty());

    auto nested = raha_test::runSource("function f() {\n    import gui\n}\n");
    CHECK(nested.hasError);
    CHECK_CONTAINS(nested.message, "import is only allowed at top level");
}

TEST_CASE(stage15_ffi_analyzer_and_guards) {
    auto denied = raha_test::analyzeSource("h = sys_lib_open(\"x\")\n");
    CHECK(denied.hasError);
    CHECK_CONTAINS(denied.message, "requires sysAccess = true or --sys-access");

    auto allowed = raha_test::analyzeSource("h = sys_lib_open(\"x\")\n", false, true);
    CHECK(!allowed.hasError);

    auto wrongArgs = raha_test::analyzeSource("sys_lib_open()\n", false, true);
    CHECK(wrongArgs.hasError);
    CHECK_CONTAINS(wrongArgs.message, "built-in sys_lib_open expects 1 argument");

    auto wrongType = raha_test::analyzeSource("sys_lib_symbol(1, 2)\n", false, true);
    CHECK(wrongType.hasError);
    CHECK_CONTAINS(wrongType.message, "argument 2 of sys_lib_symbol must be string");

    const char* guarded[] = {
        "sys_lib_symbol(5, \"f\")\n",
        "sys_lib_symbol(-1, \"f\")\n",
        "sys_lib_close(5)\n",
        "sys_lib_close(-1)\n",
        "sys_lib_call_int(5)\n",
        "sys_lib_call_int(-1)\n",
    };
    for (const char* source : guarded) {
        auto r = runS(source);
        CHECK(r.hasError);
        CHECK_EQ(r.phase, ErrorPhase::Guard);
        CHECK_CONTAINS(r.message, "invalid or unknown");
    }

    auto sentinel = runS(
        "print(sys_lib_open(\"raha_missing_library_xyz\"))\n"
        "print(sys_lib_symbol(-1, \"f\"))\n"
        "print(sys_lib_close(-1))\n"
        "print(sys_lib_call_int(-1, 1))\n",
        false);
    CHECK(!sentinel.hasError);
    CHECK_EQ(sentinel.output, std::string("-1\n-1\n-1\n-1\n"));
}

TEST_CASE(stage15_ffi_call_int) {
#if defined(_WIN32)
    const char* library = "kernel32.dll";
    const char* symbol = "GetCurrentProcessId";
#elif defined(__APPLE__)
    const char* library = "libSystem.B.dylib";
    const char* symbol = "getpid";
#else
    const char* library = "libc.so.6";
    const char* symbol = "getpid";
#endif
    auto r = runS(std::string("h = sys_lib_open(\"") + library + "\")\n" +
                  "if h < 0 {\n    print(\"open-failed\")\n} else {\n" +
                  "    s = sys_lib_symbol(h, \"" + symbol + "\")\n" +
                  "    if s < 0 {\n        print(\"symbol-failed\")\n    } else {\n" +
                  "        p = sys_lib_call_int(s)\n        if p <= 0 {\n" +
                  "            print(\"call-failed\")\n        } else {\n" +
                  "            print(sys_lib_close(h))\n        }\n    }\n}\n");
    CHECK(!r.hasError);
    CHECK(!r.output.empty());
    CHECK_CONTAINS(r.output, "0\n");
    CHECK(r.output.find("failed") == std::string::npos);
}
