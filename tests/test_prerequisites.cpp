#include "test_util.hpp"

#include <fstream>
#include <string>

using namespace raha;

namespace {

void writePrereqFile(const std::string& path, const std::string& content) {
    std::ofstream out(path, std::ios::binary);
    out << content;
}

raha_test::RunOutcome runPrereq(const std::string& source,
                                const std::string& sourcePath = {}) {
    return raha_test::runSource(source, {}, true, false, false, true, false, false,
                                sourcePath);
}

}  // namespace

TEST_CASE(prerequisite_first_class_functions) {
    auto basic = runPrereq(
        "function add(a, b) {\n"
        "    return a + b\n"
        "}\n"
        "f := add\n"
        "print(f(2, 3))\n");
    CHECK(!basic.hasError);
    CHECK_EQ(basic.output, std::string("5\n"));

    auto higherOrder = runPrereq(
        "function add(a, b) {\n"
        "    return a + b\n"
        "}\n"
        "function apply(func callback, int x, int y) {\n"
        "    return callback(x, y)\n"
        "}\n"
        "function pick() {\n"
        "    return add\n"
        "}\n"
        "func saved = pick()\n"
        "print(apply(saved, 10, 20))\n"
        "print(saved(4, 6))\n");
    CHECK(!higherOrder.hasError);
    CHECK_EQ(higherOrder.output, std::string("30\n10\n"));

    auto firstClassArray = runPrereq(
        "function inc(x) {\n"
        "    return x + 1\n"
        "}\n"
        "function dec(x) {\n"
        "    return x - 1\n"
        "}\n"
        "ops := [inc, dec]\n"
        "print(ops[0](10))\n"
        "print(ops[1](10))\n");
    CHECK(!firstClassArray.hasError);
    CHECK_EQ(firstClassArray.output, std::string("11\n9\n"));

    auto notCallable = runPrereq("x = 5\nprint(x())\n");
    CHECK(notCallable.hasError);
    CHECK_EQ(notCallable.phase, ErrorPhase::Analyze);
}

TEST_CASE(prerequisite_maps) {
    auto basics = runPrereq(
        "map m = map_new()\n"
        "m[\"name\"] = \"Raha\"\n"
        "m[\"count\"] = 2\n"
        "map_set(m, \"ok\", true)\n"
        "print(m[\"name\"], map_get(m, \"count\"), map_has(m, \"ok\"), map_len(m))\n"
        "print(map_get(m, \"missing\", 99))\n"
        "print(map_keys(m))\n"
        "print(map_delete(m, \"count\"))\n"
        "print(map_remove(m, \"count\"))\n"
        "print(map_len(m))\n");
    CHECK(!basics.hasError);
    CHECK_EQ(basics.output,
             std::string("Raha 2 true 3\n99\n[count, name, ok]\ntrue\nfalse\n2\n"));

    auto nested = runPrereq(
        "m := map_new()\n"
        "m[\"items\"] = [1, 2, 3]\n"
        "m[\"items\"][1] = 20\n"
        "m[\"inner\"] = map_new()\n"
        "m[\"inner\"][\"x\"] = 7\n"
        "m[\"total\"] = 10\n"
        "m[\"total\"] += 5\n"
        "print(m[\"items\"][1], m[\"inner\"][\"x\"], m[\"total\"])\n");
    CHECK(!nested.hasError);
    CHECK_EQ(nested.output, std::string("20 7 15\n"));

    auto missing = runPrereq("m := map_new()\nprint(m[\"nope\"])\n");
    CHECK(missing.hasError);
    CHECK_EQ(missing.phase, ErrorPhase::Runtime);
    CHECK_CONTAINS(missing.message, "map key 'nope' is not defined");

    auto badKey = runPrereq("m := map_new()\nprint(map_get(m, 1))\n");
    CHECK(badKey.hasError);
    CHECK_EQ(badKey.phase, ErrorPhase::Analyze);
    CHECK_CONTAINS(badKey.message, "must be string");

    auto notTruthy = runPrereq("m := map_new()\nif m {\n    print(1)\n}\n");
    CHECK(notTruthy.hasError);
}

