#include "database.hpp"
#include "database_backend.hpp"
#include "database_common.hpp"

#include <map>
#include <memory>
#include <string>

namespace raha {
namespace database {

namespace {

struct BackendEntry {
    std::string driver;
    std::unique_ptr<DatabaseBackend> backend;
};

class BackendRegistry {
public:
    BackendRegistry() {
        add("sqlite", createSqliteBackend());
        add("mysql", createMysqlBackend());
        add("postgres", createPostgresBackend());
        add("mongo", createMongoBackend());
    }

    void add(std::string driver, std::unique_ptr<DatabaseBackend> backend) {
        backends_.push_back({std::move(driver), std::move(backend)});
    }

    DatabaseBackend* lookup(const std::string& driver) {
        for (auto& entry : backends_) {
            if (entry.driver == driver) return entry.backend.get();
        }
        return nullptr;
    }

    long long allocateHandle(const std::string& driver) {
        const long long value = nextHandle_++;
        handles_.emplace(value, driver);
        return value;
    }

    const std::string* handleDriver(long long handle) const {
        auto it = handles_.find(handle);
        return it == handles_.end() ? nullptr : &it->second;
    }

    void releaseHandle(long long handle) { handles_.erase(handle); }

    void releaseAll() { handles_.clear(); }

    std::vector<std::pair<long long, std::string>> allHandles() const {
        std::vector<std::pair<long long, std::string>> result;
        for (const auto& entry : handles_) {
            result.push_back({entry.first, entry.second});
        }
        return result;
    }

private:
    std::vector<BackendEntry> backends_;
    std::map<long long, std::string> handles_;
    long long nextHandle_ = 1;
};

BackendRegistry& registry() {
    static BackendRegistry instance;
    return instance;
}

}  // namespace

std::string connectDriver(const std::string& driver, const std::string& configJson) {
    BackendRegistry& reg = registry();
    DatabaseBackend* backend = reg.lookup(driver);
    if (backend == nullptr) {
        return makeConnectErrorJson(
            driver, "unknown database driver '" + driver +
                        "' (available: sqlite, mysql, postgres, mongo)");
    }
    if (!backend->available()) {
        return makeConnectErrorJson(driver, backend->unavailableReason());
    }
    Value config;
    std::string parseError;
    if (!parseJsonObject(configJson, config, parseError)) {
        return makeConnectErrorJson(driver, "invalid database config: " + parseError);
    }
    const long long handle = reg.allocateHandle(driver);
    ConnectOutcome outcome = backend->connect(config, handle);
    if (!outcome.ok) {
        reg.releaseHandle(handle);
        return outcome.responseJson;
    }
    return outcome.responseJson;
}

std::string execSql(long long handle, const std::string& sql,
                    const std::string& paramsJson) {
    BackendRegistry& reg = registry();
    const std::string* driver = reg.handleDriver(handle);
    if (handle < 0 || driver == nullptr) {
        return makeErrorJson("invalid or closed database handle " +
                             std::to_string(handle));
    }
    return reg.lookup(*driver)->exec(handle, sql, paramsJson);
}

std::string command(long long handle, const std::string& commandJson) {
    BackendRegistry& reg = registry();
    const std::string* driver = reg.handleDriver(handle);
    if (handle < 0 || driver == nullptr) {
        return makeCommandErrorJson("invalid or closed database handle " +
                                    std::to_string(handle));
    }
    return reg.lookup(*driver)->command(handle, commandJson);
}

std::string closeHandle(long long handle) {
    BackendRegistry& reg = registry();
    const std::string* driver = reg.handleDriver(handle);
    if (handle < 0 || driver == nullptr) {
        return makeErrorJson("invalid or closed database handle " +
                             std::to_string(handle));
    }
    std::string result = reg.lookup(*driver)->close(handle);
    reg.releaseHandle(handle);
    return result;
}

std::string driverInfo(const std::string& driver) {
    BackendRegistry& reg = registry();
    DatabaseBackend* backend = reg.lookup(driver);
    if (backend == nullptr) {
        return "{\"driver\":" + jsonQuote(driver) +
               ",\"available\":false,\"version\":\"\",\"error\":" +
               jsonQuote("unknown database driver '" + driver +
                         "' (available: sqlite, mysql, postgres, mongo)") +
               "}";
    }
    const bool available = backend->available();
    const std::string version = available ? backend->version() : std::string();
    const std::string error = available ? std::string() : backend->unavailableReason();
    return "{\"driver\":" + jsonQuote(driver) +
           ",\"available\":" + (available ? "true" : "false") +
           ",\"version\":" + jsonQuote(version) +
           ",\"error\":" + jsonQuote(error) + "}";
}

void closeAll() {
    BackendRegistry& reg = registry();
    struct Pending {
        long long handle;
        std::string driver;
    };
    std::vector<Pending> pending;
    for (const auto& entry : reg.allHandles()) {
        pending.push_back({entry.first, entry.second});
    }
    for (const Pending& p : pending) {
        reg.lookup(p.driver)->close(p.handle);
        reg.releaseHandle(p.handle);
    }
}

}  // namespace database
}  // namespace raha
