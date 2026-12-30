#include "database_backend.hpp"

#include "sqlite3.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace raha {
namespace database {

namespace {

struct SqliteConnection {
    sqlite3* db = nullptr;
};

class SqliteBackend : public DatabaseBackend {
public:
    std::string name() const override { return "sqlite"; }
    bool available() const override { return true; }
    std::string version() override { return sqlite3_libversion(); }
    std::string unavailableReason() const override { return {}; }

    ConnectOutcome connect(const Value& config, long long handle) override {
        ConnectOutcome outcome;
        const std::string path = mapString(config, "path",
                                           mapString(config, "database", ":memory:"));
        const int flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX;
        sqlite3* db = nullptr;
        int rc = sqlite3_open_v2(path.c_str(), &db, flags, nullptr);
        if (rc != SQLITE_OK) {
            std::string message = db != nullptr ? sqlite3_errmsg(db) : "failed to open SQLite database";
            if (db != nullptr) sqlite3_close(db);
            outcome.ok = false;
            outcome.responseJson = makeConnectErrorJson("sqlite", message, rc);
            return outcome;
        }
        sqlite3_busy_timeout(db, static_cast<int>(mapInt(config, "busy_timeout", 5000)));
        bool foreignKeys = mapBool(config, "foreign_keys", true);
        if (foreignKeys) {
            sqlite3_exec(db, "PRAGMA foreign_keys = ON", nullptr, nullptr, nullptr);
        }
        auto connection = std::make_unique<SqliteConnection>();
        connection->db = db;
        connections_[handle] = std::move(connection);
        outcome.ok = true;
        outcome.responseJson =
            "{\"ok\":true,\"handle\":" + std::to_string(handle) +
            ",\"driver\":\"sqlite\",\"error\":\"\",\"code\":0,\"sqlstate\":\"\"}";
        return outcome;
    }

