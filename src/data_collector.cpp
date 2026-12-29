#include "data_collector.hpp"

#include <sstream>
#include <utility>

namespace raha {

namespace {

std::string functionNameFromSection(const std::string& section) {
    if (section == "top level") return {};
    const std::string prefix = "function ";
    if (section.rfind(prefix, 0) == 0) {
        const std::size_t open = section.find('(', prefix.size());
        if (open != std::string::npos) {
            return section.substr(prefix.size(), open - prefix.size());
        }
    }
    return {};
}

std::string jsonEscape(const std::string& value) {
    std::string out;
    out.reserve(value.size() + 2);
    out.push_back('"');
    static const char* hex = "0123456789abcdef";
    for (unsigned char c : value) {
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
                break;
        }
    }
    out.push_back('"');
    return out;
}

}  // namespace

const char* dataOutcomeName(DataOutcome outcome) {
    switch (outcome) {
        case DataOutcome::None: return "none";
        case DataOutcome::Guard: return "guard";
        case DataOutcome::Recover: return "recover";
        case DataOutcome::Leak: return "leak";
        case DataOutcome::Fatal: return "fatal";
        case DataOutcome::Effect: return "effect";
    }
    return "unknown";
}

std::string dataEffectText(DataOutcome outcome, const std::string& detail) {
    switch (outcome) {
        case DataOutcome::None: return "none";
        case DataOutcome::Guard: return "guard:" + detail;
        case DataOutcome::Recover: return "recover:" + detail;
        case DataOutcome::Leak: return "leak:" + detail;
        case DataOutcome::Fatal: return "fatal:" + detail;
        case DataOutcome::Effect: return detail;
    }
    return "unknown";
}

DataCollector::DataCollector(std::vector<RiskPointRecord> points)
    : points_(std::move(points)) {
    for (const auto& point : points_) {
        const PointKey key{functionNameFromSection(point.section),
                           static_cast<int>(point.kind), point.line, point.col};
        index_.emplace(key, &point);
    }
}

DataCollector::~DataCollector() { close(); }

bool DataCollector::open(const std::string& path, std::string& error) {
    close();
    path_ = path;
    error_.clear();
    failed_ = false;
    handledError_ = nullptr;
    internalErrorHandled_ = false;
    active_.clear();
    out_.open(path, std::ios::binary | std::ios::trunc);
    if (!out_.is_open()) {
        open_ = false;
        failed_ = true;
        error_ = "cannot open data file '" + path + "' for writing";
        error = error_;
        return false;
    }
    open_ = true;
    return true;
}

void DataCollector::close() {
    if (!out_.is_open()) {
        open_ = false;
        return;
    }
    out_.flush();
    if (!out_) markWriteFailure();
    out_.close();
    open_ = false;
}

void DataCollector::beginRun() {
    active_.clear();
    handledError_ = nullptr;
    internalErrorHandled_ = false;
}

void DataCollector::markWriteFailure() {
    if (!failed_) {
        failed_ = true;
        error_ = "failed writing data file '" + path_ + "'";
    }
}

const RiskPointRecord* DataCollector::findPoint(const std::string& functionName,
                                                RiskPointKind kind, int line, int col) const {
    const PointKey key{functionName, static_cast<int>(kind), line, col};
    auto it = index_.find(key);
    return it == index_.end() ? nullptr : it->second;
}

void DataCollector::pushPoint(const std::string& functionName, RiskPointKind kind, int line,
                              int col) {
    ActivePoint frame;
    frame.functionName = functionName;
    frame.point = findPoint(functionName, kind, line, col);
    active_.push_back(std::move(frame));
}

void DataCollector::noteRecovery(const std::string& reason) {
    for (auto it = active_.rbegin(); it != active_.rend(); ++it) {
        if (it->point == nullptr) continue;
        if (it->recoveryReason.empty()) it->recoveryReason = reason;
        return;
    }
}

DataCollector::ActivePoint DataCollector::popFrame() {
    ActivePoint frame = std::move(active_.back());
    active_.pop_back();
    return frame;
}

