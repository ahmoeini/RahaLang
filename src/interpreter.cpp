#include "interpreter.hpp"

#include "cache.hpp"
#include "database.hpp"
#include "diagnostic.hpp"
#include "json_utils.hpp"
#include "platform.hpp"
#include "risk.hpp"
#include "stdlib.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cctype>
#include <charconv>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <ostream>
#include <sstream>
#include <type_traits>

namespace raha {

namespace {

// Control-flow signal raised by sys_exit.  It unwinds through ordinary C++
// cleanup (cells, environment guards, output buffers) without being reported
// as a runtime failure.
struct SysExitSignal {
    int code = 0;
};

bool isNumeric(const Value& v) { return v.isInt() || v.isUInt() || v.isFloat(); }

double toDouble(const Value& v) {
    if (v.isInt()) return static_cast<double>(v.asInt());
    if (v.isUInt()) return static_cast<double>(v.asUInt());
    return v.asFloat();
}

long double toLongDouble(const Value& v) {
    if (v.isInt()) return static_cast<long double>(v.asInt());
    if (v.isUInt()) return static_cast<long double>(v.asUInt());
    return static_cast<long double>(v.asFloat());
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

std::string formatDisplayValue(const Value& value) {
    if (value.isString()) return value.asString();
    if (value.isBool()) return value.asBool() ? "true" : "false";
    if (value.isInt()) return std::to_string(value.asInt());
    if (value.isUInt()) return std::to_string(value.asUInt());
    if (value.isFloat()) {
        std::ostringstream os;
        os << value.asFloat();
        return os.str();
    }
    if (value.isArray()) {
        std::string out = "[";
        const auto& arr = value.asArray();
        for (size_t i = 0; i < arr->elements.size(); ++i) {
            if (i) out += ", ";
            out += formatDisplayValue(arr->elements[i]);
        }
        out += "]";
        return out;
    }
    if (value.isMap()) {
        std::string out = "{";
        bool first = true;
        for (const auto& entry : value.asMap()->entries) {
            if (!first) out += ", ";
            first = false;
            out += "\"" + entry.first + "\": " + formatDisplayValue(entry.second);
        }
        out += "}";
        return out;
    }
    if (value.isFunction()) {
        return "<function " +
               (value.asFunction().def ? value.asFunction().def->name : std::string("?")) + ">";
    }
    if (value.isPtr()) {
        return "ptr(" + std::to_string(value.asPtr().id) + ":" +
               std::to_string(value.asPtr().generation) + ")";
    }
    if (value.isHandle()) return "handle(" + std::to_string(value.asHandle().id) + ")";
    return "?";
}

bool parseIntString(const std::string& text, long long& out) {
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    if (begin == end) return false;
    const char* start = text.data() + begin;
    const char* finish = text.data() + end;
    auto res = std::from_chars(start, finish, out);
    return res.ec == std::errc() && res.ptr == finish;
}

bool parseFloatString(const std::string& text, double& out) {
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    if (begin == end) return false;
    std::string trimmed = text.substr(begin, end - begin);
    errno = 0;
    char* endPtr = nullptr;
    double value = std::strtod(trimmed.c_str(), &endPtr);
    if (endPtr != trimmed.c_str() + trimmed.size() || errno == ERANGE || !std::isfinite(value)) {
        return false;
    }
    out = value;
    return true;
}

std::string toLowerAscii(std::string text) {
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

std::string toUpperAscii(std::string text) {
    for (char& c : text) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return text;
}

std::string trimAscii(std::string text) {
    size_t begin = 0;
    while (begin < text.size() && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
    size_t end = text.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return text.substr(begin, end - begin);
}

}

Interpreter::Interpreter(std::ostream& out, bool guardsEnabled)
    : Interpreter(out,
                  InterpreterOptions{guardsEnabled, false, nullptr, {}, nullptr, true, false}) {}

Interpreter::Interpreter(std::ostream& out, InterpreterOptions options)
    : out_(out), guardsEnabled_(options.guardsEnabled), guardChecker_(options.guardsEnabled),
      recovery_(options.strict, options.warnings, std::move(options.sourcePath)),
      cachedPreconditions_(options.preconditions), gcEnabled_(options.gcEnabled),
      gcWarnOnly_(options.gcWarnOnly), warnings_(options.warnings),
      dataCollector_(options.dataCollector), sysAccessCli_(options.sysAccess),
      sysAccessEnabled_(options.sysAccess), scriptArgs_(std::move(options.scriptArgs)) {
    outBuffer_.reserve(kOutputFlushThreshold + 1024);
    recovery_.setRecoverObserver([this](const std::string& reason) {
        if (dataCollector_ != nullptr) dataCollector_->noteRecovery(reason);
    });
}

Interpreter::~Interpreter() {
    closeOpenSockets();
    closeOpenDatabases();
    closeOpenWindows();
    if (!outBuffer_.empty()) {
        try {
            flushOutput();
        } catch (...) {
        }
    }
    restoreTerminal();
}

void Interpreter::flushOutput() const {
    if (outBuffer_.empty()) return;
    out_.write(outBuffer_.data(), static_cast<std::streamsize>(outBuffer_.size()));
    out_.flush();
    outBuffer_.clear();
}

void Interpreter::appendOutput(std::string_view text) const {
    if (text.empty()) return;
    outBuffer_.append(text.data(), text.size());
    if (outBuffer_.size() >= kOutputFlushThreshold) flushOutput();
}

void Interpreter::appendFormattedValue(const Value& value) const {
    if (value.isInt()) {
        char buf[32];
        auto res = std::to_chars(buf, buf + sizeof(buf), value.asInt());
        if (res.ec == std::errc()) {
            appendOutput(std::string_view(buf, static_cast<size_t>(res.ptr - buf)));
            return;
        }
        appendOutput(std::to_string(value.asInt()));
        return;
    }
    if (value.isUInt()) {
        char buf[32];
        auto res = std::to_chars(buf, buf + sizeof(buf), value.asUInt());
        if (res.ec == std::errc()) {
            appendOutput(std::string_view(buf, static_cast<size_t>(res.ptr - buf)));
            return;
        }
        appendOutput(std::to_string(value.asUInt()));
        return;
    }
    if (value.isFloat()) {
        char buf[64];
        auto res = std::to_chars(buf, buf + sizeof(buf), value.asFloat());
        if (res.ec == std::errc()) {
            appendOutput(std::string_view(buf, static_cast<size_t>(res.ptr - buf)));
            return;
        }
        std::ostringstream os;
        os << value.asFloat();
        appendOutput(os.str());
        return;
    }
    if (value.isBool()) {
        appendOutput(value.asBool() ? "true" : "false");
        return;
    }
    if (value.isString()) {
        appendOutput(value.asString());
        return;
    }
    if (value.isArray()) {
        const auto& arr = value.asArray();
        appendOutput("[");
        for (size_t i = 0; i < arr->elements.size(); ++i) {
            if (i) appendOutput(", ");
            appendFormattedValue(arr->elements[i]);
        }
        appendOutput("]");
        return;
    }
    if (value.isMap()) {
        const auto& map = value.asMap();
        appendOutput("{");
        bool first = true;
        for (const auto& entry : map->entries) {
            if (!first) appendOutput(", ");
            first = false;
            appendOutput("\"");
            appendOutput(entry.first);
            appendOutput("\": ");
            appendFormattedValue(entry.second);
        }
        appendOutput("}");
        return;
    }
    if (value.isFunction()) {
        appendOutput("<function ");
        appendOutput(value.asFunction().def ? value.asFunction().def->name : "?");
        appendOutput(">");
        return;
    }
    if (value.isPtr()) {
        const PointerValue& p = value.asPtr();
        appendOutput("ptr(");
        char buf[32];
        auto res = std::to_chars(buf, buf + sizeof(buf), p.id);
        if (res.ec == std::errc()) {
            appendOutput(std::string_view(buf, static_cast<size_t>(res.ptr - buf)));
        } else {
            appendOutput(std::to_string(p.id));
        }
        appendOutput(":");
        res = std::to_chars(buf, buf + sizeof(buf), p.generation);
        if (res.ec == std::errc()) {
            appendOutput(std::string_view(buf, static_cast<size_t>(res.ptr - buf)));
        } else {
            appendOutput(std::to_string(p.generation));
        }
        appendOutput(")");
        return;
    }
    if (value.isHandle()) {
        appendOutput("handle(");
        char buf[32];
        auto res = std::to_chars(buf, buf + sizeof(buf), value.asHandle().id);
        if (res.ec == std::errc()) {
            appendOutput(std::string_view(buf, static_cast<size_t>(res.ptr - buf)));
        } else {
            appendOutput(std::to_string(value.asHandle().id));
        }
        appendOutput(")");
        return;
    }
    appendOutput("?");
}

template <typename Fn>
auto Interpreter::withDataPoint(RiskPointKind kind, int line, int col, Fn&& fn)
    -> decltype(fn()) {
    if (dataCollector_ == nullptr) return fn();
    dataCollector_->pushPoint(currentFunctionName(), kind, line, col);
    try {
        using Result = decltype(fn());
        if constexpr (std::is_void_v<Result>) {
            fn();
            flushOutput();
            dataCollector_->completePoint();
        } else {
            Result result = fn();
            flushOutput();
            dataCollector_->completePoint();
            return result;
        }
    } catch (const SysExitSignal&) {
        flushOutput();
        throw;
    } catch (const RahaError& error) {
        flushOutput();
        dataCollector_->failPoint(error);
        throw;
    } catch (const std::exception& error) {
        flushOutput();
        dataCollector_->failPointInternal(error.what());
        throw;
    } catch (...) {
        flushOutput();
        dataCollector_->failPointInternal("unknown internal error");
        throw;
    }
}

void Interpreter::fail(int line, int col, const std::string& message) const {
    flushOutput();
    throw RahaError(ErrorPhase::Runtime, line, col, message);
}

std::string Interpreter::currentFunctionName() const {
    if (functionStack_.empty()) return {};
    return functionStack_.back();
}

PointerStatus Interpreter::pointerStatus(const Value& value) const {
    if (!value.isPtr()) return PointerStatus::NotPointer;
    const PointerValue& pointer = value.asPtr();
    if (pointer.id == 0 || pointer.id > cells_.size()) return PointerStatus::Invalid;
    const Cell& cell = cells_[static_cast<size_t>(pointer.id - 1)];
    if (!cell.alive || cell.generation != pointer.generation) return PointerStatus::Dangling;
    return PointerStatus::Valid;
}

Interpreter::MemoryReservation* Interpreter::findReservation(const Value& handle) {
    if (!handle.isHandle()) return nullptr;
    auto it = reservations_.find(handle.asHandle().id);
    if (it == reservations_.end()) return nullptr;
    return &it->second;
}

void Interpreter::bindAllocation(const Value& value, const std::string& variable, bool autofree,
                                 int line, int col) {
    MemoryReservation* reservation = findReservation(value);
    if (reservation == nullptr) return;
    if (autofree) {
        reservation->autofree = true;
        reservation->autofreeLine = line;
        reservation->autofreeCol = col;
        reservation->variable = variable;
        return;
    }
    if (reservation->variable.empty()) reservation->variable = variable;
}

Value Interpreter::allocateHandle(const Value& sizeValue, int line, int col) {
    if (!sizeValue.isInteger()) {
        fail(line, col, "alloc size must be an integer (got: " +
                            std::string(valueTypeName(sizeValue)) + ")");
    }
    std::uint64_t size = 0;
    if (sizeValue.isInt()) {
        long long amount = sizeValue.asInt();
        if (amount <= 0) {
            fail(line, col,
                 "alloc size must be greater than 0 (got: " + std::to_string(amount) + ")");
        }
        size = static_cast<std::uint64_t>(amount);
    } else {
        unsigned long long amount = sizeValue.asUInt();
        if (amount == 0) {
            fail(line, col, "alloc size must be greater than 0 (got: 0)");
        }
        size = static_cast<std::uint64_t>(amount);
    }
    MemoryReservation reservation;
    reservation.id = nextHandleId_++;
    reservation.size = size;
    reservation.line = line;
    reservation.col = col;
    reservation.functionName = currentFunctionName();
    const std::uint64_t id = reservation.id;
    reservations_[id] = std::move(reservation);
    return Value(HandleValue{id});
}

void Interpreter::freeHandle(const Value& handleValue, int line, int col) {
    if (!handleValue.isHandle()) {
        guardChecker_.checkInvalidFree("cannot free non-Handle value (got: " +
                                           std::string(valueTypeName(handleValue)) + ")",
                                       line, col, currentFunctionName());
    }
    auto it = reservations_.find(handleValue.asHandle().id);
    if (it == reservations_.end()) {
        guardChecker_.checkInvalidFree("handle was never allocated", line, col,
                                       currentFunctionName());
    }
    if (it->second.freed) {
        guardChecker_.checkInvalidFree("double free of handle", line, col,
                                       currentFunctionName());
    }
    it->second.freed = true;
    it->second.released = true;
}

void Interpreter::cleanupLeaks() {
    if (dataCollector_ != nullptr) {
        for (const auto& entry : reservations_) {
            const MemoryReservation& reservation = entry.second;
            if (reservation.freed) continue;
            if (reservation.autofree) {
                const int line = reservation.autofreeLine != 0 ? reservation.autofreeLine
                                                               : reservation.line;
                const int col = reservation.autofreeCol != 0 ? reservation.autofreeCol
                                                             : reservation.col;
                dataCollector_->recordLeak(reservation.functionName, RiskPointKind::Autofree,
                                           line, col, reservation.size);
            } else {
                dataCollector_->recordLeak(reservation.functionName, RiskPointKind::Alloc,
                                           reservation.line, reservation.col, reservation.size);
            }
        }
    }
    if (!gcEnabled_) return;
    std::ostream& warn = warnings_ != nullptr ? *warnings_ : std::cerr;
    for (auto& entry : reservations_) {
        MemoryReservation& reservation = entry.second;
        if (reservation.freed) continue;
        if (reservation.autofree) {
            warn << "[leak] line " << reservation.line << ": autofree variable '"
                 << reservation.variable << "' (" << reservation.size
                 << " bytes) was not freed; freed by cleanup\n";
        } else if (!reservation.variable.empty()) {
            warn << "[leak] line " << reservation.line << ": allocated " << reservation.size
                 << " bytes (variable '" << reservation.variable
                 << "'), never freed; freed by cleanup\n";
        } else {
            warn << "[leak] line " << reservation.line << ": allocated " << reservation.size
                 << " bytes (unnamed handle), never freed; freed by cleanup\n";
        }
        if (!gcWarnOnly_) {
            reservation.freed = true;
            reservation.released = true;
        }
    }
}

void Interpreter::closeOpenFileHandles() {
    for (const auto& entry : fileHandles_) {
        platform::sysClose(entry.first);
    }
    fileHandles_.clear();
}

void Interpreter::closeOpenWindows() {
    for (long long handle : windowHandles_) {
        platform::sysDestroyWindow(handle);
    }
    windowHandles_.clear();
}

void Interpreter::closeOpenSockets() {
    for (long long handle : socketHandles_) {
        platform::sysNetClose(handle);
    }
    socketHandles_.clear();
}

void Interpreter::closeOpenDatabases() {
    database::closeAll();
    databaseHandles_.clear();
}

void Interpreter::restoreTerminal() { platform::sysTermRestore(); }

[[noreturn]] void Interpreter::sysGuardFail(const std::string& operation,
                                            const std::string& reason, int line,
                                            int col) const {
    flushOutput();
    std::string where = "at top level";
    if (!functionStack_.empty()) {
        where = "in function '" + functionStack_.back() + "'";
    }
    throw RahaError(ErrorPhase::Guard, line, col,
                    operation + " guard failed " + where + ": " + reason);
}

void Interpreter::noteEffect(const std::string& effect) {
    if (dataCollector_ != nullptr) dataCollector_->recordEffect(effect);
}

std::string Interpreter::effectiveStartName(const Program& program,
                                            const std::string& cliStart) {
    if (!cliStart.empty()) return cliStart;
    return program.startPointName();
}

std::uint64_t Interpreter::createCell(const std::string& name, const Value& value,
                                      bool fixed, DeclaredTypeKind lock, bool initialized) {
    if (!freeCells_.empty()) {
        const std::size_t index = freeCells_.back();
        freeCells_.pop_back();
        Cell& cell = cells_[index];
        cell.value = value;
        cell.alive = true;
        cell.initialized = initialized;
        cell.fixed = fixed;
        cell.lock = lock;
        ++cell.generation;
        cell.name = name;
        return static_cast<std::uint64_t>(index + 1);
    }
    Cell cell;
    cell.value = value;
    cell.alive = true;
    cell.initialized = initialized;
    cell.fixed = fixed;
    cell.lock = lock;
    cell.generation = 1;
    cell.name = name;
    cells_.push_back(std::move(cell));
    return static_cast<std::uint64_t>(cells_.size());
}

void Interpreter::declareVariable(const std::shared_ptr<Environment>& env,
                                  const std::string& name, const Value& value, bool fixed,
                                  DeclaredTypeKind lock, int slot) {
    std::uint64_t id = createCell(name, value, fixed, lock);
    env->cells.push_back(id);
    env->symbols[name] = Symbol::makeVariable(id);
    if (slot >= 0) storeSlot(*env, slot, id);
}

Interpreter::Cell* Interpreter::cellForSlot(Environment* env, int depth, int slot,
                                            std::uint64_t* cellIdOut) {
    if (env == nullptr || depth < 0 || slot < 0) return nullptr;
    Environment* target = env;
    for (int i = 0; i < depth; ++i) {
        if (target->parent == nullptr) return nullptr;
        target = target->parent.get();
    }
    if (static_cast<size_t>(slot) >= target->slots.size()) return nullptr;
    const std::uint64_t id = target->slots[static_cast<size_t>(slot)];
    if (id == 0 || id > cells_.size()) return nullptr;
    Cell& cell = cells_[static_cast<size_t>(id - 1)];
    if (!cell.alive) return nullptr;
    if (cellIdOut != nullptr) *cellIdOut = id;
    return &cell;
}

void Interpreter::storeSlot(Environment& env, int slot, std::uint64_t cellId) {
    if (slot < 0) return;
    if (static_cast<size_t>(slot) >= env.slots.size()) {
        env.slots.resize(static_cast<size_t>(slot) + 1, 0);
    }
    env.slots[static_cast<size_t>(slot)] = cellId;
}

Interpreter::Cell& Interpreter::cellForSymbol(const Symbol& sym, int line, int col) {
    if (sym.kind != Symbol::Kind::Variable) {
        fail(line, col, "symbol is not a variable");
    }
    std::uint64_t id = sym.var.cell;
    if (id == 0 || id > cells_.size()) {
        fail(line, col, "invalid variable storage cell");
    }
    Cell& cell = cells_[static_cast<size_t>(id - 1)];
    if (!cell.alive) {
        fail(line, col, "variable '" + cell.name + "' is no longer alive");
    }
    return cell;
}

Value Interpreter::readCellValue(Cell& cell, int line, int col) {
    if (!cell.initialized) return recovery_.uninitializedShared(cell.name, line, col);
    return cell.value;
}

void Interpreter::releaseEnvironmentCells(Environment& env) {
    for (std::uint64_t id : env.cells) {
        if (id == 0 || id > cells_.size()) continue;
        Cell& cell = cells_[static_cast<size_t>(id - 1)];
        if (cell.alive) {
            cell.alive = false;
            cell.initialized = true;
            ++cell.generation;
            cell.value = Value(0LL);
            freeCells_.push_back(static_cast<std::size_t>(id - 1));
        }
    }
    env.cells.clear();
    env.slots.clear();
}

void Interpreter::assignCell(Cell& cell, const Value& value, int line, int col) {
    if ((cell.value.isPtr() && value.isHandle()) ||
        (cell.value.isHandle() && value.isPtr())) {
        fail(line, col,
             "type mismatch: cannot mix Handle and ptr values in assignment to '" +
                 cell.name + "'");
    }
    if (cell.fixed) {
        cell.value = convertToDeclared(cell.lock, value, cell.name, line, col);
    } else {
        cell.value = value;
    }
    cell.initialized = true;
}

Interpreter::Cell& Interpreter::derefCell(const Value& pointerValue, int line, int col) {
    if (pointerValue.isHandle()) {
        fail(line, col,
             "dereference (*) is not allowed on Handle values (Handle is not a pointer; got: handle)");
    }
    if (guardsEnabled_) {
        guardChecker_.checkDereference(pointerValue, pointerStatus(pointerValue), line, col,
                                       currentFunctionName());
    }
    if (!pointerValue.isPtr()) {
        fail(line, col, "invalid pointer dereference: value is not a pointer (got: " +
                            std::string(valueTypeName(pointerValue)) + ")");
    }
    PointerValue pointer = pointerValue.asPtr();
    if (pointer.id == 0 || pointer.id > cells_.size()) {
        fail(line, col, "invalid pointer dereference: pointer target does not exist");
    }
    Cell& cell = cells_[static_cast<size_t>(pointer.id - 1)];
    if (!cell.alive || cell.generation != pointer.generation) {
        fail(line, col,
             "invalid pointer dereference (dangling pointer): pointer target is no longer alive");
    }
    return cell;
}

void Interpreter::run(const Program& program, const std::string& cliStart) {
    restoreTerminal();
    closeOpenSockets();
    closeOpenFileHandles();
    closeOpenWindows();
    fileHandles_.clear();
    processHandles_.clear();
    windowHandles_.clear();
    socketHandles_.clear();
    databaseHandles_.clear();
    cells_.clear();
    freeCells_.clear();
    reservations_.clear();
    nextHandleId_ = 1;
    compiled_.clear();
    preconditions_.clear();
    functionStack_.clear();
    callDepth_ = 0;
    inTrustedStdlib_ = false;
    exitCode_ = 0;
    sysAccessEnabled_ = sysAccessCli_ || programRequestsSysAccess(program);
    if (dataCollector_ != nullptr) dataCollector_->beginRun();
    if (cachedPreconditions_ != nullptr) {
        for (const auto& report : *cachedPreconditions_) {
            preconditions_[report.functionName] = report;
        }
    } else {
        PreconditionAnalyzer preconditionAnalyzer;
        for (auto& report : preconditionAnalyzer.collect(program)) {
            preconditions_[report.functionName] = std::move(report);
        }
    }
    activeStartName_ = effectiveStartName(program, cliStart);
    try {
        if (activeStartName_.empty()) {
            runTopLevel(program);
        } else {
            runWithEntryPoint(program, activeStartName_);
        }
    } catch (const SysExitSignal& signal) {
        flushOutput();
        restoreTerminal();
        cleanupLeaks();
        if (dataCollector_ != nullptr) dataCollector_->beginRun();
        closeOpenSockets();
        closeOpenDatabases();
        closeOpenFileHandles();
        closeOpenWindows();
        processHandles_.clear();
        exitCode_ = signal.code;
        return;
    } catch (...) {
        flushOutput();
        restoreTerminal();
        closeOpenSockets();
        closeOpenDatabases();
        closeOpenFileHandles();
        closeOpenWindows();
        processHandles_.clear();
        throw;
    }
    flushOutput();
    restoreTerminal();
    cleanupLeaks();
    closeOpenFileHandles();
    closeOpenWindows();
    closeOpenSockets();
    closeOpenDatabases();
    processHandles_.clear();
}

void Interpreter::registerFunction(FuncDeclStmt& stmt,
                                   const std::shared_ptr<Environment>& env) {
    if (env->symbols.find(stmt.name) != env->symbols.end()) {
        fail(stmt.line, stmt.col, "name '" + stmt.name + "' is already defined in this scope");
    }
    auto def = std::make_shared<FunctionDef>();
    def->name = stmt.name;
    def->params = stmt.params;
    def->body = stmt.body.get();
    def->trustedStdlib = stmt.trustedStdlib;
    def->closure = env;
    env->symbols[stmt.name] = Symbol::makeFunction(std::move(def));
}

void Interpreter::runTopLevel(const Program& program) {
    auto global = std::make_shared<Environment>(ScopeKind::TopLevel);
    for (const auto& stmt : program.statements) {
        Flow f = executeStmt(*stmt, global);
        if (f.kind == Flow::Kind::Return) {
            fail(stmt->line, stmt->col, "return statement is not allowed at top level");
        }
    }
}

void Interpreter::runWithEntryPoint(const Program& program, const std::string& startName) {
    auto global = std::make_shared<Environment>(ScopeKind::TopLevel);
    for (const auto& stmt : program.statements) {
        if (auto* fn = dynamic_cast<FuncDeclStmt*>(stmt.get())) {
            registerFunction(*fn, global);
            continue;
        }
        if (auto* typed = dynamic_cast<TypedDeclStmt*>(stmt.get())) {
            executeStmt(*typed, global);
            continue;
        }
        if (auto* assign = dynamic_cast<AssignStmt*>(stmt.get())) {
            if (dynamic_cast<VarExpr*>(assign->target.get()) != nullptr) {
                executeStmt(*assign, global);
            }
            continue;
        }
        if (auto* autofree = dynamic_cast<AutofreeDeclStmt*>(stmt.get())) {
            executeStmt(*autofree, global);
            continue;
        }
    }
    Symbol* sym = global->find(startName);
    if (sym == nullptr) {
        fail(1, 1, "start function '" + startName + "' is not defined");
    }
    if (sym->kind != Symbol::Kind::Function) {
        fail(1, 1, "start target '" + startName + "' is not a function");
    }
    callUserFunction(*sym->func, {}, 1, 1);
}

std::shared_ptr<Interpreter::CompiledFunction> Interpreter::compileFunction(const Block& body) {
    Compiler compiler(*this);
    compiler.compileScopedBlock(body);
    compiler.finish();
    return std::make_shared<CompiledFunction>(std::move(compiler.cf));
}

std::shared_ptr<Interpreter::CompiledFunction> Interpreter::getCompiledFunction(
    const FunctionDef& def) {
    const Block* key = def.body;
    auto it = compiled_.find(key);
    if (it != compiled_.end()) return it->second;
    auto compiled = compileFunction(*def.body);
    compiled_[key] = compiled;
    return compiled;
}

Interpreter::Compiler::Compiler(Interpreter& interpreter) : interp(interpreter) {
    cf.paths.push_back(std::vector<int>{0});
    path.push_back(0);
}

int Interpreter::Compiler::newScope() { return nextScopeId++; }

int Interpreter::Compiler::currentPathId() {
    for (size_t i = 0; i < cf.paths.size(); ++i) {
        if (cf.paths[i] == path) return static_cast<int>(i);
    }
    cf.paths.push_back(path);
    return static_cast<int>(cf.paths.size() - 1);
}

int Interpreter::Compiler::emit(Instruction instr) {
    cf.code.push_back(std::move(instr));
    return static_cast<int>(cf.code.size() - 1);
}

void Interpreter::Compiler::compileBlockContents(const Block& block) {
    for (const auto& stmt : block.statements) compileStmt(*stmt);
}

void Interpreter::Compiler::compileScopedBlock(const Block& block) {
    int scope = newScope();
    Instruction enter;
    enter.op = Instruction::Op::EnterScope;
    enter.scopeId = scope;
    emit(enter);
    path.push_back(scope);
    compileBlockContents(block);
    path.pop_back();
    Instruction exit;
    exit.op = Instruction::Op::ExitScope;
    exit.scopeId = scope;
    emit(exit);
}

void Interpreter::Compiler::compileIf(IfStmt& stmt) {
    Instruction jf;
    jf.op = Instruction::Op::JumpIfFalse;
    jf.expr = stmt.cond.get();
    jf.line = stmt.cond->line;
    jf.col = stmt.cond->col;
    int jfIndex = emit(jf);

    compileScopedBlock(*stmt.thenBlock);

    Instruction endJump;
    endJump.op = Instruction::Op::Jump;
    int endJumpIndex = emit(endJump);

    cf.code[static_cast<size_t>(jfIndex)].target = static_cast<int>(cf.code.size());
    if (stmt.elseBranch) {
        if (auto* block = dynamic_cast<Block*>(stmt.elseBranch.get())) {
            compileScopedBlock(*block);
        } else if (auto* nested = dynamic_cast<IfStmt*>(stmt.elseBranch.get())) {
            compileIf(*nested);
        } else {
            interp.fail(stmt.line, stmt.col, "invalid else branch during compilation");
        }
    }
    cf.code[static_cast<size_t>(endJumpIndex)].target = static_cast<int>(cf.code.size());
}

void Interpreter::Compiler::compileWhile(WhileStmt& stmt) {
    int loopStart = static_cast<int>(cf.code.size());
    Instruction jf;
    jf.op = Instruction::Op::JumpIfFalse;
    jf.expr = stmt.cond.get();
    jf.line = stmt.cond->line;
    jf.col = stmt.cond->col;
    int jfIndex = emit(jf);

    compileScopedBlock(*stmt.body);

    Instruction back;
    back.op = Instruction::Op::Jump;
    back.target = loopStart;
    emit(back);
    cf.code[static_cast<size_t>(jfIndex)].target = static_cast<int>(cf.code.size());
}

void Interpreter::Compiler::compileForC(ForCStmt& stmt) {
    int loopScope = newScope();
    Instruction enter;
    enter.op = Instruction::Op::EnterLoopScope;
    enter.scopeId = loopScope;
    enter.name = stmt.var;
    enter.expr = stmt.init.get();
    enter.line = stmt.line;
    enter.col = stmt.col;
    enter.varSlot = stmt.varSlot;
    emit(enter);

    path.push_back(loopScope);
    int checkPc = static_cast<int>(cf.code.size());
    Instruction jf;
    jf.op = Instruction::Op::JumpIfFalse;
    jf.expr = stmt.cond.get();
    jf.line = stmt.cond->line;
    jf.col = stmt.cond->col;
    int jfIndex = emit(jf);

    compileScopedBlock(*stmt.body);

    Instruction update;
    update.op = Instruction::Op::ForCUpdate;
    update.expr = stmt.update.get();
    update.name = stmt.updateVar;
    update.line = stmt.update->line;
    update.col = stmt.update->col;
    update.varSlot = stmt.updateSlot;
    update.varDepth = stmt.updateDepth;
    emit(update);

    Instruction back;
    back.op = Instruction::Op::Jump;
    back.target = checkPc;
    emit(back);

    cf.code[static_cast<size_t>(jfIndex)].target = static_cast<int>(cf.code.size());
    path.pop_back();

    Instruction exit;
    exit.op = Instruction::Op::ExitScope;
    exit.scopeId = loopScope;
    emit(exit);
}

void Interpreter::Compiler::compileForIn(ForInStmt& stmt) {
    int loopId = cf.loopCount++;
    Instruction init;
    init.op = Instruction::Op::ForInit;
    init.loopId = loopId;
    init.loopMode = stmt.isRange() ? LoopState::Mode::Range : LoopState::Mode::Index;
    init.expr = stmt.collection.get();
    init.expr2 = stmt.rangeEnd.get();
    init.line = stmt.line;
    init.col = stmt.col;
    emit(init);

    int loopScope = newScope();
    Instruction enter;
    enter.op = Instruction::Op::EnterLoopScope;
    enter.scopeId = loopScope;
    enter.name = stmt.var;
    enter.line = stmt.line;
    enter.col = stmt.col;
    enter.varSlot = stmt.varSlot;
    emit(enter);

    path.push_back(loopScope);
    int checkPc = static_cast<int>(cf.code.size());
    Instruction check;
    check.op = Instruction::Op::ForCheck;
    check.loopId = loopId;
    check.name = stmt.var;
    check.line = stmt.line;
    check.col = stmt.col;
    check.varSlot = stmt.varSlot;
    int checkIndex = emit(check);

    compileScopedBlock(*stmt.body);

    Instruction advance;
    advance.op = Instruction::Op::ForAdvance;
    advance.loopId = loopId;
    emit(advance);

    Instruction back;
    back.op = Instruction::Op::Jump;
    back.target = checkPc;
    emit(back);

    cf.code[static_cast<size_t>(checkIndex)].target = static_cast<int>(cf.code.size());
    path.pop_back();

    Instruction exit;
    exit.op = Instruction::Op::ExitScope;
    exit.scopeId = loopScope;
    emit(exit);
}

void Interpreter::Compiler::compileForOf(ForOfStmt& stmt) {
    int loopId = cf.loopCount++;
    Instruction init;
    init.op = Instruction::Op::ForInit;
    init.loopId = loopId;
    init.loopMode = LoopState::Mode::Of;
    init.viaForeach = stmt.viaForeach;
    init.expr = stmt.collection.get();
    init.line = stmt.line;
    init.col = stmt.col;
    emit(init);

    int loopScope = newScope();
    Instruction enter;
    enter.op = Instruction::Op::EnterLoopScope;
    enter.scopeId = loopScope;
    enter.name = stmt.var;
    enter.line = stmt.line;
    enter.col = stmt.col;
    enter.varSlot = stmt.varSlot;
    emit(enter);

    path.push_back(loopScope);
    int checkPc = static_cast<int>(cf.code.size());
    Instruction check;
    check.op = Instruction::Op::ForCheck;
    check.loopId = loopId;
    check.name = stmt.var;
    check.line = stmt.line;
    check.col = stmt.col;
    check.varSlot = stmt.varSlot;
    int checkIndex = emit(check);

    compileScopedBlock(*stmt.body);

    Instruction advance;
    advance.op = Instruction::Op::ForAdvance;
    advance.loopId = loopId;
    emit(advance);

    Instruction back;
    back.op = Instruction::Op::Jump;
    back.target = checkPc;
    emit(back);

    cf.code[static_cast<size_t>(checkIndex)].target = static_cast<int>(cf.code.size());
    path.pop_back();

    Instruction exit;
    exit.op = Instruction::Op::ExitScope;
    exit.scopeId = loopScope;
    emit(exit);
}

void Interpreter::Compiler::compileStmt(Stmt& stmt) {
    if (auto* block = dynamic_cast<Block*>(&stmt)) {
        compileScopedBlock(*block);
        return;
    }
    if (auto* s = dynamic_cast<IfStmt*>(&stmt)) {
        compileIf(*s);
        return;
    }
    if (auto* s = dynamic_cast<WhileStmt*>(&stmt)) {
        compileWhile(*s);
        return;
    }
    if (auto* s = dynamic_cast<ForCStmt*>(&stmt)) {
        compileForC(*s);
        return;
    }
    if (auto* s = dynamic_cast<ForInStmt*>(&stmt)) {
        compileForIn(*s);
        return;
    }
    if (auto* s = dynamic_cast<ForOfStmt*>(&stmt)) {
        compileForOf(*s);
        return;
    }
    if (auto* s = dynamic_cast<LabelStmt*>(&stmt)) {
        if (cf.labels.find(s->name) != cf.labels.end()) {
            interp.fail(s->line, s->col, "duplicate label '" + s->name + "'");
        }
        cf.labels[s->name] = {static_cast<int>(cf.code.size()), currentPathId()};
        return;
    }
    if (auto* s = dynamic_cast<GotoStmt*>(&stmt)) {
        Instruction instr;
        instr.op = Instruction::Op::Goto;
        instr.name = s->name;
        instr.line = s->line;
        instr.col = s->col;
        int index = emit(instr);
        pendingGotos.push_back({index, s->name, s->line, s->col});
        return;
    }
    if (dynamic_cast<StartPointDecl*>(&stmt)) return;
    if (dynamic_cast<AccessibleMemoryDecl*>(&stmt)) return;
    if (dynamic_cast<SysAccessDecl*>(&stmt)) return;
    if (dynamic_cast<ImportStmt*>(&stmt)) return;
    if (auto* s = dynamic_cast<FuncDeclStmt*>(&stmt)) {
        interp.fail(s->line, s->col, "function definitions are only allowed at top level");
    }
    if (dynamic_cast<AssignStmt*>(&stmt) || dynamic_cast<TypedDeclStmt*>(&stmt) ||
        dynamic_cast<AutofreeDeclStmt*>(&stmt) || dynamic_cast<ReturnStmt*>(&stmt) ||
        dynamic_cast<ExprStmt*>(&stmt)) {
        Instruction instr;
        instr.op = Instruction::Op::ExecStmt;
        instr.stmt = &stmt;
        instr.line = stmt.line;
        instr.col = stmt.col;
        emit(instr);
        return;
    }
    interp.fail(stmt.line, stmt.col, "unknown statement during function compilation");
}

void Interpreter::Compiler::finish() {
    for (const auto& pending : pendingGotos) {
        auto it = cf.labels.find(pending.label);
        if (it == cf.labels.end()) {
            interp.fail(pending.line, pending.col,
                        "goto target label '" + pending.label + "' is not defined");
        }
        cf.code[static_cast<size_t>(pending.index)].target = it->second.first;
        cf.code[static_cast<size_t>(pending.index)].pathId = it->second.second;
    }
}

Interpreter::CallResult Interpreter::executeCompiledFunction(
    const FunctionDef& def, const std::shared_ptr<Environment>& callEnv) {
    auto cf = getCompiledFunction(def);

    struct Frame {
        std::vector<std::shared_ptr<Environment>> envs;
        std::vector<int> path;
        std::vector<LoopState> loops;
    };
    Frame frame;
    frame.envs.push_back(callEnv);
    frame.path.push_back(0);
    frame.loops.resize(static_cast<size_t>(cf->loopCount));

    struct Cleanup {
        Interpreter* self;
        Frame* frame;
        ~Cleanup() {
            for (auto it = frame->envs.rbegin(); it != frame->envs.rend(); ++it) {
                self->releaseEnvironmentCells(**it);
            }
        }
    } cleanup{this, &frame};

    auto currentEnv = [&]() -> const std::shared_ptr<Environment>& {
        return frame.envs.back();
    };

    int pc = 0;
    while (pc < static_cast<int>(cf->code.size())) {
        Instruction& instr = cf->code[static_cast<size_t>(pc)];
        switch (instr.op) {
            case Instruction::Op::ExecStmt: {
                Flow flow = executeStmt(*instr.stmt, currentEnv());
                if (flow.kind == Flow::Kind::Return) {
                    CallResult result;
                    result.hasValue = flow.hasValue;
                    if (flow.hasValue) result.value = std::move(flow.value);
                    return result;
                }
                ++pc;
                break;
            }
            case Instruction::Op::Jump:
                pc = instr.target;
                break;
            case Instruction::Op::JumpIfFalse: {
                Value cond = eval(*instr.expr, currentEnv());
                if (!truthy(cond, instr.expr->line, instr.expr->col)) {
                    pc = instr.target;
                } else {
                    ++pc;
                }
                break;
            }
            case Instruction::Op::EnterScope: {
                auto env = std::make_shared<Environment>(ScopeKind::Block, currentEnv());
                frame.envs.push_back(env);
                frame.path.push_back(instr.scopeId);
                ++pc;
                break;
            }
            case Instruction::Op::ExitScope: {
                if (frame.envs.size() > 1) {
                    releaseEnvironmentCells(*frame.envs.back());
                    frame.envs.pop_back();
                    frame.path.pop_back();
                }
                ++pc;
                break;
            }
            case Instruction::Op::EnterLoopScope: {
                Value initValue(0LL);
                if (instr.expr != nullptr) initValue = eval(*instr.expr, currentEnv());
                auto env = std::make_shared<Environment>(ScopeKind::Block, currentEnv());
                frame.envs.push_back(env);
                frame.path.push_back(instr.scopeId);
                declareVariable(env, instr.name, initValue, false, DeclaredTypeKind::Int,
                                instr.varSlot);
                ++pc;
                break;
            }
            case Instruction::Op::ForCUpdate: {
                Value value = eval(*instr.expr, currentEnv());
                assignPlain(currentEnv(), instr.name, value, instr.expr->line, instr.expr->col,
                            instr.varSlot, instr.varDepth);
                ++pc;
                break;
            }
            case Instruction::Op::ForInit: {
                LoopState state;
                state.mode = instr.loopMode;
                state.active = true;
                if (instr.loopMode == LoopState::Mode::Range) {
                    Value startValue = eval(*instr.expr, currentEnv());
                    Value endValue = eval(*instr.expr2, currentEnv());
                    state.current = rangeBound(startValue, instr.expr->line, instr.expr->col,
                                               "start");
                    state.end = rangeBound(endValue, instr.expr2->line, instr.expr2->col, "end");
                } else if (instr.loopMode == LoopState::Mode::Index) {
                    Value collection = eval(*instr.expr, currentEnv());
                    if (!collection.isArray()) {
                        fail(instr.expr->line, instr.expr->col,
                             "for-in is only allowed on arrays or ranges (got: " +
                                 std::string(valueTypeName(collection)) + ")");
                    }
                    state.collection = collection;
                    state.index = 0;
                } else {
                    Value collection = eval(*instr.expr, currentEnv());
                    if (!collection.isArray()) {
                        std::string op = instr.viaForeach ? "foreach (for-of)" : "for-of";
                        fail(instr.expr->line, instr.expr->col,
                             op + " is only allowed on arrays (got: " +
                                 std::string(valueTypeName(collection)) + ")");
                    }
                    state.collection = collection;
                    state.index = 0;
                }
                frame.loops[static_cast<size_t>(instr.loopId)] = std::move(state);
                ++pc;
                break;
            }
            case Instruction::Op::ForCheck: {
                LoopState& state = frame.loops[static_cast<size_t>(instr.loopId)];
                if (!state.active) {
                    pc = instr.target;
                    break;
                }
                Value value(0LL);
                if (state.mode == LoopState::Mode::Range) {
                    if (state.current >= state.end) {
                        pc = instr.target;
                        break;
                    }
                    value = Value(state.current);
                } else {
                    auto arr = state.collection.asArray();
                    if (state.index >= arr->elements.size()) {
                        pc = instr.target;
                        break;
                    }
                    if (state.mode == LoopState::Mode::Index) {
                        value = Value(static_cast<long long>(state.index));
                    } else {
                        value = arr->elements[state.index];
                    }
                }
                auto loopEnv = currentEnv();
                if (instr.varSlot >= 0) {
                    if (Cell* cell = cellForSlot(loopEnv.get(), 0, instr.varSlot)) {
                        assignCell(*cell, value, instr.line, instr.col);
                        ++pc;
                        break;
                    }
                }
                auto it = loopEnv->symbols.find(instr.name);
                if (it == loopEnv->symbols.end()) {
                    declareVariable(loopEnv, instr.name, value, false, DeclaredTypeKind::Int,
                                    instr.varSlot);
                } else if (it->second.kind == Symbol::Kind::Function) {
                    fail(instr.line, instr.col, "cannot use function '" + instr.name +
                                                   "' as loop variable");
                } else {
                    assignCell(cellForSymbol(it->second, instr.line, instr.col), value,
                               instr.line, instr.col);
                }
                ++pc;
                break;
            }
            case Instruction::Op::ForAdvance: {
                LoopState& state = frame.loops[static_cast<size_t>(instr.loopId)];
                if (state.active) {
                    if (state.mode == LoopState::Mode::Range) {
                        if (state.current != LLONG_MAX) ++state.current;
                    } else {
                        ++state.index;
                    }
                }
                ++pc;
                break;
            }
            case Instruction::Op::Goto: {
                withDataPoint(RiskPointKind::Goto, instr.line, instr.col, [&]() {
                    const std::vector<int>& targetPath =
                        cf->paths[static_cast<size_t>(instr.pathId)];
                    size_t common = 0;
                    while (common < frame.path.size() && common < targetPath.size() &&
                           frame.path[common] == targetPath[common]) {
                        ++common;
                    }
                    while (frame.path.size() > common) {
                        releaseEnvironmentCells(*frame.envs.back());
                        frame.envs.pop_back();
                        frame.path.pop_back();
                    }
                    for (size_t i = common; i < targetPath.size(); ++i) {
                        auto env = std::make_shared<Environment>(ScopeKind::Block, currentEnv());
                        frame.envs.push_back(env);
                        frame.path.push_back(targetPath[i]);
                    }
                    pc = instr.target;
                });
                break;
            }
        }
    }
    return {};
}

Interpreter::CallResult Interpreter::callUserFunction(const FunctionDef& def,
                                                      const std::vector<Value>& args,
                                                      int line, int col) {
    if (callDepth_ >= kMaxCallDepth) {
        fail(line, col, "maximum function call depth (" + std::to_string(kMaxCallDepth) +
                            ") exceeded (infinite recursion?)");
    }
    if (args.size() != def.params.size()) {
        fail(line, col, "function '" + def.name + "' expects " +
                            std::to_string(def.params.size()) +
                            (def.params.size() == 1 ? " argument, but got "
                                                    : " arguments, but got ") +
                            std::to_string(args.size()));
    }
    struct DepthGuard {
        int& depth;
        ~DepthGuard() { --depth; }
    } guard{callDepth_};
    ++callDepth_;

    std::vector<Value> boundValues;
    boundValues.reserve(def.params.size());
    std::map<std::string, Value> argumentValues;
    std::map<std::string, PointerStatus> pointerStatuses;
    for (size_t i = 0; i < def.params.size(); ++i) {
        const Param& param = def.params[i];
        Value bound = param.hasType
                          ? convertToDeclared(param.type, args[i], param.name, line, col,
                                              "parameter")
                          : args[i];
        boundValues.push_back(bound);
        argumentValues[param.name] = bound;
        pointerStatuses[param.name] = pointerStatus(bound);
    }

    if (guardsEnabled_ && !def.trustedStdlib) {
        auto preconditionIt = preconditions_.find(def.name);
        if (preconditionIt != preconditions_.end()) {
            guardChecker_.checkEntry(preconditionIt->second, argumentValues, pointerStatuses,
                                     line, col);
        }
    }

    auto callEnv = std::make_shared<Environment>(ScopeKind::Function, def.closure);
    for (size_t i = 0; i < def.params.size(); ++i) {
        const Param& param = def.params[i];
        if (param.hasType) {
            declareVariable(callEnv, param.name, boundValues[i], param.fixed, param.type,
                            param.slot);
        } else {
            declareVariable(callEnv, param.name, boundValues[i], false,
                            DeclaredTypeKind::Int, param.slot);
        }
    }

    struct FunctionNameGuard {
        std::vector<std::string>& stack;
        explicit FunctionNameGuard(std::vector<std::string>& target, const std::string& name)
            : stack(target) {
            stack.push_back(name);
        }
        ~FunctionNameGuard() { stack.pop_back(); }
    } functionNameGuard{functionStack_, def.name};

    struct TrustedGuard {
        bool& flag;
        bool previous;
        TrustedGuard(bool& target, bool trusted) : flag(target), previous(target) {
            if (trusted) flag = true;
        }
        ~TrustedGuard() { flag = previous; }
    } trustedGuard{inTrustedStdlib_, def.trustedStdlib};

    return executeCompiledFunction(def, callEnv);
}

Interpreter::Flow Interpreter::executeBlock(const Block& block,
                                            const std::shared_ptr<Environment>& parent) {
    auto env = std::make_shared<Environment>(ScopeKind::Block, parent);
    for (const auto& stmt : block.statements) {
        Flow f = executeStmt(*stmt, env);
        if (f.kind == Flow::Kind::Return) {
            releaseEnvironmentCells(*env);
            return f;
        }
    }
    releaseEnvironmentCells(*env);
    return Flow{};
}

Interpreter::Flow Interpreter::executeStmt(Stmt& stmt,
                                           const std::shared_ptr<Environment>& env) {
    if (auto* block = dynamic_cast<Block*>(&stmt)) {
        return executeBlock(*block, env);
    }

    if (auto* s = dynamic_cast<AssignStmt*>(&stmt)) {
        if (s->kind == AssignKind::SharedUninitialized) {
            auto* targetVar = dynamic_cast<VarExpr*>(s->target.get());
            if (!targetVar) {
                fail(s->line, s->col, "shared declaration target must be a variable");
            }
            const std::string& name = targetVar->name;
            Environment* target = env->sharedTarget();
            auto it = target->symbols.find(name);
            if (it != target->symbols.end()) {
                if (it->second.kind == Symbol::Kind::Function) {
                    fail(s->line, s->col, "name '" + name + "' is already defined as a function");
                }
                fail(s->line, s->col, "redefinition of variable '" + name +
                                          "' with shared declaration is not allowed in the target scope");
            }
            std::uint64_t id = createCell(name, Value(0LL), false, DeclaredTypeKind::Int, false);
            target->cells.push_back(id);
            target->symbols[name] = Symbol::makeVariable(id);
            if (targetVar->slot >= 0) storeSlot(*target, targetVar->slot, id);
            return Flow{};
        }
        Value rhs = eval(*s->value, env);
        if (s->kind == AssignKind::AddAssign) {
            if (auto* targetVar = dynamic_cast<VarExpr*>(s->target.get())) {
                Cell* targetCell = nullptr;
                if (targetVar->slot >= 0) {
                    targetCell = cellForSlot(env.get(), targetVar->depth, targetVar->slot);
                }
                if (targetCell == nullptr) {
                    Symbol* sym = env->find(targetVar->name);
                    if (sym != nullptr) {
                        if (sym->kind == Symbol::Kind::Function) {
                            fail(s->line, s->col,
                                 "cannot assign to function '" + targetVar->name + "'");
                        }
                        targetCell = &cellForSymbol(*sym, s->line, s->col);
                    }
                }
                if (targetCell == nullptr) {
                    assignPlain(env, targetVar->name, rhs, s->line, s->col, targetVar->slot,
                                targetVar->depth);
                    return Flow{};
                }
                Value current = readCellValue(*targetCell, s->line, s->col);
                Value sum = addValues(current, rhs, s->line, s->col);
                bindAllocation(sum, targetVar->name, false);
                assignCell(*targetCell, sum, s->line, s->col);
                return Flow{};
            }
            if (auto* deref = dynamic_cast<DerefExpr*>(s->target.get())) {
                return withDataPoint(RiskPointKind::Dereference, deref->line, deref->col,
                                     [&]() -> Flow {
                    Value pointer = eval(*deref->operand, env);
                    Cell& cell = derefCell(pointer, deref->line, deref->col);
                    if (rhs.isPtr()) {
                        fail(s->line, s->col,
                             "type mismatch: cannot assign a pointer through dereference (pointer-to-pointer is not supported)");
                    }
                    if (rhs.isArray() || rhs.isMap() || rhs.isFunction()) {
                        fail(s->line, s->col,
                             "type mismatch: cannot assign an " +
                                 std::string(valueTypeName(rhs)) +
                                 " through pointer dereference (pointers refer to scalar variables)");
                    }
                    if (rhs.isHandle()) {
                        fail(s->line, s->col,
                             "type mismatch: cannot assign a Handle through pointer dereference (Handle is not a pointer target)");
                    }
                    Value current = readCellValue(cell, s->line, s->col);
                    Value sum = addValues(current, rhs, s->line, s->col);
                    assignCell(cell, sum, s->line, s->col);
                    return Flow{};
                });
            }
            if (auto* ix = dynamic_cast<IndexExpr*>(s->target.get())) {
                Value target = eval(*ix->target, env);
                Value index = eval(*ix->index, env);
                if (target.isMap()) {
                    if (!index.isString()) {
                        fail(ix->index->line, ix->index->col,
                             "map index must be string (got: " +
                                 std::string(valueTypeName(index)) + ")");
                    }
                    auto& entries = target.asMap()->entries;
                    auto it = entries.find(index.asString());
                    if (it == entries.end()) {
                        fail(s->line, s->col,
                             "map key '" + index.asString() + "' is not defined");
                    }
                    Value sum = addValues(it->second, rhs, s->line, s->col);
                    it->second = sum;
                    return Flow{};
                }
                if (target.isArray()) {
                    auto arr = target.asArray();
                    unsigned long long idx =
                        arrayIndex(index, arr->elements.size(), ix->line, ix->col);
                    Value& slot = arr->elements[static_cast<size_t>(idx)];
                    slot = addValues(slot, rhs, s->line, s->col);
                    return Flow{};
                }
                if (target.isString()) {
                    fail(s->line, s->col, "cannot assign to a string index (strings are immutable)");
                }
                fail(ix->target->line, ix->target->col,
                     "index assignment is only allowed on arrays or maps (got: " +
                         std::string(valueTypeName(target)) + ")");
            }
            fail(s->line, s->col,
                 "invalid += assignment target (expected a variable, index, or *pointer)");
        }
        if (s->kind == AssignKind::SharedAssign || s->kind == AssignKind::SharedDeclare) {
            auto* targetVar = dynamic_cast<VarExpr*>(s->target.get());
            if (!targetVar) {
                fail(s->line, s->col, "shared assignment target must be a variable");
            }
            const std::string& name = targetVar->name;
            Environment* target = env->sharedTarget();
            auto it = target->symbols.find(name);
            if (s->kind == AssignKind::SharedDeclare) {
                if (it != target->symbols.end()) {
                    if (it->second.kind == Symbol::Kind::Function) {
                        fail(s->line, s->col, "name '" + name + "' is already defined as a function");
                    }
                    fail(s->line, s->col, "redefinition of variable '" + name +
                                              "' with shared := is not allowed in the target scope");
                }
                bindAllocation(rhs, name, false);
                std::uint64_t id = createCell(name, rhs, false, DeclaredTypeKind::Int);
                target->cells.push_back(id);
                target->symbols[name] = Symbol::makeVariable(id);
                if (targetVar->slot >= 0) storeSlot(*target, targetVar->slot, id);
            } else {
                bindAllocation(rhs, name, false);
                if (it == target->symbols.end()) {
                    std::uint64_t id = createCell(name, rhs, false, DeclaredTypeKind::Int);
                    target->cells.push_back(id);
                    target->symbols[name] = Symbol::makeVariable(id);
                    if (targetVar->slot >= 0) storeSlot(*target, targetVar->slot, id);
                } else if (it->second.kind == Symbol::Kind::Function) {
                    fail(s->line, s->col, "cannot assign to function '" + name + "'");
                } else {
                    assignCell(cellForSymbol(it->second, s->line, s->col), rhs, s->line, s->col);
                }
            }
            return Flow{};
        }
        if (s->kind == AssignKind::Declare) {
            auto* targetVar = dynamic_cast<VarExpr*>(s->target.get());
            if (!targetVar) fail(s->line, s->col, "declaration target must be a variable");
            const std::string& name = targetVar->name;
            if (env->symbols.find(name) != env->symbols.end()) {
                fail(s->line, s->col, "redefinition of variable '" + name +
                                          "' in the same scope is not allowed");
            }
            bindAllocation(rhs, name, false);
            declareVariable(env, name, rhs, false, DeclaredTypeKind::Int, targetVar->slot);
            return Flow{};
        }
        if (auto* ix = dynamic_cast<IndexExpr*>(s->target.get())) {
            Value target = eval(*ix->target, env);
            Value index = eval(*ix->index, env);
            if (target.isMap()) {
                if (!index.isString()) {
                    fail(ix->index->line, ix->index->col,
                         "map index must be string (got: " +
                             std::string(valueTypeName(index)) + ")");
                }
                target.asMap()->entries[index.asString()] = rhs;
                return Flow{};
            }
            if (target.isArray()) {
                auto arr = target.asArray();
                unsigned long long idx =
                    arrayIndex(index, arr->elements.size(), ix->line, ix->col);
                arr->elements[static_cast<size_t>(idx)] = rhs;
                return Flow{};
            }
            if (target.isString()) {
                fail(s->line, s->col, "cannot assign to a string index (strings are immutable)");
            }
            fail(ix->target->line, ix->target->col,
                 "index assignment is only allowed on arrays or maps (got: " +
                     std::string(valueTypeName(target)) + ")");
        }
        if (auto* targetVar = dynamic_cast<VarExpr*>(s->target.get())) {
            bindAllocation(rhs, targetVar->name, false);
            assignPlain(env, targetVar->name, rhs, s->line, s->col, targetVar->slot,
                        targetVar->depth);
            return Flow{};
        }
        if (auto* deref = dynamic_cast<DerefExpr*>(s->target.get())) {
            return withDataPoint(RiskPointKind::Dereference, deref->line, deref->col,
                                 [&]() -> Flow {
                Value pointer = eval(*deref->operand, env);
                Cell& cell = derefCell(pointer, deref->line, deref->col);
                if (rhs.isPtr()) {
                    fail(s->line, s->col,
                         "type mismatch: cannot assign a pointer through dereference (pointer-to-pointer is not supported)");
                }
                if (rhs.isArray() || rhs.isMap() || rhs.isFunction()) {
                    fail(s->line, s->col,
                         "type mismatch: cannot assign an " +
                             std::string(valueTypeName(rhs)) +
                             " through pointer dereference (pointers refer to scalar variables)");
                }
                if (rhs.isHandle()) {
                    fail(s->line, s->col,
                         "type mismatch: cannot assign a Handle through pointer dereference (Handle is not a pointer target)");
                }
                assignCell(cell, rhs, s->line, s->col);
                return Flow{};
            });
        }
        fail(s->line, s->col, "invalid assignment target");
    }

    if (auto* s = dynamic_cast<TypedDeclStmt*>(&stmt)) {
        if (s->type == DeclaredTypeKind::Ptr && s->pointerDepth > 1) {
            fail(s->line, s->col, "pointer-to-pointer is not supported in this stage");
        }
        Value init = eval(*s->init, env);
        if (env->symbols.find(s->name) != env->symbols.end()) {
            fail(s->line, s->col, "redefinition of variable '" + s->name +
                                      "' in the same scope is not allowed");
        }
        Value converted = convertToDeclared(s->type, init, s->name, s->line, s->col);
        bindAllocation(converted, s->name, false);
        declareVariable(env, s->name, converted, s->fixed, s->type, s->slot);
        return Flow{};
    }

    if (auto* s = dynamic_cast<AutofreeDeclStmt*>(&stmt)) {
        auto finishDecl = [&](const Value& init) -> Flow {
            if (env->symbols.find(s->name) != env->symbols.end()) {
                fail(s->line, s->col, "redefinition of variable '" + s->name +
                                          "' in the same scope is not allowed");
            }
            if (!init.isHandle()) {
                fail(s->line, s->col,
                     "type mismatch: autofree variable '" + s->name +
                         "' requires a Handle from alloc");
            }
            bindAllocation(init, s->name, true, s->line, s->col);
            declareVariable(env, s->name, init, false, DeclaredTypeKind::Handle, s->slot);
            return Flow{};
        };
        if (auto* call = dynamic_cast<CallExpr*>(s->init.get());
            call != nullptr && call->callee == "alloc") {
            return withDataPoint(RiskPointKind::Autofree, s->line, s->col,
                                 [&]() -> Flow {
                if (call->args.size() != 1) {
                    fail(call->line, call->col,
                         "built-in alloc expects 1 argument, but got " +
                             std::to_string(call->args.size()));
                }
                Value sizeValue = eval(*call->args[0], env);
                Value init = allocateHandle(sizeValue, call->line, call->col);
                return finishDecl(init);
            });
        }
        Value init = eval(*s->init, env);
        return finishDecl(init);
    }

    if (auto* s = dynamic_cast<IfStmt*>(&stmt)) {
        Value c = eval(*s->cond, env);
        if (truthy(c, s->cond->line, s->cond->col)) {
            return executeBlock(*s->thenBlock, env);
        }
        if (s->elseBranch) {
            if (auto* blk = dynamic_cast<Block*>(s->elseBranch.get())) {
                return executeBlock(*blk, env);
            }
            return executeStmt(*s->elseBranch, env);
        }
        return Flow{};
    }

    if (auto* s = dynamic_cast<WhileStmt*>(&stmt)) {
        while (true) {
            Value c = eval(*s->cond, env);
            if (!truthy(c, s->cond->line, s->cond->col)) break;
            Flow f = executeBlock(*s->body, env);
            if (f.kind == Flow::Kind::Return) return f;
        }
        return Flow{};
    }

    if (auto* s = dynamic_cast<ForCStmt*>(&stmt)) {
        Value initVal = eval(*s->init, env);
        auto loopEnv = std::make_shared<Environment>(ScopeKind::Block, env);
        declareVariable(loopEnv, s->var, initVal, false, DeclaredTypeKind::Int, s->varSlot);
        while (true) {
            Value c = eval(*s->cond, loopEnv);
            if (!truthy(c, s->cond->line, s->cond->col)) break;
            Flow f = executeBlock(*s->body, loopEnv);
            if (f.kind == Flow::Kind::Return) {
                releaseEnvironmentCells(*loopEnv);
                return f;
            }
            Value upd = eval(*s->update, loopEnv);
            assignPlain(loopEnv, s->updateVar, upd, s->update->line, s->update->col,
                        s->updateSlot, s->updateDepth);
        }
        releaseEnvironmentCells(*loopEnv);
        return Flow{};
    }

    if (auto* s = dynamic_cast<ForInStmt*>(&stmt)) {
        if (s->isRange()) {
            Value startVal = eval(*s->collection, env);
            Value endVal = eval(*s->rangeEnd, env);
            long long start = rangeBound(startVal, s->collection->line, s->collection->col, "start");
            long long end = rangeBound(endVal, s->rangeEnd->line, s->rangeEnd->col, "end");
            auto loopEnv = std::make_shared<Environment>(ScopeKind::Block, env);
            declareVariable(loopEnv, s->var, Value(0LL), false, DeclaredTypeKind::Int,
                            s->varSlot);
            std::uint64_t loopCellId = 0;
            if (cellForSlot(loopEnv.get(), 0, s->varSlot, &loopCellId) == nullptr) {
                loopCellId = 0;
            }
            for (long long i = start; i < end;) {
                if (loopCellId != 0) {
                    cells_[static_cast<size_t>(loopCellId - 1)].value = Value(i);
                } else {
                    cellForSymbol(loopEnv->symbols[s->var], s->line, s->col).value = Value(i);
                }
                Flow f = executeBlock(*s->body, loopEnv);
                if (f.kind == Flow::Kind::Return) {
                    releaseEnvironmentCells(*loopEnv);
                    return f;
                }
                if (i == LLONG_MAX) break;
                ++i;
            }
            releaseEnvironmentCells(*loopEnv);
            return Flow{};
        }
        Value coll = eval(*s->collection, env);
        if (!coll.isArray()) {
            fail(s->collection->line, s->collection->col,
                 "for-in is only allowed on arrays or ranges (got: " +
                     std::string(valueTypeName(coll)) + ")");
        }
        auto arr = coll.asArray();
        auto loopEnv = std::make_shared<Environment>(ScopeKind::Block, env);
        declareVariable(loopEnv, s->var, Value(0LL), false, DeclaredTypeKind::Int,
                        s->varSlot);
        std::uint64_t loopCellId = 0;
        if (cellForSlot(loopEnv.get(), 0, s->varSlot, &loopCellId) == nullptr) {
            loopCellId = 0;
        }
        for (size_t i = 0; i < arr->elements.size(); ++i) {
            if (loopCellId != 0) {
                cells_[static_cast<size_t>(loopCellId - 1)].value =
                    Value(static_cast<long long>(i));
            } else {
                cellForSymbol(loopEnv->symbols[s->var], s->line, s->col).value =
                    Value(static_cast<long long>(i));
            }
            Flow f = executeBlock(*s->body, loopEnv);
            if (f.kind == Flow::Kind::Return) {
                releaseEnvironmentCells(*loopEnv);
                return f;
            }
        }
        releaseEnvironmentCells(*loopEnv);
        return Flow{};
    }

    if (auto* s = dynamic_cast<ForOfStmt*>(&stmt)) {
        Value coll = eval(*s->collection, env);
        if (!coll.isArray()) {
            std::string op = s->viaForeach ? "foreach (for-of)" : "for-of";
            fail(s->collection->line, s->collection->col,
                 op + " is only allowed on arrays (got: " +
                     std::string(valueTypeName(coll)) + ")");
        }
        auto arr = coll.asArray();
        auto loopEnv = std::make_shared<Environment>(ScopeKind::Block, env);
        declareVariable(loopEnv, s->var, Value(0LL), false, DeclaredTypeKind::Int,
                        s->varSlot);
        std::uint64_t loopCellId = 0;
        if (cellForSlot(loopEnv.get(), 0, s->varSlot, &loopCellId) == nullptr) {
            loopCellId = 0;
        }
        for (size_t i = 0; i < arr->elements.size(); ++i) {
            Value elem = arr->elements[i];
            if (loopCellId != 0) {
                cells_[static_cast<size_t>(loopCellId - 1)].value = elem;
            } else {
                cellForSymbol(loopEnv->symbols[s->var], s->line, s->col).value = elem;
            }
            Flow f = executeBlock(*s->body, loopEnv);
            if (f.kind == Flow::Kind::Return) {
                releaseEnvironmentCells(*loopEnv);
                return f;
            }
        }
        releaseEnvironmentCells(*loopEnv);
        return Flow{};
    }

    if (auto* s = dynamic_cast<ReturnStmt*>(&stmt)) {
        Flow f;
        f.kind = Flow::Kind::Return;
        if (s->value) {
            f.hasValue = true;
            f.value = eval(*s->value, env);
        }
        return f;
    }

    if (auto* s = dynamic_cast<FuncDeclStmt*>(&stmt)) {
        registerFunction(*s, env);
        return Flow{};
    }

    if (auto* s = dynamic_cast<ExprStmt*>(&stmt)) {
        if (auto* call = dynamic_cast<CallExpr*>(s->expr.get())) {
            const RiskPointKind kind = callRiskKind(*call, env);
            withDataPoint(kind, call->line, call->col, [&]() { invokeCall(*call, env); });
        } else {
            eval(*s->expr, env);
        }
        return Flow{};
    }

    if (dynamic_cast<StartPointDecl*>(&stmt)) return Flow{};
    if (dynamic_cast<AccessibleMemoryDecl*>(&stmt)) return Flow{};
    if (dynamic_cast<SysAccessDecl*>(&stmt)) return Flow{};
    if (dynamic_cast<ImportStmt*>(&stmt)) return Flow{};

    if (auto* s = dynamic_cast<LabelStmt*>(&stmt)) {
        fail(s->line, s->col, "label is only allowed inside a function");
    }
    if (auto* s = dynamic_cast<GotoStmt*>(&stmt)) {
        fail(s->line, s->col, "goto is only allowed inside a function");
    }

    fail(stmt.line, stmt.col, "unknown statement node during execution");
}

bool Interpreter::truthy(const Value& value, int line, int col) const {
    if (value.isBool()) return value.asBool();
    if (value.isInt()) return value.asInt() != 0;
    if (value.isUInt()) return value.asUInt() != 0;
    if (value.isFloat()) return value.asFloat() != 0.0;
    if (value.isPtr()) {
        fail(line, col, "pointer value cannot be used in a condition/logical context (got: ptr)");
    }
    if (value.isHandle()) {
        fail(line, col,
             "handle value cannot be used in a condition/logical context (got: handle)");
    }
    if (value.isString()) {
        fail(line, col,
             "string value cannot be used in a condition/logical context (got: string)");
    }
    if (value.isMap()) {
        fail(line, col, "map in condition/logical context is not allowed (got: map)");
    }
    if (value.isFunction()) {
        fail(line, col, "function in condition/logical context is not allowed (got: function)");
    }
    fail(line, col, "array in condition/logical context is not allowed (got: array)");
}

unsigned long long Interpreter::arrayIndex(const Value& value, size_t length, int line,
                                           int col) const {
    if (!value.isInteger()) {
        fail(line, col, "array index must be int (got: " + std::string(valueTypeName(value)) + ")");
    }
    if (guardsEnabled_) {
        guardChecker_.checkArrayIndex(value, length, line, col, currentFunctionName());
    }
    unsigned long long idx = 0;
    if (value.isInt()) {
        long long s = value.asInt();
        if (s < 0) {
            fail(line, col, "array index out of bounds: index " + std::to_string(s) +
                                " for length " + std::to_string(length));
        }
        idx = static_cast<unsigned long long>(s);
        if (idx >= static_cast<unsigned long long>(length)) {
            fail(line, col, "array index out of bounds: index " + std::to_string(s) +
                                " for length " + std::to_string(length));
        }
    } else {
        idx = value.asUInt();
        if (idx >= static_cast<unsigned long long>(length)) {
            fail(line, col, "array index out of bounds: index " +
                                std::to_string(value.asUInt()) + " for length " +
                                std::to_string(length));
        }
    }
    return idx;
}

long long Interpreter::rangeBound(const Value& value, int line, int col,
                                  const char* which) const {
    if (value.isInt()) return value.asInt();
    if (value.isUInt()) {
        if (value.asUInt() > static_cast<unsigned long long>(LLONG_MAX)) {
            fail(line, col, std::string("for range ") + which + " bound is outside the int range");
        }
        return static_cast<long long>(value.asUInt());
    }
    fail(line, col, std::string("for range ") + which + " bound must be int (got: " +
                        valueTypeName(value) + ")");
}

Value Interpreter::convertToDeclared(DeclaredTypeKind type, const Value& value,
                                     const std::string& name, int line, int col,
                                     const char* entity) {
    switch (type) {
        case DeclaredTypeKind::Int:
            if (value.isInt()) return value;
            if (value.isUInt()) {
                if (value.asUInt() > static_cast<unsigned long long>(LLONG_MAX)) {
                    fail(line, col, "unsigned int value is outside the int range (" +
                                        std::string(entity) + " '" + name + "')");
                }
                return Value(static_cast<long long>(value.asUInt()));
            }
            break;
        case DeclaredTypeKind::UnsignedInt:
            if (value.isUInt()) return value;
            if (value.isInt()) {
                if (value.asInt() < 0) {
                    fail(line, col, "negative value is not allowed for unsigned int (" +
                                        std::string(entity) + " '" + name + "')");
                }
                return Value(static_cast<unsigned long long>(value.asInt()));
            }
            break;
        case DeclaredTypeKind::Float:
            if (value.isFloat()) return value;
            break;
        case DeclaredTypeKind::Bool:
            if (value.isBool()) return value;
            break;
        case DeclaredTypeKind::Array:
            if (value.isArray()) return value;
            break;
        case DeclaredTypeKind::Map:
            if (value.isMap()) return value;
            break;
        case DeclaredTypeKind::Function:
            if (value.isFunction()) return value;
            break;
        case DeclaredTypeKind::Ptr:
            if (value.isPtr()) return value;
            break;
        case DeclaredTypeKind::Handle:
            if (value.isHandle()) return value;
            break;
        case DeclaredTypeKind::String:
            if (value.isString()) return value;
            break;
    }
    Value recovered;
    if (recovery_.recoverNumericConversion(type, value, recovered, line, col)) {
        return recovered;
    }
    fail(line, col, "type mismatch: " + std::string(entity) + " '" + name + "' has type " +
                        std::string(declaredTypeName(type)) + ", but value has type " +
                        valueTypeName(value));
}

void Interpreter::assignPlain(const std::shared_ptr<Environment>& env, const std::string& name,
                              const Value& value, int line, int col, int slot, int depth) {
    if (slot >= 0) {
        if (Cell* cell = cellForSlot(env.get(), depth, slot)) {
            assignCell(*cell, value, line, col);
            return;
        }
    }
    Symbol* sym = env->find(name);
    if (!sym) {
        int declareSlot = (slot >= 0 && depth == 0) ? slot : -1;
        declareVariable(env, name, value, false, DeclaredTypeKind::Int, declareSlot);
        return;
    }
    if (sym->kind == Symbol::Kind::Function) {
        fail(line, col, "cannot assign to function '" + name + "'");
    }
    assignCell(cellForSymbol(*sym, line, col), value, line, col);
}

RiskPointKind Interpreter::callRiskKind(const CallExpr& expr,
                                        const std::shared_ptr<Environment>& env) const {
    Symbol* sym = env->find(expr.callee);
    const bool userDefined = sym != nullptr && sym->kind == Symbol::Kind::Function &&
                             !sym->func->trustedStdlib;
    if (!inTrustedStdlib_ && userDefined) return RiskPointKind::Call;
    RiskPointKind kind = RiskPointKind::Call;
    if (riskKindForBuiltinCallee(expr.callee, kind)) return kind;
    if (riskKindForStdlibCallee(expr.callee, kind)) return kind;
    return RiskPointKind::Call;
}

Value Interpreter::addValues(const Value& a, const Value& b, int line, int col) const {
    if (a.isPtr() || b.isPtr()) {
        fail(line, col, "operator '+' is not allowed on pointer values");
    }
    if (a.isHandle() || b.isHandle()) {
        fail(line, col, "operator '+' is not allowed on Handle values");
    }
    if (a.isString() || b.isString()) {
        if (!a.isString() || !b.isString()) {
            fail(line, col, "operator + cannot mix strings with non-string values");
        }
        return Value(a.asString() + b.asString());
    }
    if (!isNumeric(a) || !isNumeric(b)) {
        fail(line, col, "operator + is only allowed on numeric values or strings (got: " +
                            std::string(valueTypeName(a)) + " and " +
                            valueTypeName(b) + ")");
    }
    if (a.isFloat() || b.isFloat()) {
        return Value(toDouble(a) + toDouble(b));
    }
    if (a.isUInt() || b.isUInt()) {
        long long sa = a.isInt() ? a.asInt() : 0;
        long long sb = b.isInt() ? b.asInt() : 0;
        if ((a.isInt() && sa < 0) || (b.isInt() && sb < 0)) {
            fail(line, col,
                 "mixing negative numbers and unsigned int in operator + is not allowed");
        }
        unsigned long long ua = a.isUInt() ? a.asUInt() : static_cast<unsigned long long>(sa);
        unsigned long long ub = b.isUInt() ? b.asUInt() : static_cast<unsigned long long>(sb);
        unsigned long long out = 0;
        if (!addULL(ua, ub, out)) {
            fail(line, col, "overflow or underflow in unsigned int arithmetic");
        }
        return Value(out);
    }
    long long out = 0;
    if (!addLL(a.asInt(), b.asInt(), out)) {
        fail(line, col, "overflow in int addition");
    }
    return Value(out);
}

Interpreter::CallResult Interpreter::invokeSysBuiltin(
    CallExpr& expr, const std::shared_ptr<Environment>& env) {
    const std::string& callee = expr.callee;
    auto ensureArgs = [&](size_t count) {
        if (expr.args.size() != count) {
            fail(expr.line, expr.col,
                 "built-in " + callee + " expects " + std::to_string(count) +
                     (count == 1 ? " argument, but got " : " arguments, but got ") +
                     std::to_string(expr.args.size()));
        }
    };
    auto stringArg = [&](size_t index) -> std::string {
        Value v = eval(*expr.args[index], env);
        if (!v.isString()) {
            fail(expr.line, expr.col,
                 "built-in " + callee + " expects a string argument (got: " +
                     std::string(valueTypeName(v)) + ")");
        }
        return v.asString();
    };
    auto intArg = [&](size_t index) -> Value {
        Value v = eval(*expr.args[index], env);
        if (!v.isInteger()) {
            fail(expr.line, expr.col,
                 "built-in " + callee + " expects an int argument (got: " +
                     std::string(valueTypeName(v)) + ")");
        }
        return v;
    };
    auto handleFrom = [](const Value& v) -> long long {
        if (v.isInt()) return v.asInt();
        if (v.asUInt() > static_cast<unsigned long long>(LLONG_MAX)) return -1;
        return static_cast<long long>(v.asUInt());
    };
    auto invalid = [&](const std::string& reason) {
        if (guardsEnabled_) sysGuardFail(callee, reason, expr.line, expr.col);
    };
    auto isSafeOsText = [](const std::string& text) {
        return !text.empty() && platform::isValidOsText(text);
    };

    if (callee == "sys_open") {
        ensureArgs(2);
        std::string path = stringArg(0);
        std::string mode = stringArg(1);
        if (!isSafeOsText(path)) {
            invalid("invalid path (empty or not valid UTF-8 / contains NUL)");
            return CallResult{true, Value(-1LL)};
        }
        if (mode != "r" && mode != "w" && mode != "a") {
            invalid("invalid mode '" + mode + "' (expected 'r', 'w', or 'a')");
            return CallResult{true, Value(-1LL)};
        }
        platform::SysResult result = platform::sysOpen(path, mode);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidArgument) {
                invalid("invalid path or mode");
            }
            return CallResult{true, Value(-1LL)};
        }
        fileHandles_[result.value] = path;
        noteEffect("file_open:" + path);
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_read") {
        ensureArgs(2);
        Value handleValue = intArg(0);
        Value sizeValue = intArg(1);
        long long handle = handleFrom(handleValue);
        if (handle < 0 || fileHandles_.find(handle) == fileHandles_.end()) {
            invalid("invalid or unknown file handle " + std::to_string(handle));
            return CallResult{true, Value(std::string{})};
        }
        bool badSize = false;
        unsigned long long size = 0;
        if (sizeValue.isInt()) {
            long long s = sizeValue.asInt();
            if (s < 0 || static_cast<unsigned long long>(s) > platform::kMaxReadSize) {
                badSize = true;
            } else {
                size = static_cast<unsigned long long>(s);
            }
        } else if (sizeValue.asUInt() > platform::kMaxReadSize) {
            badSize = true;
        } else {
            size = sizeValue.asUInt();
        }
        if (badSize) {
            invalid("read size must be between 0 and " +
                    std::to_string(platform::kMaxReadSize) + " bytes");
            return CallResult{true, Value(std::string{})};
        }
        platform::TextResult result = platform::sysRead(handle, size);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidHandle) {
                invalid("invalid or unknown file handle " + std::to_string(handle));
            }
            return CallResult{true, Value(std::string{})};
        }
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_write") {
        ensureArgs(2);
        Value handleValue = intArg(0);
        std::string data = stringArg(1);
        long long handle = handleFrom(handleValue);
        auto handleIt = handle < 0 ? fileHandles_.end() : fileHandles_.find(handle);
        if (handle < 0 || handleIt == fileHandles_.end()) {
            invalid("invalid or unknown file handle " + std::to_string(handle));
            return CallResult{true, Value(-1LL)};
        }
        platform::SysResult result = platform::sysWrite(handle, data);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidHandle) {
                invalid("invalid or unknown file handle " + std::to_string(handle));
            }
            return CallResult{true, Value(-1LL)};
        }
        noteEffect("file_write:" + handleIt->second);
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_close") {
        ensureArgs(1);
        Value handleValue = intArg(0);
        long long handle = handleFrom(handleValue);
        if (handle < 0 || fileHandles_.find(handle) == fileHandles_.end()) {
            invalid("invalid or unknown file handle " + std::to_string(handle));
            return CallResult{true, Value(-1LL)};
        }
        platform::SysResult result = platform::sysClose(handle);
        fileHandles_.erase(handle);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidHandle) {
                invalid("invalid or unknown file handle " + std::to_string(handle));
            }
            return CallResult{true, Value(-1LL)};
        }
        return CallResult{true, Value(0LL)};
    }
    if (callee == "sys_file_exists") {
        ensureArgs(1);
        std::string path = stringArg(0);
        if (!isSafeOsText(path)) {
            invalid("invalid path (empty or not valid UTF-8 / contains NUL)");
            return CallResult{true, Value(false)};
        }
        platform::SysResult result = platform::sysFileExists(path);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidArgument) {
                invalid("invalid path");
            }
            return CallResult{true, Value(false)};
        }
        return CallResult{true, Value(result.value != 0)};
    }
    if (callee == "sys_file_size") {
        ensureArgs(1);
        std::string path = stringArg(0);
        if (!isSafeOsText(path)) {
            invalid("invalid path (empty or not valid UTF-8 / contains NUL)");
            return CallResult{true, Value(-1LL)};
        }
        platform::SysResult result = platform::sysFileSize(path);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidArgument) {
                invalid("invalid path");
            }
            return CallResult{true, Value(-1LL)};
        }
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_mkdir" || callee == "sys_remove") {
        ensureArgs(1);
        std::string path = stringArg(0);
        if (!isSafeOsText(path)) {
            invalid("invalid path (empty or not valid UTF-8 / contains NUL)");
            return CallResult{true, Value(-1LL)};
        }
        platform::SysResult result =
            callee == "sys_mkdir" ? platform::sysMkdir(path) : platform::sysRemove(path);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidArgument) {
                invalid("invalid path");
            }
            return CallResult{true, Value(-1LL)};
        }
        if (callee == "sys_mkdir") {
            noteEffect("file_write:" + path);
        }
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_sha256") {
        ensureArgs(1);
        std::string data = stringArg(0);
        return CallResult{true, Value(sha256Hex(data))};
    }
    if (callee == "sys_exec" || callee == "sys_spawn") {
        ensureArgs(1);
        std::string command = stringArg(0);
        if (!isSafeOsText(command)) {
            invalid("invalid command (empty or not valid UTF-8 / contains NUL)");
            return CallResult{true, Value(-1LL)};
        }
        std::string dangerReason;
        if (isDangerousCommand(command, dangerReason)) {
            if (guardsEnabled_) {
                sysGuardFail(callee, "dangerous command detected (" + dangerReason + ")",
                             expr.line, expr.col);
            }
            return CallResult{true, Value(-1LL)};
        }
        platform::SysResult result =
            callee == "sys_exec" ? platform::sysExec(command) : platform::sysSpawn(command);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidArgument) {
                invalid("invalid command");
            }
            return CallResult{true, Value(-1LL)};
        }
        if (callee == "sys_spawn") processHandles_.insert(result.value);
        noteEffect("process_exec:" + command);
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_wait") {
        ensureArgs(1);
        Value handleValue = intArg(0);
        long long handle = handleFrom(handleValue);
        if (handle < 0 || processHandles_.find(handle) == processHandles_.end()) {
            invalid("invalid or unknown process handle " + std::to_string(handle));
            return CallResult{true, Value(-1LL)};
        }
        platform::SysResult result = platform::sysWait(handle);
        processHandles_.erase(handle);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidHandle) {
                invalid("invalid or unknown process handle " + std::to_string(handle));
            }
            return CallResult{true, Value(-1LL)};
        }
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_args") {
        ensureArgs(0);
        std::vector<Value> args;
        args.reserve(scriptArgs_.size());
        for (const auto& arg : scriptArgs_) args.emplace_back(arg);
        return CallResult{true, Value(std::make_shared<ArrayValue>(std::move(args)))};
    }
    if (callee == "sys_time") {
        ensureArgs(0);
        platform::SysResult result = platform::sysTime();
        if (!result.ok()) return CallResult{true, Value(-1LL)};
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_sleep") {
        ensureArgs(1);
        Value msValue = intArg(0);
        bool bad = false;
        long long ms = 0;
        if (msValue.isInt()) {
            ms = msValue.asInt();
            if (ms < 0 || ms > 2147483647LL) bad = true;
        } else if (msValue.asUInt() > 2147483647ULL) {
            bad = true;
        } else {
            ms = static_cast<long long>(msValue.asUInt());
        }
        if (bad) {
            invalid("sleep duration must be between 0 and 2147483647 milliseconds");
            return CallResult{true, Value(-1LL)};
        }
        platform::SysResult result = platform::sysSleep(ms);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidArgument) {
                invalid("invalid sleep duration");
            }
            return CallResult{true, Value(-1LL)};
        }
        return CallResult{true, Value(0LL)};
    }
    if (callee == "sys_get_env") {
        ensureArgs(1);
        std::string name = stringArg(0);
        if (name.empty() || !platform::isValidOsText(name) ||
            name.find('=') != std::string::npos) {
            invalid("invalid environment variable name");
            return CallResult{true, Value(std::string{})};
        }
        platform::TextResult result = platform::sysGetEnv(name);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidArgument) {
                invalid("invalid environment variable name");
            }
            return CallResult{true, Value(std::string{})};
        }
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_set_env") {
        ensureArgs(2);
        std::string name = stringArg(0);
        std::string value = stringArg(1);
        if (name.empty() || !platform::isValidOsText(name) ||
            name.find('=') != std::string::npos) {
            invalid("invalid environment variable name");
            return CallResult{true, Value(-1LL)};
        }
        if (!platform::isValidOsText(value)) {
            invalid("invalid environment variable value (not valid UTF-8 / contains NUL)");
            return CallResult{true, Value(-1LL)};
        }
        platform::SysResult result = platform::sysSetEnv(name, value);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidArgument) {
                invalid("invalid environment variable name or value");
            }
            return CallResult{true, Value(-1LL)};
        }
        return CallResult{true, Value(0LL)};
    }
    if (callee == "sys_exit") {
        ensureArgs(1);
        Value codeValue = intArg(0);
        long long code = 0;
        if (codeValue.isInt()) {
            code = codeValue.asInt();
        } else if (codeValue.asUInt() > static_cast<unsigned long long>(INT_MAX)) {
            invalid("exit code is outside the int range");
            return CallResult{false, Value()};
        } else {
            code = static_cast<long long>(codeValue.asUInt());
        }
        if (code < INT_MIN || code > INT_MAX) {
            invalid("exit code is outside the int range");
            return CallResult{false, Value()};
        }
        throw SysExitSignal{static_cast<int>(code)};
    }

    auto windowArg = [&](size_t index, long long& handle) -> bool {
        handle = handleFrom(intArg(index));
        if (handle < 0 || windowHandles_.find(handle) == windowHandles_.end()) {
            invalid("invalid or unknown window handle " + std::to_string(handle));
            return false;
        }
        return true;
    };
    auto rangeArg = [&](size_t index, long long minValue, long long maxValue,
                        const std::string& message, long long& out) -> bool {
        out = handleFrom(intArg(index));
        if (out < minValue || out > maxValue) {
            invalid(message);
            return false;
        }
        return true;
    };

    if (callee == "sys_create_window") {
        ensureArgs(3);
        std::string title = stringArg(0);
        long long width = handleFrom(intArg(1));
        long long height = handleFrom(intArg(2));
        if (!platform::isValidOsText(title)) {
            invalid("invalid window title (not valid UTF-8 / contains NUL)");
            return CallResult{true, Value(-1LL)};
        }
        if (width < 1 || width > 10000 || height < 1 || height > 10000) {
            invalid("window dimensions must be between 1 and 10000");
            return CallResult{true, Value(-1LL)};
        }
        platform::SysResult result = platform::sysCreateWindow(title, width, height);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidArgument) {
                invalid("invalid window title or dimensions");
            } else if (result.status == platform::SystemStatus::Unsupported) {
                invalid("GUI windows are not supported on this platform");
            }
            return CallResult{true, Value(-1LL)};
        }
        windowHandles_.insert(result.value);
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_show_window" || callee == "sys_destroy_window") {
        ensureArgs(1);
        long long handle = -1;
        if (!windowArg(0, handle)) return CallResult{true, Value(-1LL)};
        platform::SysResult result = callee == "sys_show_window"
                                         ? platform::sysShowWindow(handle)
                                         : platform::sysDestroyWindow(handle);
        if (callee == "sys_destroy_window") windowHandles_.erase(handle);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidHandle) {
                invalid("invalid or unknown window handle " + std::to_string(handle));
            }
            return CallResult{true, Value(-1LL)};
        }
        return CallResult{true, Value(0LL)};
    }
    if (callee == "sys_poll_event") {
        ensureArgs(2);
        long long handle = -1;
        if (!windowArg(0, handle)) return CallResult{true, Value(0LL)};
        long long timeoutMs = 0;
        if (!rangeArg(1, 0, 2147483647LL,
                      "event timeout must be between 0 and 2147483647 milliseconds",
                      timeoutMs)) {
            return CallResult{true, Value(0LL)};
        }
        platform::SysResult result = platform::sysPollEvent(handle, timeoutMs);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidHandle) {
                invalid("invalid or unknown window handle " + std::to_string(handle));
            }
            return CallResult{true, Value(0LL)};
        }
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_window_should_close") {
        ensureArgs(1);
        long long handle = -1;
        if (!windowArg(0, handle)) return CallResult{true, Value(false)};
        platform::SysResult result = platform::sysWindowShouldClose(handle);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidHandle) {
                invalid("invalid or unknown window handle " + std::to_string(handle));
            }
            return CallResult{true, Value(false)};
        }
        return CallResult{true, Value(result.value != 0)};
    }
    if (callee == "sys_event_key" || callee == "sys_event_x" || callee == "sys_event_y" ||
        callee == "sys_event_button" || callee == "sys_event_width" ||
        callee == "sys_event_height") {
        ensureArgs(1);
        long long handle = -1;
        if (!windowArg(0, handle)) return CallResult{true, Value(-1LL)};
        platform::SysResult result = platform::SysResult{0, platform::SystemStatus::Ok};
        if (callee == "sys_event_key") result = platform::sysEventKey(handle);
        else if (callee == "sys_event_x") result = platform::sysEventX(handle);
        else if (callee == "sys_event_y") result = platform::sysEventY(handle);
        else if (callee == "sys_event_button") result = platform::sysEventButton(handle);
        else if (callee == "sys_event_width") result = platform::sysEventWidth(handle);
        else result = platform::sysEventHeight(handle);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidHandle) {
                invalid("invalid or unknown window handle " + std::to_string(handle));
            }
            return CallResult{true, Value(-1LL)};
        }
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_begin_frame" || callee == "sys_end_frame") {
        ensureArgs(1);
        long long handle = -1;
        if (!windowArg(0, handle)) return CallResult{true, Value(-1LL)};
        platform::SysResult result = callee == "sys_begin_frame" ? platform::sysBeginFrame(handle)
                                                                 : platform::sysEndFrame(handle);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidHandle) {
                invalid("invalid or unknown window handle " + std::to_string(handle));
            }
            return CallResult{true, Value(-1LL)};
        }
        return CallResult{true, Value(0LL)};
    }
    if (callee == "sys_clear") {
        ensureArgs(2);
        long long handle = -1;
        if (!windowArg(0, handle)) return CallResult{true, Value(-1LL)};
        long long color = 0;
        if (!rangeArg(1, 0, 0xFFFFFFLL, "color must be between 0x000000 and 0xFFFFFF",
                      color)) {
            return CallResult{true, Value(-1LL)};
        }
        platform::SysResult result = platform::sysClear(handle, color);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidHandle) {
                invalid("invalid or unknown window handle " + std::to_string(handle));
            }
            return CallResult{true, Value(-1LL)};
        }
        return CallResult{true, Value(0LL)};
    }
    if (callee == "sys_fill_rect") {
        ensureArgs(6);
        long long handle = -1;
        if (!windowArg(0, handle)) return CallResult{true, Value(-1LL)};
        long long x = 0, y = 0, width = 0, height = 0, color = 0;
        if (!rangeArg(1, INT_MIN, INT_MAX, "rectangle x coordinate is outside the int range",
                      x) ||
            !rangeArg(2, INT_MIN, INT_MAX, "rectangle y coordinate is outside the int range",
                      y) ||
            !rangeArg(3, 0, 1000000, "rectangle width must be between 0 and 1000000", width) ||
            !rangeArg(4, 0, 1000000, "rectangle height must be between 0 and 1000000",
                      height) ||
            !rangeArg(5, 0, 0xFFFFFFLL, "color must be between 0x000000 and 0xFFFFFF",
                      color)) {
            return CallResult{true, Value(-1LL)};
        }
        platform::SysResult result = platform::sysFillRect(handle, x, y, width, height, color);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidHandle) {
                invalid("invalid or unknown window handle " + std::to_string(handle));
            }
            return CallResult{true, Value(-1LL)};
        }
        return CallResult{true, Value(0LL)};
    }
    if (callee == "sys_draw_text") {
        ensureArgs(6);
        long long handle = -1;
        if (!windowArg(0, handle)) return CallResult{true, Value(-1LL)};
        long long x = 0, y = 0, size = 0, color = 0;
        if (!rangeArg(1, INT_MIN, INT_MAX, "text x coordinate is outside the int range", x) ||
            !rangeArg(2, INT_MIN, INT_MAX, "text y coordinate is outside the int range", y)) {
            return CallResult{true, Value(-1LL)};
        }
        std::string text = stringArg(3);
        if (!platform::isValidOsText(text)) {
            invalid("invalid text (not valid UTF-8 / contains NUL)");
            return CallResult{true, Value(-1LL)};
        }
        if (!rangeArg(4, 1, 1000, "text size must be between 1 and 1000", size) ||
            !rangeArg(5, 0, 0xFFFFFFLL, "color must be between 0x000000 and 0xFFFFFF",
                      color)) {
            return CallResult{true, Value(-1LL)};
        }
        platform::SysResult result = platform::sysDrawText(handle, x, y, text, size, color);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidHandle) {
                invalid("invalid or unknown window handle " + std::to_string(handle));
            }
            return CallResult{true, Value(-1LL)};
        }
        return CallResult{true, Value(0LL)};
    }
    if (callee == "sys_lib_open") {
        ensureArgs(1);
        std::string path = stringArg(0);
        if (path.empty() || !platform::isValidOsText(path)) {
            invalid("invalid library path (not valid UTF-8 / contains NUL)");
            return CallResult{true, Value(-1LL)};
        }
        platform::SysResult result = platform::sysLibOpen(path);
        if (!result.ok()) return CallResult{true, Value(-1LL)};
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_lib_symbol") {
        ensureArgs(2);
        long long library = handleFrom(intArg(0));
        std::string name = stringArg(1);
        if (name.empty() || !platform::isValidOsText(name)) {
            invalid("invalid library symbol name (not valid UTF-8 / contains NUL)");
            return CallResult{true, Value(-1LL)};
        }
        if (library < 0) {
            invalid("invalid or unknown library handle " + std::to_string(library));
            return CallResult{true, Value(-1LL)};
        }
        platform::SysResult result = platform::sysLibSymbol(library, name);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidHandle) {
                invalid("invalid or unknown library handle " + std::to_string(library));
            }
            return CallResult{true, Value(-1LL)};
        }
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_lib_close") {
        ensureArgs(1);
        long long library = handleFrom(intArg(0));
        if (library < 0) {
            invalid("invalid or unknown library handle " + std::to_string(library));
            return CallResult{true, Value(-1LL)};
        }
        platform::SysResult result = platform::sysLibClose(library);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidHandle) {
                invalid("invalid or unknown library handle " + std::to_string(library));
            }
            return CallResult{true, Value(-1LL)};
        }
        return CallResult{true, Value(0LL)};
    }
    if (callee == "sys_lib_call_int") {
        if (expr.args.empty() || expr.args.size() > 7) {
            fail(expr.line, expr.col,
                 "built-in sys_lib_call_int expects between 1 and 7 arguments, but got " +
                     std::to_string(expr.args.size()));
        }
        long long symbol = handleFrom(intArg(0));
        int callArgs[6] = {0, 0, 0, 0, 0, 0};
        const int argCount = static_cast<int>(expr.args.size() - 1);
        for (int i = 0; i < argCount; ++i) {
            long long value = handleFrom(intArg(static_cast<size_t>(i + 1)));
            if (value < INT_MIN || value > INT_MAX) {
                invalid("argument " + std::to_string(i + 1) +
                        " of sys_lib_call_int is outside the int range");
                return CallResult{true, Value(-1LL)};
            }
            callArgs[i] = static_cast<int>(value);
        }
        if (symbol < 0) {
            invalid("invalid or unknown symbol handle " + std::to_string(symbol));
            return CallResult{true, Value(-1LL)};
        }
        platform::SysResult result = platform::sysLibCallInt(symbol, callArgs, argCount);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidHandle) {
                invalid("invalid or unknown symbol handle " + std::to_string(symbol));
            }
            return CallResult{true, Value(-1LL)};
        }
        return CallResult{true, Value(result.value)};
    }

    auto socketArg = [&](size_t index, long long& handle) -> bool {
        handle = handleFrom(intArg(index));
        if (handle < 0 || socketHandles_.find(handle) == socketHandles_.end()) {
            invalid("invalid or unknown socket handle " + std::to_string(handle));
            return false;
        }
        return true;
    };
    auto timeoutArg = [&](size_t index, long long& out) -> bool {
        out = handleFrom(intArg(index));
        if (out < -1 || out > 3600000) {
            invalid("timeout must be between -1 and 3600000 milliseconds");
            return false;
        }
        return true;
    };
    auto dbHandleArg = [&](size_t index, long long& handle) -> bool {
        handle = handleFrom(intArg(index));
        if (handle < 0 || databaseHandles_.find(handle) == databaseHandles_.end()) {
            invalid("invalid or unknown database handle " + std::to_string(handle));
            return false;
        }
        return true;
    };
    auto portArg = [&](size_t index, bool allowZero, long long& out) -> bool {
        out = handleFrom(intArg(index));
        long long minimum = allowZero ? 0 : 1;
        if (out < minimum || out > 65535) {
            invalid(allowZero ? "port must be between 0 and 65535"
                              : "port must be between 1 and 65535");
            return false;
        }
        return true;
    };
    auto bytesArg = [&](size_t index, unsigned long long& out) -> bool {
        long long value = handleFrom(intArg(index));
        if (value < 1 || static_cast<unsigned long long>(value) > platform::kMaxReadSize) {
            invalid("byte count must be between 1 and " +
                    std::to_string(platform::kMaxReadSize));
            return false;
        }
        out = static_cast<unsigned long long>(value);
        return true;
    };

    if (callee == "sys_net_tcp_connect") {
        ensureArgs(3);
        std::string host = stringArg(0);
        long long port = 0;
        long long timeoutMs = -1;
        if (!isSafeOsText(host)) {
            invalid("invalid host (not valid UTF-8 / contains NUL)");
            return CallResult{true, Value(-1LL)};
        }
        if (!portArg(1, false, port) || !timeoutArg(2, timeoutMs)) {
            return CallResult{true, Value(-1LL)};
        }
        platform::SysResult result = platform::sysNetTcpConnect(host, port, timeoutMs);
        if (!result.ok()) return CallResult{true, Value(-1LL)};
        socketHandles_.insert(result.value);
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_net_tcp_listen") {
        ensureArgs(3);
        std::string host = stringArg(0);
        long long port = 0;
        long long backlog = 0;
        if (!platform::isValidOsText(host)) {
            invalid("invalid bind host (not valid UTF-8 / contains NUL)");
            return CallResult{true, Value(-1LL)};
        }
        if (!portArg(1, true, port)) return CallResult{true, Value(-1LL)};
        backlog = handleFrom(intArg(2));
        if (backlog < 1 || backlog > 1000) {
            invalid("backlog must be between 1 and 1000");
            return CallResult{true, Value(-1LL)};
        }
        platform::SysResult result = platform::sysNetTcpListen(host, port, backlog);
        if (!result.ok()) return CallResult{true, Value(-1LL)};
        socketHandles_.insert(result.value);
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_net_tcp_accept") {
        ensureArgs(2);
        long long listener = -1;
        long long timeoutMs = -1;
        if (!socketArg(0, listener) || !timeoutArg(1, timeoutMs)) {
            return CallResult{true, Value(-1LL)};
        }
        platform::SysResult result = platform::sysNetTcpAccept(listener, timeoutMs);
        if (!result.ok()) return CallResult{true, Value(-1LL)};
        socketHandles_.insert(result.value);
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_net_tcp_send") {
        ensureArgs(3);
        long long handle = -1;
        if (!socketArg(0, handle)) return CallResult{true, Value(-1LL)};
        std::string data = stringArg(1);
        long long timeoutMs = -1;
        if (!timeoutArg(2, timeoutMs)) return CallResult{true, Value(-1LL)};
        platform::SysResult result = platform::sysNetTcpSend(handle, data, timeoutMs);
        if (!result.ok()) return CallResult{true, Value(-1LL)};
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_net_tcp_recv") {
        ensureArgs(3);
        long long handle = -1;
        unsigned long long maxBytes = 0;
        long long timeoutMs = -1;
        if (!socketArg(0, handle)) return CallResult{true, Value(std::string{})};
        if (!bytesArg(1, maxBytes) || !timeoutArg(2, timeoutMs)) {
            return CallResult{true, Value(std::string{})};
        }
        platform::TextResult result = platform::sysNetTcpRecv(handle, maxBytes, timeoutMs);
        if (!result.ok()) return CallResult{true, Value(std::string{})};
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_net_tcp_shutdown") {
        ensureArgs(1);
        long long handle = -1;
        if (!socketArg(0, handle)) return CallResult{true, Value(-1LL)};
        platform::SysResult result = platform::sysNetTcpShutdown(handle);
        if (!result.ok()) return CallResult{true, Value(-1LL)};
        return CallResult{true, Value(0LL)};
    }
    if (callee == "sys_net_wait") {
        ensureArgs(3);
        long long handle = -1;
        long long timeoutMs = -1;
        long long mode = 0;
        if (!socketArg(0, handle) || !timeoutArg(1, timeoutMs)) {
            return CallResult{true, Value(-1LL)};
        }
        mode = handleFrom(intArg(2));
        if (mode < 1 || mode > 3) {
            invalid("wait mode must be 1 (read), 2 (write), or 3 (both)");
            return CallResult{true, Value(-1LL)};
        }
        platform::SysResult result = platform::sysNetWait(handle, timeoutMs, mode);
        if (!result.ok()) return CallResult{true, Value(-1LL)};
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_net_udp_bind") {
        ensureArgs(2);
        std::string host = stringArg(0);
        long long port = 0;
        if (!platform::isValidOsText(host)) {
            invalid("invalid bind host (not valid UTF-8 / contains NUL)");
            return CallResult{true, Value(-1LL)};
        }
        if (!portArg(1, true, port)) return CallResult{true, Value(-1LL)};
        platform::SysResult result = platform::sysNetUdpBind(host, port);
        if (!result.ok()) return CallResult{true, Value(-1LL)};
        socketHandles_.insert(result.value);
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_net_udp_send") {
        ensureArgs(4);
        long long handle = -1;
        if (!socketArg(0, handle)) return CallResult{true, Value(-1LL)};
        std::string host = stringArg(1);
        if (!isSafeOsText(host)) {
            invalid("invalid host (not valid UTF-8 / contains NUL)");
            return CallResult{true, Value(-1LL)};
        }
        long long port = 0;
        if (!portArg(2, false, port)) return CallResult{true, Value(-1LL)};
        std::string data = stringArg(3);
        platform::SysResult result = platform::sysNetUdpSend(handle, host, port, data);
        if (!result.ok()) return CallResult{true, Value(-1LL)};
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_net_udp_recv") {
        ensureArgs(3);
        long long handle = -1;
        unsigned long long maxBytes = 0;
        long long timeoutMs = -1;
        if (!socketArg(0, handle)) return CallResult{true, Value(std::string{})};
        if (!bytesArg(1, maxBytes) || !timeoutArg(2, timeoutMs)) {
            return CallResult{true, Value(std::string{})};
        }
        platform::TextResult result = platform::sysNetUdpRecv(handle, maxBytes, timeoutMs);
        if (!result.ok()) return CallResult{true, Value(std::string{})};
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_net_last_peer_ip") {
        ensureArgs(1);
        long long handle = -1;
        if (!socketArg(0, handle)) return CallResult{true, Value(std::string{})};
        platform::TextResult result = platform::sysNetLastPeerIp(handle);
        if (!result.ok()) return CallResult{true, Value(std::string{})};
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_net_last_peer_port") {
        ensureArgs(1);
        long long handle = -1;
        if (!socketArg(0, handle)) return CallResult{true, Value(-1LL)};
        platform::SysResult result = platform::sysNetLastPeerPort(handle);
        if (!result.ok()) return CallResult{true, Value(-1LL)};
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_net_local_port") {
        ensureArgs(1);
        long long handle = -1;
        if (!socketArg(0, handle)) return CallResult{true, Value(-1LL)};
        platform::SysResult result = platform::sysNetLocalPort(handle);
        if (!result.ok()) return CallResult{true, Value(-1LL)};
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_net_resolve") {
        ensureArgs(1);
        std::string host = stringArg(0);
        if (!isSafeOsText(host)) {
            invalid("invalid host (not valid UTF-8 / contains NUL)");
            return CallResult{true, Value(std::string{})};
        }
        platform::TextResult result = platform::sysNetResolve(host);
        if (!result.ok()) return CallResult{true, Value(std::string{})};
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_net_close") {
        ensureArgs(1);
        long long handle = -1;
        if (!socketArg(0, handle)) return CallResult{true, Value(-1LL)};
        platform::SysResult result = platform::sysNetClose(handle);
        socketHandles_.erase(handle);
        if (!result.ok()) return CallResult{true, Value(-1LL)};
        return CallResult{true, Value(0LL)};
    }
    if (callee == "sys_term_isatty") {
        ensureArgs(0);
        platform::SysResult result = platform::sysTermIsTty();
        if (!result.ok()) return CallResult{true, Value(false)};
        return CallResult{true, Value(result.value != 0)};
    }
    if (callee == "sys_term_width" || callee == "sys_term_height") {
        ensureArgs(0);
        platform::SysResult result = callee == "sys_term_width" ? platform::sysTermWidth()
                                                               : platform::sysTermHeight();
        if (!result.ok()) return CallResult{true, Value(0LL)};
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_term_raw_enable" || callee == "sys_term_raw_disable" ||
        callee == "sys_term_restore") {
        ensureArgs(0);
        platform::SysResult result = callee == "sys_term_raw_enable"
                                         ? platform::sysTermRawEnable()
                                         : callee == "sys_term_raw_disable"
                                               ? platform::sysTermRawDisable()
                                               : platform::sysTermRestore();
        if (!result.ok()) return CallResult{true, Value(-1LL)};
        return CallResult{true, Value(0LL)};
    }
    if (callee == "sys_term_read") {
        ensureArgs(1);
        long long timeoutMs = 0;
        if (!timeoutArg(0, timeoutMs)) return CallResult{true, Value(std::string{})};
        platform::TextResult result = platform::sysTermRead(timeoutMs);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidArgument) {
                invalid("invalid terminal read timeout");
            }
            return CallResult{true, Value(std::string{})};
        }
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_term_write") {
        ensureArgs(1);
        std::string data = stringArg(0);
        if (!data.empty() && !platform::isValidOsText(data)) {
            invalid("invalid terminal text (not valid UTF-8 / contains NUL)");
            return CallResult{true, Value(-1LL)};
        }
        flushOutput();
        platform::SysResult result = platform::sysTermWrite(data);
        if (!result.ok()) {
            if (result.status == platform::SystemStatus::InvalidArgument) {
                invalid("invalid terminal text");
            }
            return CallResult{true, Value(-1LL)};
        }
        return CallResult{true, Value(result.value)};
    }
    if (callee == "sys_db_connect") {
        ensureArgs(2);
        std::string driver = stringArg(0);
        std::string configJson = stringArg(1);
        std::string result = database::connectDriver(driver, configJson);
        // The Raha module that called us inspects `ok`/`handle` itself.  The
        // handle is registered so the interpreter tears it down on exit, even
        // when the user forgets to call `sys_db_close`.
        //
        // We only register successful handles.  Parsed here with a minimal
        // JSON string search.  This is safe because `database::connectDriver`
        // produces a well-formed object with `"handle":<int>`.
        const std::string marker = "\"handle\":";
        const std::size_t handleIndex = result.find(marker);
        if (handleIndex != std::string::npos) {
            const std::string suffix = result.substr(handleIndex + marker.size());
            std::size_t digitsStart = 0;
            while (digitsStart < suffix.size() &&
                   (suffix[digitsStart] == ' ' || suffix[digitsStart] == ':')) {
                ++digitsStart;
            }
            std::size_t digitsEnd = digitsStart;
            while (digitsEnd < suffix.size() &&
                   suffix[digitsEnd] >= '0' && suffix[digitsEnd] <= '9') {
                ++digitsEnd;
            }
            if (digitsStart < digitsEnd) {
                const long long handle =
                    std::stoll(suffix.substr(digitsStart, digitsEnd - digitsStart));
                databaseHandles_.insert(handle);
            }
        }
        return CallResult{true, Value(result)};
    }
    if (callee == "sys_db_exec") {
        ensureArgs(3);
        long long handle = -1;
        if (!dbHandleArg(0, handle)) {
            return CallResult{true, Value(database::execSql(-1, "", ""))};
        }
        std::string sql = stringArg(1);
        std::string paramsJson = stringArg(2);
        if (paramsJson.empty()) paramsJson = "[]";
        std::string result = database::execSql(handle, sql, paramsJson);
        return CallResult{true, Value(result)};
    }
    if (callee == "sys_db_command") {
        ensureArgs(2);
        long long handle = -1;
        if (!dbHandleArg(0, handle)) {
            return CallResult{true, Value(database::command(-1, ""))};
        }
        std::string commandJson = stringArg(1);
        return CallResult{true, Value(database::command(handle, commandJson))};
    }
    if (callee == "sys_db_close") {
        ensureArgs(1);
        long long handle = -1;
        if (!dbHandleArg(0, handle)) {
            return CallResult{true, Value(database::closeHandle(-1))};
        }
        std::string result = database::closeHandle(handle);
        databaseHandles_.erase(handle);
        return CallResult{true, Value(result)};
    }
    if (callee == "sys_db_info") {
        ensureArgs(1);
        std::string driver = stringArg(0);
        return CallResult{true, Value(database::driverInfo(driver))};
    }
    fail(expr.line, expr.col, "unknown built-in '" + callee + "'");
}

