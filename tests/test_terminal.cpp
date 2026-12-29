#include "test_util.hpp"

#include "platform.hpp"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <string>

using namespace raha;

namespace {

raha_test::RunOutcome runTermBody(const std::string& body, bool guards = true,
                                  bool sysAccess = false) {
    return raha_test::runSource("import term\n" + body, {}, guards, false, false, true,
                                false, sysAccess);
}

std::string readAllText(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream out;
    out << in.rdbuf();
    return out.str();
}

std::string quoteArg(const std::string& value) { return "\"" + value + "\""; }

std::string withoutCarriageReturns(std::string text) {
    text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
    return text;
}

const char* const kKeyHelper =
    "function keys(string raw) {\n"
    "    r = term_extract_keys(raw)\n"
    "    e = r[\"events\"]\n"
    "    out = \"\"\n"
    "    i = 0\n"
    "    while i < len(e) {\n"
    "        ev = e[i]\n"
    "        if i > 0 { out += \",\" }\n"
    "        if ev[\"type\"] == \"key\" {\n"
    "            out += ev[\"name\"]\n"
    "            if len(ev[\"char\"]) > 0 { out += \":\" + ev[\"char\"] }\n"
    "        } else {\n"
    "            out += \"mouse:\" + ev[\"name\"] + \":\" + ev[\"button\"] + \":\" +\n"
    "                   to_string(ev[\"x\"]) + \":\" + to_string(ev[\"y\"])\n"
    "        }\n"
    "        i += 1\n"
    "    }\n"
    "    return out\n"
    "}\n";

}  // namespace

TEST_CASE(terminal_module_gating_and_validation) {
    auto wrapper = runTermBody("print(term_width() >= 0)\nprint(term_height() >= 0)\n");
    CHECK(!wrapper.hasError);
    CHECK(wrapper.output.find("true") != std::string::npos);

    auto denied = raha_test::analyzeSource("import term\nw = sys_term_width()\n");
    CHECK(denied.hasError);
    CHECK_CONTAINS(denied.message, "requires sysAccess = true or --sys-access");

    auto allowed = raha_test::analyzeSource("import term\nw = sys_term_width()\n", false, true);
    CHECK(!allowed.hasError);

    auto noImport = raha_test::runSource("print(term_width())\n");
    CHECK(noImport.hasError);
    CHECK_EQ(noImport.phase, ErrorPhase::Analyze);
    CHECK_CONTAINS(noImport.message, "not defined");

    auto nested = raha_test::runSource("function f() {\n    import term\n}\n");
    CHECK(nested.hasError);
    CHECK_CONTAINS(nested.message, "import is only allowed at top level");

    auto unknown = raha_test::runSource("import bogus\n");
    CHECK(unknown.hasError);
    CHECK_CONTAINS(unknown.message, "unknown built-in module");

    CHECK_CONTAINS(embeddedTermModuleSource(), "function term_extract_keys");
    CHECK_CONTAINS(embeddedTermModuleSource(), "function term_mouse_enable");
    CHECK(!embeddedTermModuleHash().empty());

    auto wrongArgs = raha_test::analyzeSource("import term\nsys_term_read()\n", false, true);
    CHECK(wrongArgs.hasError);
    CHECK_CONTAINS(wrongArgs.message, "built-in sys_term_read expects 1 argument");

    auto wrongCount = raha_test::analyzeSource("import term\nsys_term_width(1)\n", false, true);
    CHECK(wrongCount.hasError);
    CHECK_CONTAINS(wrongCount.message, "built-in sys_term_width expects 0 arguments");

    auto wrongType = raha_test::analyzeSource("import term\nsys_term_write(1)\n", false, true);
    CHECK(wrongType.hasError);
    CHECK_CONTAINS(wrongType.message, "argument 1 of sys_term_write must be string");

    auto wrongTimeout = raha_test::analyzeSource("import term\nsys_term_read(\"x\")\n", false,
                                                 true);
    CHECK(wrongTimeout.hasError);
    CHECK_CONTAINS(wrongTimeout.message, "argument 1 of sys_term_read must be int");

    auto guard = runTermBody("print(sys_term_read(-2))\n", true, true);
    CHECK(guard.hasError);
    CHECK_EQ(guard.phase, ErrorPhase::Guard);
    CHECK_CONTAINS(guard.message, "timeout must be between -1 and 3600000");

    auto sentinel = runTermBody(
        "print(sys_term_read(-2) == \"\")\n"
        "print(sys_term_raw_disable())\n"
        "print(sys_term_restore())\n"
        "print(sys_term_width() >= 0)\n"
        "print(sys_term_height() >= 0)\n",
        false, true);
    CHECK(!sentinel.hasError);
    CHECK_EQ(sentinel.output, std::string("true\n0\n0\ntrue\ntrue\n"));
}

