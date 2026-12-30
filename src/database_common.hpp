#pragma once

#include "types.hpp"

#include <string>
#include <vector>

namespace raha {
namespace database {

// A single value returned by an SQL backend.  Raha has no dedicated null
// value, so NULL is tracked separately and exposed through the result's
// `nulls` list instead of turning into a meaningful zero.
struct SqlCell {
    enum class Kind { Null, Int, Float, String };
    Kind kind = Kind::Null;
    long long intValue = 0;
    double floatValue = 0.0;
    std::string stringValue;
};

struct SqlResult {
    bool ok = false;
    std::string error;
    long long code = 0;
    std::string sqlstate;
    std::vector<std::string> columns;
    std::vector<std::string> columnTypes;
    std::vector<std::vector<SqlCell>> rows;
    long long affectedRows = 0;
    long long lastInsertId = 0;
};

std::string jsonEscape(const std::string& text);
std::string jsonQuote(const std::string& text);
std::string formatDouble(double value);
std::string makeErrorJson(const std::string& error, long long code = 0,
                          const std::string& sqlstate = {});
std::string makeConnectErrorJson(const std::string& driver, const std::string& error,
                                 long long code = 0,
                                 const std::string& sqlstate = {});
std::string sqlResultToJson(const SqlResult& result);
std::string makeCommandOkJson(const std::string& resultJson);
std::string makeCommandErrorJson(const std::string& error, long long code = 0,
                                 const std::string& extraJson = {});

bool parseJsonObject(const std::string& text, Value& out, std::string& error);
std::string mapString(const Value& object, const std::string& key,
                      const std::string& fallback = {});
long long mapInt(const Value& object, const std::string& key, long long fallback = 0);
bool mapBool(const Value& object, const std::string& key, bool fallback = false);
const Value* mapValue(const Value& object, const std::string& key);

// Parses a Raha JSON array of SQL parameters.  The special object
// {"$null": true} (also accepted with the key "null") represents SQL NULL.
bool parseSqlParams(const std::string& json, std::vector<SqlCell>& out, std::string& error);

}  // namespace database
}  // namespace raha