Interpreter::CallResult Interpreter::invokeCall(CallExpr& expr,
                                                const std::shared_ptr<Environment>& env) {
    if (expr.calleeExpr) {
        Value callee = eval(*expr.calleeExpr, env);
        if (!callee.isFunction() || !callee.asFunction().def) {
            fail(expr.line, expr.col,
                 "value of type " + std::string(valueTypeName(callee)) +
                     " is not callable (expected a function)");
        }
        std::vector<Value> args;
        args.reserve(expr.args.size());
        for (const auto& a : expr.args) args.push_back(eval(*a, env));
        return callUserFunction(*callee.asFunction().def, args, expr.line, expr.col);
    }
    if (expr.callee == "alloc") {
        return withDataPoint(RiskPointKind::Alloc, expr.line, expr.col,
                             [&]() -> CallResult {
            if (expr.args.size() != 1) {
                fail(expr.line, expr.col, "built-in alloc expects 1 argument, but got " +
                                              std::to_string(expr.args.size()));
            }
            Value sizeValue = eval(*expr.args[0], env);
            return CallResult{true, allocateHandle(sizeValue, expr.line, expr.col)};
        });
    }
    if (expr.callee == "free") {
        return withDataPoint(RiskPointKind::Free, expr.line, expr.col,
                             [&]() -> CallResult {
            if (expr.args.size() != 1) {
                fail(expr.line, expr.col, "built-in free expects 1 argument, but got " +
                                              std::to_string(expr.args.size()));
            }
            Value handleValue = eval(*expr.args[0], env);
            freeHandle(handleValue, expr.line, expr.col);
            return CallResult{false, Value()};
        });
    }
    if (expr.callee == "print") {
        for (size_t i = 0; i < expr.args.size(); ++i) {
            Value v = eval(*expr.args[i], env);
            if (i) appendOutput(" ");
            appendFormattedValue(v);
        }
        appendOutput("\n");
        return CallResult{true, Value(0LL)};
    }

    Symbol* sym = env->find(expr.callee);
    const bool userFunction =
        sym != nullptr && sym->kind == Symbol::Kind::Function && !sym->func->trustedStdlib;
    const bool forceBuiltin = inTrustedStdlib_;

    if (expr.callee == "len" && (forceBuiltin || !userFunction)) {
        if (expr.args.size() != 1) {
            fail(expr.line, expr.col, "built-in len expects 1 argument, but got " +
                                          std::to_string(expr.args.size()));
        }
        Value v = eval(*expr.args[0], env);
        if (v.isArray()) {
            return CallResult{true,
                              Value(static_cast<long long>(v.asArray()->elements.size()))};
        }
        if (v.isString()) {
            return CallResult{true, Value(static_cast<long long>(v.asString().size()))};
        }
        fail(expr.line, expr.col, "built-in len is only allowed on arrays or strings (got: " +
                                      std::string(valueTypeName(v)) + ")");
    }

    auto builtinAllowed = [&](const char* name) {
        return expr.callee == name && (forceBuiltin || !userFunction);
    };
    auto expectArgCount = [&](size_t count) {
        if (expr.args.size() != count) {
            fail(expr.line, expr.col,
                 "built-in " + expr.callee + " expects " + std::to_string(count) +
                     (count == 1 ? " argument, but got " : " arguments, but got ") +
                     std::to_string(expr.args.size()));
        }
    };
    if (builtinAllowed("map_new")) {
        expectArgCount(0);
        return CallResult{true, Value(std::make_shared<MapValue>())};
    }
    if (builtinAllowed("map_get")) {
        if (expr.args.size() != 2 && expr.args.size() != 3) {
            fail(expr.line, expr.col,
                 "built-in map_get expects 2 or 3 arguments, but got " +
                     std::to_string(expr.args.size()));
        }
        Value map = eval(*expr.args[0], env);
        Value key = eval(*expr.args[1], env);
        if (!map.isMap()) {
            fail(expr.args[0]->line, expr.args[0]->col,
                 "built-in map_get expects a map as argument 1 (got: " +
                     std::string(valueTypeName(map)) + ")");
        }
        if (!key.isString()) {
            fail(expr.args[1]->line, expr.args[1]->col,
                 "built-in map_get expects a string key as argument 2 (got: " +
                     std::string(valueTypeName(key)) + ")");
        }
        const auto& entries = map.asMap()->entries;
        auto it = entries.find(key.asString());
        if (it != entries.end()) return CallResult{true, it->second};
        if (expr.args.size() == 3) {
            return CallResult{true, eval(*expr.args[2], env)};
        }
        fail(expr.line, expr.col, "map key '" + key.asString() + "' is not defined");
    }
    if (builtinAllowed("map_set")) {
        expectArgCount(3);
        Value map = eval(*expr.args[0], env);
        Value key = eval(*expr.args[1], env);
        Value value = eval(*expr.args[2], env);
        if (!map.isMap()) {
            fail(expr.args[0]->line, expr.args[0]->col,
                 "built-in map_set expects a map as argument 1 (got: " +
                     std::string(valueTypeName(map)) + ")");
        }
        if (!key.isString()) {
            fail(expr.args[1]->line, expr.args[1]->col,
                 "built-in map_set expects a string key as argument 2 (got: " +
                     std::string(valueTypeName(key)) + ")");
        }
        map.asMap()->entries[key.asString()] = value;
        return CallResult{true, Value(0LL)};
    }
    if (builtinAllowed("map_has")) {
        expectArgCount(2);
        Value map = eval(*expr.args[0], env);
        Value key = eval(*expr.args[1], env);
        if (!map.isMap()) {
            fail(expr.args[0]->line, expr.args[0]->col,
                 "built-in map_has expects a map as argument 1 (got: " +
                     std::string(valueTypeName(map)) + ")");
        }
        if (!key.isString()) {
            fail(expr.args[1]->line, expr.args[1]->col,
                 "built-in map_has expects a string key as argument 2 (got: " +
                     std::string(valueTypeName(key)) + ")");
        }
        return CallResult{true,
                          Value(map.asMap()->entries.find(key.asString()) !=
                                map.asMap()->entries.end())};
    }
    if (builtinAllowed("map_delete") || builtinAllowed("map_remove")) {
        expectArgCount(2);
        Value map = eval(*expr.args[0], env);
        Value key = eval(*expr.args[1], env);
        if (!map.isMap()) {
            fail(expr.args[0]->line, expr.args[0]->col,
                 "built-in " + expr.callee + " expects a map as argument 1 (got: " +
                     std::string(valueTypeName(map)) + ")");
        }
        if (!key.isString()) {
            fail(expr.args[1]->line, expr.args[1]->col,
                 "built-in " + expr.callee + " expects a string key as argument 2 (got: " +
                     std::string(valueTypeName(key)) + ")");
        }
        return CallResult{true, Value(map.asMap()->entries.erase(key.asString()) > 0)};
    }
    if (builtinAllowed("map_keys")) {
        expectArgCount(1);
        Value map = eval(*expr.args[0], env);
        if (!map.isMap()) {
            fail(expr.args[0]->line, expr.args[0]->col,
                 "built-in map_keys expects a map as argument 1 (got: " +
                     std::string(valueTypeName(map)) + ")");
        }
        std::vector<Value> keys;
        keys.reserve(map.asMap()->entries.size());
        for (const auto& entry : map.asMap()->entries) keys.push_back(Value(entry.first));
        return CallResult{true, Value(std::make_shared<ArrayValue>(std::move(keys)))};
    }
    if (builtinAllowed("map_len")) {
        expectArgCount(1);
        Value map = eval(*expr.args[0], env);
        if (!map.isMap()) {
            fail(expr.args[0]->line, expr.args[0]->col,
                 "built-in map_len expects a map as argument 1 (got: " +
                     std::string(valueTypeName(map)) + ")");
        }
        return CallResult{
            true, Value(static_cast<long long>(map.asMap()->entries.size()))};
    }
    if (builtinAllowed("json_parse")) {
        expectArgCount(1);
        Value text = eval(*expr.args[0], env);
        if (!text.isString()) {
            fail(expr.args[0]->line, expr.args[0]->col,
                 "built-in json_parse expects a string (got: " +
                     std::string(valueTypeName(text)) + ")");
        }
        Value parsed;
        std::string error;
        if (!jsonParseValue(text.asString(), parsed, error)) {
            fail(expr.line, expr.col, "json_parse failed: " + error);
        }
        return CallResult{true, parsed};
    }
    if (builtinAllowed("json_stringify")) {
        expectArgCount(1);
        Value value = eval(*expr.args[0], env);
        std::string encoded;
        std::string error;
        if (!jsonStringifyValue(value, encoded, error)) {
            fail(expr.line, expr.col, "json_stringify failed: " + error);
        }
        return CallResult{true, Value(std::move(encoded))};
    }
    if (builtinAllowed("to_string")) {
        expectArgCount(1);
        return CallResult{true, Value(formatDisplayValue(eval(*expr.args[0], env)))};
    }
    if (builtinAllowed("to_int") || builtinAllowed("to_float") || builtinAllowed("to_bool")) {
        expectArgCount(1);
        Value v = eval(*expr.args[0], env);
        if (expr.callee == "to_int") {
            if (v.isInt()) return CallResult{true, v};
            if (v.isUInt()) {
                if (v.asUInt() > static_cast<unsigned long long>(LLONG_MAX)) {
                    fail(expr.line, expr.col, "to_int: unsigned value is outside the int range");
                }
                return CallResult{true, Value(static_cast<long long>(v.asUInt()))};
            }
            if (v.isFloat()) {
                if (!std::isfinite(v.asFloat()) || v.asFloat() > 9.22e18 ||
                    v.asFloat() < -9.22e18) {
                    fail(expr.line, expr.col, "to_int: float is outside the int range");
                }
                return CallResult{true, Value(static_cast<long long>(v.asFloat()))};
            }
            if (v.isBool()) return CallResult{true, Value(v.asBool() ? 1LL : 0LL)};
            if (v.isString()) {
                long long parsed = 0;
                if (!parseIntString(v.asString(), parsed)) {
                    fail(expr.line, expr.col,
                         "to_int: invalid integer string '" + v.asString() + "'");
                }
                return CallResult{true, Value(parsed)};
            }
            fail(expr.line, expr.col,
                 "to_int: unsupported value type " + std::string(valueTypeName(v)));
        }
        if (expr.callee == "to_float") {
            if (v.isFloat()) return CallResult{true, v};
            if (v.isInt()) return CallResult{true, Value(static_cast<double>(v.asInt()))};
            if (v.isUInt()) return CallResult{true, Value(static_cast<double>(v.asUInt()))};
            if (v.isBool()) return CallResult{true, Value(v.asBool() ? 1.0 : 0.0)};
            if (v.isString()) {
                double parsed = 0;
                if (!parseFloatString(v.asString(), parsed)) {
                    fail(expr.line, expr.col,
                         "to_float: invalid float string '" + v.asString() + "'");
                }
                return CallResult{true, Value(parsed)};
            }
            fail(expr.line, expr.col,
                 "to_float: unsupported value type " + std::string(valueTypeName(v)));
        }
        if (v.isBool()) return CallResult{true, v};
        if (v.isInt()) return CallResult{true, Value(v.asInt() != 0)};
        if (v.isUInt()) return CallResult{true, Value(v.asUInt() != 0)};
        if (v.isFloat()) return CallResult{true, Value(v.asFloat() != 0.0)};
        if (v.isString()) {
            std::string lower = toLowerAscii(trimAscii(v.asString()));
            if (lower == "true" || lower == "1" || lower == "yes") {
                return CallResult{true, Value(true)};
            }
            if (lower == "false" || lower == "0" || lower == "no" || lower.empty()) {
                return CallResult{true, Value(false)};
            }
            fail(expr.line, expr.col,
                 "to_bool: invalid boolean string '" + v.asString() + "'");
        }
        fail(expr.line, expr.col,
             "to_bool: unsupported value type " + std::string(valueTypeName(v)));
    }
    if (builtinAllowed("str_split")) {
        expectArgCount(2);
        Value s = eval(*expr.args[0], env);
        Value sep = eval(*expr.args[1], env);
        if (!s.isString() || !sep.isString()) {
            fail(expr.line, expr.col, "built-in str_split expects two strings");
        }
        std::vector<Value> parts;
        const std::string& text = s.asString();
        const std::string& delimiter = sep.asString();
        if (delimiter.empty()) {
            for (char c : text) parts.push_back(Value(std::string(1, c)));
        } else {
            size_t start = 0;
            while (true) {
                size_t pos = text.find(delimiter, start);
                if (pos == std::string::npos) {
                    parts.push_back(Value(text.substr(start)));
                    break;
                }
                parts.push_back(Value(text.substr(start, pos - start)));
                start = pos + delimiter.size();
            }
        }
        return CallResult{true, Value(std::make_shared<ArrayValue>(std::move(parts)))};
    }
    if (builtinAllowed("str_join")) {
        expectArgCount(2);
        Value arrValue = eval(*expr.args[0], env);
        Value sepValue = eval(*expr.args[1], env);
        if (!arrValue.isArray()) {
            fail(expr.args[0]->line, expr.args[0]->col,
                 "built-in str_join expects an array as argument 1 (got: " +
                     std::string(valueTypeName(arrValue)) + ")");
        }
        if (!sepValue.isString()) {
            fail(expr.args[1]->line, expr.args[1]->col,
                 "built-in str_join expects a string separator as argument 2 (got: " +
                     std::string(valueTypeName(sepValue)) + ")");
        }
        std::string out;
        const auto& elements = arrValue.asArray()->elements;
        for (size_t i = 0; i < elements.size(); ++i) {
            if (!elements[i].isString()) {
                fail(expr.args[0]->line, expr.args[0]->col,
                     "built-in str_join expects an array of strings (element " +
                         std::to_string(i) + " is " + valueTypeName(elements[i]) + ")");
            }
            if (i) out += sepValue.asString();
            out += elements[i].asString();
        }
        return CallResult{true, Value(std::move(out))};
    }
    if (builtinAllowed("str_trim") || builtinAllowed("str_lower") ||
        builtinAllowed("str_upper")) {
        expectArgCount(1);
        Value s = eval(*expr.args[0], env);
        if (!s.isString()) {
            fail(expr.args[0]->line, expr.args[0]->col,
                 "built-in " + expr.callee + " expects a string (got: " +
                     std::string(valueTypeName(s)) + ")");
        }
        std::string result = s.asString();
        if (expr.callee == "str_trim") result = trimAscii(std::move(result));
        else if (expr.callee == "str_lower") result = toLowerAscii(std::move(result));
        else result = toUpperAscii(std::move(result));
        return CallResult{true, Value(std::move(result))};
    }
    if (builtinAllowed("str_contains") || builtinAllowed("str_starts_with") ||
        builtinAllowed("str_ends_with") || builtinAllowed("str_index_of")) {
        expectArgCount(2);
        Value s = eval(*expr.args[0], env);
        Value needle = eval(*expr.args[1], env);
        if (!s.isString() || !needle.isString()) {
            fail(expr.line, expr.col, "built-in " + expr.callee + " expects two strings");
        }
        const std::string& text = s.asString();
        const std::string& sub = needle.asString();
        if (expr.callee == "str_contains") {
            return CallResult{true, Value(text.find(sub) != std::string::npos)};
        }
        if (expr.callee == "str_starts_with") {
            return CallResult{true, Value(text.rfind(sub, 0) == 0)};
        }
        if (expr.callee == "str_ends_with") {
            return CallResult{
                true, Value(text.size() >= sub.size() &&
                            text.compare(text.size() - sub.size(), sub.size(), sub) == 0)};
        }
        size_t pos = text.find(sub);
        return CallResult{true,
                          Value(pos == std::string::npos ? -1LL
                                                         : static_cast<long long>(pos))};
    }
    if (builtinAllowed("str_replace")) {
        expectArgCount(3);
        Value s = eval(*expr.args[0], env);
        Value from = eval(*expr.args[1], env);
        Value to = eval(*expr.args[2], env);
        if (!s.isString() || !from.isString() || !to.isString()) {
            fail(expr.line, expr.col, "built-in str_replace expects three strings");
        }
        const std::string& text = s.asString();
        const std::string& needle = from.asString();
        std::string out;
        if (needle.empty()) {
            out = text;
        } else {
            size_t start = 0;
            while (true) {
                size_t pos = text.find(needle, start);
                if (pos == std::string::npos) {
                    out += text.substr(start);
                    break;
                }
                out += text.substr(start, pos - start);
                out += to.asString();
                start = pos + needle.size();
            }
        }
        return CallResult{true, Value(std::move(out))};
    }
    if (builtinAllowed("str_substr")) {
        expectArgCount(3);
        Value s = eval(*expr.args[0], env);
        Value startValue = eval(*expr.args[1], env);
        Value lengthValue = eval(*expr.args[2], env);
        if (!s.isString()) {
            fail(expr.args[0]->line, expr.args[0]->col,
                 "built-in str_substr expects a string as argument 1");
        }
        if (!startValue.isInteger() || !lengthValue.isInteger()) {
            fail(expr.line, expr.col, "built-in str_substr expects integer start and length");
        }
        long long start = startValue.isInt() ? startValue.asInt() : 0;
        if (startValue.isUInt()) {
            if (startValue.asUInt() > static_cast<unsigned long long>(LLONG_MAX)) {
                fail(expr.line, expr.col, "str_substr start is outside the int range");
            }
            start = static_cast<long long>(startValue.asUInt());
        }
        long long length = lengthValue.isInt() ? lengthValue.asInt() : 0;
        if (lengthValue.isUInt()) {
            if (lengthValue.asUInt() > static_cast<unsigned long long>(LLONG_MAX)) {
                fail(expr.line, expr.col, "str_substr length is outside the int range");
            }
            length = static_cast<long long>(lengthValue.asUInt());
        }
        const std::string& text = s.asString();
        if (start < 0 || length < 0 ||
            static_cast<unsigned long long>(start) > text.size() ||
            static_cast<unsigned long long>(length) >
                text.size() - static_cast<unsigned long long>(start)) {
            fail(expr.line, expr.col, "str_substr range is out of bounds");
        }
        return CallResult{true,
                          Value(text.substr(static_cast<size_t>(start),
                                            static_cast<size_t>(length)))};
    }

    static const std::set<std::string> kSysBuiltins = {
        "sys_open", "sys_read", "sys_write", "sys_close", "sys_file_exists",
        "sys_file_size", "sys_mkdir", "sys_remove", "sys_sha256",
        "sys_exec", "sys_spawn", "sys_wait", "sys_time",
        "sys_sleep", "sys_get_env", "sys_set_env", "sys_exit", "sys_args",
        "sys_create_window", "sys_show_window", "sys_destroy_window", "sys_poll_event",
        "sys_window_should_close", "sys_event_key", "sys_event_x", "sys_event_y",
        "sys_event_button", "sys_event_width", "sys_event_height", "sys_begin_frame",
        "sys_clear", "sys_fill_rect", "sys_draw_text", "sys_end_frame",
        "sys_lib_open", "sys_lib_symbol", "sys_lib_call_int", "sys_lib_close",
        "sys_net_tcp_connect", "sys_net_tcp_listen", "sys_net_tcp_accept",
        "sys_net_tcp_send", "sys_net_tcp_recv", "sys_net_tcp_shutdown",
        "sys_net_wait", "sys_net_udp_bind", "sys_net_udp_send", "sys_net_udp_recv",
        "sys_net_last_peer_ip", "sys_net_last_peer_port", "sys_net_local_port",
        "sys_net_resolve", "sys_net_close",
        "sys_term_isatty", "sys_term_width", "sys_term_height",
        "sys_term_raw_enable", "sys_term_raw_disable", "sys_term_restore",
        "sys_term_read", "sys_term_write",
        "sys_db_connect", "sys_db_exec", "sys_db_command", "sys_db_close",
        "sys_db_info"};
    if (kSysBuiltins.find(expr.callee) != kSysBuiltins.end() &&
        (forceBuiltin || !userFunction)) {
        if (!forceBuiltin && !sysAccessEnabled_) {
            fail(expr.line, expr.col,
                 "direct access to built-in '" + expr.callee +
                     "' requires sysAccess = true or --sys-access");
        }
        return invokeSysBuiltin(expr, env);
    }

    if (!sym) {
        fail(expr.line, expr.col, "function '" + expr.callee + "' is not defined");
    }
    std::shared_ptr<FunctionDef> fn;
    if (sym->kind == Symbol::Kind::Function) {
        fn = sym->func;
    } else {
        Value callee = readCellValue(cellForSymbol(*sym, expr.line, expr.col),
                                     expr.line, expr.col);
        if (!callee.isFunction() || !callee.asFunction().def) {
            fail(expr.line, expr.col,
                 "name '" + expr.callee + "' is not a function (it is a " +
                     std::string(valueTypeName(callee)) + ")");
        }
        fn = callee.asFunction().def;
    }
    if (expr.args.size() != fn->params.size()) {
        fail(expr.line, expr.col, "function '" + expr.callee + "' expects " +
                                      std::to_string(fn->params.size()) +
                                      (fn->params.size() == 1 ? " argument, but got "
                                                              : " arguments, but got ") +
                                      std::to_string(expr.args.size()));
    }
    std::vector<Value> args;
    args.reserve(expr.args.size());
    for (const auto& a : expr.args) args.push_back(eval(*a, env));
    return callUserFunction(*fn, args, expr.line, expr.col);
}