TEST_CASE(terminal_render_helpers) {
    const std::string source =
        "print(term_reset() == \"\\x1b[0m\")\n"
        "print(term_bold() == \"\\x1b[1m\", term_dim() == \"\\x1b[2m\")\n"
        "print(term_italic() == \"\\x1b[3m\", term_underline() == \"\\x1b[4m\", "
        "term_reverse() == \"\\x1b[7m\")\n"
        "print(term_fg(1) == \"\\x1b[31m\", term_fg(9) == \"\\x1b[91m\")\n"
        "print(term_bg(2) == \"\\x1b[42m\", term_bg(14) == \"\\x1b[106m\")\n"
        "print(len(term_fg(20)), len(term_bg(-1)))\n"
        "print(term_fg_rgb(1, 2, 3) == \"\\x1b[38;2;1;2;3m\")\n"
        "print(term_bg_rgb(255, 0, 16) == \"\\x1b[48;2;255;0;16m\")\n"
        "print(len(term_bg_rgb(256, 0, 0)))\n"
        "print(term_clear_screen() == \"\\x1b[2J\", term_clear_line() == \"\\x1b[2K\")\n"
        "print(term_clear_to_end() == \"\\x1b[J\", term_home() == \"\\x1b[H\")\n"
        "print(term_move(0, -3) == \"\\x1b[1;1H\", term_move(4, 7) == \"\\x1b[4;7H\")\n"
        "print(term_up(0) == \"\\x1b[1A\", term_down(3) == \"\\x1b[3B\")\n"
        "print(term_right(2) == \"\\x1b[2C\", term_left(1) == \"\\x1b[1D\")\n"
        "print(term_alt_screen_enter() == \"\\x1b[?1049h\", "
        "term_alt_screen_leave() == \"\\x1b[?1049l\")\n"
        "print(term_cursor_hide() == \"\\x1b[?25l\", term_cursor_show() == \"\\x1b[?25h\")\n"
        "print(term_mouse_enable() == \"\\x1b[?1000h\\x1b[?1006h\")\n"
        "print(term_mouse_disable() == \"\\x1b[?1000l\\x1b[?1006l\")\n"
        "print(term_repeat(\"ab\", 3) == \"ababab\", term_repeat(\"x\", 0) == \"\")\n"
        "print(term_progress(0, 10, 10))\n"
        "print(term_progress(5, 10, 10))\n"
        "print(term_progress(10, 10, 4))\n"
        "print(term_progress(5, 0, 3))\n"
        "print(term_clear_line_text(\"hi\") == \"\\r\\x1b[2Khi\")\n"
        "s = term_size()\n"
        "print(s[\"width\"] >= 1, s[\"height\"] >= 1)\n"
        "r = term_poll_size(s[\"width\"], s[\"height\"])\n"
        "print(map_len(r))\n"
        "r = term_poll_size(0, 0)\n"
        "print(map_len(r), r[\"type\"], r[\"name\"], r[\"width\"] >= 1, r[\"height\"] >= 1)\n"
        "print(term_isatty() == term_isatty())\n"
        "print(term_write(\"\"))\n"
        "print(term_restore(), term_raw_leave())\n";
    auto r = runTermBody(source);
    CHECK(!r.hasError);
    CHECK_EQ(r.output,
             std::string(
                 "true\n"
                 "true true\n"
                 "true true true\n"
                 "true true\n"
                 "true true\n"
                 "0 0\n"
                 "true\n"
                 "true\n"
                 "0\n"
                 "true true\n"
                 "true true\n"
                 "true true\n"
                 "true true\n"
                 "true true\n"
                 "true true\n"
                 "true true\n"
                 "true\n"
                 "true\n"
                 "true true\n"
                 "[----------] 0%\n"
                 "[#####-----] 50%\n"
                 "[####] 100%\n"
                 "[###] 100%\n"
                 "true\n"
                 "true true\n"
                 "0\n"
                 "4 resize resize true true\n"
                 "true\n"
                 "0\n"
                 "true true\n"));
}

