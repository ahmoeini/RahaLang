#include "test_util.hpp"

#include "platform.hpp"
#include "stdlib.hpp"

#include <string>

using namespace raha;

namespace {

raha_test::RunOutcome runS(const std::string& source, bool guards = true,
                           bool sysAccess = true) {
    return raha_test::runSource(source, {}, guards, false, false, true, false, sysAccess);
}

}  // namespace

TEST_CASE(stage14_gui_analyzer_validation) {
    auto denied = raha_test::analyzeSource("h = sys_create_window(\"t\", 100, 100)\n");
    CHECK(denied.hasError);
    CHECK_CONTAINS(denied.message, "requires sysAccess = true or --sys-access");

    auto allowed =
        raha_test::analyzeSource("h = sys_create_window(\"t\", 100, 100)\n", false, true);
    CHECK(!allowed.hasError);

    auto wrapper = raha_test::analyzeSource("h = create_window(\"t\", 100, 100)\n");
    CHECK(!wrapper.hasError);

    auto wrongArgs =
        raha_test::analyzeSource("sys_poll_event(1)\n", false, true);
    CHECK(wrongArgs.hasError);
    CHECK_CONTAINS(wrongArgs.message, "built-in sys_poll_event expects 2 arguments");

    auto wrongType = raha_test::analyzeSource(
        "sys_draw_text(1, 0, 0, 42, 12, 0)\n", false, true);
    CHECK(wrongType.hasError);
    CHECK_CONTAINS(wrongType.message, "argument 4 of sys_draw_text must be string");

    auto shouldClose =
        raha_test::riskSource("h = create_window(\"t\", 100, 100)\n"
                              "if window_should_close(h) { print(1) }\n");
    CHECK(!shouldClose.hasError);

    CHECK_CONTAINS(embeddedStdlibSource(), "function create_window");
    CHECK_CONTAINS(embeddedStdlibSource(), "function event_quit");
}

TEST_CASE(stage14_gui_invalid_handles_guarded) {
    const char* sources[] = {
        "poll_event(-1, 0)\n",
        "show_window(5)\n",
        "destroy_window(5)\n",
        "window_should_close(5)\n",
        "event_key(5)\n",
        "event_width(5)\n",
        "begin_frame(5)\n",
        "clear(5, 0)\n",
        "fill_rect(5, 0, 0, 10, 10, 0)\n",
        "draw_text(5, 0, 0, \"hi\", 12, 0)\n",
        "end_frame(5)\n",
    };
    for (const char* source : sources) {
        auto r = runS(source);
        CHECK(r.hasError);
        CHECK_EQ(r.phase, ErrorPhase::Guard);
        CHECK_CONTAINS(r.message, "invalid or unknown window handle");
    }
}

TEST_CASE(stage14_gui_no_guards_sentinels) {
    auto r = runS(
        "print(poll_event(-1, 0))\n"
        "print(window_should_close(-1))\n"
        "print(event_key(-1))\n"
        "print(show_window(-1))\n"
        "print(create_window(\"x\", 0, 100))\n"
        "print(create_window(\"x\", 10001, 100))\n"
        "print(create_window(\"x\", 100, 10001))\n"
        "print(clear(-1, 0))\n"
        "print(fill_rect(-1, 0, 0, 10, 10, 0))\n"
        "print(draw_text(-1, 0, 0, \"hi\", 12, 0))\n",
        false, true);
    CHECK(!r.hasError);
    CHECK_EQ(r.output, "0\nfalse\n-1\n-1\n-1\n-1\n-1\n-1\n-1\n-1\n");
}

TEST_CASE(stage14_gui_platform_invalid_handle) {
    platform::SysResult poll = platform::sysPollEvent(-1, 0);
    CHECK(!poll.ok());
    CHECK(poll.status == platform::SystemStatus::InvalidHandle ||
          poll.status == platform::SystemStatus::Unsupported);

    platform::SysResult destroy = platform::sysDestroyWindow(-1);
    CHECK(!destroy.ok());

    platform::SysResult create = platform::sysCreateWindow("x", 0, 100);
    CHECK(!create.ok());
}