Value Interpreter::eval(Expr& expr, const std::shared_ptr<Environment>& env) {
    if (auto* e = dynamic_cast<IntLitExpr*>(&expr)) return Value(e->value);
    if (auto* e = dynamic_cast<FloatLitExpr*>(&expr)) return Value(e->value);
    if (auto* e = dynamic_cast<BoolLitExpr*>(&expr)) return Value(e->value);
    if (auto* e = dynamic_cast<StringLitExpr*>(&expr)) return Value(e->value);
    if (auto* e = dynamic_cast<VarExpr*>(&expr)) {
        if (e->slot >= 0) {
            if (Cell* cell = cellForSlot(env.get(), e->depth, e->slot)) {
                return readCellValue(*cell, e->line, e->col);
            }
        }
        Symbol* sym = env->find(e->name);
        if (!sym) return recovery_.undefinedVariable(e->name, e->line, e->col);
        if (sym->kind == Symbol::Kind::Function) {
            return Value(FunctionValue{sym->func});
        }
        Cell& cell = cellForSymbol(*sym, e->line, e->col);
        return readCellValue(cell, e->line, e->col);
    }
    if (auto* e = dynamic_cast<MemberExpr*>(&expr)) {
        (void)e;
        fail(expr.line, expr.col, "member access is not supported at runtime");
    }
    if (auto* e = dynamic_cast<ArrayLitExpr*>(&expr)) {
        std::vector<Value> elems;
        elems.reserve(e->elements.size());
        for (const auto& el : e->elements) elems.push_back(eval(*el, env));
        return Value(std::make_shared<ArrayValue>(std::move(elems)));
    }
    if (auto* e = dynamic_cast<UnaryExpr*>(&expr)) return evalUnary(*e, env);
    if (auto* e = dynamic_cast<AddressOfExpr*>(&expr)) return evalAddressOf(*e, env);
    if (auto* e = dynamic_cast<DerefExpr*>(&expr)) return evalDeref(*e, env);
    if (auto* e = dynamic_cast<BinaryExpr*>(&expr)) {
        if (e->op == BinaryOp::Div || e->op == BinaryOp::Mod) {
            return withDataPoint(RiskPointKind::Division, e->line, e->col,
                                 [&]() -> Value { return evalBinary(*e, env); });
        }
        return evalBinary(*e, env);
    }
    if (auto* e = dynamic_cast<IndexExpr*>(&expr)) return evalIndex(*e, env);
    if (auto* e = dynamic_cast<CallExpr*>(&expr)) {
        return withDataPoint(callRiskKind(*e, env), e->line, e->col, [&]() -> Value {
            CallResult r = invokeCall(*e, env);
            if (!r.hasValue) {
                return recovery_.missingReturnValue(e->callee, e->line, e->col);
            }
            return r.value;
        });
    }
    fail(expr.line, expr.col, "unknown expression node during execution");
}

