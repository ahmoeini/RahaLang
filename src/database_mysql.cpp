#include "database_backend.hpp"
#include "database_native.hpp"

#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace raha {
namespace database {

namespace {

using MYSQL_PTR = void*;
using MYSQL_RES_PTR = void*;
using MYSQL_ROW_PTR = char**;

// A minimal, ABI-compatible view of the first fields of MYSQL_FIELD.  Only
// `name` and `type` are accessed, which matches the public client layout.
struct MysqlFieldAbi {
    char* name;
    char* org_name;
    char* table;
    char* org_table;
    char* db;
    char* catalog;
    char* def;
    unsigned long length;
    unsigned long max_length;
    unsigned int name_length;
    unsigned int org_name_length;
    unsigned int table_length;
    unsigned int org_table_length;
    unsigned int db_length;
    unsigned int catalog_length;
    unsigned int def_length;
    unsigned int flags;
    unsigned int decimals;
    unsigned int charsetnr;
    int type;
};

struct MysqlFunctions {
    DynamicLibrary library;

    void* (*mysql_init)(void*) = nullptr;
    void* (*mysql_real_connect)(void*, const char*, const char*, const char*,
                                 const char*, unsigned int, const char*,
                                 unsigned long) = nullptr;
    int (*mysql_options)(void*, int, const void*) = nullptr;
    int (*mysql_set_character_set)(void*, const char*) = nullptr;
    int (*mysql_real_query)(void*, const char*, unsigned long) = nullptr;
    void* (*mysql_store_result)(void*) = nullptr;
    unsigned int (*mysql_num_fields)(void*) = nullptr;
    MysqlFieldAbi* (*mysql_fetch_field_direct)(void*, unsigned int) = nullptr;
    char** (*mysql_fetch_row)(void*) = nullptr;
    unsigned long* (*mysql_fetch_lengths)(void*) = nullptr;
    unsigned long long (*mysql_affected_rows)(void*) = nullptr;
    unsigned long long (*mysql_insert_id)(void*) = nullptr;
    unsigned int (*mysql_errno)(void*) = nullptr;
    const char* (*mysql_error)(void*) = nullptr;
    const char* (*mysql_sqlstate)(void*) = nullptr;
    void (*mysql_free_result)(void*) = nullptr;
    void (*mysql_close)(void*) = nullptr;
    const char* (*mysql_get_server_info)(void*) = nullptr;
    unsigned long (*mysql_real_escape_string)(void*, char*, const char*,
                                              unsigned long) = nullptr;

