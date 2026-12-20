#pragma once

#include "ast.hpp"
#include "environment.hpp"
#include "types.hpp"

#include <iosfwd>
#include <memory>
#include <string>

namespace raha {

class Interpreter {
public:
    explicit Interpreter(std::ostream& out);

    void run(const Program& program);

private:
    struct Flow {
        enum class Kind { Normal, Return } kind = Kind::Normal;
        bool hasValue = false;
        Value value;
    };

    struct CallResult {
        bool hasValue = false;
        Value value;
    };

    static constexpr int kMaxCallDepth = 100;

    std::ostream& out_;
    int callDepth_ = 0;

    [[noreturn]] void fail(int line, int col, const std::string& message) const;

    Flow executeStmt(Stmt& stmt, const std::shared_ptr<Environment>& env);
    Flow executeBlock(const Block& block, const std::shared_ptr<Environment>& parent);

    Value eval(Expr& expr, const std::shared_ptr<Environment>& env);
    Value evalBinary(BinaryExpr& expr, const std::shared_ptr<Environment>& env);
    Value evalUnary(UnaryExpr& expr, const std::shared_ptr<Environment>& env);
    Value evalIndex(IndexExpr& expr, const std::shared_ptr<Environment>& env);
    CallResult invokeCall(CallExpr& expr, const std::shared_ptr<Environment>& env);
    CallResult callUserFunction(const FunctionDef& def, const std::vector<Value>& args,
                                int line, int col);

    bool truthy(const Value& value, int line, int col) const;
    unsigned long long arrayIndex(const Value& value, size_t length, int line, int col) const;
    long long rangeBound(const Value& value, int line, int col, const char* which) const;

    Value convertToDeclared(DeclaredTypeKind type, const Value& value,
                            const std::string& name, int line, int col) const;
    void assignSlot(VarSlot& slot, const std::string& name, const Value& value,
                    int line, int col);
    void assignPlain(const std::shared_ptr<Environment>& env, const std::string& name,
                     const Value& value, int line, int col);
    bool validateArrayOperand(const Value& value, int line, int col, const std::string& op) const;

    std::string formatValue(const Value& value) const;
};

}