Value Interpreter::evalAddressOf(AddressOfExpr& expr,
                                 const std::shared_ptr<Environment>& env) {
    auto* var = dynamic_cast<VarExpr*>(expr.operand.get());
    if (!var) {
        fail(expr.line, expr.col, "address-of (&) is only allowed on a local variable");
    }
    Cell* fastCell = nullptr;
    std::uint64_t fastCellId = 0;
    if (var->slot >= 0) {
        fastCell = cellForSlot(env.get(), var->depth, var->slot, &fastCellId);
    }
    Cell* cellPtr = fastCell;
    std::uint64_t cellId = fastCellId;
    if (cellPtr == nullptr) {
        Symbol* sym = env->find(var->name);
        if (!sym) {
            fail(var->line, var->col, "variable '" + var->name + "' is not defined");
        }
        if (sym->kind != Symbol::Kind::Variable) {
            fail(expr.line, expr.col, "cannot take address of function '" + var->name + "'");
        }
        cellPtr = &cellForSymbol(*sym, expr.line, expr.col);
        cellId = sym->var.cell;
    }
    Cell& cell = *cellPtr;
    if (cell.value.isArray() || cell.value.isMap() || cell.value.isFunction()) {
        fail(expr.line, expr.col,
             "cannot take address of " + std::string(valueTypeName(cell.value)) +
                 " variable '" + var->name +
                 "' (only non-array scalar variables are supported)");
    }
    if (cell.value.isPtr()) {
        fail(expr.line, expr.col,
             "pointer-to-pointer is not supported: cannot take address of pointer variable '" +
                 var->name + "'");
    }
    if (cell.value.isHandle()) {
        fail(expr.line, expr.col,
             "cannot take address of Handle variable '" + var->name +
                 "' (Handle is not a pointer target)");
    }
    return Value(PointerValue{cellId, cell.generation});
}

