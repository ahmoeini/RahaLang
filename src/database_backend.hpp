#pragma once

#include "database_common.hpp"

#include <memory>
#include <string>

namespace raha {
namespace database {

struct ConnectOutcome {
    bool ok = false;
    std::string responseJson;
};

// Interface implemented by each native database adapter.  Adapters own their
// client-library connection handles and turn every failure into a structured
// map-like JSON response instead of throwing across the interpreter boundary.
class DatabaseBackend {
public:
    virtual ~DatabaseBackend() = default;
    virtual std::string name() const = 0;
    virtual bool available() const = 0;
    virtual std::string version() = 0;
    virtual std::string unavailableReason() const = 0;
    virtual ConnectOutcome connect(const Value& config, long long handle) = 0;
    virtual std::string exec(long long handle, const std::string& sql,
                             const std::string& paramsJson) = 0;
    virtual std::string command(long long handle, const std::string& commandJson) {
        (void)handle;
        (void)commandJson;
        return makeCommandErrorJson("driver '" + name() + "' does not support commands");
    }
    virtual std::string close(long long handle) = 0;
};

std::unique_ptr<DatabaseBackend> createSqliteBackend();
std::unique_ptr<DatabaseBackend> createMysqlBackend();
std::unique_ptr<DatabaseBackend> createPostgresBackend();
std::unique_ptr<DatabaseBackend> createMongoBackend();

}  // namespace database
}  // namespace raha