    bool resolve() {
        library.load("RAHA_MYSQL_LIBRARY", {
#if defined(_WIN32)
            "libmysql.dll", "libmysqlclient.dll", "libmariadb.dll",
#else
            "libmysqlclient.so", "libmariadb.so",
#endif
        });
        if (!library.loaded()) return false;
        mysql_init = reinterpret_cast<void* (*)(void*)>(library.symbol("mysql_init"));
        if (mysql_init == nullptr) return false;
        mysql_real_connect =
            reinterpret_cast<void* (*)(void*, const char*, const char*, const char*,
                                       const char*, unsigned int, const char*,
                                       unsigned long)>(
                library.symbol("mysql_real_connect"));
        mysql_options =
            reinterpret_cast<int (*)(void*, int, const void*)>(
                library.symbol("mysql_options"));
        mysql_set_character_set =
            reinterpret_cast<int (*)(void*, const char*)>(
                library.symbol("mysql_set_character_set"));
        mysql_real_query =
            reinterpret_cast<int (*)(void*, const char*, unsigned long)>(
                library.symbol("mysql_real_query"));
        mysql_store_result =
            reinterpret_cast<void* (*)(void*)>(library.symbol("mysql_store_result"));
        mysql_num_fields =
            reinterpret_cast<unsigned int (*)(void*)>(
                library.symbol("mysql_num_fields"));
        mysql_fetch_field_direct =
            reinterpret_cast<MysqlFieldAbi* (*)(void*, unsigned int)>(
                library.symbol("mysql_fetch_field_direct"));
        mysql_fetch_row =
            reinterpret_cast<char** (*)(void*)>(library.symbol("mysql_fetch_row"));
        mysql_fetch_lengths =
            reinterpret_cast<unsigned long* (*)(void*)>(
                library.symbol("mysql_fetch_lengths"));
        mysql_affected_rows =
            reinterpret_cast<unsigned long long (*)(void*)>(
                library.symbol("mysql_affected_rows"));
        mysql_insert_id =
            reinterpret_cast<unsigned long long (*)(void*)>(
                library.symbol("mysql_insert_id"));
        mysql_errno =
            reinterpret_cast<unsigned int (*)(void*)>(library.symbol("mysql_errno"));
        mysql_error =
            reinterpret_cast<const char* (*)(void*)>(library.symbol("mysql_error"));
        mysql_sqlstate =
            reinterpret_cast<const char* (*)(void*)>(
                library.symbol("mysql_sqlstate"));
        mysql_free_result =
            reinterpret_cast<void (*)(void*)>(library.symbol("mysql_free_result"));
        mysql_close =
            reinterpret_cast<void (*)(void*)>(library.symbol("mysql_close"));
        mysql_get_server_info =
            reinterpret_cast<const char* (*)(void*)>(
                library.symbol("mysql_get_server_info"));
        mysql_real_escape_string =
            reinterpret_cast<unsigned long (*)(void*, char*, const char*,
                                               unsigned long)>(
                library.symbol("mysql_real_escape_string"));
        return true;
    }
};

std::string formatMysqlType(int type) {
    switch (type) {
        case 0: return "DECIMAL";
        case 1: return "TINY";
        case 2: return "SHORT";
        case 3: return "LONG";
        case 4: return "FLOAT";
        case 5: return "DOUBLE";
        case 6: return "NULL";
        case 7: return "TIMESTAMP";
        case 8: return "LONGLONG";
        case 9: return "INT24";
        case 10: return "DATE";
        case 11: return "TIME";
        case 12: return "DATETIME";
        case 13: return "YEAR";
        case 14: return "NEWDATE";
        case 15: return "VARCHAR";
        case 16: return "BIT";
        case 17: return "TIMESTAMP2";
        case 18: return "DATETIME2";
        case 19: return "TIME2";
        case 244: return "BOOL";
        case 245: return "JSON";
        case 246: return "NEWDECIMAL";
        case 247: return "ENUM";
        case 248: return "SET";
        case 249: return "TINY_BLOB";
        case 250: return "MEDIUM_BLOB";
        case 251: return "LONG_BLOB";
        case 252: return "BLOB";
        case 253: return "VAR_STRING";
        case 254: return "STRING";
        case 255: return "GEOMETRY";
        default: return "TYPE_" + std::to_string(type);
    }
}

// Walk the SQL string and replace `?` placeholders with literal values,
// respecting quotes so a literal `?` inside a string is not treated as a
// placeholder.  The escaped text is produced by the caller.
std::string renderMysqlSql(const std::string& sql,
                           const std::vector<std::string>& literals) {
    std::string out;
    out.reserve(sql.size() + literals.size() * 8);
    char quoteState = 0;
    bool inEscape = false;
    int placeholder = 0;
    for (std::size_t i = 0; i < sql.size(); ++i) {
        const char c = sql[i];
        if (quoteState != 0) {
            out.push_back(c);
            if (inEscape) {
                inEscape = false;
                continue;
            }
            if (c == '\\' && quoteState == '\'') {
                inEscape = true;
                continue;
            }
            if (c == quoteState) {
                quoteState = 0;
            }
            continue;
        }
        if (c == '\'' || c == '"' || c == '`') {
            quoteState = c;
            out.push_back(c);
            continue;
        }
        if (c == '?' && placeholder < static_cast<int>(literals.size())) {
            out += literals[static_cast<std::size_t>(placeholder)];
            ++placeholder;
            continue;
        }
        out.push_back(c);
    }
    return out;
}

}  // namespace

class MysqlBackend : public DatabaseBackend {
public:
    MysqlBackend() {
        if (!functions_.resolve()) return;
        available_ = true;
    }

    std::string name() const override { return "mysql"; }
    bool available() const override { return available_; }
    std::string version() override {
        return available_ ? "libmysqlclient" : "unavailable";
    }
    std::string unavailableReason() const override {
        if (available_) return {};
        if (!functions_.library.loaded()) {
            std::string reason = "libmysqlclient is not installed or not found";
            if (!functions_.library.error().empty()) {
                reason += " (" + functions_.library.error() + ")";
            }
            reason += " (set RAHA_MYSQL_LIBRARY to a full path to the shared library)";
            return reason;
        }
        return "libmysqlclient was loaded but required symbols are missing";
    }

