#include "analyzer.hpp"

#include "diagnostic.hpp"

#include <algorithm>
#include <initializer_list>
#include <iomanip>
#include <set>
#include <sstream>

namespace raha {

namespace {
bool isBoolOrNumeric(const StaticType& t) {
    return t.kind == StaticTypeKind::Bool || isNumericType(t);
}

bool isDeclaredCompatible(DeclaredTypeKind declared, const StaticType& rhs) {
    switch (declared) {
        case DeclaredTypeKind::Int:
        case DeclaredTypeKind::UnsignedInt: return isIntegerType(rhs);
        case DeclaredTypeKind::Float: return rhs.kind == StaticTypeKind::Float;
        case DeclaredTypeKind::Bool: return rhs.kind == StaticTypeKind::Bool;
        case DeclaredTypeKind::Array: return rhs.kind == StaticTypeKind::Array;
        case DeclaredTypeKind::Map: return rhs.kind == StaticTypeKind::Map;
        case DeclaredTypeKind::Ptr: return rhs.kind == StaticTypeKind::Ptr;
        case DeclaredTypeKind::Handle: return rhs.kind == StaticTypeKind::Handle;
        case DeclaredTypeKind::String: return rhs.kind == StaticTypeKind::String;
        case DeclaredTypeKind::Function: return rhs.kind == StaticTypeKind::Function;
    }
    return false;
}

bool isRecoverableNumericMismatch(DeclaredTypeKind declared, const StaticType& rhs) {
    if (!isNumericType(rhs)) return false;
    switch (declared) {
        case DeclaredTypeKind::Int:
        case DeclaredTypeKind::UnsignedInt: return rhs.kind == StaticTypeKind::Float;
        case DeclaredTypeKind::Float:
            return rhs.kind == StaticTypeKind::Int || rhs.kind == StaticTypeKind::UnsignedInt;
        case DeclaredTypeKind::Bool:
        case DeclaredTypeKind::Array:
        case DeclaredTypeKind::Map:
        case DeclaredTypeKind::Ptr:
        case DeclaredTypeKind::Handle:
        case DeclaredTypeKind::String:
        case DeclaredTypeKind::Function: return false;
    }
    return false;
}
}

void Analyzer::analyze(const Program& program, bool deferRecoverable, bool accessibleMemoryCli,
                       bool sysAccessCli) {
    deferRecoverable_ = deferRecoverable;
    accessibleMemoryCli_ = accessibleMemoryCli;
    sysAccessCli_ = sysAccessCli;
    currentTrustedStdlib_ = false;
    scopes_.clear();
    inFunction_ = false;
    returnTypes_.clear();
    hasBareReturn_ = false;
    currentFunctionName_.clear();
    currentLabels_.clear();
    startPoints_.clear();
    memoryAnalysis_.clear();

    bool sourceDeclSeen = false;
    bool sourceValue = false;
    for (const auto& stmt : program.statements) {
        auto* decl = dynamic_cast<const AccessibleMemoryDecl*>(stmt.get());
        if (decl == nullptr) continue;
        if (sourceDeclSeen) {
            error(decl->line, decl->col, "duplicate accessibleMemory declaration");
        }
        sourceDeclSeen = true;
        sourceValue = decl->value;
    }
    accessibleMemory_ = accessibleMemoryCli_ ? true : (sourceDeclSeen ? sourceValue : false);

    bool sysDeclSeen = false;
    bool sysSourceValue = false;
    for (const auto& stmt : program.statements) {
        auto* decl = dynamic_cast<const SysAccessDecl*>(stmt.get());
        if (decl == nullptr) continue;
        if (sysDeclSeen) {
            error(decl->line, decl->col, "duplicate sysAccess declaration");
        }
        sysDeclSeen = true;
        sysSourceValue = decl->value;
    }
    sysAccess_ = sysAccessCli_ ? true : (sysDeclSeen ? sysSourceValue : false);

    Scope top;
    top.kind = ScopeKind::TopLevel;
    scopes_.push_back(std::move(top));

    for (const auto& stmt : program.statements) {
        bool terminated = analyzeStmt(*stmt);
        if (terminated) break;
    }

    for (const auto& sp : startPoints_) {
        validateStartTarget(sp.name, sp.line, sp.col, "startPoint");
    }
    memoryAnalysis_ = collectMemoryAnalysis(program);
}

void Analyzer::validateCliStartTarget(const std::string& name) const {
    validateStartTarget(name, 1, 1, "--start");
}

void Analyzer::validateStartTarget(const std::string& name, int line, int col,
                                   const std::string& context) const {
    if (scopes_.empty()) {
        error(line, col, context + " target '" + name + "' is not defined");
    }
    auto it = scopes_[0].symbols.find(name);
    if (it == scopes_[0].symbols.end()) {
        error(line, col, context + " target '" + name + "' is not defined");
    }
    if (!it->second.isFunction) {
        error(line, col, context + " target '" + name + "' is not a function");
    }
    if (!it->second.func.params.empty()) {
        error(line, col, context + " target '" + name +
                              "' must be a parameterless function (it has " +
                              std::to_string(it->second.func.params.size()) +
                              (it->second.func.params.size() == 1 ? " parameter)" : " parameters)"));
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

Analyzer::Symbol* Analyzer::lookup(const std::string& name, size_t* scopeIndex) {
    for (size_t i = scopes_.size(); i-- > 0;) {
        auto it = scopes_[i].symbols.find(name);
        if (it != scopes_[i].symbols.end()) {
            if (scopeIndex != nullptr) *scopeIndex = i;
            return &it->second;
        }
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
    if (name == "print" || name == "alloc" || name == "free") {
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
        case DeclaredTypeKind::Map: return typeOf(StaticTypeKind::Map);
        case DeclaredTypeKind::Ptr: return typeOf(StaticTypeKind::Ptr);
        case DeclaredTypeKind::Handle: return typeOf(StaticTypeKind::Handle);
        case DeclaredTypeKind::String: return typeOf(StaticTypeKind::String);
        case DeclaredTypeKind::Function: return typeOf(StaticTypeKind::Function);
    }
    return unknownType();
}

void Analyzer::checkDeclaredCompatible(DeclaredTypeKind declared, const StaticType& rhs,
                                       const std::string& name, int line, int col,
                                       const std::string& context) const {
    if (isUnknownType(rhs)) return;
    if (isDeclaredCompatible(declared, rhs)) return;
    if ((declared == DeclaredTypeKind::Handle && rhs.kind == StaticTypeKind::Ptr) ||
        (declared == DeclaredTypeKind::Ptr && rhs.kind == StaticTypeKind::Handle)) {
        error(line, col,
              "type mismatch: cannot mix Handle and ptr values in declaration for '" + name + "'");
    }
    if (deferRecoverable_ && isRecoverableNumericMismatch(declared, rhs)) return;
    error(line, col, "type mismatch: " + context + " for '" + name + "' has type " +
                         declaredTypeName(declared) + ", but value has type " +
                         staticTypeName(rhs.kind));
}

void Analyzer::checkArgumentCompatible(const Param& param, const StaticType& rhs,
                                       const std::string& functionName, size_t index,
                                       int line, int col) const {
    if (isUnknownType(rhs)) return;
    if (isDeclaredCompatible(param.type, rhs)) return;
    if ((param.type == DeclaredTypeKind::Handle && rhs.kind == StaticTypeKind::Ptr) ||
        (param.type == DeclaredTypeKind::Ptr && rhs.kind == StaticTypeKind::Handle)) {
        error(line, col,
              "type mismatch: cannot mix Handle and ptr values in argument " +
                  std::to_string(index) + " for parameter '" + param.name +
                  "' of function '" + functionName + "'");
    }
    if (deferRecoverable_ && isRecoverableNumericMismatch(param.type, rhs)) return;
    error(line, col, "type mismatch: argument " + std::to_string(index) +
                         " for parameter '" + param.name + "' of function '" + functionName +
                         "' has type " + declaredTypeName(param.type) + ", but value has type " +
                         staticTypeName(rhs.kind));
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
        case DeclaredTypeKind::Map: ok = (rhs.kind == StaticTypeKind::Map); break;
        case DeclaredTypeKind::Ptr: ok = (rhs.kind == StaticTypeKind::Ptr); break;
        case DeclaredTypeKind::Handle: ok = (rhs.kind == StaticTypeKind::Handle); break;
        case DeclaredTypeKind::String: ok = (rhs.kind == StaticTypeKind::String); break;
        case DeclaredTypeKind::Function: ok = (rhs.kind == StaticTypeKind::Function); break;
    }
    if (!ok && deferRecoverable_ && isRecoverableNumericMismatch(info.lock, rhs)) return;
    if (!ok) {
        error(line, col, "type mismatch: variable '" + name + "' has type " +
                             declaredTypeName(info.lock) + ", is locked, and a value of type " +
                             staticTypeName(rhs.kind) + " is not assignable");
    }
}

void Analyzer::assignToVar(VarInfo& info, const std::string& name, const StaticType& rhs,
                           int line, int col) {
    if ((info.type.kind == StaticTypeKind::Handle && rhs.kind == StaticTypeKind::Ptr) ||
        (info.type.kind == StaticTypeKind::Ptr && rhs.kind == StaticTypeKind::Handle)) {
        error(line, col,
              "type mismatch: cannot mix Handle and ptr values in assignment to '" + name + "'");
    }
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
    sym.slot = scopes_.back().nextSlot++;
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
                sym.slot = (sa.slot == sb.slot) ? sa.slot : -1;
                sym.var = v;
                merged[name] = std::move(sym);
            }
        }
        out[i].symbols = std::move(merged);
        out[i].nextSlot = std::max(a[i].nextSlot, b[i].nextSlot);
    }
    return out;
}