Value Interpreter::evalDeref(DerefExpr& expr, const std::shared_ptr<Environment>& env) {
    return withDataPoint(RiskPointKind::Dereference, expr.line, expr.col, [&]() -> Value {
        Value pointer = eval(*expr.operand, env);
        Cell& cell = derefCell(pointer, expr.line, expr.col);
        return readCellValue(cell, expr.line, expr.col);
    });
}

Value Interpreter::evalUnary(UnaryExpr& expr, const std::shared_ptr<Environment>& env) {
    Value v = eval(*expr.operand, env);
    if (expr.op == UnaryOp::Not) {
        if (v.isPtr()) {
            fail(expr.line, expr.col, "operator 'not' is not allowed on pointer values");
        }
        if (v.isHandle()) {
            fail(expr.line, expr.col, "operator 'not' is not allowed on Handle values");
        }
        return Value(!truthy(v, expr.line, expr.col));
    }
    if (v.isPtr()) {
        fail(expr.line, expr.col, "operator '-' is not allowed on pointer values");
    }
    if (v.isHandle()) {
        fail(expr.line, expr.col, "operator '-' is not allowed on Handle values");
    }
    if (v.isInt()) {
        if (v.asInt() == LLONG_MIN) fail(expr.line, expr.col, "overflow negating int");
        return Value(-v.asInt());
    }
    if (v.isFloat()) return Value(-v.asFloat());
    if (v.isUInt()) fail(expr.line, expr.col, "negating unsigned int is not allowed");
    fail(expr.line, expr.col, "operator - is only allowed on numeric values (got: " +
                                  std::string(valueTypeName(v)) + ")");
}

