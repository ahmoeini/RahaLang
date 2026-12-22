#include "recovery.hpp"

#include <array>
#include <charconv>
#include <climits>
#include <cmath>
#include <iostream>
#include <sstream>
#include <utility>

namespace raha {

namespace {

std::string formatRecoveryValue(const Value& value) {
    if (value.isInt()) return std::to_string(value.asInt());
    if (value.isUInt()) return std::to_string(value.asUInt());
    if (value.isFloat()) {
        std::array<char, 64> buf{};
        auto res = std::to_chars(buf.data(), buf.data() + buf.size(), value.asFloat());
        if (res.ec == std::errc()) return std::string(buf.data(), res.ptr);
        std::ostringstream os;
        os << value.asFloat();
        return os.str();
    }
    if (value.isBool()) return value.asBool() ? "true" : "false";
    return valueTypeName(value);
}

long long floatToInt(double raw) {
    if (std::isnan(raw)) return 0;
    long double value = std::trunc(static_cast<long double>(raw));
    const long double minValue = -9223372036854775808.0L;
    const long double maxValue = 9223372036854775807.0L;
    if (value <= minValue) return LLONG_MIN;
    if (value >= maxValue) return LLONG_MAX;
    return static_cast<long long>(value);
}

unsigned long long floatToUInt(double raw) {
    if (std::isnan(raw)) return 0;
    long double value = std::trunc(static_cast<long double>(raw));
    const long double maxValue = 18446744073709551615.0L;
    if (value <= 0.0L) return 0;
    if (value >= maxValue) return ULLONG_MAX;
    return static_cast<unsigned long long>(value);
}

}

RecoveryPolicy::RecoveryPolicy(bool strict, std::ostream* warnings, std::string sourcePath)
    : strict_(strict), warnings_(warnings), sourcePath_(std::move(sourcePath)) {}

void RecoveryPolicy::warning(int line, int col, const std::string& message) const {
    std::ostream& out = warnings_ != nullptr ? *warnings_ : std::cerr;
    if (!sourcePath_.empty()) out << sourcePath_ << ": ";
    out << "[recover] line " << line << ", col " << col << ": " << message << "\n";
}

void RecoveryPolicy::strictFailure(int line, int col, const std::string& message) const {
    throw RahaError(ErrorPhase::Strict, line, col, message);
}

void RecoveryPolicy::notifyRecovered(const std::string& reason) {
    if (recoverObserver_) recoverObserver_(reason);
}

Value RecoveryPolicy::undefinedVariable(const std::string& name, int line, int col) {
    std::string reason = "undefined variable '" + name + "'";
    if (strict_) strictFailure(line, col, reason);
    warning(line, col, reason + "; using default 0");
    notifyRecovered(reason);
    return Value(0LL);
}

Value RecoveryPolicy::missingReturnValue(const std::string& functionName, int line, int col) {
    std::string reason = "function '" + functionName + "' returned no value";
    if (strict_) strictFailure(line, col, reason);
    warning(line, col, reason + "; using default 0");
    notifyRecovered(reason);
    return Value(0LL);
}

Value RecoveryPolicy::uninitializedShared(const std::string& name, int line, int col) {
    std::string reason = "shared variable '" + name + "' has no value";
    if (strict_) strictFailure(line, col, reason);
    warning(line, col, reason + "; using default 0");
    notifyRecovered(reason);
    return Value(0LL);
}

bool RecoveryPolicy::recoverNumericConversion(DeclaredTypeKind target, const Value& value,
                                              Value& converted, int line, int col) {
    Value result;
    bool mismatch = false;
    if (value.isFloat()) {
        if (target == DeclaredTypeKind::Int) {
            result = Value(floatToInt(value.asFloat()));
            mismatch = true;
        } else if (target == DeclaredTypeKind::UnsignedInt) {
            result = Value(floatToUInt(value.asFloat()));
            mismatch = true;
        }
    } else if (value.isInt()) {
        if (target == DeclaredTypeKind::Float) {
            result = Value(static_cast<double>(value.asInt()));
            mismatch = true;
        }
    } else if (value.isUInt()) {
        if (target == DeclaredTypeKind::Float) {
            result = Value(static_cast<double>(value.asUInt()));
            mismatch = true;
        }
    }
    if (!mismatch) return false;
    std::string reason = "implicit conversion from " + std::string(valueTypeName(value)) + " to " +
                         std::string(declaredTypeName(target));
    if (strict_) strictFailure(line, col, reason + " is not allowed");
    warning(line, col, reason + " (" + formatRecoveryValue(value) + " -> " +
                            formatRecoveryValue(result) + ")");
    notifyRecovered(reason);
    converted = result;
    return true;
}

}