TEST_CASE(terminal_key_parser) {
    const std::string source = std::string(kKeyHelper) +
        "print(keys(\"\\x1b[A\\x1b[B\\x1b[C\\x1b[D\\x1b[H\\x1b[F\"))\n"
        "print(keys(\"\\x1b[1;5A\\x1b[1;2C\\x1b[1;3D\\x1b[1;6B\\x1b[1;4F\"))\n"
        "print(keys(\"\\x1b[5~\\x1b[6~\\x1b[2~\\x1b[3~\\x1b[11~\\x1b[24~\\x1b[1;5P\"))\n"
        "print(keys(\"\\x1bOA\\x1bOB\\x1bOC\\x1bOD\\x1bOP\\x1bOQ\\x1b[Z\"))\n"
        "print(keys(\"\\r\\r\\n\\n\\t\\x7f\\x08\"))\n"
        "print(keys(\"\\x01\\x03\\x1a\\x00\\x1c\\x1d\\x1e\\x1f\"))\n"
        "print(keys(\"a\\xC3\\xA9\\xF0\\x9F\\x98\\x80\"))\n"
        "print(keys(\"\\x1ba\\x1b\\xC3\\xA9\"))\n"
        "print(keys(\"\\x1b\"))\n"
        "print(keys(\"\\x1b[?25h\\x1b[999~Z\"))\n"
        "r = term_extract_keys(\"\\x1b[1;5\")\n"
        "print(len(r[\"events\"]), r[\"rest\"] == \"\\x1b[1;5\")\n"
        "r2 = term_extract_keys(r[\"rest\"] + \"A\")\n"
        "print(len(r2[\"events\"]), r2[\"events\"][0][\"name\"], r2[\"rest\"] == \"\")\n"
        "r = term_extract_keys(\"\\x1b\\x1b\")\n"
        "print(len(r[\"events\"]), r[\"events\"][0][\"name\"], r[\"rest\"] == \"\\x1b\")\n"
        "f = term_flush_keys(\"\\x1b\")\n"
        "print(len(f[\"events\"]), f[\"events\"][0][\"name\"], f[\"rest\"] == \"\")\n"
        "r = term_extract_keys(\"\\xC3\")\n"
        "print(len(r[\"events\"]), r[\"rest\"] == \"\\xC3\")\n"
        "f = term_flush_keys(\"\\xC3\")\n"
        "print(len(f[\"events\"]), f[\"events\"][0][\"name\"], "
        "len(f[\"events\"][0][\"char\"]))\n";
    auto r = runTermBody(source);
    CHECK(!r.hasError);
    CHECK_EQ(r.output,
             std::string(
                 "up,down,right,left,home,end\n"
                 "ctrl_up,shift_right,alt_left,ctrl_shift_down,alt_shift_end\n"
                 "page_up,page_down,insert,delete,f1,f12,ctrl_f1\n"
                 "up,down,right,left,f1,f2,shift_tab\n"
                 "enter,enter,enter,tab,backspace,backspace\n"
                 "ctrl_a,ctrl_c,ctrl_z,ctrl_space,ctrl_backslash,ctrl_bracket,ctrl_caret,"
                 "ctrl_underscore\n"
                 "char:a,char:\xC3\xA9,char:\xF0\x9F\x98\x80\n"
                 "alt_a:a,alt_\xC3\xA9:\xC3\xA9\n"
                 "\n"
                 "char:Z\n"
                 "0 true\n"
                 "1 ctrl_up true\n"
                 "1 esc true\n"
                 "1 esc true\n"
                 "0 true\n"
                 "1 char 1\n"));
}

