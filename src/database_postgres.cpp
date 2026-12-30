#include "database_backend.hpp"
#include "database_native.hpp"

#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <vector>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace raha {
namespace database {

namespace {

using PGconn = void*;
using PGresult = void*;

struct PostgresFunctions {
    DynamicLibrary library;

    PGconn (*PQconnectdb)(const char*) = nullptr;
    int (*PQstatus)(PGconn) = nullptr;
    const char* (*PQerrorMessage)(PGconn) = nullptr;
    int (*PQsetClientEncoding)(PGconn, const char*) = nullptr;
    long (*PQserverVersion)(PGconn) = nullptr;
    PGresult (*PQexecParams)(PGconn, const char*, int, const unsigned int* paramTypes,
                             const char* const* paramValues, const int* paramLengths,
                             const int* paramFormats, int resultFormat) = nullptr;
    int (*PQresultStatus)(PGresult) = nullptr;
    const char* (*PQresultErrorMessage)(PGresult) = nullptr;
    const char* (*PQresultErrorField)(PGresult, int) = nullptr;
    int (*PQntuples)(PGresult) = nullptr;
    int (*PQnfields)(PGresult) = nullptr;
    const char* (*PQfname)(PGresult, int) = nullptr;
    unsigned int (*PQftype)(PGresult, int) = nullptr;
    const char* (*PQgetvalue)(PGresult, int, int) = nullptr;
    int (*PQgetlength)(PGresult, int, int) = nullptr;
    int (*PQgetisnull)(PGresult, int, int) = nullptr;
    const char* (*PQcmdTuples)(PGresult) = nullptr;
    void (*PQclear)(PGresult) = nullptr;
    void (*PQfinish)(PGconn) = nullptr;

