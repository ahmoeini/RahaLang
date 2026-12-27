#pragma once

#include "types.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace raha {

struct Environment;
struct Block;

struct FunctionDef {
    std::string name;
    std::vector<Param> params;
    const Block* body = nullptr;
    bool trustedStdlib = false;
    std::shared_ptr<Environment> closure;
};

struct VarSlot {
    std::uint64_t cell = 0;
};

struct Symbol {
    enum class Kind { Variable, Function };
    Kind kind = Kind::Variable;
    VarSlot var;
    std::shared_ptr<FunctionDef> func;

    static Symbol makeVariable(std::uint64_t cell) {
        Symbol s;
        s.kind = Kind::Variable;
        s.var.cell = cell;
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
    std::vector<std::uint64_t> cells;
    std::vector<std::uint64_t> slots;

    Symbol* find(const std::string& name);
    const Symbol* find(const std::string& name) const;
    Symbol* findLocal(const std::string& name);
    Environment* sharedTarget();
};

}