    ConnectOutcome connect(const Value& config, long long handle) override {
        ConnectOutcome outcome;
        MysqlFunctions& f = functions_;
        if (!available_) {
            outcome.ok = false;
            outcome.responseJson = makeConnectErrorJson("mysql", unavailableReason());
            return outcome;
        }
        void* mysql = f.mysql_init(nullptr);
        if (mysql == nullptr) {
            outcome.ok = false;
            outcome.responseJson = makeConnectErrorJson("mysql", "mysql_init failed");
            return outcome;
        }
        const std::string host = mapString(config, "host", "127.0.0.1");
        const long long port = mapInt(config, "port", 3306);
        const std::string user =
            mapString(config, "user", mapString(config, "username", "root"));
        const std::string password = mapString(config, "password");
        const std::string db = mapString(config, "database", mapString(config, "db", ""));
        const long long connectTimeoutSeconds = mapInt(config, "connect_timeout", 10);
        if (f.mysql_options != nullptr) {
            unsigned int ct = static_cast<unsigned int>(connectTimeoutSeconds);
            f.mysql_options(mysql, 0, &ct);
        }
        void* connected = f.mysql_real_connect(
            mysql, host.c_str(), user.c_str(), password.c_str(), db.c_str(),
            static_cast<unsigned int>(port), nullptr, 0);
        if (connected == nullptr) {
            unsigned int code =
                f.mysql_errno != nullptr ? f.mysql_errno(mysql) : 0;
            std::string message =
                f.mysql_error != nullptr ? f.mysql_error(mysql)
                                          : "mysql_real_connect failed";
            if (message.empty()) message = "mysql_real_connect failed";
            f.mysql_close(mysql);
            outcome.ok = false;
            outcome.responseJson = makeConnectErrorJson("mysql", message,
                                                        static_cast<long long>(code));
            return outcome;
        }
        if (f.mysql_set_character_set != nullptr) {
            f.mysql_set_character_set(mysql, "utf8mb4");
        }
        connections_[handle] = mysql;
        std::string serverInfo = "unknown";
        if (f.mysql_get_server_info != nullptr) {
            serverInfo = f.mysql_get_server_info(mysql);
        }
        outcome.ok = true;
        outcome.responseJson =
            "{\"ok\":true,\"handle\":" + std::to_string(handle) +
            ",\"driver\":\"mysql\",\"error\":\"\",\"code\":0,\"sqlstate\":\"\",\"server\":" +
            jsonQuote(serverInfo) + ",\"host\":" + jsonQuote(host) +
            ",\"port\":" + std::to_string(port) + ",\"database\":" + jsonQuote(db) +
            "}";
        return outcome;
    }