TEST_CASE(terminal_mouse_parser) {
    const std::string source = std::string(kKeyHelper) +
        "print(keys(\"\\x1b[<0;10;20M\\x1b[<0;10;20m\\x1b[<1;2;3M\\x1b[<2;4;5M\"))\n"
        "print(keys(\"\\x1b[<32;5;6M\\x1b[<33;6;7M\\x1b[<34;7;8M\\x1b[<35;8;9M\"))\n"
        "print(keys(\"\\x1b[<64;9;10M\\x1b[<65;10;11M\"))\n"
        "e = term_extract_keys(\"\\x1b[<28;1;1M\")[\"events\"][0]\n"
        "print(e[\"type\"], e[\"name\"], e[\"button\"], e[\"x\"], e[\"y\"])\n"
        "print(e[\"press\"], e[\"shift\"], e[\"alt\"], e[\"ctrl\"])\n"
        "print(term_is_mouse(e), term_is_key(e, \"left\"))\n"
        "bad = term_extract_keys(\"\\x1b[<0;;2M\")\n"
        "print(len(bad[\"events\"]), bad[\"rest\"] == \"\")\n"
        "k = term_extract_keys(\"\\x1b[A\")[\"events\"][0]\n"
        "print(term_is_key(k, \"up\"), term_is_key(k, \"down\"), term_is_mouse(k))\n"
        "u = term_extract_keys(\"\\x1b[<3;1;2M\")[\"events\"][0]\n"
        "print(u[\"name\"], u[\"button\"], u[\"press\"])\n";
    auto r = runTermBody(source);
    CHECK(!r.hasError);
    CHECK_EQ(r.output,
             std::string(
                 "mouse:left:left:10:20,mouse:release:left:10:20,"
                 "mouse:middle:middle:2:3,mouse:right:right:4:5\n"
                 "mouse:left_drag:left:5:6,mouse:middle_drag:middle:6:7,"
                 "mouse:right_drag:right:7:8,mouse:move:none:8:9\n"
                 "mouse:wheel_up:none:9:10,mouse:wheel_down:none:10:11\n"
                 "mouse left left 1 1\n"
                 "true true true true\n"
                 "true false\n"
                 "0 true\n"
                 "true false false\n"
                 "release none true\n"));
}

TEST_CASE(terminal_cli_import_and_analyze) {
    const std::string rahaBin = RAHA_BIN_PATH;
    raha_test::TempDirectory dir("terminal_cli");
    const std::string script = dir.write(
        "term_demo.rh",
        "import term\n"
        "print(term_fg(2) == \"\\x1b[32m\")\n"
        "print(len(term_extract_keys(\"\\x1b[A\")[\"events\"]))\n"
        "print(term_progress(3, 4, 4))\n"
        "print(term_size()[\"width\"] > 0)\n"
        "print(term_restore())\n");

    {
        const std::string log = dir.file("run.log");
        const std::string command = quoteArg(rahaBin) + " " + quoteArg(script) +
                                    " --no-cache > " + quoteArg(log) + " 2>&1";
        platform::SysResult spawned = platform::sysSpawn(command);
        CHECK(spawned.ok());
        if (spawned.ok()) {
            platform::SysResult waited = platform::sysWait(spawned.value);
            CHECK(waited.ok());
            CHECK_EQ(waited.value, 0);
        }
        const std::string text = withoutCarriageReturns(readAllText(log));
        CHECK_CONTAINS(text, "true\n1\n[###-] 75%\ntrue\ntrue\n");
    }

    {
        const std::string log = dir.file("analyze.log");
        const std::string command = quoteArg(rahaBin) + " " + quoteArg(script) +
                                    " --analyze > " + quoteArg(log) + " 2>&1";
        platform::SysResult spawned = platform::sysSpawn(command);
        CHECK(spawned.ok());
        if (spawned.ok()) {
            platform::SysResult waited = platform::sysWait(spawned.value);
            CHECK(waited.ok());
            CHECK_EQ(waited.value, 0);
        }
    }
}