    bool resolve() {
        library.load("RAHA_POSTGRES_LIBRARY", {
#if defined(_WIN32)
            "libpq.dll",
#else
            "libpq.so.5", "libpq.so",
#endif
        });
        if (!library.loaded()) return false;
        PQconnectdb =
            reinterpret_cast<PGconn (*)(const char*)>(library.symbol("PQconnectdb"));
        if (PQconnectdb == nullptr) return false;
        PQstatus =
            reinterpret_cast<int (*)(PGconn)>(library.symbol("PQstatus"));
        PQerrorMessage =
            reinterpret_cast<const char* (*)(PGconn)>(
                library.symbol("PQerrorMessage"));
        PQsetClientEncoding =
            reinterpret_cast<int (*)(PGconn, const char*)>(
                library.symbol("PQsetClientEncoding"));
        PQserverVersion =
            reinterpret_cast<long (*)(PGconn)>(library.symbol("PQserverVersion"));
        PQexecParams =
            reinterpret_cast<PGresult (*)(PGconn, const char*, int,
                                           const unsigned int*,
                                           const char* const*, const int*, const int*,
                                           int)>(library.symbol("PQexecParams"));
        PQresultStatus =
            reinterpret_cast<int (*)(PGresult)>(library.symbol("PQresultStatus"));
        PQresultErrorMessage =
            reinterpret_cast<const char* (*)(PGresult)>(
                library.symbol("PQresultErrorMessage"));
        PQresultErrorField =
            reinterpret_cast<const char* (*)(PGresult, int)>(
                library.symbol("PQresultErrorField"));
        PQntuples =
            reinterpret_cast<int (*)(PGresult)>(library.symbol("PQntuples"));
        PQnfields =
            reinterpret_cast<int (*)(PGresult)>(library.symbol("PQnfields"));
        PQfname =
            reinterpret_cast<const char* (*)(PGresult, int)>(
                library.symbol("PQfname"));
        PQftype =
            reinterpret_cast<unsigned int (*)(PGresult, int)>(
                library.symbol("PQftype"));
        PQgetvalue =
            reinterpret_cast<const char* (*)(PGresult, int, int)>(
                library.symbol("PQgetvalue"));
        PQgetlength =
            reinterpret_cast<int (*)(PGresult, int, int)>(
                library.symbol("PQgetlength"));
        PQgetisnull =
            reinterpret_cast<int (*)(PGresult, int, int)>(
                library.symbol("PQgetisnull"));
        PQcmdTuples =
            reinterpret_cast<const char* (*)(PGresult)>(
                library.symbol("PQcmdTuples"));
        PQclear =
            reinterpret_cast<void (*)(PGresult)>(library.symbol("PQclear"));
        PQfinish =
            reinterpret_cast<void (*)(PGconn)>(library.symbol("PQfinish"));
        return PQresultStatus != nullptr && PQntuples != nullptr &&
               PQnfields != nullptr && PQgetvalue != nullptr && PQclear != nullptr &&
               PQfinish != nullptr;
    }
};

std::string formatPgOid(unsigned int oid) {
    switch (oid) {
        case 16: return "BYTEA";
        case 17: return "CHAR";
        case 18: return "NAME";
        case 19: return "OID";
        case 20: return "INT8";
        case 21: return "INT2";
        case 23: return "INT4";
        case 24: return "REGPROC";
        case 25: return "TEXT";
        case 26: return "OID";
        case 28: return "TID";
        case 29: return "XID";
        case 30: return "CID";
        case 114: return "UNKNOWN";
        case 142: return "XML";
        case 160: return "BIT";
        case 162: return "BOOL";
        case 170: return "DATE";
        case 171: return "TIME";
        case 174: return "DATERANGE";
        case 175: return "TIMESTAMP";
        case 178: return "TIMESTAMPTZ";
        case 180: return "TIMETZ";
        case 186: return "NUMERIC";
        case 188: return "MACADDR8";
        case 189: return "INETSMLL";
        case 190: return "BPCHAR";
        case 192: return "FLOAT8";
        case 194: return "TIMETZ";
        case 199: return "HSTORE";
        case 210: return "TIMESTAMPTZ";
        case 214: return "POINT";
        case 215: return "LSEG";
        case 216: return "PATH";
        case 217: return "BOX";
        case 218: return "POLYGON";
        case 219: return "LINE";
        case 220: return "CIDR";
        case 221: return "FLOAT4";
        case 2950: return "MACADDR";
        case 3203: return "INET";
        case 3220: return "MONEY";
        case 3221: return "LINEP";
        case 326: return "INT4RANGE";
        case 327: return "INT4MULTIRANGE";
        case 3310: return "INT8RANGE";
        case 3311: return "NUMRANGE";
        case 3802: return "TIMESTAMPTZ_RANGE";
        case 1114: return "JSON";
        case 3906: return "UNKNOWN";
        case 3902: return "JSONB";
        default: return "OID_" + std::to_string(oid);
    }
}

std::string parsePgAffected(const std::string& text) {
    // `PQcmdTuples` returns "<command> <affected>".  Extract the affected
    // portion when it looks like an integer.
    const auto space = text.find(' ');
    if (space == std::string::npos) {
        try {
            return std::to_string(std::stoll(text));
        } catch (...) {
            return "0";
        }
    }
    return text.substr(space + 1);
}

std::string escapeConninfoValue(const std::string& value) {
    std::string out;
    out.reserve(value.size() + 2);
    out.push_back('\'');
    for (char c : value) {
        if (c == '\'' || c == '\\') out.push_back('\\');
        out.push_back(c);
    }
    out.push_back('\'');
    return out;
}

}  // namespace

class PostgresBackend : public DatabaseBackend {
public:
    PostgresBackend() {
        if (!functions_.resolve()) return;
        available_ = true;
    }

    std::string name() const override { return "postgres"; }
    bool available() const override { return available_; }
    std::string version() override {
        return available_ ? "libpq" : "unavailable";
    }
    std::string unavailableReason() const override {
        if (available_) return {};
        if (!functions_.library.loaded()) {
            return "libpq is not installed or not found "
                   "(set RAHA_POSTGRES_LIBRARY to a full path to the shared library)";
        }
        return "libpq was loaded but required symbols are missing";
    }

