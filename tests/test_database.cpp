#include "test_util.hpp"

#include <string>

using namespace raha;

namespace {

raha_test::RunOutcome runDbBody(const std::string& body, bool sysAccess = false) {
    return raha_test::runSource("import sqlite\nimport mysql\nimport postgres\nimport mongo\n" + body, {},
                                false, false, false, true, false, sysAccess);
}

}  // namespace

TEST_CASE(database_module_gating_and_validation) {
    auto noImport = raha_test::runSource("print(sqlite_version())\n");
    CHECK(noImport.hasError);
    CHECK_EQ(noImport.phase, static_cast<raha::ErrorPhase>(1));

    auto unknown = raha_test::runSource("import bogus_db\n");
    CHECK(unknown.hasError);
    CHECK_CONTAINS(unknown.message, "unknown built-in module");

    auto directSysDenied =
        raha_test::analyzeSource("import sqlite\nw = sys_db_info(\"sqlite\")\n", false, false);
    CHECK(directSysDenied.hasError);
    CHECK_CONTAINS(directSysDenied.message, "requires sysAccess = true or --sys-access");

    auto directSysAllowed =
        raha_test::analyzeSource("import sqlite\nw = sys_db_info(\"sqlite\")\n", false, true);
    CHECK(!directSysAllowed.hasError);

    auto wrongArgs =
        raha_test::analyzeSource("import sqlite\nsys_db_connect(\"sqlite\")\n", false, true);
    CHECK(wrongArgs.hasError);
    CHECK_CONTAINS(wrongArgs.message, "built-in sys_db_connect expects 2 arguments");

    auto wrongType =
        raha_test::analyzeSource("import sqlite\nsys_db_connect(1, 2)\n", false, true);
    CHECK(wrongType.hasError);
    CHECK_CONTAINS(wrongType.message, "must be string");
}

TEST_CASE(database_driver_info) {
    const std::string source =
        "info = sys_db_info(\"sqlite\")\n"
        "p = json_parse(info)\n"
        "print(p[\"available\"] == true, p[\"version\"] != \"\")\n"
        "unknown = sys_db_info(\"bogus\")\n"
        "up = json_parse(unknown)\n"
        "print(up[\"available\"] == false, up[\"error\"] != \"\")\n";
    auto r = runDbBody(source, true);
    CHECK(!r.hasError);
    CHECK_CONTAINS(r.output, "true true");
}

TEST_CASE(database_sqlite_lifecycle_and_queries) {
    const std::string source =
        "cfg = map_new()\n"
        "map_set(cfg, \"path\", \":memory:\")\n"
        "map_set(cfg, \"busy_timeout\", 1000)\n"
        "map_set(cfg, \"foreign_keys\", true)\n"
        "conn = sqlite_connect(cfg)\n"
        "print(conn[\"ok\"] == true, conn[\"driver\"] == \"sqlite\")\n"
        "create = sqlite_exec(conn, \"CREATE TABLE users(id INTEGER PRIMARY KEY, name TEXT, note TEXT)\", [])\n"
        "print(create[\"ok\"] == true, create[\"error\"] == \"\")\n"
        "insert = sqlite_exec(conn, \"INSERT INTO users(name, note) VALUES (?, ?)\", [\"Ali\", sqlite_null()])\n"
        "print(insert[\"ok\"] == true, insert[\"affected_rows\"] == 1, insert[\"last_insert_id\"] == 1)\n"
        "query = sqlite_exec(conn, \"SELECT id, name, note FROM users\", [])\n"
        "print(query[\"ok\"] == true, len(query[\"rows\"]) == 1)\n"
        "print(query[\"rows\"][0][\"id\"] == 1, query[\"rows\"][0][\"name\"] == \"Ali\")\n"
        "print(len(query[\"nulls\"][0]) == 1, query[\"nulls\"][0][0] == \"note\")\n"
        "close = sqlite_close(conn)\n"
        "print(close[\"ok\"] == true, close[\"error\"] == \"\")\n"
        "after = sqlite_close(conn)\n"
        "print(after[\"ok\"] == false, after[\"error\"] != \"\")\n";
    auto r = runDbBody(source, false);
    CHECK(!r.hasError);
    CHECK_EQ(r.output,
             "true true\ntrue true\ntrue true true\ntrue true\ntrue true\ntrue true\n"
             "true true\ntrue true\n");
}

