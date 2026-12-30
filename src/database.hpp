#pragma once

#include <string>

namespace raha {
namespace database {

// Generic database bridge used by the trusted stdlib database modules through
// private sys_db_* builtins.  Handles are opaque non-negative integers that are
// tracked by the interpreter, just like socket and terminal handles.
//
// All functions return a JSON object string.  Connection responses contain
// `{ok, handle, driver, error, code, sqlstate}` and query responses contain
// `{ok, error, code, sqlstate, columns, column_types, rows, nulls,
// affected_rows, last_insert_id}`.
std::string connectDriver(const std::string& driver, const std::string& configJson);
std::string execSql(long long handle, const std::string& sql, const std::string& paramsJson);
std::string command(long long handle, const std::string& commandJson);
std::string closeHandle(long long handle);
std::string driverInfo(const std::string& driver);

// Closes every open driver connection held by the registry.  Used by the
// interpreter during shutdown/error cleanup so a crashed program does not
// leave database handles dangling.
void closeAll();

}  // namespace database
}  // namespace raha