    std::string exec(long long handle, const std::string& sql,
                     const std::string& paramsJson) override {
        auto it = connections_.find(handle);
        if (it == connections_.end()) {
            return makeErrorJson("invalid or closed sqlite connection");
        }
        sqlite3* db = it->second->db;
        std::vector<SqlCell> params;
        std::string parseError;
        if (!parseSqlParams(paramsJson, params, parseError)) {
            return makeErrorJson(parseError);
        }
        sqlite3_stmt* stmt = nullptr;
        int rc = sqlite3_prepare_v2(db, sql.c_str(), static_cast<int>(sql.size()), &stmt, nullptr);
        if (rc != SQLITE_OK) {
            SqlResult result;
            result.ok = false;
            result.error = sqlite3_errmsg(db);
            result.code = rc;
            return sqlResultToJson(result);
        }
        auto finalize = [&]() {
            if (stmt != nullptr) sqlite3_finalize(stmt);
        };
        const int expected = sqlite3_bind_parameter_count(stmt);
        if (expected != static_cast<int>(params.size())) {
            finalize();
            return makeErrorJson("sqlite statement expects " + std::to_string(expected) +
                                 " parameter(s), but got " + std::to_string(params.size()));
        }
        for (int i = 0; i < expected; ++i) {
            const SqlCell& param = params[static_cast<std::size_t>(i)];
            const int index = i + 1;
            switch (param.kind) {
                case SqlCell::Kind::Null:
                    rc = sqlite3_bind_null(stmt, index);
                    break;
                case SqlCell::Kind::Int:
                    rc = sqlite3_bind_int64(stmt, index, param.intValue);
                    break;
                case SqlCell::Kind::Float:
                    rc = sqlite3_bind_double(stmt, index, param.floatValue);
                    break;
                case SqlCell::Kind::String:
                    rc = sqlite3_bind_text(stmt, index, param.stringValue.data(),
                                           static_cast<int>(param.stringValue.size()),
                                           SQLITE_TRANSIENT);
                    break;
            }
            if (rc != SQLITE_OK) {
                std::string message = sqlite3_errmsg(db);
                finalize();
                return makeErrorJson(message, rc);
            }
        }

        SqlResult result;
        result.ok = true;
        const int columnCount = sqlite3_column_count(stmt);
        for (int i = 0; i < columnCount; ++i) {
            const char* name = sqlite3_column_name(stmt, i);
            result.columns.push_back(name != nullptr ? name : ("column_" + std::to_string(i + 1)));
            const char* decl = sqlite3_column_decltype(stmt, i);
            result.columnTypes.push_back(decl != nullptr ? decl : "");
        }
        while ((rc = sqlite3_step(stmt)) == SQLITE_ROW) {
            std::vector<SqlCell> row;
            row.reserve(static_cast<std::size_t>(columnCount));
            for (int i = 0; i < columnCount; ++i) {
                SqlCell cell;
                const int type = sqlite3_column_type(stmt, i);
                if (type == SQLITE_NULL) {
                    cell.kind = SqlCell::Kind::Null;
                    if (result.columnTypes[static_cast<std::size_t>(i)].empty()) {
                        result.columnTypes[static_cast<std::size_t>(i)] = "NULL";
                    }
                } else if (type == SQLITE_INTEGER) {
                    cell.kind = SqlCell::Kind::Int;
                    cell.intValue = sqlite3_column_int64(stmt, i);
                    if (result.columnTypes[static_cast<std::size_t>(i)].empty()) {
                        result.columnTypes[static_cast<std::size_t>(i)] = "INTEGER";
                    }
                } else if (type == SQLITE_FLOAT) {
                    cell.kind = SqlCell::Kind::Float;
                    cell.floatValue = sqlite3_column_double(stmt, i);
                    if (result.columnTypes[static_cast<std::size_t>(i)].empty()) {
                        result.columnTypes[static_cast<std::size_t>(i)] = "REAL";
                    }
                } else if (type == SQLITE_BLOB) {
                    cell.kind = SqlCell::Kind::String;
                    const void* data = sqlite3_column_blob(stmt, i);
                    const int bytes = sqlite3_column_bytes(stmt, i);
                    if (data != nullptr && bytes > 0) {
                        cell.stringValue.assign(static_cast<const char*>(data),
                                                static_cast<std::size_t>(bytes));
                    }
                    if (result.columnTypes[static_cast<std::size_t>(i)].empty()) {
                        result.columnTypes[static_cast<std::size_t>(i)] = "BLOB";
                    }
                } else {
                    cell.kind = SqlCell::Kind::String;
                    const unsigned char* data = sqlite3_column_text(stmt, i);
                    const int bytes = sqlite3_column_bytes(stmt, i);
                    if (data != nullptr && bytes > 0) {
                        cell.stringValue.assign(reinterpret_cast<const char*>(data),
                                                static_cast<std::size_t>(bytes));
                    }
                    if (result.columnTypes[static_cast<std::size_t>(i)].empty()) {
                        result.columnTypes[static_cast<std::size_t>(i)] = "TEXT";
                    }
                }
                row.push_back(std::move(cell));
            }
            result.rows.push_back(std::move(row));
        }
        if (rc != SQLITE_DONE) {
            result.ok = false;
            result.error = sqlite3_errmsg(db);
            result.code = rc;
            result.rows.clear();
            finalize();
            return sqlResultToJson(result);
        }
        finalize();
        if (columnCount == 0) {
            result.affectedRows = sqlite3_changes64(db);
            result.lastInsertId = sqlite3_last_insert_rowid(db);
        }
        return sqlResultToJson(result);
    }

    std::string close(long long handle) override {
        auto it = connections_.find(handle);
        if (it == connections_.end()) {
            return makeErrorJson("invalid or closed sqlite connection");
        }
        int rc = sqlite3_close(it->second->db);
        if (rc != SQLITE_OK) {
            return makeErrorJson("failed to close sqlite connection (busy statements?)", rc);
        }
        connections_.erase(it);
        return "{\"ok\":true,\"error\":\"\",\"code\":0,\"sqlstate\":\"\"}";
    }

private:
    std::map<long long, std::unique_ptr<SqliteConnection>> connections_;
};

}  // namespace

std::unique_ptr<DatabaseBackend> createSqliteBackend() {
    return std::make_unique<SqliteBackend>();
}

}  // namespace database
}  // namespace raha