TEST_CASE(prerequisite_namespaced_imports) {
    raha_test::TempDirectory dir("prerequisites_namespace");
    writePrereqFile(dir.file("sub.rh"),
                    "function helper() {\n"
                    "    return 5\n"
                    "}\n");
    writePrereqFile(dir.file("math.rh"),
                    "import \"sub.rh\"\n"
                    "import \"sub.rh\" as inner\n"
                    "base := 10\n"
                    "function add(a, b) {\n"
                    "    return a + b + base + helper()\n"
                    "}\n"
                    "function bump(x) {\n"
                    "    return x + 1\n"
                    "}\n"
                    "function via_inner() {\n"
                    "    return inner.helper()\n"
                    "}\n");
    writePrereqFile(dir.file("other.rh"),
                    "function bump(x) {\n"
                    "    return x + 1\n"
                    "}\n");
    const std::string mainPath = dir.file("main.rh");

    auto r = runPrereq(
        "import \"math.rh\" as m\n"
        "import \"other.rh\" as other\n"
        "function bump(x) {\n"
        "    return x + 100\n"
        "}\n"
        "print(m.add(1, 2))\n"
        "print(m.bump(4))\n"
        "print(other.bump(9))\n"
        "print(m.base)\n"
        "print(m.helper())\n"
        "print(m.via_inner())\n"
        "print(m.inner.helper())\n"
        "print(bump(1))\n",
        mainPath);
    CHECK(!r.hasError);
    CHECK_EQ(r.output, std::string("18\n5\n10\n10\n5\n5\n5\n101\n"));

    auto wrongArgCount = raha_test::runSource("import \"math.rh\" as m\nprint(m.add(1))\n", {},
                                              true, false, false, true, false, false,
                                              mainPath);
    CHECK(wrongArgCount.hasError);
    CHECK_EQ(wrongArgCount.phase, ErrorPhase::Analyze);
    CHECK_CONTAINS(wrongArgCount.message, "expects 2 arguments");

    auto unexposed = raha_test::runSource("import \"math.rh\" as m\nprint(add(1, 2))\n", {}, true,
                                          false, false, true, false, false, mainPath);
    CHECK(unexposed.hasError);
    CHECK_EQ(unexposed.phase, ErrorPhase::Analyze);

    auto duplicate = runPrereq(
        "import \"other.rh\" as o\n"
        "import \"other.rh\" as o\n"
        "print(o.bump(1))\n",
        mainPath);
    CHECK(!duplicate.hasError);
    CHECK_EQ(duplicate.output, std::string("2\n"));

    writePrereqFile(dir.file("grant.rh"), "sysAccess = true\n");
    auto grant = raha_test::runSource("import \"grant.rh\" as g\nprint(1)\n", {}, true,
                                      false, false, true, false, false, mainPath);
    CHECK(grant.hasError);
    CHECK_EQ(grant.phase, ErrorPhase::Syntax);
    CHECK_CONTAINS(grant.message, "sysAccess is only allowed in the main program file");
}