TEST_CASE(database_sqlite_error_handling) {
    const std::string source =
        "cfg = map_new()\n"
        "map_set(cfg, \"path\", \":memory:\")\n"
        "map_set(cfg, \"busy_timeout\", 100)\n"
        "conn = sqlite_connect(cfg)\n"
        "bad = sqlite_exec(conn, \"SELECT * FROM missing_table\", [])\n"
        "print(bad[\"ok\"] == false, bad[\"error\"] != \"\")\n"
        "close = sqlite_close(conn)\n"
        "print(close[\"ok\"] == true)\n";
    auto r = runDbBody(source, false);
    CHECK(!r.hasError);
    CHECK_EQ(r.output, "true true\ntrue\n");
}

TEST_CASE(database_unavailable_drivers_report_structured_errors) {
    // When the native client libraries are not installed, the modules must
    // still run and report a structured error instead of crashing or
    // throwing a guard error.
    const std::string source =
        "mcfg = map_new()\n"
        "map_set(mcfg, \"host\", \"127.0.0.1\")\n"
        "map_set(mcfg, \"port\", 3306)\n"
        "map_set(mcfg, \"user\", \"root\")\n"
        "map_set(mcfg, \"password\", \"\")\n"
        "map_set(mcfg, \"database\", \"test\")\n"
        "map_set(mcfg, \"connect_timeout\", 2)\n"
        "mysql = mysql_connect(mcfg)\n"
        "if mysql[\"ok\"] == false {\n"
        "    print(\"mysql_unavailable\", mysql[\"error\"] != \"\")\n"
        "} else {\n"
        "    print(\"mysql_available\", mysql[\"server\"] != \"\")\n"
        "    mc = mysql_close(mysql)\n"
        "    print(mc[\"ok\"] == true)\n"
        "}\n"
        "pcfg = map_new()\n"
        "map_set(pcfg, \"host\", \"127.0.0.1\")\n"
        "map_set(pcfg, \"port\", 5432)\n"
        "map_set(pcfg, \"user\", \"postgres\")\n"
        "map_set(pcfg, \"password\", \"\")\n"
        "map_set(pcfg, \"database\", \"postgres\")\n"
        "map_set(pcfg, \"connect_timeout\", 2)\n"
        "postgres = postgres_connect(pcfg)\n"
        "if postgres[\"ok\"] == false {\n"
        "    print(\"postgres_unavailable\", postgres[\"error\"] != \"\")\n"
        "} else {\n"
        "    print(\"postgres_available\", postgres[\"database\"] != \"\")\n"
        "    pc = postgres_close(postgres)\n"
        "    print(pc[\"ok\"] == true)\n"
        "}\n"
        "gcfg = map_new()\n"
        "map_set(gcfg, \"uri\", \"mongodb://127.0.0.1:27017/\")\n"
        "map_set(gcfg, \"database\", \"test\")\n"
        "mongo = mongo_connect(gcfg)\n"
        "if mongo[\"ok\"] == false {\n"
        "    print(\"mongo_unavailable\", mongo[\"error\"] != \"\")\n"
        "} else {\n"
        "    print(\"mongo_available\", mongo[\"uri\"] != \"\")\n"
        "    mping = mongo_ping(mongo)\n"
        "    print(mping[\"ok\"] == true)\n"
        "    mcc = mongo_close(mongo)\n"
        "    print(mcc[\"ok\"] == true)\n"
        "}\n";
    auto r = runDbBody(source, false);
    CHECK(!r.hasError);
    CHECK_CONTAINS(r.output, "unavailable");
}

TEST_CASE(database_null_and_type_helpers) {
    const std::string source =
        "n = sqlite_null()\n"
        "print(n[\"$null\"] == true, n[\"null\"] == true)\n"
        "params = [1, 2.5, \"three\", true, sqlite_null()]\n"
        "encoded = json_stringify(params)\n"
        "print(encoded == \"[1,2.5,\\\"three\\\",true,{\\\"$null\\\":true,\\\"null\\\":true}]\")\n";
    auto r = runDbBody(source, false);
    CHECK(!r.hasError);
    CHECK_EQ(r.output, "true true\ntrue\n");
}
