#pragma once

#include "diagnostic.hpp"
#include "types.hpp"

#include <functional>
#include <iosfwd>
#include <string>
#include <utility>

namespace raha {

class RecoveryPolicy {
public:
    using RecoverObserver = std::function<void(const std::string&)>;

    RecoveryPolicy(bool strict, std::ostream* warnings, std::string sourcePath);

    bool strict() const { return strict_; }
    void setRecoverObserver(RecoverObserver observer) {
        recoverObserver_ = std::move(observer);
    }

    Value undefinedVariable(const std::string& name, int line, int col);
    Value missingReturnValue(const std::string& functionName, int line, int col);
    Value uninitializedShared(const std::string& name, int line, int col);

    bool recoverNumericConversion(DeclaredTypeKind target, const Value& value, Value& converted,
                                  int line, int col);

private:
    bool strict_ = false;
    std::ostream* warnings_ = nullptr;
    std::string sourcePath_;
    RecoverObserver recoverObserver_;

    void warning(int line, int col, const std::string& message) const;
    void notifyRecovered(const std::string& reason);
    [[noreturn]] void strictFailure(int line, int col, const std::string& message) const;
};

}