Value Interpreter::evalBinary(BinaryExpr& expr, const std::shared_ptr<Environment>& env) {
    if (expr.op == BinaryOp::And || expr.op == BinaryOp::Or) {
        Value left = eval(*expr.left, env);
        bool lt = truthy(left, expr.left->line, expr.left->col);
        if (expr.op == BinaryOp::And && !lt) return Value(false);
        if (expr.op == BinaryOp::Or && lt) return Value(true);
        Value right = eval(*expr.right, env);
        return Value(truthy(right, expr.right->line, expr.right->col));
    }

    Value a = eval(*expr.left, env);
    Value b = eval(*expr.right, env);

    const char* opName = binaryOpName(expr.op);
    if (a.isPtr() || b.isPtr()) {
        fail(expr.line, expr.col, "operator '" + std::string(opName) +
                                      "' is not allowed on pointer values");
    }
    if (a.isHandle() || b.isHandle()) {
        fail(expr.line, expr.col, "operator '" + std::string(opName) +
                                      "' is not allowed on Handle values");
    }

    auto requireNumeric = [&](const Value& v) {
        if (!isNumeric(v)) {
            fail(expr.line, expr.col, "operator " + std::string(opName) +
                                          " is only allowed on numeric values (got: " +
                                          valueTypeName(v) + ")");
        }
    };

    if (a.isString() || b.isString()) {
        if (!a.isString() || !b.isString()) {
            fail(expr.line, expr.col, "operator '" + std::string(opName) +
                                          "' cannot mix strings with non-string values");
        }
        const std::string& as = a.asString();
        const std::string& bs = b.asString();
        if (expr.op == BinaryOp::Add) return Value(as + bs);
        if (expr.op == BinaryOp::Eq) return Value(as == bs);
        if (expr.op == BinaryOp::Ne) return Value(as != bs);
        if (expr.op == BinaryOp::Lt || expr.op == BinaryOp::Gt ||
            expr.op == BinaryOp::Le || expr.op == BinaryOp::Ge) {
            int cmp = 0;
            const size_t common = std::min(as.size(), bs.size());
            for (size_t i = 0; i < common; ++i) {
                unsigned char ac = static_cast<unsigned char>(as[i]);
                unsigned char bc = static_cast<unsigned char>(bs[i]);
                if (ac != bc) {
                    cmp = ac < bc ? -1 : 1;
                    break;
                }
            }
            if (cmp == 0) {
                if (as.size() != bs.size()) cmp = as.size() < bs.size() ? -1 : 1;
            }
            bool result = false;
            if (expr.op == BinaryOp::Lt) result = cmp < 0;
            else if (expr.op == BinaryOp::Gt) result = cmp > 0;
            else if (expr.op == BinaryOp::Le) result = cmp <= 0;
            else result = cmp >= 0;
            return Value(result);
        }
        fail(expr.line, expr.col, "operator '" + std::string(opName) +
                                      "' is not supported on string values");
    }

    if (expr.op == BinaryOp::Eq || expr.op == BinaryOp::Ne) {
        bool eq = false;
        if (a.isBool() && b.isBool()) {
            eq = (a.asBool() == b.asBool());
        } else if (a.isBool() || b.isBool()) {
            Value av = a.isBool() ? Value(static_cast<long long>(a.asBool() ? 1 : 0)) : a;
            Value bv = b.isBool() ? Value(static_cast<long long>(b.asBool() ? 1 : 0)) : b;
            if (!isNumeric(av) || !isNumeric(bv)) {
                fail(expr.line, expr.col, "comparison with == or != is not supported between these types");
            }
            eq = numericEqual(av, bv);
        } else if (isNumeric(a) && isNumeric(b)) {
            eq = numericEqual(a, b);
        } else {
            fail(expr.line, expr.col, "comparison with == or != is not supported between these types");
        }
        return Value(expr.op == BinaryOp::Eq ? eq : !eq);
    }

    if (expr.op == BinaryOp::Lt || expr.op == BinaryOp::Gt ||
        expr.op == BinaryOp::Le || expr.op == BinaryOp::Ge) {
        if (!isNumeric(a) || !isNumeric(b)) {
            fail(expr.line, expr.col, "ordered comparison is only allowed on numeric values");
        }
        bool result = false;
        switch (expr.op) {
            case BinaryOp::Lt: result = numericLess(a, b); break;
            case BinaryOp::Gt: result = numericLess(b, a); break;
            case BinaryOp::Le: result = numericLess(a, b) || numericEqual(a, b); break;
            case BinaryOp::Ge: result = numericLess(b, a) || numericEqual(a, b); break;
            default: break;
        }
        return Value(result);
    }

    requireNumeric(a);
    requireNumeric(b);

    if (expr.op == BinaryOp::Div) {
        double x = toDouble(a);
        double y = toDouble(b);
        if (y == 0.0) {
            guardChecker_.checkZeroDivisor(false, expr.line, expr.col, currentFunctionName());
            fail(expr.line, expr.col, "division by zero");
        }
        return Value(x / y);
    }

    if (a.isFloat() || b.isFloat()) {
        double x = toDouble(a);
        double y = toDouble(b);
        switch (expr.op) {
            case BinaryOp::Add: return Value(x + y);
            case BinaryOp::Sub: return Value(x - y);
            case BinaryOp::Mul: return Value(x * y);
            case BinaryOp::Mod:
                if (y == 0.0) {
                    guardChecker_.checkZeroDivisor(true, expr.line, expr.col,
                                                   currentFunctionName());
                    fail(expr.line, expr.col, "modulo by zero");
                }
                return Value(std::fmod(x, y));
            default: break;
        }
    }

    if (a.isUInt() || b.isUInt()) {
        long long sa = a.isInt() ? a.asInt() : 0;
        long long sb = b.isInt() ? b.asInt() : 0;
        if ((a.isInt() && sa < 0) || (b.isInt() && sb < 0)) {
            fail(expr.line, expr.col, "mixing negative numbers and unsigned int in operator " +
                                          std::string(opName) + " is not allowed");
        }
        unsigned long long ua = a.isUInt() ? a.asUInt() : static_cast<unsigned long long>(sa);
        unsigned long long ub = b.isUInt() ? b.asUInt() : static_cast<unsigned long long>(sb);
        unsigned long long out = 0;
        bool ok = true;
        if (expr.op == BinaryOp::Add) ok = addULL(ua, ub, out);
        else if (expr.op == BinaryOp::Sub) ok = subULL(ua, ub, out);
        else if (expr.op == BinaryOp::Mul) ok = mulULL(ua, ub, out);
        else if (expr.op == BinaryOp::Mod) {
            if (ub == 0) {
                guardChecker_.checkZeroDivisor(true, expr.line, expr.col, currentFunctionName());
                fail(expr.line, expr.col, "modulo by zero");
            }
            out = ua % ub;
        } else {
            fail(expr.line, expr.col, "unknown operator for unsigned int");
        }
        if (!ok) fail(expr.line, expr.col, "overflow or underflow in unsigned int arithmetic");
        return Value(out);
    }

    long long x = a.asInt();
    long long y = b.asInt();
    long long out = 0;
    if (expr.op == BinaryOp::Add) {
        if (!addLL(x, y, out)) fail(expr.line, expr.col, "overflow in int addition");
        return Value(out);
    }
    if (expr.op == BinaryOp::Sub) {
        if (!subLL(x, y, out)) fail(expr.line, expr.col, "overflow in int subtraction");
        return Value(out);
    }
    if (expr.op == BinaryOp::Mul) {
        if (!mulLL(x, y, out)) fail(expr.line, expr.col, "overflow in int multiplication");
        return Value(out);
    }
    if (expr.op == BinaryOp::Mod) {
        if (y == 0) {
            guardChecker_.checkZeroDivisor(true, expr.line, expr.col, currentFunctionName());
            fail(expr.line, expr.col, "modulo by zero");
        }
        if (x == LLONG_MIN && y == -1) return Value(0LL);
        return Value(x % y);
    }
    fail(expr.line, expr.col, "unknown binary operator");
}

