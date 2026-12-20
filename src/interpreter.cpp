#include "interpreter.hpp"

#include "diagnostic.hpp"

#include <array>
#include <charconv>
#include <climits>
#include <cmath>
#include <ostream>
#include <sstream>

namespace raha {

namespace {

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

}

Interpreter::Interpreter(std::ostream& out) : out_(out) {}

void Interpreter::fail(int line, int col, const std::string& message) const {
    throw RahaError(ErrorPhase::Runtime, line, col, message);
}

void Interpreter::run(const Program& program) {
    auto global = std::make_shared<Environment>(ScopeKind::TopLevel);
    for (const auto& stmt : program.statements) {
        Flow f = executeStmt(*stmt, global);
        if (f.kind == Flow::Kind::Return) {
            fail(stmt->line, stmt->col, "return statement is not allowed at top level");
        }
    }
}

bool Interpreter::truthy(const Value& value, int line, int col) const {
    if (value.isBool()) return value.asBool();
    if (value.isInt()) return value.asInt() != 0;
    if (value.isUInt()) return value.asUInt() != 0;
    if (value.isFloat()) return value.asFloat() != 0.0;
    fail(line, col, "array in condition/logical context is not allowed (got: array)");
}

unsigned long long Interpreter::arrayIndex(const Value& value, size_t length, int line,
                                           int col) const {
    if (!value.isInteger()) {
        fail(line, col, "array index must be int (got: " + std::string(valueTypeName(value)) + ")");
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
                                     const std::string& name, int line, int col) const {
    switch (type) {
        case DeclaredTypeKind::Int:
            if (value.isInt()) return value;
            if (value.isUInt()) {
                if (value.asUInt() > static_cast<unsigned long long>(LLONG_MAX)) {
                    fail(line, col, "unsigned int value is outside the int range (variable '" + name + "')");
                }
                return Value(static_cast<long long>(value.asUInt()));
            }
            break;
        case DeclaredTypeKind::UnsignedInt:
            if (value.isUInt()) return value;
            if (value.isInt()) {
                if (value.asInt() < 0) {
                    fail(line, col, "negative value is not allowed for unsigned int (variable '" + name + "')");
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
    }
    fail(line, col, "type mismatch: variable '" + name + "' has type " +
                        std::string(declaredTypeName(type)) + ", but value has type " +
                        valueTypeName(value));
}

void Interpreter::assignSlot(VarSlot& slot, const std::string& name, const Value& value,
                             int line, int col) {
    if (slot.fixed) {
        slot.value = convertToDeclared(slot.lock, value, name, line, col);
    } else {
        slot.value = value;
    }
}

void Interpreter::assignPlain(const std::shared_ptr<Environment>& env, const std::string& name,
                              const Value& value, int line, int col) {
    Symbol* sym = env->find(name);
    if (!sym) {
        env->symbols[name] = Symbol::makeVariable(value);
        return;
    }
    if (sym->kind == Symbol::Kind::Function) {
        fail(line, col, "cannot assign to function '" + name + "'");
    }
    assignSlot(sym->var, name, value, line, col);
}

std::string Interpreter::formatValue(const Value& value) const {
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
    if (value.isArray()) {
        const auto& arr = value.asArray();
        std::string s = "[";
        for (size_t i = 0; i < arr->elements.size(); ++i) {
            if (i) s += ", ";
            s += formatValue(arr->elements[i]);
        }
        s += "]";
        return s;
    }
    return "?";
}

Interpreter::Flow Interpreter::executeBlock(const Block& block,
                                            const std::shared_ptr<Environment>& parent) {
    auto env = std::make_shared<Environment>(ScopeKind::Block, parent);
    for (const auto& stmt : block.statements) {
        Flow f = executeStmt(*stmt, env);
        if (f.kind == Flow::Kind::Return) return f;
    }
    return Flow{};
}

Interpreter::CallResult Interpreter::callUserFunction(const FunctionDef& def,
                                                      const std::vector<Value>& args,
                                                      int line, int col) {
    if (callDepth_ >= kMaxCallDepth) {
        fail(line, col, "maximum function call depth (" + std::to_string(kMaxCallDepth) +
                            ") exceeded (infinite recursion?)");
    }
    struct DepthGuard {
        int& depth;
        ~DepthGuard() { --depth; }
    } guard{callDepth_};
    ++callDepth_;

    auto callEnv = std::make_shared<Environment>(ScopeKind::Function, def.closure);
    for (size_t i = 0; i < def.params.size(); ++i) {
        callEnv->symbols[def.params[i]] = Symbol::makeVariable(args[i]);
    }
    Flow f = executeBlock(*def.body, callEnv);
    CallResult result;
    if (f.kind == Flow::Kind::Return) {
        result.hasValue = f.hasValue;
        if (f.hasValue) result.value = std::move(f.value);
    }
    return result;
}

Interpreter::CallResult Interpreter::invokeCall(CallExpr& expr,
                                                const std::shared_ptr<Environment>& env) {
    if (expr.callee == "print") {
        for (size_t i = 0; i < expr.args.size(); ++i) {
            Value v = eval(*expr.args[i], env);
            if (i) out_ << ' ';
            out_ << formatValue(v);
        }
        out_ << '\n';
        return CallResult{true, Value(0LL)};
    }
    if (expr.callee == "len") {
        if (expr.args.size() != 1) {
            fail(expr.line, expr.col, "built-in len expects 1 argument, but got " +
                                          std::to_string(expr.args.size()));
        }
        Value v = eval(*expr.args[0], env);
        if (!v.isArray()) {
            fail(expr.line, expr.col, "built-in len is only allowed on arrays (got: " +
                                          std::string(valueTypeName(v)) + ")");
        }
        return CallResult{true, Value(static_cast<long long>(v.asArray()->elements.size()))};
    }

    Symbol* sym = env->find(expr.callee);
    if (!sym) {
        fail(expr.line, expr.col, "function '" + expr.callee + "' is not defined");
    }
    if (sym->kind != Symbol::Kind::Function) {
        fail(expr.line, expr.col, "name '" + expr.callee + "' is not a function (it is a variable)");
    }
    std::shared_ptr<FunctionDef> fn = sym->func;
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

Interpreter::Flow Interpreter::executeStmt(Stmt& stmt,
                                           const std::shared_ptr<Environment>& env) {
    if (auto* block = dynamic_cast<Block*>(&stmt)) {
        return executeBlock(*block, env);
    }

    if (auto* s = dynamic_cast<AssignStmt*>(&stmt)) {
        Value rhs = eval(*s->value, env);
        if (s->kind == AssignKind::SharedAssign || s->kind == AssignKind::SharedDeclare) {
            Environment* target = env->sharedTarget();
            auto it = target->symbols.find(s->name);
            if (s->kind == AssignKind::SharedDeclare) {
                if (it != target->symbols.end()) {
                    if (it->second.kind == Symbol::Kind::Function) {
                        fail(s->line, s->col, "name '" + s->name + "' is already defined as a function");
                    }
                    fail(s->line, s->col, "redefinition of variable '" + s->name +
                                              "' with shared := is not allowed in the target scope");
                }
                target->symbols[s->name] = Symbol::makeVariable(rhs);
            } else {
                if (it == target->symbols.end()) {
                    target->symbols[s->name] = Symbol::makeVariable(rhs);
                } else if (it->second.kind == Symbol::Kind::Function) {
                    fail(s->line, s->col, "cannot assign to function '" + s->name + "'");
                } else {
                    assignSlot(it->second.var, s->name, rhs, s->line, s->col);
                }
            }
            return Flow{};
        }
        if (s->kind == AssignKind::Declare) {
            if (env->symbols.find(s->name) != env->symbols.end()) {
                fail(s->line, s->col, "redefinition of variable '" + s->name +
                                           "' in the same scope is not allowed");
            }
            env->symbols[s->name] = Symbol::makeVariable(rhs);
            return Flow{};
        }
        assignPlain(env, s->name, rhs, s->line, s->col);
        return Flow{};
    }

    if (auto* s = dynamic_cast<TypedDeclStmt*>(&stmt)) {
        Value init = eval(*s->init, env);
        if (env->symbols.find(s->name) != env->symbols.end()) {
            fail(s->line, s->col, "redefinition of variable '" + s->name +
                                       "' in the same scope is not allowed");
        }
        Value converted = convertToDeclared(s->type, init, s->name, s->line, s->col);
        env->symbols[s->name] = Symbol::makeVariable(converted, s->fixed, s->type);
        return Flow{};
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
        loopEnv->symbols[s->var] = Symbol::makeVariable(initVal);
        while (true) {
            Value c = eval(*s->cond, loopEnv);
            if (!truthy(c, s->cond->line, s->cond->col)) break;
            Flow f = executeBlock(*s->body, loopEnv);
            if (f.kind == Flow::Kind::Return) return f;
            Value upd = eval(*s->update, loopEnv);
            assignPlain(loopEnv, s->updateVar, upd, s->update->line, s->update->col);
        }
        return Flow{};
    }

    if (auto* s = dynamic_cast<ForInStmt*>(&stmt)) {
        if (s->isRange()) {
            Value startVal = eval(*s->collection, env);
            Value endVal = eval(*s->rangeEnd, env);
            long long start = rangeBound(startVal, s->collection->line, s->collection->col, "start");
            long long end = rangeBound(endVal, s->rangeEnd->line, s->rangeEnd->col, "end");
            auto loopEnv = std::make_shared<Environment>(ScopeKind::Block, env);
            loopEnv->symbols[s->var] = Symbol::makeVariable(Value(0LL));
            for (long long i = start; i < end;) {
                loopEnv->symbols[s->var].var.value = Value(i);
                Flow f = executeBlock(*s->body, loopEnv);
                if (f.kind == Flow::Kind::Return) return f;
                if (i == LLONG_MAX) break;
                ++i;
            }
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
        loopEnv->symbols[s->var] = Symbol::makeVariable(Value(0LL));
        for (size_t i = 0; i < arr->elements.size(); ++i) {
            loopEnv->symbols[s->var].var.value = Value(static_cast<long long>(i));
            Flow f = executeBlock(*s->body, loopEnv);
            if (f.kind == Flow::Kind::Return) return f;
        }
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
        loopEnv->symbols[s->var] = Symbol::makeVariable(Value(0LL));
        for (size_t i = 0; i < arr->elements.size(); ++i) {
            Value elem = arr->elements[i];
            loopEnv->symbols[s->var].var.value = elem;
            Flow f = executeBlock(*s->body, loopEnv);
            if (f.kind == Flow::Kind::Return) return f;
        }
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
        if (env->symbols.find(s->name) != env->symbols.end()) {
            fail(s->line, s->col, "name '" + s->name + "' is already defined in this scope");
        }
        auto def = std::make_shared<FunctionDef>();
        def->name = s->name;
        def->params = s->params;
        def->body = s->body.get();
        def->closure = env;
        env->symbols[s->name] = Symbol::makeFunction(def);
        return Flow{};
    }

    if (auto* s = dynamic_cast<ExprStmt*>(&stmt)) {
        if (auto* call = dynamic_cast<CallExpr*>(s->expr.get())) {
            invokeCall(*call, env);
        } else {
            eval(*s->expr, env);
        }
        return Flow{};
    }

    fail(stmt.line, stmt.col, "unknown statement node during execution");
}

Value Interpreter::eval(Expr& expr, const std::shared_ptr<Environment>& env) {
    if (auto* e = dynamic_cast<IntLitExpr*>(&expr)) return Value(e->value);
    if (auto* e = dynamic_cast<FloatLitExpr*>(&expr)) return Value(e->value);
    if (auto* e = dynamic_cast<BoolLitExpr*>(&expr)) return Value(e->value);
    if (auto* e = dynamic_cast<VarExpr*>(&expr)) {
        Symbol* sym = env->find(e->name);
        if (!sym) fail(e->line, e->col, "variable '" + e->name + "' is not defined");
        if (sym->kind == Symbol::Kind::Function) {
            fail(e->line, e->col, "function '" + e->name +
                                      "' is not a first-class value and cannot be used as a value");
        }
        return sym->var.value;
    }
    if (auto* e = dynamic_cast<ArrayLitExpr*>(&expr)) {
        std::vector<Value> elems;
        elems.reserve(e->elements.size());
        for (const auto& el : e->elements) elems.push_back(eval(*el, env));
        return Value(std::make_shared<ArrayValue>(std::move(elems)));
    }
    if (auto* e = dynamic_cast<UnaryExpr*>(&expr)) return evalUnary(*e, env);
    if (auto* e = dynamic_cast<BinaryExpr*>(&expr)) return evalBinary(*e, env);
    if (auto* e = dynamic_cast<IndexExpr*>(&expr)) return evalIndex(*e, env);
    if (auto* e = dynamic_cast<CallExpr*>(&expr)) {
        CallResult r = invokeCall(*e, env);
        if (!r.hasValue) {
            fail(e->line, e->col, "function '" + e->callee +
                                      "' does not return a value (empty return or no return)");
        }
        return r.value;
    }
    fail(expr.line, expr.col, "unknown expression node during execution");
}

Value Interpreter::evalUnary(UnaryExpr& expr, const std::shared_ptr<Environment>& env) {
    Value v = eval(*expr.operand, env);
    if (expr.op == UnaryOp::Not) return Value(!truthy(v, expr.line, expr.col));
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

    auto requireNumeric = [&](const Value& v) {
        if (!isNumeric(v)) {
            fail(expr.line, expr.col, "operator " + std::string(opName) +
                                          " is only allowed on numeric values (got: " +
                                          valueTypeName(v) + ")");
        }
    };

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
        if (y == 0.0) fail(expr.line, expr.col, "division by zero");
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
                if (y == 0.0) fail(expr.line, expr.col, "modulo by zero");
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
            if (ub == 0) fail(expr.line, expr.col, "modulo by zero");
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
        if (y == 0) fail(expr.line, expr.col, "modulo by zero");
        if (x == LLONG_MIN && y == -1) return Value(0LL);
        return Value(x % y);
    }
    fail(expr.line, expr.col, "unknown binary operator");
}

Value Interpreter::evalIndex(IndexExpr& expr, const std::shared_ptr<Environment>& env) {
    Value target = eval(*expr.target, env);
    if (!target.isArray()) {
        fail(expr.target->line, expr.target->col,
             "index access is only allowed on arrays (got: " +
                 std::string(valueTypeName(target)) + ")");
    }
    Value index = eval(*expr.index, env);
    auto arr = target.asArray();
    unsigned long long idx = arrayIndex(index, arr->elements.size(), expr.line, expr.col);
    return arr->elements[static_cast<size_t>(idx)];
}

}
