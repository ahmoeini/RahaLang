#include "guard.hpp"

#include "diagnostic.hpp"

#include <array>
#include <charconv>
#include <climits>
#include <cmath>
#include <sstream>

namespace raha {

namespace {

std::string locationText(const std::string& functionName) {
    if (functionName.empty()) return "at top level";
    return "in function '" + functionName + "'";
}

[[noreturn]] void guardFail(int line, int col, const std::string& message) {
    throw RahaError(ErrorPhase::Guard, line, col, message);
}

std::string formatGuardValue(const Value& value) {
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
    if (value.isString()) return value.asString();
    if (value.isArray()) {
        const auto& arr = value.asArray();
        std::string s = "[";
        for (std::size_t i = 0; i < arr->elements.size(); ++i) {
            if (i) s += ", ";
            s += formatGuardValue(arr->elements[i]);
        }
        s += "]";
        return s;
    }
    if (value.isPtr()) {
        const PointerValue& p = value.asPtr();
        return "ptr(" + std::to_string(p.id) + ":" + std::to_string(p.generation) + ")";
    }
    if (value.isHandle()) {
        return "handle(" + std::to_string(value.asHandle().id) + ")";
    }
    return "?";
}

bool isNumeric(const Value& value) {
    return value.isInt() || value.isUInt() || value.isFloat();
}

double toDouble(const Value& value) {
    if (value.isInt()) return static_cast<double>(value.asInt());
    if (value.isUInt()) return static_cast<double>(value.asUInt());
    return value.asFloat();
}

long double toLongDouble(const Value& value) {
    if (value.isInt()) return static_cast<long double>(value.asInt());
    if (value.isUInt()) return static_cast<long double>(value.asUInt());
    return static_cast<long double>(value.asFloat());
}

bool addLL(long long a, long long b, long long& out) {
    if (b > 0 && a > LLONG_MAX - b) return false;
    if (b < 0 && a < LLONG_MIN - b) return false;
    out = a + b;
    return true;
}

bool subLL(long long a, long long b, long long& out) {
    if (b < 0 && a > LLONG_MAX + b) return false;
    if (b > 0 && a < LLONG_MIN + b) return false;
    out = a - b;
    return true;
}

bool mulLL(long long a, long long b, long long& out) {
    if (a == 0 || b == 0) {
        out = 0;
        return true;
    }
    if ((a == LLONG_MIN && b == -1) || (a == -1 && b == LLONG_MIN)) return false;
    bool neg = (a < 0) != (b < 0);
    unsigned long long ua = a < 0 ? static_cast<unsigned long long>(-(a + 1)) + 1ULL
                                  : static_cast<unsigned long long>(a);
    unsigned long long ub = b < 0 ? static_cast<unsigned long long>(-(b + 1)) + 1ULL
                                  : static_cast<unsigned long long>(b);
    unsigned long long limit = neg ? static_cast<unsigned long long>(LLONG_MAX) + 1ULL
                                   : static_cast<unsigned long long>(LLONG_MAX);
    if (ua > limit / ub) return false;
    unsigned long long mag = ua * ub;
    if (neg) {
        if (mag == (1ULL << 63)) out = LLONG_MIN;
        else out = -static_cast<long long>(mag);
    } else {
        out = static_cast<long long>(mag);
    }
    return true;
}

bool addULL(unsigned long long a, unsigned long long b, unsigned long long& out) {
    if (ULLONG_MAX - a < b) return false;
    out = a + b;
    return true;
}

bool subULL(unsigned long long a, unsigned long long b, unsigned long long& out) {
    if (a < b) return false;
    out = a - b;
    return true;
}

bool mulULL(unsigned long long a, unsigned long long b, unsigned long long& out) {
    if (a != 0 && b > ULLONG_MAX / a) return false;
    out = a * b;
    return true;
}

bool numericEqual(const Value& a, const Value& b) {
    if (a.isFloat() || b.isFloat()) return toLongDouble(a) == toLongDouble(b);
    if (a.isInt() && b.isInt()) return a.asInt() == b.asInt();
    if (a.isUInt() && b.isUInt()) return a.asUInt() == b.asUInt();
    long long s = a.isInt() ? a.asInt() : b.asInt();
    unsigned long long u = a.isUInt() ? a.asUInt() : b.asUInt();
    if (s < 0) return false;
    return static_cast<unsigned long long>(s) == u;
}

bool numericLess(const Value& a, const Value& b) {
    if (a.isFloat() || b.isFloat()) return toLongDouble(a) < toLongDouble(b);
    if (a.isInt() && b.isInt()) return a.asInt() < b.asInt();
    if (a.isUInt() && b.isUInt()) return a.asUInt() < b.asUInt();
    if (a.isInt()) {
        long long s = a.asInt();
        if (s < 0) return true;
        return static_cast<unsigned long long>(s) < b.asUInt();
    }
    long long s = b.asInt();
    if (s < 0) return false;
    return a.asUInt() < static_cast<unsigned long long>(s);
}

bool truthy(const Value& value, bool& ok) {
    if (value.isBool()) return value.asBool();
    if (value.isInt()) return value.asInt() != 0;
    if (value.isUInt()) return value.asUInt() != 0;
    if (value.isFloat()) return value.asFloat() != 0.0;
    ok = false;
    return false;
}

bool evalEntryExpr(const Expr& expr, const std::map<std::string, Value>& arguments, Value& out);

bool evalEntryUnary(const UnaryExpr& expr, const std::map<std::string, Value>& arguments,
                    Value& out) {
    Value v;
    if (!evalEntryExpr(*expr.operand, arguments, v)) return false;
    if (expr.op == UnaryOp::Not) {
        if (!isNumeric(v) && !v.isBool()) return false;
        bool ok = true;
        bool t = truthy(v, ok);
        if (!ok) return false;
        out = Value(!t);
        return true;
    }
    if (v.isInt()) {
        if (v.asInt() == LLONG_MIN) return false;
        out = Value(-v.asInt());
        return true;
    }
    if (v.isFloat()) {
        out = Value(-v.asFloat());
        return true;
    }
    return false;
}

bool evalEntryBinary(const BinaryExpr& expr, const std::map<std::string, Value>& arguments,
                     Value& out) {
    if (expr.op == BinaryOp::And || expr.op == BinaryOp::Or) {
        Value left;
        if (!evalEntryExpr(*expr.left, arguments, left)) return false;
        bool ok = true;
        bool lt = truthy(left, ok);
        if (!ok) return false;
        if (expr.op == BinaryOp::And && !lt) {
            out = Value(false);
            return true;
        }
        if (expr.op == BinaryOp::Or && lt) {
            out = Value(true);
            return true;
        }
        Value right;
        if (!evalEntryExpr(*expr.right, arguments, right)) return false;
        bool rt = truthy(right, ok);
        if (!ok) return false;
        out = Value(rt);
        return true;
    }

    Value a;
    Value b;
    if (!evalEntryExpr(*expr.left, arguments, a)) return false;
    if (!evalEntryExpr(*expr.right, arguments, b)) return false;
    if (!isNumeric(a) || !isNumeric(b)) return false;

    if (expr.op == BinaryOp::Eq || expr.op == BinaryOp::Ne) {
        bool eq = numericEqual(a, b);
        out = Value(expr.op == BinaryOp::Eq ? eq : !eq);
        return true;
    }
    if (expr.op == BinaryOp::Lt || expr.op == BinaryOp::Gt ||
        expr.op == BinaryOp::Le || expr.op == BinaryOp::Ge) {
        bool result = false;
        if (expr.op == BinaryOp::Lt) result = numericLess(a, b);
        else if (expr.op == BinaryOp::Gt) result = numericLess(b, a);
        else if (expr.op == BinaryOp::Le) result = numericLess(a, b) || numericEqual(a, b);
        else result = numericLess(b, a) || numericEqual(a, b);
        out = Value(result);
        return true;
    }
    if (expr.op == BinaryOp::Div) {
        double y = toDouble(b);
        if (y == 0.0) return false;
        out = Value(toDouble(a) / y);
        return true;
    }
    if (expr.op == BinaryOp::Mod) {
        if (a.isFloat() || b.isFloat()) {
            double y = toDouble(b);
            if (y == 0.0) return false;
            out = Value(std::fmod(toDouble(a), y));
            return true;
        }
        if (a.isUInt() || b.isUInt()) {
            if ((a.isInt() && a.asInt() < 0) || (b.isInt() && b.asInt() < 0)) return false;
            unsigned long long ua = a.isUInt() ? a.asUInt()
                                               : static_cast<unsigned long long>(a.asInt());
            unsigned long long ub = b.isUInt() ? b.asUInt()
                                               : static_cast<unsigned long long>(b.asInt());
            if (ub == 0) return false;
            out = Value(ua % ub);
            return true;
        }
        long long x = a.asInt();
        long long y = b.asInt();
        if (y == 0) return false;
        if (x == LLONG_MIN && y == -1) {
            out = Value(0LL);
            return true;
        }
        out = Value(x % y);
        return true;
    }
    if (a.isFloat() || b.isFloat()) {
        double x = toDouble(a);
        double y = toDouble(b);
        if (expr.op == BinaryOp::Add) out = Value(x + y);
        else if (expr.op == BinaryOp::Sub) out = Value(x - y);
        else if (expr.op == BinaryOp::Mul) out = Value(x * y);
        else return false;
        return true;
    }
    if (a.isUInt() || b.isUInt()) {
        if ((a.isInt() && a.asInt() < 0) || (b.isInt() && b.asInt() < 0)) return false;
        unsigned long long ua = a.isUInt() ? a.asUInt()
                                           : static_cast<unsigned long long>(a.asInt());
        unsigned long long ub = b.isUInt() ? b.asUInt()
                                           : static_cast<unsigned long long>(b.asInt());
        unsigned long long result = 0;
        bool ok = false;
        if (expr.op == BinaryOp::Add) ok = addULL(ua, ub, result);
        else if (expr.op == BinaryOp::Sub) ok = subULL(ua, ub, result);
        else if (expr.op == BinaryOp::Mul) ok = mulULL(ua, ub, result);
        if (!ok) return false;
        out = Value(result);
        return true;
    }
    long long result = 0;
    bool ok = false;
    if (expr.op == BinaryOp::Add) ok = addLL(a.asInt(), b.asInt(), result);
    else if (expr.op == BinaryOp::Sub) ok = subLL(a.asInt(), b.asInt(), result);
    else if (expr.op == BinaryOp::Mul) ok = mulLL(a.asInt(), b.asInt(), result);
    if (!ok) return false;
    out = Value(result);
    return true;
}

bool evalEntryExpr(const Expr& expr, const std::map<std::string, Value>& arguments, Value& out) {
    if (auto* e = dynamic_cast<const IntLitExpr*>(&expr)) {
        out = Value(e->value);
        return true;
    }
    if (auto* e = dynamic_cast<const FloatLitExpr*>(&expr)) {
        out = Value(e->value);
        return true;
    }
    if (auto* e = dynamic_cast<const BoolLitExpr*>(&expr)) {
        out = Value(e->value);
        return true;
    }
    if (auto* e = dynamic_cast<const VarExpr*>(&expr)) {
        auto it = arguments.find(e->name);
        if (it == arguments.end()) return false;
        out = it->second;
        return true;
    }
    if (auto* e = dynamic_cast<const UnaryExpr*>(&expr)) {
        return evalEntryUnary(*e, arguments, out);
    }
    if (auto* e = dynamic_cast<const BinaryExpr*>(&expr)) {
        return evalEntryBinary(*e, arguments, out);
    }
    return false;
}

bool isNegativeNumeric(const Value& value) {
    if (value.isInt()) return value.asInt() < 0;
    if (value.isFloat()) return value.asFloat() < 0.0;
    return false;
}

bool isAtLeastLength(const Value& value, std::size_t length) {
    if (value.isInt()) {
        long long index = value.asInt();
        if (index < 0) return false;
        return static_cast<unsigned long long>(index) >= static_cast<unsigned long long>(length);
    }
    if (value.isUInt()) {
        return value.asUInt() >= static_cast<unsigned long long>(length);
    }
    if (value.isFloat()) return value.asFloat() >= static_cast<long double>(length);
    return false;
}

}

GuardChecker::GuardChecker(bool enabled) : enabled_(enabled) {}

void GuardChecker::checkEntry(const FunctionPreconditions& preconditions,
                              const std::map<std::string, Value>& arguments,
                              const std::map<std::string, PointerStatus>& pointerStatuses,
                              int line, int col) const {
    if (!enabled_) return;
    const std::string& fn = preconditions.functionName;
    for (const auto& requirement : preconditions.requirements) {
        if (!requirement.entryCheckable) continue;
        if (requirement.kind == PreconditionKind::IndexBounds) {
            Value indexValue;
            if (requirement.expression == nullptr) continue;
            if (!evalEntryExpr(*requirement.expression, arguments, indexValue)) continue;
            if (!isNumeric(indexValue)) continue;

            if (isNegativeNumeric(indexValue)) {
                std::string detail = "index expression evaluated to " +
                                     formatGuardValue(indexValue);
                guardFail(line, col,
                          "precondition guard failed at entry to function '" + fn + "': " +
                              requirement.text + " (" + detail + ")");
            }

            if (requirement.upperKind == PreconditionUpperKind::Variable) {
                auto baseIt = arguments.find(requirement.upperName);
                if (baseIt == arguments.end() || !baseIt->second.isArray()) continue;
                std::size_t length = baseIt->second.asArray()->elements.size();
                if (isAtLeastLength(indexValue, length)) {
                    std::string detail = "index expression evaluated to " +
                                         formatGuardValue(indexValue) + ", len(" +
                                         requirement.upperName + ") = " +
                                         std::to_string(length);
                    guardFail(line, col,
                              "precondition guard failed at entry to function '" + fn + "': " +
                                  requirement.text + " (" + detail + ")");
                }
            } else if (requirement.upperKind == PreconditionUpperKind::Literal) {
                if (isAtLeastLength(indexValue, requirement.upperLength)) {
                    std::string detail = "index expression evaluated to " +
                                         formatGuardValue(indexValue) + ", length = " +
                                         std::to_string(requirement.upperLength);
                    guardFail(line, col,
                              "precondition guard failed at entry to function '" + fn + "': " +
                                  requirement.text + " (" + detail + ")");
                }
            }
        } else if (requirement.kind == PreconditionKind::NonZero) {
            Value divisor;
            if (requirement.expression == nullptr) continue;
            if (!evalEntryExpr(*requirement.expression, arguments, divisor)) continue;
            if (!isNumeric(divisor)) continue;
            bool isZero = divisor.isInt() ? divisor.asInt() == 0
                         : divisor.isUInt() ? divisor.asUInt() == 0
                                            : divisor.asFloat() == 0.0;
            if (isZero) {
                guardFail(line, col,
                          "precondition guard failed at entry to function '" + fn + "': " +
                              requirement.text + " (divisor evaluated to " +
                              formatGuardValue(divisor) + ")");
            }
        } else if (requirement.kind == PreconditionKind::NonNull) {
            auto argIt = arguments.find(requirement.parameter);
            if (argIt == arguments.end()) continue;
            PointerStatus status = PointerStatus::NotPointer;
            auto statusIt = pointerStatuses.find(requirement.parameter);
            if (statusIt != pointerStatuses.end()) status = statusIt->second;
            if (status == PointerStatus::Valid) continue;
            std::string detail;
            if (status == PointerStatus::NotPointer) {
                detail = "parameter '" + requirement.parameter +
                         "' is not a pointer, got " + valueTypeName(argIt->second);
            } else if (status == PointerStatus::Invalid) {
                detail = "parameter '" + requirement.parameter + "' is an invalid pointer";
            } else {
                detail = "parameter '" + requirement.parameter + "' is a dangling pointer";
            }
            guardFail(line, col,
                      "precondition guard failed at entry to function '" + fn + "': " +
                          requirement.text + " (" + detail + ")");
        } else if (requirement.kind == PreconditionKind::LoopLowerBound) {
            auto argIt = arguments.find(requirement.parameter);
            if (argIt == arguments.end()) continue;
            const Value& value = argIt->second;
            if (!isNumeric(value)) continue;
            if (isNegativeNumeric(value)) {
                guardFail(line, col,
                          "precondition guard failed at entry to function '" + fn + "': " +
                              requirement.text + " (parameter '" + requirement.parameter +
                              "' evaluated to " + formatGuardValue(value) + ")");
            }
        }
    }
}

void GuardChecker::checkArrayIndex(const Value& index, std::size_t length, int line, int col,
                                   const std::string& functionName) const {
    if (!enabled_) return;
    bool invalid = false;
    std::string indexText;
    if (index.isInt()) {
        long long value = index.asInt();
        invalid = value < 0 ||
                  static_cast<unsigned long long>(value) >=
                      static_cast<unsigned long long>(length);
        indexText = std::to_string(value);
    } else if (index.isUInt()) {
        unsigned long long value = index.asUInt();
        invalid = value >= static_cast<unsigned long long>(length);
        indexText = std::to_string(value);
    }
    if (!invalid) return;
    guardFail(line, col,
              "array index guard failed " + locationText(functionName) + ": index " +
                  indexText + " out of bounds for array of length " +
                  std::to_string(length));
}

void GuardChecker::checkZeroDivisor(bool modulo, int line, int col,
                                    const std::string& functionName) const {
    if (!enabled_) return;
    guardFail(line, col,
              std::string(modulo ? "modulo" : "division") + " guard failed " +
                  locationText(functionName) + ": divisor is zero");
}

void GuardChecker::checkDereference(const Value& pointer, PointerStatus status, int line, int col,
                                    const std::string& functionName) const {
    if (!enabled_ || status == PointerStatus::Valid) return;
    std::string reason;
    if (status == PointerStatus::NotPointer) {
        reason = "cannot dereference non-pointer value (got " +
                 std::string(valueTypeName(pointer)) + ")";
    } else if (status == PointerStatus::Invalid) {
        reason = "pointer target is null or invalid";
    } else {
        reason = "dangling pointer (target is no longer alive)";
    }
    guardFail(line, col,
              "pointer guard failed " + locationText(functionName) + ": " + reason);
}

[[noreturn]] void GuardChecker::checkInvalidFree(const std::string& reason, int line, int col,
                                                 const std::string& functionName) const {
    guardFail(line, col,
              "free guard failed " + locationText(functionName) + ": " + reason);
}

}