TEST_CASE(prerequisite_json_and_string_helpers) {
    auto json = runPrereq(
        "text := \"{\\\"name\\\":\\\"Raha\\\",\\\"nums\\\":[1,2,3],\\\"ok\\\":true,\"\n"
        "text += \"\\\"nested\\\":{\\\"x\\\":2.5},\\\"none\\\":null}\"\n"
        "data := json_parse(text)\n"
        "print(data[\"name\"], data[\"nums\"][1], data[\"ok\"])\n"
        "print(data[\"nested\"][\"x\"], data[\"none\"])\n"
        "print(json_stringify(data))\n"
        "print(json_stringify(map_new()))\n"
        "print(json_parse(\"[1, 2, 3]\")[2])\n");
    CHECK(!json.hasError);
    CHECK_EQ(json.output,
             std::string("Raha 2 true\n2.5 0\n"
                         "{\"name\":\"Raha\",\"nested\":{\"x\":2.5},\"none\":0,"
                         "\"nums\":[1,2,3],\"ok\":true}\n{}\n3\n"));

    auto invalidJson = runPrereq("print(json_parse(\"{bad\"))\n");
    CHECK(invalidJson.hasError);
    CHECK_EQ(invalidJson.phase, ErrorPhase::Runtime);
    CHECK_CONTAINS(invalidJson.message, "json_parse failed");

    auto cannotEncode = runPrereq("function f() {\n    return 1\n}\nprint(json_stringify(f))\n");
    CHECK(cannotEncode.hasError);
    CHECK_EQ(cannotEncode.phase, ErrorPhase::Runtime);
    CHECK_CONTAINS(cannotEncode.message, "json_stringify failed");

    auto strings = runPrereq(
        "print(str_split(\"a,b,c\", \",\"))\n"
        "print(str_join(str_split(\"a,b,c\", \",\"), \"-\"))\n"
        "print(str_trim(\"  hi  \"), \"|\")\n"
        "print(str_contains(\"hello\", \"ell\"), str_starts_with(\"hello\", \"he\"), "
        "str_ends_with(\"hello\", \"lo\"))\n"
        "print(str_index_of(\"hello\", \"l\"), str_index_of(\"hello\", \"z\"))\n"
        "print(str_replace(\"a-b-a\", \"a\", \"x\"))\n"
        "print(str_substr(\"abcdef\", 1, 3))\n"
        "print(str_lower(\"AbC\"), str_upper(\"AbC\"))\n");
    CHECK(!strings.hasError);
    CHECK_EQ(strings.output,
             std::string("[a, b, c]\na-b-c\nhi |\ntrue true true\n2 -1\nx-b-x\nbcd\nabc ABC\n"));

    auto conversions = runPrereq(
        "print(to_int(\"42\") + 1)\n"
        "print(to_float(\"2.5\") * 2)\n"
        "print(to_bool(\"yes\"), to_bool(\"0\"), to_bool(1))\n"
        "print(to_string(12), to_string(true), to_string([1, 2]))\n"
        "print(to_int(3.9), to_float(2))\n");
    CHECK(!conversions.hasError);
    CHECK_EQ(conversions.output,
             std::string("43\n5\ntrue false true\n12 true [1, 2]\n3 2\n"));

    auto badInt = runPrereq("print(to_int(\"abc\"))\n");
    CHECK(badInt.hasError);
    CHECK_EQ(badInt.phase, ErrorPhase::Runtime);
    CHECK_CONTAINS(badInt.message, "invalid integer string");

    auto substrBounds = runPrereq("print(str_substr(\"abc\", 2, 5))\n");
    CHECK(substrBounds.hasError);
    CHECK_EQ(substrBounds.phase, ErrorPhase::Runtime);
    CHECK_CONTAINS(substrBounds.message, "out of bounds");

    auto shadowed = runPrereq(
        "function to_string(x) {\n"
        "    return \"custom\"\n"
        "}\n"
        "print(to_string(1))\n");
    CHECK(!shadowed.hasError);
    CHECK_EQ(shadowed.output, std::string("custom\n"));
}

TEST_CASE(prerequisite_risk_and_analysis_compatibility) {
    raha_test::TempDirectory dir("prerequisites_risk");
    writePrereqFile(dir.file("lib.rh"),
                    "function add(a, b) {\n"
                    "    return a + b\n"
                    "}\n");
    const std::string mainPath = dir.file("main.rh");
    const std::string source =
        "import \"lib.rh\" as lib\n"
        "function apply(func f, int a, int b) {\n"
        "    return f(a, b)\n"
        "}\n"
        "m := map_new()\n"
        "m[\"sum\"] = apply(lib.add, 2, 3)\n"
        "print(json_stringify(m))\n";
    auto analyzed = raha_test::riskSource(source, false, false, mainPath);
    CHECK(!analyzed.hasError);
    auto run = runPrereq(source, mainPath);
    CHECK(!run.hasError);
    CHECK_EQ(run.output, std::string("{\"sum\":5}\n"));
}