    std::string exec(long long handle, const std::string& sql,
                     const std::string& paramsJson) override {
        auto it = connections_.find(handle);
        if (it == connections_.end()) {
            return makeErrorJson("invalid or closed mysql connection");
        }
        MysqlFunctions& f = functions_;
        void* mysql = it->second;

        std::vector<SqlCell> params;
        std::string parseError;
        if (!parseSqlParams(paramsJson, params, parseError)) {
            return makeErrorJson(parseError);
        }

        int placeholderCount = 0;
        {
            char q = 0;
            bool esc = false;
            for (std::size_t i = 0; i < sql.size(); ++i) {
                const char c = sql[i];
                if (q != 0) {
                    if (esc) {
                        esc = false;
                        continue;
                    }
                    if (c == '\\' && q == '\'') {
                        esc = true;
                        continue;
                    }
                    if (c == q) q = 0;
                    continue;
                }
                if (c == '\'' || c == '"' || c == '`') {
                    q = c;
                    continue;
                }
                if (c == '?') ++placeholderCount;
            }
        }
        if (placeholderCount != static_cast<int>(params.size())) {
            return makeErrorJson("mysql statement has " +
                                 std::to_string(placeholderCount) +
                                 " placeholder(s), but " +
                                 std::to_string(params.size()) +
                                 " parameter(s) provided");
        }

        std::vector<std::string> literals;
        literals.reserve(params.size());
        for (const SqlCell& p : params) {
            switch (p.kind) {
                case SqlCell::Kind::Null:
                    literals.push_back("NULL");
                    break;
                case SqlCell::Kind::Int:
                    literals.push_back(std::to_string(p.intValue));
                    break;
                case SqlCell::Kind::Float:
                    literals.push_back(formatDouble(p.floatValue));
                    break;
                case SqlCell::Kind::String:
                    literals.push_back(quoteSqlText(mysql, p.stringValue));
                    break;
            }
        }
        const std::string finalSql = renderMysqlSql(sql, literals);

        const int rc = f.mysql_real_query(
            mysql, finalSql.c_str(), static_cast<unsigned long>(finalSql.size()));
        if (rc != 0) {
            unsigned int code = f.mysql_errno != nullptr ? f.mysql_errno(mysql) : 0;
            std::string state;
            if (f.mysql_sqlstate != nullptr) {
                state = f.mysql_sqlstate(mysql);
            }
            std::string message =
                f.mysql_error != nullptr ? f.mysql_error(mysql) : "mysql query failed";
            if (message.empty()) message = "mysql query failed";
            SqlResult result;
            result.ok = false;
            result.error = message;
            result.code = static_cast<long long>(code);
            result.sqlstate = state;
            return sqlResultToJson(result);
        }

        void* res = f.mysql_store_result(mysql);
        SqlResult result;
        result.ok = true;
        if (res == nullptr) {
            unsigned int code = f.mysql_errno != nullptr ? f.mysql_errno(mysql) : 0;
            if (code != 0) {
                std::string state;
                if (f.mysql_sqlstate != nullptr) {
                    state = f.mysql_sqlstate(mysql);
                }
                result.ok = false;
                result.error =
                    "mysql query returned no result set but reported an error";
                result.code = static_cast<long long>(code);
                result.sqlstate = state;
            }
            result.affectedRows =
                f.mysql_affected_rows != nullptr
                    ? static_cast<long long>(f.mysql_affected_rows(mysql))
                    : 0;
            result.lastInsertId =
                f.mysql_insert_id != nullptr
                    ? static_cast<long long>(f.mysql_insert_id(mysql))
                    : 0;
            return sqlResultToJson(result);
        }
        const unsigned int fieldCount = f.mysql_num_fields(res);
        for (unsigned int i = 0; i < fieldCount; ++i) {
            MysqlFieldAbi* field = f.mysql_fetch_field_direct != nullptr
                                       ? f.mysql_fetch_field_direct(res, i)
                                       : nullptr;
            if (field == nullptr) {
                result.columns.push_back("column_" + std::to_string(i + 1));
                result.columnTypes.push_back("UNKNOWN");
                continue;
            }
            result.columns.push_back(field->name != nullptr
                                         ? field->name
                                         : ("column_" + std::to_string(i + 1)));
            result.columnTypes.push_back(
                formatMysqlType(static_cast<int>(field->type)));
        }
        char** row = nullptr;
        unsigned long* lengths = nullptr;
        while ((row = f.mysql_fetch_row(res)) != nullptr) {
            lengths = f.mysql_fetch_lengths != nullptr
                          ? f.mysql_fetch_lengths(res)
                          : nullptr;
            std::vector<SqlCell> cells;
            cells.reserve(fieldCount);
            for (unsigned int i = 0; i < fieldCount; ++i) {
                SqlCell cell;
                if (row[i] == nullptr) {
                    cell.kind = SqlCell::Kind::Null;
                } else if (lengths != nullptr) {
                    cell.kind = SqlCell::Kind::String;
                    cell.stringValue.assign(row[i], lengths[i]);
                } else {
                    cell.kind = SqlCell::Kind::String;
                    cell.stringValue = row[i];
                }
                cells.push_back(std::move(cell));
            }
            result.rows.push_back(std::move(cells));
        }
        f.mysql_free_result(res);
        return sqlResultToJson(result);
    }

    std::string close(long long handle) override {
        auto it = connections_.find(handle);
        if (it == connections_.end()) {
            return makeErrorJson("invalid or closed mysql connection");
        }
        MysqlFunctions& f = functions_;
        if (f.mysql_close != nullptr) {
            f.mysql_close(it->second);
        }
        connections_.erase(it);
        return "{\"ok\":true,\"error\":\"\",\"code\":0,\"sqlstate\":\"\"}";
    }

private:
    std::string quoteSqlText(void* mysql, const std::string& value) {
        if (value.empty()) return "''";
        MysqlFunctions& f = functions_;
        std::string escaped;
        if (f.mysql_real_escape_string != nullptr && mysql != nullptr) {
            escaped.reserve(value.size() * 2 + 1);
            escaped.resize(value.size() * 2 + 1, 0);
            unsigned long outLen = f.mysql_real_escape_string(
                mysql, escaped.data(), value.c_str(),
                static_cast<unsigned long>(value.size()));
            escaped.resize(outLen);
            return "'" + escaped + "'";
        }
        escaped.reserve(value.size() * 2);
        for (char ch : value) {
            switch (ch) {
                case '\'': escaped += "\\'"; break;
                case '\\': escaped += "\\\\"; break;
                case '\0': escaped += "\\0"; break;
                case '\n': escaped += "\\n"; break;
                case '\r': escaped += "\\r"; break;
                default: escaped += ch;
            }
        }
        return "'" + escaped + "'";
    }

    MysqlFunctions functions_;
    bool available_ = false;
    std::map<long long, void*> connections_;
};

std::unique_ptr<DatabaseBackend> createMysqlBackend() {
    return std::make_unique<MysqlBackend>();
}

}  // namespace database
}  // namespace raha
