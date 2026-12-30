#include "database_common.hpp"

#include "json_utils.hpp"

#include <charconv>
#include <cmath>
#include <string>

namespace raha {
namespace database {

std::string jsonEscape(const std::string& text) {
    std::string out;
    out.reserve(text.size() + 8);
    static const char* hex = "0123456789abcdef";
    for (unsigned char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    out += "\\u00";
                    out.push_back(hex[(c >> 4) & 0x0f]);
                    out.push_back(hex[c & 0x0f]);
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    return out;
}

std::string jsonQuote(const std::string& text) {
    return "\"" + jsonEscape(text) + "\"";
}

std::string formatDouble(double value) {
    if (!std::isfinite(value)) return "null";
    char buf[64];
    auto res = std::to_chars(buf, buf + sizeof(buf), value);
    if (res.ec != std::errc()) return "0";
    return std::string(buf, static_cast<std::size_t>(res.ptr - buf));
}

std::string makeErrorJson(const std::string& error, long long code,
                          const std::string& sqlstate) {
    return "{\"ok\":false,\"error\":" + jsonQuote(error) +
           ",\"code\":" + std::to_string(code) +
           ",\"sqlstate\":" + jsonQuote(sqlstate) +
           ",\"columns\":[],\"column_types\":[],\"rows\":[],\"nulls\":[],"
           "\"affected_rows\":0,\"last_insert_id\":0}";
}

std::string makeConnectErrorJson(const std::string& driver, const std::string& error,
                                 long long code, const std::string& sqlstate) {
    return "{\"ok\":false,\"handle\":-1,\"driver\":" + jsonQuote(driver) +
           ",\"error\":" + jsonQuote(error) +
           ",\"code\":" + std::to_string(code) +
           ",\"sqlstate\":" + jsonQuote(sqlstate) + "}";
}

namespace {

std::string cellToJson(const SqlCell& cell) {
    switch (cell.kind) {
        case SqlCell::Kind::Null: return "0";
        case SqlCell::Kind::Int: return std::to_string(cell.intValue);
        case SqlCell::Kind::Float: return formatDouble(cell.floatValue);
        case SqlCell::Kind::String: return jsonQuote(cell.stringValue);
    }
    return "0";
}

}  // namespace

std::string sqlResultToJson(const SqlResult& result) {
    if (!result.ok) {
        return makeErrorJson(result.error, result.code, result.sqlstate);
    }
    std::string out = "{\"ok\":true,\"error\":\"\",\"code\":0,\"sqlstate\":\"\"";
    out += ",\"columns\":[";
    for (std::size_t i = 0; i < result.columns.size(); ++i) {
        if (i) out += ",";
        out += jsonQuote(result.columns[i]);
    }
    out += "],\"column_types\":[";
    for (std::size_t i = 0; i < result.columnTypes.size(); ++i) {
        if (i) out += ",";
        out += jsonQuote(result.columnTypes[i]);
    }
    out += "],\"rows\":[";
    for (std::size_t r = 0; r < result.rows.size(); ++r) {
        if (r) out += ",";
        out += "{";
        for (std::size_t c = 0; c < result.rows[r].size(); ++c) {
            if (c) out += ",";
            const std::string& name =
                c < result.columns.size() ? result.columns[c] : ("column_" + std::to_string(c + 1));
            out += jsonQuote(name) + ":" + cellToJson(result.rows[r][c]);
        }
        out += "}";
    }
    out += "],\"nulls\":[";
    for (std::size_t r = 0; r < result.rows.size(); ++r) {
        if (r) out += ",";
        out += "[";
        bool first = true;
        for (std::size_t c = 0; c < result.rows[r].size(); ++c) {
            if (result.rows[r][c].kind != SqlCell::Kind::Null) continue;
            if (!first) out += ",";
            first = false;
            const std::string& name =
                c < result.columns.size() ? result.columns[c] : ("column_" + std::to_string(c + 1));
            out += jsonQuote(name);
        }
        out += "]";
    }
    out += "],\"affected_rows\":" + std::to_string(result.affectedRows);
    out += ",\"last_insert_id\":" + std::to_string(result.lastInsertId);
    out += "}";
    return out;
}

std::string makeCommandOkJson(const std::string& resultJson) {
    return "{\"ok\":true,\"error\":\"\",\"code\":0,\"result\":" + resultJson + "}";
}

std::string makeCommandErrorJson(const std::string& error, long long code,
                                 const std::string& extraJson) {
    std::string out = "{\"ok\":false,\"error\":" + jsonQuote(error) +
                      ",\"code\":" + std::to_string(code);
    if (!extraJson.empty()) out += "," + extraJson;
    out += "}";
    return out;
}

bool parseJsonObject(const std::string& text, Value& out, std::string& error) {
    if (!jsonParseValue(text, out, error)) return false;
    if (!out.isMap()) {
        error = "expected a JSON object";
        return false;
    }
    return true;
}

const Value* mapValue(const Value& object, const std::string& key) {
    if (!object.isMap()) return nullptr;
    const auto& entries = object.asMap()->entries;
    auto it = entries.find(key);
    if (it == entries.end()) return nullptr;
    return &it->second;
}

std::string mapString(const Value& object, const std::string& key,
                      const std::string& fallback) {
    const Value* value = mapValue(object, key);
    if (value == nullptr) return fallback;
    if (value->isString()) return value->asString();
    if (value->isInt()) return std::to_string(value->asInt());
    if (value->isUInt()) return std::to_string(value->asUInt());
    if (value->isFloat()) return formatDouble(value->asFloat());
    if (value->isBool()) return value->asBool() ? "true" : "false";
    return fallback;
}

long long mapInt(const Value& object, const std::string& key, long long fallback) {
    const Value* value = mapValue(object, key);
    if (value == nullptr) return fallback;
    if (value->isInt()) return value->asInt();
    if (value->isUInt()) return static_cast<long long>(value->asUInt());
    if (value->isFloat()) return static_cast<long long>(value->asFloat());
    if (value->isBool()) return value->asBool() ? 1 : 0;
    if (value->isString()) {
        try {
            std::size_t used = 0;
            long long parsed = std::stoll(value->asString(), &used, 10);
            if (used == value->asString().size()) return parsed;
        } catch (...) {
        }
    }
    return fallback;
}

bool mapBool(const Value& object, const std::string& key, bool fallback) {
    const Value* value = mapValue(object, key);
    if (value == nullptr) return fallback;
    if (value->isBool()) return value->asBool();
    if (value->isInt()) return value->asInt() != 0;
    if (value->isUInt()) return value->asUInt() != 0;
    if (value->isString()) {
        const std::string& s = value->asString();
        return s == "true" || s == "1" || s == "yes" || s == "on";
    }
    return fallback;
}

bool parseSqlParams(const std::string& json, std::vector<SqlCell>& out, std::string& error) {
    out.clear();
    if (json.empty()) return true;
    Value parsed;
    if (!jsonParseValue(json, parsed, error)) return false;
    if (!parsed.isArray()) {
        error = "SQL parameters must be a JSON array";
        return false;
    }
    const auto& elements = parsed.asArray()->elements;
    out.reserve(elements.size());
    for (const Value& v : elements) {
        SqlCell cell;
        if (v.isInt()) {
            cell.kind = SqlCell::Kind::Int;
            cell.intValue = v.asInt();
        } else if (v.isUInt()) {
            cell.kind = SqlCell::Kind::Int;
            cell.intValue = static_cast<long long>(v.asUInt());
        } else if (v.isFloat()) {
            cell.kind = SqlCell::Kind::Float;
            cell.floatValue = v.asFloat();
        } else if (v.isBool()) {
            cell.kind = SqlCell::Kind::Int;
            cell.intValue = v.asBool() ? 1 : 0;
        } else if (v.isString()) {
            cell.kind = SqlCell::Kind::String;
            cell.stringValue = v.asString();
        } else if (v.isMap()) {
            const Value* nullFlag = mapValue(v, "$null");
            if (nullFlag == nullptr) nullFlag = mapValue(v, "null");
            if (nullFlag != nullptr && ((nullFlag->isBool() && nullFlag->asBool()) ||
                                        (nullFlag->isInt() && nullFlag->asInt() != 0))) {
                cell.kind = SqlCell::Kind::Null;
            } else {
                error = "unsupported SQL parameter object (expected {null: true})";
                out.clear();
                return false;
            }
        } else {
            error = std::string("unsupported SQL parameter type: ") + valueTypeName(v);
            out.clear();
            return false;
        }
        out.push_back(std::move(cell));
    }
    return true;
}

}  // namespace database
}  // namespace raha
