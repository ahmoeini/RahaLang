#pragma once

#include "types.hpp"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace raha {

struct Environment;
struct Block;

struct FunctionDef {
    std::string name;
    std::vector<std::string> params;
    const Block* body = nullptr;
    std::shared_ptr<Environment> closure;
};

struct VarSlot {
    Value value;
    bool fixed = false;
    DeclaredTypeKind lock = DeclaredTypeKind::Int;
};

struct Symbol {
    enum class Kind { Variable, Function };
    Kind kind = Kind::Variable;
    VarSlot var;
    std::shared_ptr<FunctionDef> func;

    static Symbol makeVariable(Value value, bool fixed = false,
                               DeclaredTypeKind lock = DeclaredTypeKind::Int) {
        Symbol s;
        s.kind = Kind::Variable;
        s.var.value = std::move(value);
        s.var.fixed = fixed;
        s.var.lock = lock;
        return s;
    }
    static Symbol makeFunction(std::shared_ptr<FunctionDef> fn) {
        Symbol s;
        s.kind = Kind::Function;
        s.func = std::move(fn);
        return s;
    }
};

enum class ScopeKind { TopLevel, Function, Block };

class Environment {
public:
    Environment(ScopeKind kind, std::shared_ptr<Environment> parent = nullptr);

    ScopeKind kind;
    std::shared_ptr<Environment> parent;
    std::map<std::string, Symbol> symbols;

    Symbol* find(const std::string& name);
    const Symbol* find(const std::string& name) const;
    Symbol* findLocal(const std::string& name);
    Environment* sharedTarget();
};

}