    ConnectOutcome connect(const Value& config, long long handle) override {
        ConnectOutcome outcome;
        PostgresFunctions& f = functions_;
        if (!available_) {
            outcome.ok = false;
            outcome.responseJson = makeConnectErrorJson("postgres", unavailableReason());
            return outcome;
        }
        std::string conninfo;
        bool first = true;
        const std::string host = mapString(config, "host", "127.0.0.1");
        const long long port = mapInt(config, "port", 5432);
        const std::string user =
            mapString(config, "user", mapString(config, "username", "postgres"));
        const std::string password = mapString(config, "password");
        const std::string dbname =
            mapString(config, "database", mapString(config, "dbname", "postgres"));
        const std::string sslmode = mapString(config, "sslmode", "prefer");
        const int connectTimeout = static_cast<int>(mapInt(config, "connect_timeout", 10));
        const std::string applicationName = mapString(config, "application_name", "raha");
        if (mapBool(config, "use_conninfo", false)) {
            conninfo = mapString(config, "conninfo", "");
            if (conninfo.empty()) {
                outcome.ok = false;
                outcome.responseJson =
                    makeConnectErrorJson("postgres", "conninfo is empty");
                return outcome;
            }
        } else {
            auto addPair = [&conninfo, &first](const std::string& key,
                                                const std::string& value) {
                if (!first) conninfo += " ";
                first = false;
                conninfo += key + "=" + escapeConninfoValue(value);
            };
            addPair("host", host);
            addPair("port", std::to_string(port));
            addPair("user", user);
            if (!password.empty()) addPair("password", password);
            addPair("dbname", dbname);
            addPair("sslmode", sslmode);
            addPair("connect_timeout", std::to_string(connectTimeout));
            addPair("application_name", applicationName);
        }
        PGconn conn = f.PQconnectdb(conninfo.c_str());
        if (conn == nullptr) {
            outcome.ok = false;
            outcome.responseJson = makeConnectErrorJson("postgres", "PQconnectdb failed");
            return outcome;
        }
        const int status = f.PQstatus(conn);
        if (status != 0) {
            std::string message = f.PQerrorMessage != nullptr
                                       ? f.PQerrorMessage(conn)
                                       : "connection failed";
            if (message.empty()) message = "connection failed";
            f.PQfinish(conn);
            outcome.ok = false;
            outcome.responseJson = makeConnectErrorJson("postgres", message);
            return outcome;
        }
        if (f.PQsetClientEncoding != nullptr) {
            f.PQsetClientEncoding(conn, "UTF8");
        }
        connections_[handle] = conn;
        long serverVersion =
            f.PQserverVersion != nullptr ? f.PQserverVersion(conn) : 0;
        outcome.ok = true;
        outcome.responseJson =
            "{\"ok\":true,\"handle\":" + std::to_string(handle) +
            ",\"driver\":\"postgres\",\"error\":\"\",\"code\":0,\"sqlstate\":\"\",\"server_version\":" +
            std::to_string(serverVersion) +
            ",\"host\":" + jsonQuote(host) + ",\"port\":" + std::to_string(port) +
            ",\"database\":" + jsonQuote(dbname) + "}";
        return outcome;
    }

