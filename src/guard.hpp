#pragma once

#include "precondition.hpp"
#include "types.hpp"

#include <cstddef>
#include <map>
#include <string>

namespace raha {

enum class PointerStatus { Valid, NotPointer, Invalid, Dangling };

class GuardChecker {
public:
    explicit GuardChecker(bool enabled = true);

    bool enabled() const { return enabled_; }

    void checkEntry(const FunctionPreconditions& preconditions,
                    const std::map<std::string, Value>& arguments,
                    const std::map<std::string, PointerStatus>& pointerStatuses,
                    int line, int col) const;

    void checkArrayIndex(const Value& index, std::size_t length, int line, int col,
                         const std::string& functionName) const;

    void checkZeroDivisor(bool modulo, int line, int col,
                          const std::string& functionName) const;

    void checkDereference(const Value& pointer, PointerStatus status, int line, int col,
                          const std::string& functionName) const;

    [[noreturn]] void checkInvalidFree(const std::string& reason, int line, int col,
                                       const std::string& functionName) const;

private:
    bool enabled_ = true;
};

}
