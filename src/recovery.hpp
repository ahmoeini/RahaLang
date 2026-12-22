#pragma once

#include "diagnostic.hpp"
#include "types.hpp"

#include <iosfwd>
#include <string>

namespace raha {

class RecoveryPolicy {
public:
    RecoveryPolicy(bool strict, std::ostream* warnings, std::string sourcePath);

    bool strict() const { return strict_; }

    Value undefinedVariable(const std::string& name, int line, int col);
    Value missingReturnValue(const std::string& functionName, int line, int col);
    Value uninitializedShared(const std::string& name, int line, int col);

    bool recoverNumericConversion(DeclaredTypeKind target, const Value& value, Value& converted,
                                  int line, int col);

private:
    bool strict_ = false;
    std::ostream* warnings_ = nullptr;
    std::string sourcePath_;

    void warning(int line, int col, const std::string& message) const;
    [[noreturn]] void strictFailure(int line, int col, const std::string& message) const;
};

}