void DataCollector::completePoint() {
    if (active_.empty()) return;
    ActivePoint frame = popFrame();
    if (frame.point == nullptr) return;
    if (!frame.recoveryReason.empty()) {
        writeRecord(*frame.point, frame.functionName, DataOutcome::Recover,
                    frame.recoveryReason);
    } else if (!frame.effects.empty()) {
        for (const auto& effect : frame.effects) {
            writeRecord(*frame.point, frame.functionName, DataOutcome::Effect, effect);
        }
    } else {
        writeRecord(*frame.point, frame.functionName, DataOutcome::None, {});
    }
}

void DataCollector::recordEffect(const std::string& effect) {
    for (auto it = active_.rbegin(); it != active_.rend(); ++it) {
        if (it->point == nullptr) continue;
        it->effects.push_back(effect);
        return;
    }
}

void DataCollector::failPoint(const RahaError& error) {
    if (active_.empty()) return;
    const bool alreadyHandled = handledError_ == &error || internalErrorHandled_;
    ActivePoint frame = popFrame();
    if (frame.point == nullptr || alreadyHandled) return;
    const DataOutcome outcome =
        error.phase() == ErrorPhase::Guard ? DataOutcome::Guard : DataOutcome::Fatal;
    writeRecord(*frame.point, frame.functionName, outcome, error.message());
    handledError_ = &error;
}

void DataCollector::failPointInternal(const std::string& reason) {
    if (active_.empty()) return;
    const bool alreadyHandled = internalErrorHandled_;
    ActivePoint frame = popFrame();
    if (frame.point == nullptr || alreadyHandled) return;
    writeRecord(*frame.point, frame.functionName, DataOutcome::Fatal, reason);
    internalErrorHandled_ = true;
}

void DataCollector::recordLeak(const std::string& functionName, RiskPointKind kind, int line,
                               int col, std::uint64_t bytes) {
    const RiskPointRecord* point = findPoint(functionName, kind, line, col);
    if (point == nullptr) return;
    std::string detail = std::to_string(bytes) + " bytes";
    writeRecord(*point, functionName, DataOutcome::Leak, detail);
}

void DataCollector::writeRecord(const RiskPointRecord& point, const std::string& functionName,
                                DataOutcome outcome, const std::string& detail) {
    if (!open_ || failed_) return;
    std::ostringstream line;
    line << "{\"line\":" << point.line;
    line << ",\"function\":";
    if (functionName.empty()) {
        line << "null";
    } else {
        line << jsonEscape(functionName);
    }
    line << ",\"point\":" << jsonEscape(point.text);
    line << ",\"kind\":" << jsonEscape(riskPointKindName(point.kind));
    line << ",\"features\":[";
    for (std::size_t i = 0; i < point.features.values.size(); ++i) {
        if (i != 0) line << ',';
        line << static_cast<int>(point.features.values[i]);
    }
    line << ']';
    line << ",\"heuristic\":" << point.heuristicScore;
    if (!riskPointUsesNn(point.kind) || point.nnScore < 0) {
        line << ",\"nn\":null";
    } else {
        line << ",\"nn\":" << point.nnScore;
    }
    line << ",\"final\":" << point.finalScore;
    line << ",\"zone\":" << jsonEscape(riskZoneName(point.finalScore));
    if (!point.packageName.empty()) {
        line << ",\"package\":" << jsonEscape(point.packageName);
        line << ",\"package_version\":" << jsonEscape(point.packageVersion);
        line << ",\"package_function\":" << jsonEscape(point.packageFunction);
        if (point.packageScore >= 1) {
            line << ",\"package_nn\":" << point.packageScore;
            line << ",\"package_trusted\":"
                 << (point.packageTrusted ? "true" : "false");
        }
    }
    line << ",\"outcome\":" << jsonEscape(dataOutcomeName(outcome));
    line << ",\"effect\":"
         << jsonEscape(dataEffectText(outcome, detail));
    line << "}\n";
    const std::string text = line.str();
    out_.write(text.data(), static_cast<std::streamsize>(text.size()));
    if (!out_) markWriteFailure();
}

}  // namespace raha