    std::string exec(long long handle, const std::string& sql,
                     const std::string& paramsJson) override {
        auto it = connections_.find(handle);
        if (it == connections_.end()) {
            return makeErrorJson("invalid or closed postgres connection");
        }
        PostgresFunctions& f = functions_;
        PGconn conn = it->second;
        if (f.PQexecParams == nullptr) {
            return makeErrorJson("PQexecParams is unavailable in the loaded libpq");
        }
        std::vector<SqlCell> params;
        std::string parseError;
        if (!parseSqlParams(paramsJson, params, parseError)) {
            return makeErrorJson(parseError);
        }
        // `PQexecParams` takes pointers to C strings that must outlive the
        // call.  We own a side buffer of the rendered values and point at it.
        std::vector<std::string> owned;
        owned.reserve(params.size());
        for (const SqlCell& p : params) {
            switch (p.kind) {
                case SqlCell::Kind::Null:
                    owned.push_back("");
                    break;
                case SqlCell::Kind::Int:
                    owned.push_back(std::to_string(p.intValue));
                    break;
                case SqlCell::Kind::Float:
                    owned.push_back(formatDouble(p.floatValue));
                    break;
                case SqlCell::Kind::String:
                    owned.push_back(p.stringValue);
                    break;
            }
        }
        std::vector<const char*> textValues;
        textValues.reserve(params.size());
        for (std::size_t i = 0; i < owned.size(); ++i) {
            textValues.push_back(owned[i].data());
        }
        std::vector<int> lengths(params.size(), 0);
        std::vector<int> formats(params.size(), 0);
        // `PQexecParams` uses `nullptr` for a NULL parameter.
        for (std::size_t i = 0; i < params.size(); ++i) {
            if (params[i].kind == SqlCell::Kind::Null) {
                textValues[i] = nullptr;
            }
        }
        const int nParams = static_cast<int>(params.size());
        PGresult result = f.PQexecParams(conn, sql.c_str(), nParams, nullptr,
                                          textValues.data(), lengths.data(),
                                          formats.data(), 0);
        const int status =
            f.PQresultStatus != nullptr ? f.PQresultStatus(result) : -1;
        if (status == 7) {  // PGRES_FATAL_ERROR
            std::string message = f.PQresultErrorMessage != nullptr
                                       ? f.PQresultErrorMessage(result)
                                       : "query failed";
            std::string sqlstate;
            if (f.PQresultErrorField != nullptr) {
                sqlstate = f.PQresultErrorField(result, 67);  // 'C'
                if (sqlstate.empty()) sqlstate = "UNKNOWN";
            }
            SqlResult out;
            out.ok = false;
            out.error = message;
            out.sqlstate = sqlstate;
            f.PQclear(result);
            return sqlResultToJson(out);
        }
        SqlResult out;
        out.ok = true;
        if (status == 1 || status == 2) {  // COMMAND_OK or TUPLES_OK
            const int rows = f.PQntuples(result);
            const int fields = f.PQnfields(result);
            for (int i = 0; i < fields; ++i) {
                const char* name = f.PQfname(result, i);
                out.columns.push_back(
                    name != nullptr ? name : ("column_" + std::to_string(i + 1)));
                out.columnTypes.push_back(formatPgOid(f.PQftype(result, i)));
            }
            for (int r = 0; r < rows; ++r) {
                std::vector<SqlCell> row;
                row.reserve(static_cast<std::size_t>(fields));
                for (int c = 0; c < fields; ++c) {
                    SqlCell cell;
                    const bool isNull = f.PQgetisnull(result, r, c) != 0;
                    if (isNull) {
                        cell.kind = SqlCell::Kind::Null;
                    } else {
                        const char* value = f.PQgetvalue(result, r, c);
                        const int len = f.PQgetlength(result, r, c);
                        cell.kind = SqlCell::Kind::String;
                        cell.stringValue.assign(
                            value != nullptr ? value : "",
                            len > 0 ? static_cast<std::size_t>(len) : 0);
                    }
                    row.push_back(std::move(cell));
                }
                out.rows.push_back(std::move(row));
            }
            const char* cmd =
                f.PQcmdTuples != nullptr ? f.PQcmdTuples(result) : nullptr;
            if (cmd != nullptr) {
                try {
                    out.affectedRows =
                        std::stoll(parsePgAffected(cmd));
                } catch (...) {
                    out.affectedRows = 0;
                }
            }
        }
        f.PQclear(result);
        return sqlResultToJson(out);
    }

    std::string close(long long handle) override {
        auto it = connections_.find(handle);
        if (it == connections_.end()) {
            return makeErrorJson("invalid or closed postgres connection");
        }
        PostgresFunctions& f = functions_;
        if (f.PQfinish != nullptr) {
            f.PQfinish(it->second);
        }
        connections_.erase(it);
        return "{\"ok\":true,\"error\":\"\",\"code\":0,\"sqlstate\":\"\"}";
    }

private:
    PostgresFunctions functions_;
    bool available_ = false;
    std::map<long long, void*> connections_;
};

std::unique_ptr<DatabaseBackend> createPostgresBackend() {
    return std::make_unique<PostgresBackend>();
}

}  // namespace database
}  // namespace raha
