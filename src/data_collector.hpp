#pragma once

#include "ast.hpp"
#include "diagnostic.hpp"
#include "risk.hpp"

#include <cstdint>
#include <fstream>
#include <map>
#include <string>
#include <tuple>
#include <vector>

namespace raha {

// Records in-interpreter outcomes (none, guard, recover, leak, fatal) and
// successful operating-system effects (effect) using the prefixes
// file_open:<path>, file_write:<path>, and process_exec:<cmd>.
// file_delete:<path> and network_connect:<host> remain reserved.
enum class DataOutcome { None, Guard, Recover, Leak, Fatal, Effect };

const char* dataOutcomeName(DataOutcome outcome);
std::string dataEffectText(DataOutcome outcome, const std::string& detail);

class DataCollector {
public:
    explicit DataCollector(std::vector<RiskPointRecord> points);
    ~DataCollector();

    DataCollector(const DataCollector&) = delete;
    DataCollector& operator=(const DataCollector&) = delete;
    DataCollector(DataCollector&&) = delete;
    DataCollector& operator=(DataCollector&&) = delete;

    bool open(const std::string& path, std::string& error);
    void close();
    void beginRun();

    bool failed() const { return failed_; }
    const std::string& error() const { return error_; }

    void pushPoint(const std::string& functionName, RiskPointKind kind, int line, int col);
    void noteRecovery(const std::string& reason);
    void completePoint();
    void failPoint(const RahaError& error);
    void failPointInternal(const std::string& reason);
    void recordLeak(const std::string& functionName, RiskPointKind kind, int line, int col,
                    std::uint64_t bytes);
    void recordEffect(const std::string& effect);

private:
    struct ActivePoint {
        const RiskPointRecord* point = nullptr;
        std::string functionName;
        std::string recoveryReason;
        std::vector<std::string> effects;
    };

    using PointKey = std::tuple<std::string, int, int, int>;

    std::vector<RiskPointRecord> points_;
    std::map<PointKey, const RiskPointRecord*> index_;
    std::vector<ActivePoint> active_;
    std::ofstream out_;
    std::string path_;
    std::string error_;
    bool open_ = false;
    bool failed_ = false;
    const RahaError* handledError_ = nullptr;
    bool internalErrorHandled_ = false;

    const RiskPointRecord* findPoint(const std::string& functionName, RiskPointKind kind,
                                     int line, int col) const;
    ActivePoint popFrame();
    void writeRecord(const RiskPointRecord& point, const std::string& functionName,
                     DataOutcome outcome, const std::string& detail);
    void markWriteFailure();
};

}  // namespace raha
