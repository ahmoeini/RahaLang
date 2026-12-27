#include "stdlib.hpp"

#include "lexer.hpp"
#include "parser.hpp"
#include "stdlib_embed.hpp"

#include <memory>
#include <set>
#include <utility>
#include <vector>

namespace raha {

const std::string& embeddedStdlibSource() {
    static const std::string source = kEmbeddedStdlibSource;
    return source;
}

const std::string& embeddedStdlibHash() {
    static const std::string hash = kEmbeddedStdlibHash;
    return hash;
}

bool programRequestsSysAccess(const Program& program) {
    for (const auto& stmt : program.statements) {
        if (auto* decl = dynamic_cast<const SysAccessDecl*>(stmt.get())) {
            if (decl->value) return true;
        }
    }
    return false;
}

void injectStdlib(Program& program) {
    for (const auto& stmt : program.statements) {
        if (auto* fn = dynamic_cast<const FuncDeclStmt*>(stmt.get())) {
            if (fn->trustedStdlib) return;
        }
    }

    Lexer lexer(embeddedStdlibSource());
    Parser parser(lexer.tokenize());
    Program stdlib = parser.parseProgram();

    std::set<std::string> userNames;
    for (const auto& stmt : program.statements) {
        if (auto* fn = dynamic_cast<const FuncDeclStmt*>(stmt.get())) {
            userNames.insert(fn->name);
        } else if (auto* decl = dynamic_cast<const TypedDeclStmt*>(stmt.get())) {
            userNames.insert(decl->name);
        } else if (auto* assign = dynamic_cast<const AssignStmt*>(stmt.get())) {
            if (auto* var = dynamic_cast<const VarExpr*>(assign->target.get())) {
                userNames.insert(var->name);
            }
        } else if (auto* autofree = dynamic_cast<const AutofreeDeclStmt*>(stmt.get())) {
            userNames.insert(autofree->name);
        } else if (auto* forIn = dynamic_cast<const ForInStmt*>(stmt.get())) {
            (void)forIn;
        }
    }

    std::vector<StmtPtr> combined;
    combined.reserve(program.statements.size() + stdlib.statements.size());
    for (auto& stmt : stdlib.statements) {
        auto* fn = dynamic_cast<FuncDeclStmt*>(stmt.get());
        if (fn == nullptr) continue;
        if (userNames.find(fn->name) != userNames.end()) continue;
        fn->trustedStdlib = true;
        combined.push_back(std::move(stmt));
    }
    for (auto& stmt : program.statements) {
        combined.push_back(std::move(stmt));
    }
    program.statements = std::move(combined);
}

}  // namespace raha
