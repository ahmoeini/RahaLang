#include "analyzer.hpp"

#include "diagnostic.hpp"

#include <set>

namespace raha {

namespace {
bool isBoolOrNumeric(const StaticType& t) {
    return t.kind == StaticTypeKind::Bool || isNumericType(t);
}
}

void Analyzer::analyze(const Program& program) {
    scopes_.clear();
    inFunction_ = false;
    returnTypes_.clear();
    hasBareReturn_ = false;

    Scope top;
    top.kind = ScopeKind::TopLevel;
    scopes_.push_back(std::move(top));

    for (const auto& stmt : program.statements) {
        bool terminated = analyzeStmt(*stmt);
        if (terminated) break;
    }
}

void Analyzer::error(int line, int col, const std::string& message) const {
    throw RahaError(ErrorPhase::Analyze, line, col, message);
}

void Analyzer::pushScope(ScopeKind kind) {
    Scope s;
    s.kind = kind;
    scopes_.push_back(std::move(s));
}

void Analyzer::popScope() {
    if (scopes_.size() > 1) scopes_.pop_back();
}

Analyzer::Symbol* Analyzer::lookup(const std::string& name) {
    for (size_t i = scopes_.size(); i-- > 0;) {
        auto it = scopes_[i].symbols.find(name);
        if (it != scopes_[i].symbols.end()) return &it->second;
    }
    return nullptr;
}

Analyzer::Symbol* Analyzer::lookupLocal(const std::string& name) {
    if (scopes_.empty()) return nullptr;
    auto it = scopes_.back().symbols.find(name);
    if (it == scopes_.back().symbols.end()) return nullptr;
    return &it->second;
}

void Analyzer::checkBuiltinName(const std::string& name, int line, int col) const {
    if (name == "print" || name == "len") {
        error(line, col, "name '" + name + "' is reserved for a built-in function and cannot be used as a variable or parameter name");
    }
}

void Analyzer::checkCondition(const StaticType& type, int line, int col,
                              const std::string& where) const {
    if (isUnknownType(type)) return;
    if (isBoolOrNumeric(type)) return;
    error(line, col, "condition of " + where + " must be Bool or numeric (got: " +
                         staticTypeName(type.kind) + ")");
}

StaticType Analyzer::canonicalDeclared(DeclaredTypeKind declared) {
    switch (declared) {
        case DeclaredTypeKind::Int: return typeOf(StaticTypeKind::Int);
        case DeclaredTypeKind::UnsignedInt: return typeOf(StaticTypeKind::UnsignedInt);
        case DeclaredTypeKind::Float: return typeOf(StaticTypeKind::Float);
        case DeclaredTypeKind::Bool: return typeOf(StaticTypeKind::Bool);
        case DeclaredTypeKind::Array: return typeOf(StaticTypeKind::Array);
    }
    return unknownType();
}

void Analyzer::checkDeclaredCompatible(DeclaredTypeKind declared, const StaticType& rhs,
                                       const std::string& name, int line, int col,
                                       const std::string& context) const {
    if (isUnknownType(rhs)) return;
    bool ok = false;
    switch (declared) {
        case DeclaredTypeKind::Int:
        case DeclaredTypeKind::UnsignedInt: ok = isIntegerType(rhs); break;
        case DeclaredTypeKind::Float: ok = (rhs.kind == StaticTypeKind::Float); break;
        case DeclaredTypeKind::Bool: ok = (rhs.kind == StaticTypeKind::Bool); break;
        case DeclaredTypeKind::Array: ok = (rhs.kind == StaticTypeKind::Array); break;
    }
    if (!ok) {
        error(line, col, "type mismatch: " + context + " for '" + name + "' has type " +
                             declaredTypeName(declared) + ", but value has type " +
                             staticTypeName(rhs.kind));
    }
}

void Analyzer::checkFixedCompatible(const VarInfo& info, const StaticType& rhs,
                                    const std::string& name, int line, int col) const {
    if (isUnknownType(rhs)) return;
    bool ok = false;
    switch (info.lock) {
        case DeclaredTypeKind::Int:
        case DeclaredTypeKind::UnsignedInt: ok = isIntegerType(rhs); break;
        case DeclaredTypeKind::Float: ok = (rhs.kind == StaticTypeKind::Float); break;
        case DeclaredTypeKind::Bool: ok = (rhs.kind == StaticTypeKind::Bool); break;
        case DeclaredTypeKind::Array: ok = (rhs.kind == StaticTypeKind::Array); break;
    }
    if (!ok) {
        error(line, col, "type mismatch: variable '" + name + "' has type " +
                             declaredTypeName(info.lock) + ", is locked, and a value of type " +
                             staticTypeName(rhs.kind) + " is not assignable");
    }
}

void Analyzer::assignToVar(VarInfo& info, const std::string& name, const StaticType& rhs,
                           int line, int col) {
    if (info.fixed) {
        checkFixedCompatible(info, rhs, name, line, col);
        info.type = canonicalDeclared(info.lock);
    } else {
        info.type = rhs;
    }
}

void Analyzer::declareLocal(const std::string& name, const VarInfo& info, int line, int col) {
    checkBuiltinName(name, line, col);
    if (lookupLocal(name) != nullptr) {
        error(line, col, "redefinition of variable '" + name + "' in the same scope is not allowed");
    }
    Symbol sym;
    sym.isFunction = false;
    sym.var = info;
    scopes_.back().symbols[name] = std::move(sym);
}

void Analyzer::assignPlain(const std::string& name, const StaticType& rhs, int line, int col) {
    Symbol* sym = lookup(name);
    if (!sym) {
        VarInfo info;
        info.type = rhs;
        declareLocal(name, info, line, col);
        return;
    }
    if (sym->isFunction) {
        error(line, col, "cannot assign to function '" + name + "'");
    }
    assignToVar(sym->var, name, rhs, line, col);
}

void Analyzer::degradeGlobals() {
    if (scopes_.empty()) return;
    for (auto& entry : scopes_[0].symbols) {
        Symbol& sym = entry.second;
        if (!sym.isFunction && !sym.var.fixed) sym.var.type = unknownType();
    }
}

StaticType Analyzer::joinTypes(const StaticType& a, const StaticType& b) {
    if (a.kind == b.kind) return a;
    return unknownType();
}

Analyzer::Scopes Analyzer::mergeStates(const Scopes& a, const Scopes& b) {
    Scopes out = a;
    size_t depth = std::min(a.size(), b.size());
    for (size_t i = 0; i < depth; ++i) {
        std::map<std::string, Symbol> merged;
        for (const auto& entry : a[i].symbols) {
            const std::string& name = entry.first;
            const Symbol& sa = entry.second;
            auto it = b[i].symbols.find(name);
            if (it == b[i].symbols.end()) continue;
            const Symbol& sb = it->second;
            if (sa.isFunction != sb.isFunction) continue;
            if (sa.isFunction) {
                merged[name] = sa;
            } else {
                VarInfo v;
                v.fixed = sa.var.fixed && sb.var.fixed && sa.var.lock == sb.var.lock;
                v.lock = sa.var.lock;
                v.type = joinTypes(sa.var.type, sb.var.type);
                if (v.fixed) v.type = canonicalDeclared(v.lock);
                Symbol sym;
                sym.isFunction = false;
                sym.var = v;
                merged[name] = std::move(sym);
            }
        }
        out[i].symbols = std::move(merged);
    }
    return out;
}

bool Analyzer::analyzeStmt(Stmt& stmt) {
    if (auto* b = dynamic_cast<Block*>(&stmt)) return analyzeBlock(*b);
    if (auto* s = dynamic_cast<IfStmt*>(&stmt)) return analyzeIf(*s);
    if (auto* s = dynamic_cast<WhileStmt*>(&stmt)) return analyzeWhile(*s);
    if (auto* s = dynamic_cast<ForCStmt*>(&stmt)) return analyzeForC(*s);
    if (auto* s = dynamic_cast<ForInStmt*>(&stmt)) return analyzeForIn(*s);
    if (auto* s = dynamic_cast<ForOfStmt*>(&stmt)) return analyzeForOf(*s);
    if (auto* s = dynamic_cast<FuncDeclStmt*>(&stmt)) return analyzeFunction(*s);
    if (auto* s = dynamic_cast<ReturnStmt*>(&stmt)) return analyzeReturn(*s);
    if (auto* s = dynamic_cast<AssignStmt*>(&stmt)) return analyzeAssign(*s);
    if (auto* s = dynamic_cast<TypedDeclStmt*>(&stmt)) return analyzeTypedDecl(*s);
    if (auto* s = dynamic_cast<ExprStmt*>(&stmt)) return analyzeExprStmt(*s);
    error(stmt.line, stmt.col, "unknown statement node during analysis");
}

bool Analyzer::analyzeBlock(Block& block) {
    pushScope(ScopeKind::Block);
    bool terminated = false;
    for (const auto& st : block.statements) {
        terminated = analyzeStmt(*st);
        if (terminated) break;
    }
    popScope();
    return terminated;
}

bool Analyzer::analyzeIf(IfStmt& stmt) {
    StaticType cond = analyzeExpr(*stmt.cond);
    checkCondition(cond, stmt.cond->line, stmt.cond->col, "if");

    Scopes before = scopes_;
    bool thenTerm = analyzeBlock(*stmt.thenBlock);
    Scopes afterThen = scopes_;

    bool elseTerm = false;
    Scopes afterElse;
    if (stmt.elseBranch) {
        scopes_ = before;
        if (auto* blk = dynamic_cast<Block*>(stmt.elseBranch.get())) {
            elseTerm = analyzeBlock(*blk);
        } else if (auto* nested = dynamic_cast<IfStmt*>(stmt.elseBranch.get())) {
            elseTerm = analyzeIf(*nested);
        } else {
            error(stmt.line, stmt.col, "invalid else branch");
        }
        afterElse = scopes_;
    } else {
        afterElse = before;
        elseTerm = false;
    }

    if (thenTerm && elseTerm) {
        scopes_ = mergeStates(afterThen, afterElse);
        return true;
    }
    if (thenTerm) {
        scopes_ = afterElse;
        return false;
    }
    if (elseTerm) {
        scopes_ = afterThen;
        return false;
    }
    scopes_ = mergeStates(afterThen, afterElse);
    return false;
}

bool Analyzer::analyzeWhile(WhileStmt& stmt) {
    StaticType cond = analyzeExpr(*stmt.cond);
    checkCondition(cond, stmt.cond->line, stmt.cond->col, "while");

    Scopes beforeIter = scopes_;
    bool bodyTerm = analyzeBlock(*stmt.body);
    if (bodyTerm) {
        scopes_ = beforeIter;
    } else {
        Scopes afterIter = scopes_;
        scopes_ = mergeStates(beforeIter, afterIter);
    }
    return false;
}

bool Analyzer::analyzeForC(ForCStmt& stmt) {
    StaticType initType = analyzeExpr(*stmt.init);

    pushScope(ScopeKind::Block);
    checkBuiltinName(stmt.var, stmt.line, stmt.col);
    {
        Symbol loopVar;
        loopVar.isFunction = false;
        loopVar.var.type = initType;
        scopes_.back().symbols[stmt.var] = std::move(loopVar);
    }

    StaticType cond = analyzeExpr(*stmt.cond);
    checkCondition(cond, stmt.cond->line, stmt.cond->col, "for");

    Scopes preIter = scopes_;
    bool bodyTerm = analyzeBlock(*stmt.body);
    if (!bodyTerm) {
        StaticType updType = analyzeExpr(*stmt.update);
        assignPlain(stmt.updateVar, updType, stmt.update->line, stmt.update->col);
    }
    Scopes postIter = scopes_;
    popScope();

    Scopes preOuter = preIter;
    preOuter.pop_back();
    Scopes postOuter = postIter;
    postOuter.pop_back();

    if (bodyTerm) {
        scopes_ = preOuter;
    } else {
        scopes_ = mergeStates(preOuter, postOuter);
    }
    return false;
}

bool Analyzer::analyzeForIn(ForInStmt& stmt) {
    if (stmt.isRange()) {
        StaticType startT = analyzeExpr(*stmt.collection);
        if (!isUnknownType(startT) && !isIntegerType(startT)) {
            error(stmt.collection->line, stmt.collection->col,
                  "for-in range start must be int (got: " +
                      std::string(staticTypeName(startT.kind)) + ")");
        }
        StaticType endT = analyzeExpr(*stmt.rangeEnd);
        if (!isUnknownType(endT) && !isIntegerType(endT)) {
            error(stmt.rangeEnd->line, stmt.rangeEnd->col,
                  "for-in range end must be int (got: " +
                      std::string(staticTypeName(endT.kind)) + ")");
        }
    } else {
        StaticType collT = analyzeExpr(*stmt.collection);
        if (!isUnknownType(collT) && collT.kind != StaticTypeKind::Array) {
            error(stmt.collection->line, stmt.collection->col,
                  "for-in is only allowed on arrays or ranges (got: " +
                      std::string(staticTypeName(collT.kind)) + ")");
        }
    }

    Scopes preOuter = scopes_;
    pushScope(ScopeKind::Block);
    checkBuiltinName(stmt.var, stmt.line, stmt.col);
    {
        Symbol loopVar;
        loopVar.isFunction = false;
        loopVar.var.type = typeOf(StaticTypeKind::Int);
        scopes_.back().symbols[stmt.var] = std::move(loopVar);
    }
    bool bodyTerm = analyzeBlock(*stmt.body);
    popScope();
    if (bodyTerm) {
        scopes_ = preOuter;
    } else {
        scopes_ = mergeStates(preOuter, scopes_);
    }
    return false;
}

bool Analyzer::analyzeForOf(ForOfStmt& stmt) {
    StaticType collT = analyzeExpr(*stmt.collection);
    if (!isUnknownType(collT) && collT.kind != StaticTypeKind::Array) {
        std::string op = stmt.viaForeach ? "foreach (for-of)" : "for-of";
        error(stmt.collection->line, stmt.collection->col,
              op + " is only allowed on arrays (got: " +
                  std::string(staticTypeName(collT.kind)) + ")");
    }

    Scopes preOuter = scopes_;
    pushScope(ScopeKind::Block);
    checkBuiltinName(stmt.var, stmt.line, stmt.col);
    {
        Symbol loopVar;
        loopVar.isFunction = false;
        loopVar.var.type = unknownType();
        scopes_.back().symbols[stmt.var] = std::move(loopVar);
    }
    bool bodyTerm = analyzeBlock(*stmt.body);
    popScope();
    if (bodyTerm) {
        scopes_ = preOuter;
    } else {
        scopes_ = mergeStates(preOuter, scopes_);
    }
    return false;
}

bool Analyzer::analyzeFunction(FuncDeclStmt& stmt) {
    if (inFunction_ || scopes_.size() != 1) {
        error(stmt.line, stmt.col, "function definitions are only allowed at top level in this stage");
    }
    checkBuiltinName(stmt.name, stmt.line, stmt.col);
    if (lookupLocal(stmt.name) != nullptr) {
        error(stmt.line, stmt.col, "name '" + stmt.name + "' is already defined at top level");
    }
    std::set<std::string> seenParams;
    for (const auto& p : stmt.params) {
        checkBuiltinName(p, stmt.line, stmt.col);
        if (!seenParams.insert(p).second) {
            error(stmt.line, stmt.col, "duplicate parameter '" + p + "' in function " + stmt.name);
        }
    }

    Symbol fnSym;
    fnSym.isFunction = true;
    fnSym.func.params = stmt.params;
    fnSym.func.returnType = unknownType();
    scopes_[0].symbols[stmt.name] = std::move(fnSym);

    Scopes saved = scopes_;
    Scopes fnScopes;
    fnScopes.push_back(saved[0]);
    Scope fnScope;
    fnScope.kind = ScopeKind::Function;
    for (const auto& p : stmt.params) {
        Symbol param;
        param.isFunction = false;
        param.var.type = unknownType();
        fnScope.symbols[p] = std::move(param);
    }
    fnScopes.push_back(std::move(fnScope));
    scopes_ = std::move(fnScopes);

    bool oldInFunction = inFunction_;
    auto oldReturnTypes = returnTypes_;
    bool oldBare = hasBareReturn_;
    inFunction_ = true;
    returnTypes_.clear();
    hasBareReturn_ = false;

    analyzeBlock(*stmt.body);

    StaticType ret = unknownType();
    if (!hasBareReturn_ && !returnTypes_.empty()) {
        ret = returnTypes_[0];
        for (size_t i = 1; i < returnTypes_.size(); ++i) {
            ret = joinTypes(ret, returnTypes_[i]);
        }
    }

    inFunction_ = oldInFunction;
    returnTypes_ = std::move(oldReturnTypes);
    hasBareReturn_ = oldBare;
    scopes_ = std::move(saved);

    auto it = scopes_[0].symbols.find(stmt.name);
    if (it != scopes_[0].symbols.end() && it->second.isFunction) {
        it->second.func.returnType = ret;
    }
    return false;
}

bool Analyzer::analyzeReturn(ReturnStmt& stmt) {
    if (!inFunction_) {
        error(stmt.line, stmt.col, "return statement is only allowed inside a function");
    }
    if (stmt.value) {
        returnTypes_.push_back(analyzeExpr(*stmt.value));
    } else {
        hasBareReturn_ = true;
    }
    return true;
}

bool Analyzer::analyzeAssign(AssignStmt& stmt) {
    StaticType rhs = analyzeExpr(*stmt.value);

    if (stmt.kind == AssignKind::SharedAssign || stmt.kind == AssignKind::SharedDeclare) {
        size_t targetIdx = scopes_.size() - 1;
        while (targetIdx > 0 && scopes_[targetIdx].kind == ScopeKind::Block) --targetIdx;
        Scope& target = scopes_[targetIdx];

        auto it = target.symbols.find(stmt.name);
        if (stmt.kind == AssignKind::SharedDeclare) {
            checkBuiltinName(stmt.name, stmt.line, stmt.col);
            if (it != target.symbols.end()) {
                if (it->second.isFunction) {
                    error(stmt.line, stmt.col, "name '" + stmt.name + "' is already defined as a function");
                }
                error(stmt.line, stmt.col, "redefinition of variable '" + stmt.name +
                                               "' with shared := is not allowed in the target scope");
            }
            Symbol sym;
            sym.isFunction = false;
            sym.var.type = rhs;
            target.symbols[stmt.name] = std::move(sym);
        } else {
            if (it == target.symbols.end()) {
                checkBuiltinName(stmt.name, stmt.line, stmt.col);
                Symbol sym;
                sym.isFunction = false;
                sym.var.type = rhs;
                target.symbols[stmt.name] = std::move(sym);
            } else if (it->second.isFunction) {
                error(stmt.line, stmt.col, "cannot assign to function '" + stmt.name + "'");
            } else {
                assignToVar(it->second.var, stmt.name, rhs, stmt.line, stmt.col);
            }
        }
        return false;
    }

    if (stmt.kind == AssignKind::Declare) {
        VarInfo info;
        info.type = rhs;
        declareLocal(stmt.name, info, stmt.line, stmt.col);
        return false;
    }

    assignPlain(stmt.name, rhs, stmt.line, stmt.col);
    return false;
}

bool Analyzer::analyzeTypedDecl(TypedDeclStmt& stmt) {
    checkBuiltinName(stmt.name, stmt.line, stmt.col);
    if (lookupLocal(stmt.name) != nullptr) {
        error(stmt.line, stmt.col, "redefinition of variable '" + stmt.name + "' in the same scope is not allowed");
    }
    StaticType initT = analyzeExpr(*stmt.init);
    checkDeclaredCompatible(stmt.type, initT, stmt.name, stmt.line, stmt.col,
                            "typed declaration initializer");

    Symbol sym;
    sym.isFunction = false;
    sym.var.fixed = stmt.fixed;
    sym.var.lock = stmt.type;
    sym.var.type = canonicalDeclared(stmt.type);
    scopes_.back().symbols[stmt.name] = std::move(sym);
    return false;
}

bool Analyzer::analyzeExprStmt(ExprStmt& stmt) {
    analyzeExpr(*stmt.expr);
    return false;
}

StaticType Analyzer::analyzeExpr(Expr& expr) {
    if (auto* e = dynamic_cast<IntLitExpr*>(&expr)) { (void)e; return typeOf(StaticTypeKind::Int); }
    if (auto* e = dynamic_cast<FloatLitExpr*>(&expr)) { (void)e; return typeOf(StaticTypeKind::Float); }
    if (auto* e = dynamic_cast<BoolLitExpr*>(&expr)) { (void)e; return typeOf(StaticTypeKind::Bool); }
    if (auto* e = dynamic_cast<VarExpr*>(&expr)) return analyzeVar(*e);
    if (auto* e = dynamic_cast<ArrayLitExpr*>(&expr)) {
        for (const auto& el : e->elements) analyzeExpr(*el);
        return typeOf(StaticTypeKind::Array);
    }
    if (auto* e = dynamic_cast<UnaryExpr*>(&expr)) return analyzeUnary(*e);
    if (auto* e = dynamic_cast<BinaryExpr*>(&expr)) return analyzeBinary(*e);
    if (auto* e = dynamic_cast<IndexExpr*>(&expr)) return analyzeIndex(*e);
    if (auto* e = dynamic_cast<CallExpr*>(&expr)) return analyzeCall(*e);
    error(expr.line, expr.col, "unknown expression node during analysis");
}

StaticType Analyzer::analyzeVar(VarExpr& expr) {
    Symbol* sym = lookup(expr.name);
    if (!sym) {
        error(expr.line, expr.col, "variable '" + expr.name + "' is not defined");
    }
    if (sym->isFunction) {
        error(expr.line, expr.col,
              "function '" + expr.name + "' is not a first-class value and cannot be used as a value");
    }
    return sym->var.type;
}

StaticType Analyzer::analyzeUnary(UnaryExpr& expr) {
    StaticType t = analyzeExpr(*expr.operand);
    if (expr.op == UnaryOp::Not) {
        if (!isUnknownType(t) && !isBoolOrNumeric(t)) {
            error(expr.line, expr.col, "operator not is only allowed on Bool or numeric values (got: " +
                                           std::string(staticTypeName(t.kind)) + ")");
        }
        return typeOf(StaticTypeKind::Bool);
    }
    if (isUnknownType(t)) return unknownType();
    if (t.kind == StaticTypeKind::Int) return typeOf(StaticTypeKind::Int);
    if (t.kind == StaticTypeKind::Float) return typeOf(StaticTypeKind::Float);
    if (t.kind == StaticTypeKind::UnsignedInt) {
        error(expr.line, expr.col, "negating unsigned int is not allowed");
    }
    error(expr.line, expr.col, "operator - is only allowed on numeric values (got: " +
                                   std::string(staticTypeName(t.kind)) + ")");
}

StaticType Analyzer::analyzeBinary(BinaryExpr& expr) {
    StaticType l = analyzeExpr(*expr.left);
    StaticType r = analyzeExpr(*expr.right);

    if (expr.op == BinaryOp::And || expr.op == BinaryOp::Or) {
        if (!isUnknownType(l) && !isBoolOrNumeric(l)) {
            error(expr.line, expr.col, "operator " + std::string(binaryOpName(expr.op)) +
                                           " is only allowed on Bool or numeric values (got: " +
                                           staticTypeName(l.kind) + ")");
        }
        if (!isUnknownType(r) && !isBoolOrNumeric(r)) {
            error(expr.line, expr.col, "operator " + std::string(binaryOpName(expr.op)) +
                                           " is only allowed on Bool or numeric values (got: " +
                                           staticTypeName(r.kind) + ")");
        }
        return typeOf(StaticTypeKind::Bool);
    }

    if (expr.op == BinaryOp::Eq || expr.op == BinaryOp::Ne) {
        if (l.kind == StaticTypeKind::Array || r.kind == StaticTypeKind::Array) {
            error(expr.line, expr.col, "array comparison with == or != is not supported");
        }
        if (!isUnknownType(l) && !isUnknownType(r)) {
            bool lNum = isNumericType(l);
            bool rNum = isNumericType(r);
            bool ok = (lNum && rNum) || (l.kind == StaticTypeKind::Bool && r.kind == StaticTypeKind::Bool) ||
                      (l.kind == StaticTypeKind::Bool && rNum) || (r.kind == StaticTypeKind::Bool && lNum);
            if (!ok) {
                error(expr.line, expr.col, "operands of == or != have incompatible types (" +
                                               std::string(staticTypeName(l.kind)) + " and " +
                                               staticTypeName(r.kind) + ")");
            }
        }
        return typeOf(StaticTypeKind::Bool);
    }

    if (expr.op == BinaryOp::Lt || expr.op == BinaryOp::Gt ||
        expr.op == BinaryOp::Le || expr.op == BinaryOp::Ge) {
        auto checkOrder = [&](const StaticType& t) {
            if (isUnknownType(t)) return;
            if (t.kind == StaticTypeKind::Bool) {
                error(expr.line, expr.col, "ordered comparison (< > <= >=) is not allowed on Bool");
            }
            if (!isNumericType(t)) {
                error(expr.line, expr.col, "ordered comparison is only allowed on numeric values (got: " +
                                               std::string(staticTypeName(t.kind)) + ")");
            }
        };
        checkOrder(l);
        checkOrder(r);
        return typeOf(StaticTypeKind::Bool);
    }

    const char* opName = binaryOpName(expr.op);
    if (expr.op == BinaryOp::Div) {
        if ((!isUnknownType(l) && !isNumericType(l)) ||
            (!isUnknownType(r) && !isNumericType(r))) {
            error(expr.line, expr.col, "operator / is only allowed on numeric values");
        }
        return typeOf(StaticTypeKind::Float);
    }

    if ((!isUnknownType(l) && !isNumericType(l)) ||
        (!isUnknownType(r) && !isNumericType(r))) {
        error(expr.line, expr.col, "operator " + std::string(opName) +
                                       " is only allowed on numeric values (types: " +
                                       staticTypeName(l.kind) + " and " +
                                       staticTypeName(r.kind) + ")");
    }
    if (isUnknownType(l) || isUnknownType(r)) return unknownType();

    if (expr.op == BinaryOp::Mod) {
        if (l.kind == StaticTypeKind::Float || r.kind == StaticTypeKind::Float) {
            return typeOf(StaticTypeKind::Float);
        }
        if (l.kind == StaticTypeKind::UnsignedInt || r.kind == StaticTypeKind::UnsignedInt) {
            return typeOf(StaticTypeKind::UnsignedInt);
        }
        return typeOf(StaticTypeKind::Int);
    }

    if (l.kind == StaticTypeKind::Float || r.kind == StaticTypeKind::Float) {
        return typeOf(StaticTypeKind::Float);
    }
    if (l.kind == StaticTypeKind::UnsignedInt || r.kind == StaticTypeKind::UnsignedInt) {
        return typeOf(StaticTypeKind::UnsignedInt);
    }
    return typeOf(StaticTypeKind::Int);
}

StaticType Analyzer::analyzeIndex(IndexExpr& expr) {
    StaticType targetT = analyzeExpr(*expr.target);
    StaticType indexT = analyzeExpr(*expr.index);
    if (!isUnknownType(targetT) && targetT.kind != StaticTypeKind::Array) {
        error(expr.target->line, expr.target->col,
              "index access is only allowed on arrays (got: " +
                  std::string(staticTypeName(targetT.kind)) + ")");
    }
    if (!isUnknownType(indexT) && !isIntegerType(indexT)) {
        error(expr.index->line, expr.index->col,
              "array index must be int (got: " +
                  std::string(staticTypeName(indexT.kind)) + ")");
    }
    return unknownType();
}

StaticType Analyzer::analyzeCall(CallExpr& expr) {
    if (expr.callee == "print") {
        for (const auto& arg : expr.args) analyzeExpr(*arg);
        return typeOf(StaticTypeKind::Int);
    }
    if (expr.callee == "len") {
        if (expr.args.size() != 1) {
            error(expr.line, expr.col, "built-in len expects 1 argument, but got " +
                                           std::to_string(expr.args.size()));
        }
        StaticType t = analyzeExpr(*expr.args[0]);
        if (!isUnknownType(t) && t.kind != StaticTypeKind::Array) {
            error(expr.line, expr.col, "built-in len is only allowed on arrays (got: " +
                                           std::string(staticTypeName(t.kind)) + ")");
        }
        return typeOf(StaticTypeKind::Int);
    }

    Symbol* sym = lookup(expr.callee);
    if (!sym) {
        error(expr.line, expr.col, "function '" + expr.callee +
                                       "' is not defined (or was called before its definition)");
    }
    if (!sym->isFunction) {
        error(expr.line, expr.col, "name '" + expr.callee + "' is not a function (it is a variable)");
    }
    if (expr.args.size() != sym->func.params.size()) {
        error(expr.line, expr.col, "function '" + expr.callee + "' expects " +
                                       std::to_string(sym->func.params.size()) +
                                       (sym->func.params.size() == 1 ? " argument, but got "
                                                                     : " arguments, but got ") +
                                       std::to_string(expr.args.size()));
    }
    for (const auto& arg : expr.args) analyzeExpr(*arg);
    StaticType ret = sym->func.returnType;
    degradeGlobals();
    return ret;
}

}