Value Interpreter::evalIndex(IndexExpr& expr, const std::shared_ptr<Environment>& env) {
    return withDataPoint(RiskPointKind::ArrayIndex, expr.line, expr.col, [&]() -> Value {
        Value target = eval(*expr.target, env);
        if (target.isPtr()) {
            fail(expr.target->line, expr.target->col,
                 "index access on pointer values is not supported");
        }
        if (target.isHandle()) {
            fail(expr.target->line, expr.target->col,
                 "index access on Handle values is not supported");
        }
        if (!target.isArray() && !target.isString() && !target.isMap()) {
            fail(expr.target->line, expr.target->col,
                 "index access is only allowed on arrays, maps, or strings (got: " +
                     std::string(valueTypeName(target)) + ")");
        }
        Value index = eval(*expr.index, env);
        if (target.isMap()) {
            if (!index.isString()) {
                fail(expr.index->line, expr.index->col,
                     "map index must be string (got: " +
                         std::string(valueTypeName(index)) + ")");
            }
            const auto& entries = target.asMap()->entries;
            auto it = entries.find(index.asString());
            if (it == entries.end()) {
                fail(expr.line, expr.col,
                     "map key '" + index.asString() + "' is not defined");
            }
            return it->second;
        }
        if (target.isString()) {
            const std::string& text = target.asString();
            unsigned long long idx = arrayIndex(index, text.size(), expr.line, expr.col);
            return Value(text.substr(static_cast<size_t>(idx), 1));
        }
        auto arr = target.asArray();
        unsigned long long idx = arrayIndex(index, arr->elements.size(), expr.line, expr.col);
        return arr->elements[static_cast<size_t>(idx)];
    });
}

}