void Analyzer::collectLabels(const Stmt& stmt, const std::string& functionName,
                             std::map<std::string, std::pair<int, int>>& labels) {
    if (auto* l = dynamic_cast<const LabelStmt*>(&stmt)) {
        if (labels.find(l->name) != labels.end()) {
            error(l->line, l->col,
                  "duplicate label '" + l->name + "' in function '" + functionName + "'");
        }
        labels[l->name] = {l->line, l->col};
        return;
    }
    if (auto* b = dynamic_cast<const Block*>(&stmt)) {
        for (const auto& st : b->statements) collectLabels(*st, functionName, labels);
        return;
    }
    if (auto* s = dynamic_cast<const IfStmt*>(&stmt)) {
        collectLabels(*s->thenBlock, functionName, labels);
        if (s->elseBranch) collectLabels(*s->elseBranch, functionName, labels);
        return;
    }
    if (auto* s = dynamic_cast<const WhileStmt*>(&stmt)) {
        collectLabels(*s->body, functionName, labels);
        return;
    }
    if (auto* s = dynamic_cast<const ForCStmt*>(&stmt)) {
        collectLabels(*s->body, functionName, labels);
        return;
    }
    if (auto* s = dynamic_cast<const ForInStmt*>(&stmt)) {
        collectLabels(*s->body, functionName, labels);
        return;
    }
    if (auto* s = dynamic_cast<const ForOfStmt*>(&stmt)) {
        collectLabels(*s->body, functionName, labels);
        return;
    }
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
    if (auto* s = dynamic_cast<AutofreeDeclStmt*>(&stmt)) return analyzeAutofree(*s);
    if (auto* s = dynamic_cast<AccessibleMemoryDecl*>(&stmt)) return analyzeAccessibleMemory(*s);
    if (auto* s = dynamic_cast<SysAccessDecl*>(&stmt)) return analyzeSysAccess(*s);
    if (auto* s = dynamic_cast<ImportStmt*>(&stmt)) return analyzeImport(*s);
    if (auto* s = dynamic_cast<ExprStmt*>(&stmt)) return analyzeExprStmt(*s);
    if (auto* s = dynamic_cast<LabelStmt*>(&stmt)) return analyzeLabel(*s);
    if (auto* s = dynamic_cast<GotoStmt*>(&stmt)) return analyzeGoto(*s);
    if (auto* s = dynamic_cast<StartPointDecl*>(&stmt)) return analyzeStartPoint(*s);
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
    if (initType.kind == StaticTypeKind::Void) {
        error(stmt.init->line, stmt.init->col,
              "free(...) does not return a value and cannot be used as a for initializer");
    }

    pushScope(ScopeKind::Block);
    checkBuiltinName(stmt.var, stmt.line, stmt.col);
    {
        Symbol loopVar;
        loopVar.isFunction = false;
        loopVar.slot = scopes_.back().nextSlot++;
        loopVar.var.type = initType;
        stmt.varSlot = loopVar.slot;
        scopes_.back().symbols[stmt.var] = std::move(loopVar);
    }

    StaticType cond = analyzeExpr(*stmt.cond);
    checkCondition(cond, stmt.cond->line, stmt.cond->col, "for");

    Scopes preIter = scopes_;
    bool bodyTerm = analyzeBlock(*stmt.body);
    if (!bodyTerm) {
        StaticType updType = analyzeExpr(*stmt.update);
        if (updType.kind == StaticTypeKind::Void) {
            error(stmt.update->line, stmt.update->col,
                  "free(...) does not return a value and cannot be used as a for update");
        }
        assignPlain(stmt.updateVar, updType, stmt.update->line, stmt.update->col);
        size_t updateIdx = 0;
        if (Symbol* updSym = lookup(stmt.updateVar, &updateIdx)) {
            if (!updSym->isFunction) {
                stmt.updateSlot = updSym->slot;
                stmt.updateDepth = static_cast<int>((scopes_.size() - 1) - updateIdx);
            }
        }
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
        loopVar.slot = scopes_.back().nextSlot++;
        loopVar.var.type = typeOf(StaticTypeKind::Int);
        stmt.varSlot = loopVar.slot;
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
        loopVar.slot = scopes_.back().nextSlot++;
        loopVar.var.type = unknownType();
        stmt.varSlot = loopVar.slot;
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
        checkBuiltinName(p.name, stmt.line, stmt.col);
        if (!seenParams.insert(p.name).second) {
            error(stmt.line, stmt.col, "duplicate parameter '" + p.name + "' in function " + stmt.name);
        }
        if (p.hasType && p.type == DeclaredTypeKind::Ptr && p.pointerDepth > 1) {
            error(p.line, p.col,
                  "pointer-to-pointer is not supported in this stage (parameter '" + p.name +
                      "' has pointer depth " + std::to_string(p.pointerDepth) + ")");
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
    for (size_t i = 0; i < stmt.params.size(); ++i) {
        Param& p = stmt.params[i];
        Symbol param;
        param.isFunction = false;
        param.slot = fnScope.nextSlot++;
        p.slot = param.slot;
        if (p.hasType) {
            param.var.type = canonicalDeclared(p.type);
            param.var.fixed = p.fixed;
            param.var.lock = p.type;
        } else {
            param.var.type = unknownType();
        }
        fnScope.symbols[p.name] = std::move(param);
    }
    fnScopes.push_back(std::move(fnScope));
    scopes_ = std::move(fnScopes);

    bool oldInFunction = inFunction_;
    bool oldTrusted = currentTrustedStdlib_;
    currentTrustedStdlib_ = stmt.trustedStdlib;
    auto oldReturnTypes = returnTypes_;
    bool oldBare = hasBareReturn_;
    inFunction_ = true;
    returnTypes_.clear();
    hasBareReturn_ = false;
    std::map<std::string, std::pair<int, int>> oldLabels = std::move(currentLabels_);
    std::string oldFunctionName = std::move(currentFunctionName_);
    std::map<std::string, std::pair<int, int>> labels;
    collectLabels(*stmt.body, stmt.name, labels);
    currentLabels_ = std::move(labels);
    currentFunctionName_ = stmt.name;

    analyzeBlock(*stmt.body);

    StaticType ret = unknownType();
    if (!hasBareReturn_ && !returnTypes_.empty()) {
        ret = returnTypes_[0];
        for (size_t i = 1; i < returnTypes_.size(); ++i) {
            ret = joinTypes(ret, returnTypes_[i]);
        }
    }

    inFunction_ = oldInFunction;
    currentTrustedStdlib_ = oldTrusted;
    returnTypes_ = std::move(oldReturnTypes);
    hasBareReturn_ = oldBare;
    currentLabels_ = std::move(oldLabels);
    currentFunctionName_ = std::move(oldFunctionName);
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
        StaticType type = analyzeExpr(*stmt.value);
        if (type.kind == StaticTypeKind::Void) {
            error(stmt.value->line, stmt.value->col,
                  "free(...) does not return a value and cannot be returned");
        }
        returnTypes_.push_back(type);
    } else {
        hasBareReturn_ = true;
    }
    return true;
}

bool Analyzer::analyzeAssign(AssignStmt& stmt) {
    if (stmt.kind == AssignKind::SharedUninitialized) {
        auto* targetVar = dynamic_cast<VarExpr*>(stmt.target.get());
        if (!targetVar) {
            error(stmt.line, stmt.col, "shared declaration target must be a variable");
        }
        const std::string& name = targetVar->name;
        size_t targetIdx = scopes_.size() - 1;
        while (targetIdx > 0 && scopes_[targetIdx].kind == ScopeKind::Block) --targetIdx;
        Scope& target = scopes_[targetIdx];
        checkBuiltinName(name, stmt.line, stmt.col);
        auto it = target.symbols.find(name);
        if (it != target.symbols.end()) {
            if (it->second.isFunction) {
                error(stmt.line, stmt.col, "name '" + name + "' is already defined as a function");
            }
            error(stmt.line, stmt.col, "redefinition of variable '" + name +
                                           "' with shared declaration is not allowed in the target scope");
        }
        Symbol sym;
        sym.isFunction = false;
        sym.slot = target.nextSlot++;
        targetVar->slot = sym.slot;
        targetVar->depth = static_cast<int>((scopes_.size() - 1) - targetIdx);
        sym.var.type = unknownType();
        target.symbols[name] = std::move(sym);
        return false;
    }

    StaticType rhs = analyzeExpr(*stmt.value);
    if (rhs.kind == StaticTypeKind::Void) {
        error(stmt.value->line, stmt.value->col,
              "free(...) does not return a value and cannot be used in an assignment");
    }

    if (stmt.kind == AssignKind::AddAssign) {
        auto addTypes = [&](const StaticType& lhs) -> StaticType {
            if (lhs.kind == StaticTypeKind::String || rhs.kind == StaticTypeKind::String) {
                if ((!isUnknownType(lhs) && lhs.kind != StaticTypeKind::String) ||
                    (!isUnknownType(rhs) && rhs.kind != StaticTypeKind::String)) {
                    error(stmt.line, stmt.col,
                          "operator += requires both operands to be strings when either is a string");
                }
                return typeOf(StaticTypeKind::String);
            }
            if ((!isUnknownType(lhs) && !isNumericType(lhs)) ||
                (!isUnknownType(rhs) && !isNumericType(rhs))) {
                error(stmt.line, stmt.col,
                      "operator += is only allowed on numeric values or strings");
            }
            if (isUnknownType(lhs) || isUnknownType(rhs)) return unknownType();
            if (lhs.kind == StaticTypeKind::Float || rhs.kind == StaticTypeKind::Float) {
                return typeOf(StaticTypeKind::Float);
            }
            if (lhs.kind == StaticTypeKind::UnsignedInt || rhs.kind == StaticTypeKind::UnsignedInt) {
                return typeOf(StaticTypeKind::UnsignedInt);
            }
            return typeOf(StaticTypeKind::Int);
        };
        if (auto* targetVar = dynamic_cast<VarExpr*>(stmt.target.get())) {
            size_t targetIdx = 0;
            Symbol* sym = lookup(targetVar->name, &targetIdx);
            if (!sym) {
                if (deferRecoverable_) {
                    targetVar->slot = -1;
                    targetVar->depth = 0;
                    return false;
                }
                error(stmt.line, stmt.col, "variable '" + targetVar->name + "' is not defined");
            }
            if (sym->isFunction) {
                error(stmt.line, stmt.col, "cannot assign to function '" + targetVar->name + "'");
            }
            targetVar->slot = sym->slot;
            targetVar->depth = static_cast<int>((scopes_.size() - 1) - targetIdx);
            StaticType resultType = addTypes(sym->var.type);
            assignPlain(targetVar->name, resultType, stmt.line, stmt.col);
            return false;
        }
        if (auto* ix = dynamic_cast<IndexExpr*>(stmt.target.get())) {
            StaticType tt = analyzeExpr(*ix->target);
            StaticType it = analyzeExpr(*ix->index);
            if (tt.kind == StaticTypeKind::String) {
                error(stmt.line, stmt.col, "cannot assign to a string index (strings are immutable)");
            }
            if (tt.kind == StaticTypeKind::Map) {
                if (!isUnknownType(it) && it.kind != StaticTypeKind::String) {
                    error(ix->index->line, ix->index->col,
                          "map index must be string (got: " +
                              std::string(staticTypeName(it.kind)) + ")");
                }
            } else if (!isUnknownType(tt) && tt.kind != StaticTypeKind::Array) {
                error(ix->target->line, ix->target->col,
                      "index assignment is only allowed on arrays or maps (got: " +
                          std::string(staticTypeName(tt.kind)) + ")");
            } else if (!isUnknownType(tt) && !isUnknownType(it) && !isIntegerType(it)) {
                error(ix->index->line, ix->index->col,
                      "array or string index must be int (got: " +
                          std::string(staticTypeName(it.kind)) + ")");
            }
            addTypes(unknownType());
            return false;
        }
        if (auto* deref = dynamic_cast<DerefExpr*>(stmt.target.get())) {
            analyzeDeref(*deref);
            addTypes(unknownType());
            return false;
        }
        error(stmt.line, stmt.col, "invalid += assignment target (expected a variable, index, or *pointer)");
    }

    if (stmt.kind == AssignKind::SharedAssign || stmt.kind == AssignKind::SharedDeclare) {
        auto* targetVar = dynamic_cast<VarExpr*>(stmt.target.get());
        if (!targetVar) {
            error(stmt.line, stmt.col, "shared assignment target must be a variable");
        }
        const std::string& name = targetVar->name;
        size_t targetIdx = scopes_.size() - 1;
        while (targetIdx > 0 && scopes_[targetIdx].kind == ScopeKind::Block) --targetIdx;
        Scope& target = scopes_[targetIdx];
        const int targetDepth = static_cast<int>((scopes_.size() - 1) - targetIdx);

        auto it = target.symbols.find(name);
        if (stmt.kind == AssignKind::SharedDeclare) {
            checkBuiltinName(name, stmt.line, stmt.col);
            if (it != target.symbols.end()) {
                if (it->second.isFunction) {
                    error(stmt.line, stmt.col, "name '" + name + "' is already defined as a function");
                }
                error(stmt.line, stmt.col, "redefinition of variable '" + name +
                                               "' with shared := is not allowed in the target scope");
            }
            Symbol sym;
            sym.isFunction = false;
            sym.slot = target.nextSlot++;
            sym.var.type = rhs;
            targetVar->slot = sym.slot;
            targetVar->depth = targetDepth;
            target.symbols[name] = std::move(sym);
        } else {
            if (it == target.symbols.end()) {
                checkBuiltinName(name, stmt.line, stmt.col);
                Symbol sym;
                sym.isFunction = false;
                sym.slot = target.nextSlot++;
                sym.var.type = rhs;
                targetVar->slot = sym.slot;
                targetVar->depth = targetDepth;
                target.symbols[name] = std::move(sym);
            } else if (it->second.isFunction) {
                error(stmt.line, stmt.col, "cannot assign to function '" + name + "'");
            } else {
                targetVar->slot = it->second.slot;
                targetVar->depth = targetDepth;
                assignToVar(it->second.var, name, rhs, stmt.line, stmt.col);
            }
        }
        return false;
    }

    if (stmt.kind == AssignKind::Declare) {
        auto* targetVar = dynamic_cast<VarExpr*>(stmt.target.get());
        if (!targetVar) {
            error(stmt.line, stmt.col, "declaration ':=' target must be a variable");
        }
        VarInfo info;
        info.type = rhs;
        declareLocal(targetVar->name, info, stmt.line, stmt.col);
        if (Symbol* local = lookupLocal(targetVar->name)) {
            targetVar->slot = local->slot;
            targetVar->depth = 0;
        }
        return false;
    }

    if (auto* targetVar = dynamic_cast<VarExpr*>(stmt.target.get())) {
        assignPlain(targetVar->name, rhs, stmt.line, stmt.col);
        size_t targetIdx = 0;
        if (Symbol* sym = lookup(targetVar->name, &targetIdx)) {
            if (!sym->isFunction) {
                targetVar->slot = sym->slot;
                targetVar->depth = static_cast<int>((scopes_.size() - 1) - targetIdx);
            }
        }
        return false;
    }
    if (auto* ix = dynamic_cast<IndexExpr*>(stmt.target.get())) {
        StaticType tt = analyzeExpr(*ix->target);
        StaticType it = analyzeExpr(*ix->index);
        if (tt.kind == StaticTypeKind::Ptr) {
            error(ix->target->line, ix->target->col,
                  "index access on pointer values is not supported (pointer indexing is disabled)");
        }
        if (tt.kind == StaticTypeKind::Handle) {
            error(ix->target->line, ix->target->col,
                  "index access on Handle values is not supported");
        }
        if (tt.kind == StaticTypeKind::String) {
            error(stmt.line, stmt.col, "cannot assign to a string index (strings are immutable)");
        }
        if (tt.kind == StaticTypeKind::Map) {
            if (!isUnknownType(it) && it.kind != StaticTypeKind::String) {
                error(ix->index->line, ix->index->col,
                      "map index must be string (got: " +
                          std::string(staticTypeName(it.kind)) + ")");
            }
        } else if (!isUnknownType(tt) && tt.kind != StaticTypeKind::Array) {
            error(ix->target->line, ix->target->col,
                  "index assignment is only allowed on arrays or maps (got: " +
                      std::string(staticTypeName(tt.kind)) + ")");
        } else if (!isUnknownType(tt) && !isUnknownType(it) && !isIntegerType(it)) {
            error(ix->index->line, ix->index->col,
                  "array or string index must be int (got: " +
                      std::string(staticTypeName(it.kind)) + ")");
        }
        return false;
    }
    if (auto* deref = dynamic_cast<DerefExpr*>(stmt.target.get())) {
        analyzeDeref(*deref);
        if (rhs.kind == StaticTypeKind::Ptr) {
            error(stmt.line, stmt.col,
                  "type mismatch: cannot assign a pointer through dereference (pointer-to-pointer is not supported)");
        }
        if (rhs.kind == StaticTypeKind::Array || rhs.kind == StaticTypeKind::Map ||
            rhs.kind == StaticTypeKind::Function) {
            error(stmt.line, stmt.col,
                  "type mismatch: cannot assign an " + std::string(staticTypeName(rhs.kind)) +
                      " through pointer dereference (pointers refer to scalar variables)");
        }
        if (rhs.kind == StaticTypeKind::Handle) {
            error(stmt.line, stmt.col,
                  "type mismatch: cannot assign a Handle through pointer dereference (Handle is not a pointer target)");
        }
        return false;
    }
    error(stmt.line, stmt.col, "invalid assignment target (expected a variable, index, or *pointer)");
}

bool Analyzer::analyzeTypedDecl(TypedDeclStmt& stmt) {
    checkBuiltinName(stmt.name, stmt.line, stmt.col);
    if (stmt.type == DeclaredTypeKind::Ptr && stmt.pointerDepth > 1) {
        error(stmt.line, stmt.col,
              "pointer-to-pointer is not supported in this stage (declaration '" + stmt.name +
                  "' has pointer depth " + std::to_string(stmt.pointerDepth) + ")");
    }
    if (lookupLocal(stmt.name) != nullptr) {
        error(stmt.line, stmt.col, "redefinition of variable '" + stmt.name + "' in the same scope is not allowed");
    }
    StaticType initT = analyzeExpr(*stmt.init);
    checkDeclaredCompatible(stmt.type, initT, stmt.name, stmt.line, stmt.col,
                            "typed declaration initializer");

    Symbol sym;
    sym.isFunction = false;
    sym.slot = scopes_.back().nextSlot++;
    stmt.slot = sym.slot;
    sym.var.fixed = stmt.fixed;
    sym.var.lock = stmt.type;
    sym.var.type = canonicalDeclared(stmt.type);
    scopes_.back().symbols[stmt.name] = std::move(sym);
    return false;
}

bool Analyzer::analyzeAutofree(AutofreeDeclStmt& stmt) {
    if (!accessibleMemory_) {
        error(stmt.line, stmt.col, "autofree only valid with accessibleMemory = true");
    }
    auto* call = dynamic_cast<CallExpr*>(stmt.init.get());
    if (call == nullptr || call->callee != "alloc") {
        error(stmt.line, stmt.col, "autofree requires alloc initialization");
    }
    checkBuiltinName(stmt.name, stmt.line, stmt.col);
    if (lookupLocal(stmt.name) != nullptr) {
        error(stmt.line, stmt.col,
              "redefinition of variable '" + stmt.name + "' in the same scope is not allowed");
    }
    analyzeExpr(*stmt.init);
    Symbol sym;
    sym.isFunction = false;
    sym.slot = scopes_.back().nextSlot++;
    stmt.slot = sym.slot;
    sym.var.fixed = false;
    sym.var.lock = DeclaredTypeKind::Handle;
    sym.var.type = typeOf(StaticTypeKind::Handle);
    scopes_.back().symbols[stmt.name] = std::move(sym);
    return false;
}

bool Analyzer::analyzeAccessibleMemory(AccessibleMemoryDecl& stmt) {
    if (inFunction_ || scopes_.size() != 1) {
        error(stmt.line, stmt.col, "accessibleMemory is only allowed at top level");
    }
    return false;
}

bool Analyzer::analyzeSysAccess(SysAccessDecl& stmt) {
    if (inFunction_ || scopes_.size() != 1) {
        error(stmt.line, stmt.col, "sysAccess is only allowed at top level");
    }
    return false;
}

bool Analyzer::analyzeImport(ImportStmt& stmt) {
    if (inFunction_ || scopes_.size() != 1) {
        error(stmt.line, stmt.col, "import is only allowed at top level");
    }
    if (!stmt.alias.empty()) {
        if (stmt.isPath) {
            error(stmt.line, stmt.col,
                  "namespaced file import '" + stmt.target + "' was not expanded before analysis");
        }
        error(stmt.line, stmt.col,
              "namespace aliases are only supported for file imports (not module '" +
                  stmt.target + "')");
    }
    if (stmt.isPath) {
        error(stmt.line, stmt.col,
              "file import '" + stmt.target + "' was not expanded before analysis");
    }
    if (stmt.target == "std" || stmt.target == "gui" || stmt.target == "net" ||
        stmt.target == "term" || stmt.target == "sqlite" || stmt.target == "mysql" ||
        stmt.target == "postgres" || stmt.target == "mongo") {
        return false;
    }
    error(stmt.line, stmt.col,
          "unknown built-in module '" + stmt.target +
              "' (available: std, gui, net, term, sqlite, mysql, postgres, mongo)");
}

bool Analyzer::analyzeExprStmt(ExprStmt& stmt) {
    analyzeExpr(*stmt.expr);
    return false;
}

bool Analyzer::analyzeLabel(LabelStmt& stmt) {
    if (!inFunction_) {
        error(stmt.line, stmt.col, "label is only allowed inside a function");
    }
    return false;
}

bool Analyzer::analyzeGoto(GotoStmt& stmt) {
    if (!inFunction_) {
        error(stmt.line, stmt.col, "goto is only allowed inside a function");
    }
    if (currentLabels_.find(stmt.name) == currentLabels_.end()) {
        error(stmt.line, stmt.col, "goto target label '" + stmt.name +
                                       "' is not defined in function '" + currentFunctionName_ + "'");
    }
    return false;
}

bool Analyzer::analyzeStartPoint(StartPointDecl& stmt) {
    if (inFunction_ || scopes_.size() != 1) {
        error(stmt.line, stmt.col, "startPoint is only allowed at top level");
    }
    if (!startPoints_.empty()) {
        error(stmt.line, stmt.col,
              "duplicate startPoint declaration (already set to '" + startPoints_[0].name + "')");
    }
    startPoints_.push_back({stmt.name, stmt.line, stmt.col});
    return false;
}

StaticType Analyzer::analyzeExpr(Expr& expr) {
    if (auto* e = dynamic_cast<IntLitExpr*>(&expr)) { (void)e; return typeOf(StaticTypeKind::Int); }
    if (auto* e = dynamic_cast<FloatLitExpr*>(&expr)) { (void)e; return typeOf(StaticTypeKind::Float); }
    if (auto* e = dynamic_cast<BoolLitExpr*>(&expr)) { (void)e; return typeOf(StaticTypeKind::Bool); }
    if (auto* e = dynamic_cast<StringLitExpr*>(&expr)) { (void)e; return typeOf(StaticTypeKind::String); }
    if (auto* e = dynamic_cast<VarExpr*>(&expr)) return analyzeVar(*e);
    if (auto* e = dynamic_cast<MemberExpr*>(&expr)) {
        analyzeExpr(*e->object);
        error(expr.line, expr.col,
              "member access '." + e->name +
                  "' is not supported (use 'import \"file.rh\" as namespace' for namespaced imports)");
    }
    if (auto* e = dynamic_cast<ArrayLitExpr*>(&expr)) {
        for (const auto& el : e->elements) analyzeExpr(*el);
        return typeOf(StaticTypeKind::Array);
    }
    if (auto* e = dynamic_cast<UnaryExpr*>(&expr)) return analyzeUnary(*e);
    if (auto* e = dynamic_cast<AddressOfExpr*>(&expr)) return analyzeAddressOf(*e);
    if (auto* e = dynamic_cast<DerefExpr*>(&expr)) return analyzeDeref(*e);
    if (auto* e = dynamic_cast<BinaryExpr*>(&expr)) return analyzeBinary(*e);
    if (auto* e = dynamic_cast<IndexExpr*>(&expr)) return analyzeIndex(*e);
    if (auto* e = dynamic_cast<CallExpr*>(&expr)) return analyzeCall(*e);
    error(expr.line, expr.col, "unknown expression node during analysis");
}

StaticType Analyzer::analyzeAddressOf(AddressOfExpr& expr) {
    auto* var = dynamic_cast<VarExpr*>(expr.operand.get());
    if (!var) {
        error(expr.line, expr.col,
              "address-of (&) is only allowed on a local variable (not arrays, array elements, or functions)");
    }
    size_t scopeIdx = 0;
    Symbol* sym = lookup(var->name, &scopeIdx);
    if (!sym) {
        error(var->line, var->col, "variable '" + var->name + "' is not defined");
    }
    if (sym->isFunction) {
        error(expr.line, expr.col, "cannot take address of function '" + var->name + "'");
    }
    var->slot = sym->slot;
    var->depth = static_cast<int>((scopes_.size() - 1) - scopeIdx);
    StaticType t = sym->var.type;
    if (t.kind == StaticTypeKind::Array || t.kind == StaticTypeKind::Map ||
        t.kind == StaticTypeKind::Function) {
        error(expr.line, expr.col,
              "cannot take address of " + std::string(staticTypeName(t.kind)) +
                  " variable '" + var->name +
                  "' (only non-array scalar variables are supported)");
    }
    if (t.kind == StaticTypeKind::Ptr) {
        error(expr.line, expr.col,
              "pointer-to-pointer is not supported: cannot take address of pointer variable '" +
                  var->name + "'");
    }
    if (t.kind == StaticTypeKind::Handle) {
        error(expr.line, expr.col,
              "cannot take address of Handle variable '" + var->name +
                  "' (Handle is not a pointer target)");
    }
    if (t.kind == StaticTypeKind::Void) {
        error(expr.line, expr.col,
              "cannot take address of a variable with no value");
    }
    return typeOf(StaticTypeKind::Ptr);
}

StaticType Analyzer::analyzeDeref(DerefExpr& expr) {
    if (dynamic_cast<DerefExpr*>(expr.operand.get()) != nullptr) {
        error(expr.line, expr.col,
              "pointer-to-pointer is not supported: multiple dereference is not allowed");
    }
    StaticType t = analyzeExpr(*expr.operand);
    if (t.kind == StaticTypeKind::Ptr || isUnknownType(t)) return unknownType();
    if (t.kind == StaticTypeKind::Handle) {
        error(expr.line, expr.col,
              "dereference (*) is not allowed on Handle values (Handle is not a pointer; got: handle)");
    }
    error(expr.line, expr.col,
          "dereference (*) is only allowed on pointer (ptr) values (got: " +
              std::string(staticTypeName(t.kind)) + ")");
}

StaticType Analyzer::analyzeVar(VarExpr& expr) {
    size_t scopeIdx = 0;
    Symbol* sym = lookup(expr.name, &scopeIdx);
    if (!sym) {
        if (deferRecoverable_) return unknownType();
        error(expr.line, expr.col, "variable '" + expr.name + "' is not defined");
    }
    if (sym->isFunction) {
        expr.slot = -1;
        expr.depth = 0;
        return typeOf(StaticTypeKind::Function);
    }
    expr.slot = sym->slot;
    expr.depth = static_cast<int>((scopes_.size() - 1) - scopeIdx);
    return sym->var.type;
}

StaticType Analyzer::analyzeUnary(UnaryExpr& expr) {
    StaticType t = analyzeExpr(*expr.operand);
    if (t.kind == StaticTypeKind::Ptr) {
        error(expr.line, expr.col,
              "operator " + std::string(unaryOpName(expr.op)) +
                  " is not allowed on pointer values (pointer arithmetic and logic are not supported)");
    }
    if (t.kind == StaticTypeKind::Handle) {
        error(expr.line, expr.col,
              "operator " + std::string(unaryOpName(expr.op)) +
                  " is not allowed on Handle values");
    }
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

    if (l.kind == StaticTypeKind::Ptr || r.kind == StaticTypeKind::Ptr) {
        error(expr.line, expr.col,
              "operator '" + std::string(binaryOpName(expr.op)) +
                  "' is not allowed on pointer values (pointer arithmetic and comparison are not supported)");
    }
    if (l.kind == StaticTypeKind::Handle || r.kind == StaticTypeKind::Handle) {
        error(expr.line, expr.col,
              "operator '" + std::string(binaryOpName(expr.op)) +
                  "' is not allowed on Handle values");
    }

    if (l.kind == StaticTypeKind::String || r.kind == StaticTypeKind::String) {
        auto isStrOrUnknown = [](const StaticType& t) {
            return isUnknownType(t) || t.kind == StaticTypeKind::String;
        };
        if (expr.op == BinaryOp::Eq || expr.op == BinaryOp::Ne) {
            if (!isStrOrUnknown(l) || !isStrOrUnknown(r)) {
                error(expr.line, expr.col,
                      "string comparison with == or != requires both operands to be strings (got: " +
                          std::string(staticTypeName(l.kind)) + " and " +
                          staticTypeName(r.kind) + ")");
            }
            return typeOf(StaticTypeKind::Bool);
        }
        if (expr.op == BinaryOp::Lt || expr.op == BinaryOp::Gt ||
            expr.op == BinaryOp::Le || expr.op == BinaryOp::Ge) {
            if (!isStrOrUnknown(l) || !isStrOrUnknown(r)) {
                error(expr.line, expr.col,
                      "ordered string comparison requires both operands to be strings (got: " +
                          std::string(staticTypeName(l.kind)) + " and " +
                          staticTypeName(r.kind) + ")");
            }
            return typeOf(StaticTypeKind::Bool);
        }
        if (expr.op == BinaryOp::Add) {
            if (!isStrOrUnknown(l) || !isStrOrUnknown(r)) {
                error(expr.line, expr.col,
                      "operator + cannot mix strings with non-string values (got: " +
                          std::string(staticTypeName(l.kind)) + " and " +
                          staticTypeName(r.kind) + ")");
            }
            return typeOf(StaticTypeKind::String);
        }
        error(expr.line, expr.col,
              "operator '" + std::string(binaryOpName(expr.op)) +
                  "' is not allowed on string values");
    }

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
    if (targetT.kind == StaticTypeKind::Ptr) {
        error(expr.target->line, expr.target->col,
              "index access on pointer values is not supported (pointer indexing is disabled)");
    }
    if (targetT.kind == StaticTypeKind::Handle) {
        error(expr.target->line, expr.target->col,
              "index access on Handle values is not supported");
    }
    if (!isUnknownType(targetT) && targetT.kind != StaticTypeKind::Array &&
        targetT.kind != StaticTypeKind::String && targetT.kind != StaticTypeKind::Map) {
        error(expr.target->line, expr.target->col,
              "index access is only allowed on arrays, maps, or strings (got: " +
                  std::string(staticTypeName(targetT.kind)) + ")");
    }
    if (targetT.kind == StaticTypeKind::Map) {
        if (!isUnknownType(indexT) && indexT.kind != StaticTypeKind::String) {
            error(expr.index->line, expr.index->col,
                  "map index must be string (got: " +
                      std::string(staticTypeName(indexT.kind)) + ")");
        }
        return unknownType();
    }
    if (isUnknownType(targetT)) return unknownType();
    if (!isUnknownType(indexT) && !isIntegerType(indexT)) {
        error(expr.index->line, expr.index->col,
              "array or string index must be int (got: " +
                  std::string(staticTypeName(indexT.kind)) + ")");
    }
    if (targetT.kind == StaticTypeKind::String) return typeOf(StaticTypeKind::String);
    return unknownType();
}

StaticType Analyzer::analyzeCall(CallExpr& expr) {
    if (expr.calleeExpr) {
        StaticType calleeType = analyzeExpr(*expr.calleeExpr);
        if (calleeType.kind == StaticTypeKind::Void) {
            error(expr.line, expr.col, "expression does not return a value and cannot be called");
        }
        for (const auto& arg : expr.args) {
            StaticType argType = analyzeExpr(*arg);
            if (argType.kind == StaticTypeKind::Void) {
                error(arg->line, arg->col,
                      "free(...) does not return a value and cannot be used as an argument");
            }
        }
        degradeGlobals();
        return unknownType();
    }
    if (expr.callee == "alloc") {
        if (!accessibleMemory_) {
            error(expr.line, expr.col, "alloc/free require accessibleMemory = true");
        }
        if (expr.args.size() != 1) {
            error(expr.line, expr.col, "built-in alloc expects 1 argument, but got " +
                                           std::to_string(expr.args.size()));
        }
        StaticType argType = analyzeExpr(*expr.args[0]);
        if (argType.kind == StaticTypeKind::Void) {
            error(expr.args[0]->line, expr.args[0]->col,
                  "free(...) does not return a value and cannot be used as an alloc size");
        }
        return typeOf(StaticTypeKind::Handle);
    }
    if (expr.callee == "free") {
        if (!accessibleMemory_) {
            error(expr.line, expr.col, "alloc/free require accessibleMemory = true");
        }
        if (expr.args.size() != 1) {
            error(expr.line, expr.col, "built-in free expects 1 argument, but got " +
                                           std::to_string(expr.args.size()));
        }
        StaticType argType = analyzeExpr(*expr.args[0]);
        if (argType.kind == StaticTypeKind::Void) {
            error(expr.args[0]->line, expr.args[0]->col,
                  "free(...) does not return a value and cannot be freed");
        }
        return typeOf(StaticTypeKind::Void);
    }
    if (expr.callee == "print") {
        for (const auto& arg : expr.args) {
            StaticType argType = analyzeExpr(*arg);
            if (argType.kind == StaticTypeKind::Void) {
                error(arg->line, arg->col,
                      "free(...) does not return a value and cannot be printed");
            }
        }
        return typeOf(StaticTypeKind::Int);
    }

    Symbol* sym = lookup(expr.callee);
    bool userFunction = sym != nullptr && sym->isFunction;

    if (expr.callee == "len" && (currentTrustedStdlib_ || !userFunction)) {
        if (expr.args.size() != 1) {
            error(expr.line, expr.col, "built-in len expects 1 argument, but got " +
                                           std::to_string(expr.args.size()));
        }
        StaticType t = analyzeExpr(*expr.args[0]);
        if (t.kind == StaticTypeKind::Void) {
            error(expr.args[0]->line, expr.args[0]->col,
                  "free(...) does not return a value and cannot be used as a len argument");
        }
        if (!isUnknownType(t) && t.kind != StaticTypeKind::Array &&
            t.kind != StaticTypeKind::String) {
            error(expr.line, expr.col, "built-in len is only allowed on arrays or strings (got: " +
                                           std::string(staticTypeName(t.kind)) + ")");
        }
        return typeOf(StaticTypeKind::Int);
    }

    auto builtinActive = [&](const char* name) {
        return expr.callee == name && (currentTrustedStdlib_ || !userFunction);
    };
    auto expectCount = [&](const std::string& name, size_t minArgs, size_t maxArgs) {
        size_t n = expr.args.size();
        if (n >= minArgs && n <= maxArgs) return;
        if (minArgs == maxArgs) {
            error(expr.line, expr.col, "built-in " + name + " expects " +
                                           std::to_string(minArgs) +
                                           (minArgs == 1 ? " argument, but got "
                                                         : " arguments, but got ") +
                                           std::to_string(n));
        }
        error(expr.line, expr.col, "built-in " + name + " expects between " +
                                       std::to_string(minArgs) + " and " +
                                       std::to_string(maxArgs) +
                                       " arguments, but got " + std::to_string(n));
    };
    auto requireArg = [&](const std::string& name, size_t index,
                          std::initializer_list<StaticTypeKind> allowed,
                          const std::string& expected) -> StaticType {
        StaticType t = analyzeExpr(*expr.args[index]);
        if (t.kind == StaticTypeKind::Void) {
            error(expr.args[index]->line, expr.args[index]->col,
                  "free(...) does not return a value and cannot be used as an argument");
        }
        if (!isUnknownType(t)) {
            bool ok = false;
            for (StaticTypeKind k : allowed) {
                if (t.kind == k) ok = true;
            }
            if (!ok) {
                error(expr.args[index]->line, expr.args[index]->col,
                      "type mismatch: argument " + std::to_string(index + 1) +
                          " of built-in " + name + " must be " + expected +
                          " (got: " + staticTypeName(t.kind) + ")");
            }
        }
        return t;
    };
    auto requireAnyArg = [&](const std::string&, size_t index) {
        StaticType t = analyzeExpr(*expr.args[index]);
        if (t.kind == StaticTypeKind::Void) {
            error(expr.args[index]->line, expr.args[index]->col,
                  "free(...) does not return a value and cannot be used as an argument");
        }
        return t;
    };

    if (builtinActive("map_new")) {
        expectCount("map_new", 0, 0);
        return typeOf(StaticTypeKind::Map);
    }
    if (builtinActive("map_get") || builtinActive("map_set") || builtinActive("map_has") ||
        builtinActive("map_delete") || builtinActive("map_remove") ||
        builtinActive("map_keys") || builtinActive("map_len")) {
        const std::string name = expr.callee;
        if (name == "map_get") {
            expectCount(name, 2, 3);
            requireArg(name, 0, {StaticTypeKind::Map}, "map");
            requireArg(name, 1, {StaticTypeKind::String}, "string");
            for (size_t i = 2; i < expr.args.size(); ++i) requireAnyArg(name, i);
            return unknownType();
        }
        if (name == "map_set") {
            expectCount(name, 3, 3);
            requireArg(name, 0, {StaticTypeKind::Map}, "map");
            requireArg(name, 1, {StaticTypeKind::String}, "string");
            requireAnyArg(name, 2);
            return typeOf(StaticTypeKind::Int);
        }
        if (name == "map_has" || name == "map_delete" || name == "map_remove") {
            expectCount(name, 2, 2);
            requireArg(name, 0, {StaticTypeKind::Map}, "map");
            requireArg(name, 1, {StaticTypeKind::String}, "string");
            return typeOf(StaticTypeKind::Bool);
        }
        if (name == "map_keys") {
            expectCount(name, 1, 1);
            requireArg(name, 0, {StaticTypeKind::Map}, "map");
            return typeOf(StaticTypeKind::Array);
        }
        expectCount(name, 1, 1);
        requireArg(name, 0, {StaticTypeKind::Map}, "map");
        return typeOf(StaticTypeKind::Int);
    }
    if (builtinActive("json_parse")) {
        expectCount("json_parse", 1, 1);
        requireArg("json_parse", 0, {StaticTypeKind::String}, "string");
        return unknownType();
    }
    if (builtinActive("json_stringify") || builtinActive("to_string")) {
        const std::string name = expr.callee;
        expectCount(name, 1, 1);
        requireAnyArg(name, 0);
        return typeOf(StaticTypeKind::String);
    }
    if (builtinActive("to_int") || builtinActive("to_float") || builtinActive("to_bool")) {
        const std::string name = expr.callee;
        expectCount(name, 1, 1);
        requireArg(name, 0, {StaticTypeKind::String, StaticTypeKind::Int,
                             StaticTypeKind::UnsignedInt, StaticTypeKind::Float,
                             StaticTypeKind::Bool},
                   "string or numeric value");
        return typeOf(name == "to_float" ? StaticTypeKind::Float
                                         : (name == "to_bool" ? StaticTypeKind::Bool
                                                              : StaticTypeKind::Int));
    }
    if (builtinActive("str_split") || builtinActive("str_join") ||
        builtinActive("str_trim") || builtinActive("str_contains") ||
        builtinActive("str_starts_with") || builtinActive("str_ends_with") ||
        builtinActive("str_replace") || builtinActive("str_substr") ||
        builtinActive("str_lower") || builtinActive("str_upper") ||
        builtinActive("str_index_of")) {
        const std::string name = expr.callee;
        if (name == "str_split") {
            expectCount(name, 2, 2);
            requireArg(name, 0, {StaticTypeKind::String}, "string");
            requireArg(name, 1, {StaticTypeKind::String}, "string");
            return typeOf(StaticTypeKind::Array);
        }
        if (name == "str_join") {
            expectCount(name, 2, 2);
            requireArg(name, 0, {StaticTypeKind::Array}, "array");
            requireArg(name, 1, {StaticTypeKind::String}, "string");
            return typeOf(StaticTypeKind::String);
        }
        if (name == "str_trim" || name == "str_lower" || name == "str_upper") {
            expectCount(name, 1, 1);
            requireArg(name, 0, {StaticTypeKind::String}, "string");
            return typeOf(StaticTypeKind::String);
        }
        if (name == "str_contains" || name == "str_starts_with" ||
            name == "str_ends_with" || name == "str_index_of") {
            expectCount(name, 2, 2);
            requireArg(name, 0, {StaticTypeKind::String}, "string");
            requireArg(name, 1, {StaticTypeKind::String}, "string");
            return typeOf(name == "str_index_of" ? StaticTypeKind::Int
                                                 : StaticTypeKind::Bool);
        }
        if (name == "str_replace") {
            expectCount(name, 3, 3);
            requireArg(name, 0, {StaticTypeKind::String}, "string");
            requireArg(name, 1, {StaticTypeKind::String}, "string");
            requireArg(name, 2, {StaticTypeKind::String}, "string");
            return typeOf(StaticTypeKind::String);
        }
        expectCount(name, 3, 3);
        requireArg(name, 0, {StaticTypeKind::String}, "string");
        requireArg(name, 1, {StaticTypeKind::Int}, "int");
        requireArg(name, 2, {StaticTypeKind::Int}, "int");
        return typeOf(StaticTypeKind::String);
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
        (currentTrustedStdlib_ || !userFunction)) {
        if (!currentTrustedStdlib_ && !sysAccess_) {
            error(expr.line, expr.col,
                  "direct access to built-in '" + expr.callee +
                      "' requires sysAccess = true or --sys-access");
        }
        auto expectArgs = [&](size_t count) {
            if (expr.args.size() != count) {
                error(expr.line, expr.col, "built-in " + expr.callee + " expects " +
                                               std::to_string(count) +
                                               (count == 1 ? " argument, but got " : " arguments, but got ") +
                                               std::to_string(expr.args.size()));
            }
        };
        auto requireString = [&](size_t index) {
            StaticType t = analyzeExpr(*expr.args[index]);
            if (t.kind == StaticTypeKind::Void) {
                error(expr.args[index]->line, expr.args[index]->col,
                      "free(...) does not return a value and cannot be used as an argument");
            }
            if (!isUnknownType(t) && t.kind != StaticTypeKind::String) {
                error(expr.args[index]->line, expr.args[index]->col,
                      "type mismatch: argument " + std::to_string(index + 1) + " of " +
                          expr.callee + " must be string (got: " +
                          staticTypeName(t.kind) + ")");
            }
        };
        auto requireInt = [&](size_t index) {
            StaticType t = analyzeExpr(*expr.args[index]);
            if (t.kind == StaticTypeKind::Void) {
                error(expr.args[index]->line, expr.args[index]->col,
                      "free(...) does not return a value and cannot be used as an argument");
            }
            if (!isUnknownType(t) && !isIntegerType(t)) {
                error(expr.args[index]->line, expr.args[index]->col,
                      "type mismatch: argument " + std::to_string(index + 1) + " of " +
                          expr.callee + " must be int (got: " +
                          staticTypeName(t.kind) + ")");
            }
        };
        if (expr.callee == "sys_open") {
            expectArgs(2);
            requireString(0);
            requireString(1);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_read") {
            expectArgs(2);
            requireInt(0);
            requireInt(1);
            return typeOf(StaticTypeKind::String);
        }
        if (expr.callee == "sys_write") {
            expectArgs(2);
            requireInt(0);
            requireString(1);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_close" || expr.callee == "sys_wait" ||
            expr.callee == "sys_sleep") {
            expectArgs(1);
            requireInt(0);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_file_exists") {
            expectArgs(1);
            requireString(0);
            return typeOf(StaticTypeKind::Bool);
        }
        if (expr.callee == "sys_file_size") {
            expectArgs(1);
            requireString(0);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_mkdir" || expr.callee == "sys_remove") {
            expectArgs(1);
            requireString(0);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_sha256") {
            expectArgs(1);
            requireString(0);
            return typeOf(StaticTypeKind::String);
        }
        if (expr.callee == "sys_exec" || expr.callee == "sys_spawn") {
            expectArgs(1);
            requireString(0);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_args") {
            expectArgs(0);
            return typeOf(StaticTypeKind::Array);
        }
        if (expr.callee == "sys_time") {
            expectArgs(0);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_get_env") {
            expectArgs(1);
            requireString(0);
            return typeOf(StaticTypeKind::String);
        }
        if (expr.callee == "sys_set_env") {
            expectArgs(2);
            requireString(0);
            requireString(1);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_exit") {
            expectArgs(1);
            requireInt(0);
            return typeOf(StaticTypeKind::Void);
        }
        if (expr.callee == "sys_create_window") {
            expectArgs(3);
            requireString(0);
            requireInt(1);
            requireInt(2);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_show_window" || expr.callee == "sys_destroy_window" ||
            expr.callee == "sys_event_key" || expr.callee == "sys_event_x" ||
            expr.callee == "sys_event_y" || expr.callee == "sys_event_button" ||
            expr.callee == "sys_event_width" || expr.callee == "sys_event_height" ||
            expr.callee == "sys_begin_frame" || expr.callee == "sys_end_frame") {
            expectArgs(1);
            requireInt(0);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_poll_event") {
            expectArgs(2);
            requireInt(0);
            requireInt(1);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_window_should_close") {
            expectArgs(1);
            requireInt(0);
            return typeOf(StaticTypeKind::Bool);
        }
        if (expr.callee == "sys_clear") {
            expectArgs(2);
            requireInt(0);
            requireInt(1);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_fill_rect") {
            expectArgs(6);
            for (size_t i = 0; i < 6; ++i) requireInt(i);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_draw_text") {
            expectArgs(6);
            requireInt(0);
            requireInt(1);
            requireInt(2);
            requireString(3);
            requireInt(4);
            requireInt(5);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_lib_open") {
            expectArgs(1);
            requireString(0);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_lib_symbol") {
            expectArgs(2);
            requireInt(0);
            requireString(1);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_lib_close") {
            expectArgs(1);
            requireInt(0);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_lib_call_int") {
            if (expr.args.empty() || expr.args.size() > 7) {
                error(expr.line, expr.col,
                      "built-in sys_lib_call_int expects between 1 and 7 arguments, but got " +
                          std::to_string(expr.args.size()));
            }
            for (size_t i = 0; i < expr.args.size(); ++i) requireInt(i);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_net_tcp_connect" || expr.callee == "sys_net_tcp_listen") {
            expectArgs(3);
            requireString(0);
            requireInt(1);
            requireInt(2);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_net_tcp_accept") {
            expectArgs(2);
            requireInt(0);
            requireInt(1);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_net_wait") {
            expectArgs(3);
            requireInt(0);
            requireInt(1);
            requireInt(2);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_net_tcp_send") {
            expectArgs(3);
            requireInt(0);
            requireString(1);
            requireInt(2);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_net_tcp_recv" || expr.callee == "sys_net_udp_recv") {
            expectArgs(3);
            requireInt(0);
            requireInt(1);
            requireInt(2);
            return typeOf(StaticTypeKind::String);
        }
        if (expr.callee == "sys_net_tcp_shutdown" || expr.callee == "sys_net_close" ||
            expr.callee == "sys_net_local_port" || expr.callee == "sys_net_last_peer_port") {
            expectArgs(1);
            requireInt(0);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_net_last_peer_ip" || expr.callee == "sys_net_resolve") {
            expectArgs(1);
            if (expr.callee == "sys_net_resolve") {
                requireString(0);
            } else {
                requireInt(0);
            }
            return typeOf(StaticTypeKind::String);
        }
        if (expr.callee == "sys_net_udp_bind") {
            expectArgs(2);
            requireString(0);
            requireInt(1);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_net_udp_send") {
            expectArgs(4);
            requireInt(0);
            requireString(1);
            requireInt(2);
            requireString(3);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_term_isatty") {
            expectArgs(0);
            return typeOf(StaticTypeKind::Bool);
        }
        if (expr.callee == "sys_term_width" || expr.callee == "sys_term_height" ||
            expr.callee == "sys_term_raw_enable" || expr.callee == "sys_term_raw_disable" ||
            expr.callee == "sys_term_restore") {
            expectArgs(0);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_term_read") {
            expectArgs(1);
            requireInt(0);
            return typeOf(StaticTypeKind::String);
        }
        if (expr.callee == "sys_term_write") {
            expectArgs(1);
            requireString(0);
            return typeOf(StaticTypeKind::Int);
        }
        if (expr.callee == "sys_db_connect") {
            expectArgs(2);
            requireString(0);
            requireString(1);
            return typeOf(StaticTypeKind::String);
        }
        if (expr.callee == "sys_db_exec") {
            expectArgs(3);
            requireInt(0);
            requireString(1);
            requireString(2);
            return typeOf(StaticTypeKind::String);
        }
        if (expr.callee == "sys_db_command") {
            expectArgs(2);
            requireInt(0);
            requireString(1);
            return typeOf(StaticTypeKind::String);
        }
        if (expr.callee == "sys_db_close") {
            expectArgs(1);
            requireInt(0);
            return typeOf(StaticTypeKind::String);
        }
        if (expr.callee == "sys_db_info") {
            expectArgs(1);
            requireString(0);
            return typeOf(StaticTypeKind::String);
        }
    }

    if (!sym) {
        error(expr.line, expr.col, "function '" + expr.callee +
                                       "' is not defined (or was called before its definition)");
    }
    if (!sym->isFunction) {
        if (sym->var.type.kind != StaticTypeKind::Function && !isUnknownType(sym->var.type)) {
            error(expr.line, expr.col,
                  "name '" + expr.callee + "' is not a function (it is a variable)");
        }
        for (const auto& arg : expr.args) {
            StaticType argType = analyzeExpr(*arg);
            if (argType.kind == StaticTypeKind::Void) {
                error(arg->line, arg->col,
                      "free(...) does not return a value and cannot be used as an argument");
            }
        }
        degradeGlobals();
        return unknownType();
    }
    if (expr.args.size() != sym->func.params.size()) {
        error(expr.line, expr.col, "function '" + expr.callee + "' expects " +
                                       std::to_string(sym->func.params.size()) +
                                       (sym->func.params.size() == 1 ? " argument, but got "
                                                                     : " arguments, but got ") +
                                       std::to_string(expr.args.size()));
    }
    for (size_t i = 0; i < expr.args.size(); ++i) {
        StaticType argType = analyzeExpr(*expr.args[i]);
        if (argType.kind == StaticTypeKind::Void) {
            error(expr.args[i]->line, expr.args[i]->col,
                  "free(...) does not return a value and cannot be used as an argument");
        }
        const Param& param = sym->func.params[i];
        if (param.hasType) {
            checkArgumentCompatible(param, argType, expr.callee, i + 1, expr.line, expr.col);
        }
    }
    StaticType ret = sym->func.returnType;
    degradeGlobals();
    return ret;
}

namespace {

class MemoryAnalysisCollector {
public:
    std::vector<MemoryAnalysisRecord> records;

    void scanProgram(const Program& program) {
        for (const auto& stmt : program.statements) scanStmt(*stmt);
    }

private:
    std::string functionName_;

    void add(MemoryAnalysisKind kind, int line, int col, const std::string& variable,
             const std::string& detail) {
        MemoryAnalysisRecord record;
        record.kind = kind;
        record.functionName = functionName_;
        record.line = line;
        record.col = col;
        record.variable = variable;
        record.detail = detail;
        records.push_back(std::move(record));
    }

    void scanExpr(const Expr* expr) {
        if (expr == nullptr) return;
        if (auto* e = dynamic_cast<const ArrayLitExpr*>(expr)) {
            for (const auto& element : e->elements) scanExpr(element.get());
            return;
        }
        if (auto* e = dynamic_cast<const UnaryExpr*>(expr)) {
            scanExpr(e->operand.get());
            return;
        }
        if (auto* e = dynamic_cast<const AddressOfExpr*>(expr)) {
            scanExpr(e->operand.get());
            return;
        }
        if (auto* e = dynamic_cast<const DerefExpr*>(expr)) {
            scanExpr(e->operand.get());
            return;
        }
        if (auto* e = dynamic_cast<const BinaryExpr*>(expr)) {
            scanExpr(e->left.get());
            scanExpr(e->right.get());
            return;
        }
        if (auto* e = dynamic_cast<const IndexExpr*>(expr)) {
            scanExpr(e->target.get());
            scanExpr(e->index.get());
            return;
        }
        if (auto* e = dynamic_cast<const MemberExpr*>(expr)) {
            scanExpr(e->object.get());
            return;
        }
        if (auto* e = dynamic_cast<const CallExpr*>(expr)) {
            if (e->callee == "alloc") {
                add(MemoryAnalysisKind::Alloc, e->line, e->col, "", e->callee);
            } else if (e->callee == "free") {
                add(MemoryAnalysisKind::Free, e->line, e->col, "", e->callee);
            }
            scanExpr(e->calleeExpr.get());
            for (const auto& arg : e->args) scanExpr(arg.get());
            return;
        }
    }

    void scanStmt(const Stmt& stmt) {
        if (auto* block = dynamic_cast<const Block*>(&stmt)) {
            for (const auto& child : block->statements) scanStmt(*child);
            return;
        }
        if (auto* s = dynamic_cast<const AssignStmt*>(&stmt)) {
            scanExpr(s->target.get());
            scanExpr(s->value.get());
            return;
        }
        if (auto* s = dynamic_cast<const TypedDeclStmt*>(&stmt)) {
            scanExpr(s->init.get());
            return;
        }
        if (auto* s = dynamic_cast<const AutofreeDeclStmt*>(&stmt)) {
            add(MemoryAnalysisKind::Autofree, s->line, s->col, s->name, "autofree");
            scanExpr(s->init.get());
            return;
        }
        if (auto* s = dynamic_cast<const IfStmt*>(&stmt)) {
            scanExpr(s->cond.get());
            scanStmt(*s->thenBlock);
            if (s->elseBranch) scanStmt(*s->elseBranch);
            return;
        }
        if (auto* s = dynamic_cast<const WhileStmt*>(&stmt)) {
            scanExpr(s->cond.get());
            scanStmt(*s->body);
            return;
        }
        if (auto* s = dynamic_cast<const ForCStmt*>(&stmt)) {
            scanExpr(s->init.get());
            scanExpr(s->cond.get());
            scanExpr(s->update.get());
            scanStmt(*s->body);
            return;
        }
        if (auto* s = dynamic_cast<const ForInStmt*>(&stmt)) {
            scanExpr(s->collection.get());
            scanExpr(s->rangeEnd.get());
            scanStmt(*s->body);
            return;
        }
        if (auto* s = dynamic_cast<const ForOfStmt*>(&stmt)) {
            scanExpr(s->collection.get());
            scanStmt(*s->body);
            return;
        }
        if (auto* s = dynamic_cast<const FuncDeclStmt*>(&stmt)) {
            if (s->trustedStdlib) return;
            std::string saved = functionName_;
            functionName_ = s->name;
            scanStmt(*s->body);
            functionName_ = saved;
            return;
        }
        if (auto* s = dynamic_cast<const ReturnStmt*>(&stmt)) {
            scanExpr(s->value.get());
            return;
        }
        if (auto* s = dynamic_cast<const ExprStmt*>(&stmt)) {
            scanExpr(s->expr.get());
            return;
        }
    }
};

}

std::vector<MemoryAnalysisRecord> collectMemoryAnalysis(const Program& program) {
    MemoryAnalysisCollector collector;
    collector.scanProgram(program);
    return collector.records;
}

}
