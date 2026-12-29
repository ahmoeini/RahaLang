#include "imports.hpp"

#include "diagnostic.hpp"
#include "lexer.hpp"
#include "parser.hpp"

#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <utility>
#include <vector>

namespace raha {

namespace {

std::filesystem::path resolveImportPath(const std::string& target,
                                         const std::string& currentPath) {
    std::filesystem::path path(target);
    if (path.is_relative()) {
        std::filesystem::path base;
        if (currentPath.empty()) {
            base = std::filesystem::current_path();
        } else {
            base = std::filesystem::path(currentPath).parent_path();
            if (base.empty()) base = ".";
        }
        path = base / path;
    }
    std::error_code ec;
    std::filesystem::path canonical = std::filesystem::weakly_canonical(path, ec);
    if (!ec) return canonical;
    return path.lexically_normal();
}

bool readSourceFile(const std::string& path, std::string& out) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::ostringstream buffer;
    buffer << in.rdbuf();
    out = buffer.str();
    return true;
}

void collectTopLevelNames(const Program& program, std::set<std::string>& names) {
    for (const auto& stmt : program.statements) {
        if (auto* fn = dynamic_cast<const FuncDeclStmt*>(stmt.get())) {
            names.insert(fn->name);
        } else if (auto* decl = dynamic_cast<const TypedDeclStmt*>(stmt.get())) {
            names.insert(decl->name);
        } else if (auto* autofree = dynamic_cast<const AutofreeDeclStmt*>(stmt.get())) {
            names.insert(autofree->name);
        } else if (auto* assign = dynamic_cast<const AssignStmt*>(stmt.get())) {
            if (auto* var = dynamic_cast<const VarExpr*>(assign->target.get())) {
                names.insert(var->name);
            }
        }
    }
}

// Rewrites a single imported source file so its top-level symbols live under a
// namespace prefix.  Plain imports inherit the prefix; aliased imports add one
// more component and expose only `alias.member` to the importing file.
class NamespaceRewriter {
public:
    NamespaceRewriter(const std::string& prefix, const std::set<std::string>& qualifiable,
                      const std::map<std::string, std::string>& aliases,
                      bool markSourcePath, const std::string& sourcePath)
        : prefix_(prefix),
          qualifiable_(qualifiable),
          aliases_(aliases),
          markSourcePath_(markSourcePath),
          sourcePath_(sourcePath) {}

    void rewriteTopLevel(Stmt& stmt) { rewriteStmt(stmt, true); }

private:
    std::string prefix_;
    const std::set<std::string>& qualifiable_;
    const std::map<std::string, std::string>& aliases_;
    bool markSourcePath_ = false;
    std::string sourcePath_;
    std::vector<std::set<std::string>> scopes_;

    bool isShadowed(const std::string& name) const {
        for (const auto& scope : scopes_) {
            if (scope.find(name) != scope.end()) return true;
        }
        return false;
    }

    std::string qualify(const std::string& name) const {
        if (isShadowed(name)) return name;
        if (qualifiable_.find(name) == qualifiable_.end()) return name;
        return prefix_ + name;
    }

    // Resolves a member chain such as `ns.item` or `ns.sub.item` whose root is
    // an import alias in the current file.  Returns false for ordinary member
    // access so the analyzer can report it as unsupported.
    bool resolveAliasMember(const Expr& expr, std::string& out) const {
        std::vector<std::string> parts;
        const Expr* current = &expr;
        while (auto* member = dynamic_cast<const MemberExpr*>(current)) {
            parts.push_back(member->name);
            current = member->object.get();
        }
        auto* root = dynamic_cast<const VarExpr*>(current);
        if (root == nullptr || isShadowed(root->name)) return false;
        auto aliasIt = aliases_.find(root->name);
        if (aliasIt == aliases_.end()) return false;
        out = aliasIt->second;
        for (std::size_t i = parts.size(); i > 0; --i) {
            out += parts[i - 1];
            if (i > 1) out += ".";
        }
        return true;
    }

    void pushScope(std::set<std::string> names = {}) {
        scopes_.push_back(std::move(names));
    }
    void popScope() { scopes_.pop_back(); }

    void rewriteExpr(ExprPtr& expr) {
        if (!expr) return;
        if (auto* var = dynamic_cast<VarExpr*>(expr.get())) {
            var->name = qualify(var->name);
            return;
        }
        if (auto* member = dynamic_cast<MemberExpr*>(expr.get())) {
            std::string resolved;
            if (resolveAliasMember(*member, resolved)) {
                auto replacement = std::make_unique<VarExpr>();
                replacement->line = member->line;
                replacement->col = member->col;
                replacement->name = std::move(resolved);
                expr = std::move(replacement);
                return;
            }
            rewriteExpr(member->object);
            return;
        }
        if (auto* call = dynamic_cast<CallExpr*>(expr.get())) {
            if (!call->callee.empty()) {
                call->callee = qualify(call->callee);
            } else if (call->calleeExpr) {
                std::string resolved;
                if (resolveAliasMember(*call->calleeExpr, resolved)) {
                    call->callee = std::move(resolved);
                    call->calleeExpr.reset();
                }
            }
            rewriteExpr(call->calleeExpr);
            for (auto& arg : call->args) rewriteExpr(arg);
            return;
        }
        if (auto* arr = dynamic_cast<ArrayLitExpr*>(expr.get())) {
            for (auto& element : arr->elements) rewriteExpr(element);
            return;
        }
        if (auto* unary = dynamic_cast<UnaryExpr*>(expr.get())) {
            rewriteExpr(unary->operand);
            return;
        }
        if (auto* addr = dynamic_cast<AddressOfExpr*>(expr.get())) {
            rewriteExpr(addr->operand);
            return;
        }
        if (auto* deref = dynamic_cast<DerefExpr*>(expr.get())) {
            rewriteExpr(deref->operand);
            return;
        }
        if (auto* binary = dynamic_cast<BinaryExpr*>(expr.get())) {
            rewriteExpr(binary->left);
            rewriteExpr(binary->right);
            return;
        }
        if (auto* index = dynamic_cast<IndexExpr*>(expr.get())) {
            rewriteExpr(index->target);
            rewriteExpr(index->index);
            return;
        }
    }

    void rewriteBlock(Block& block) {
        pushScope();
        for (auto& stmt : block.statements) rewriteStmt(*stmt, false);
        popScope();
    }

    void rewriteStmt(Stmt& stmt, bool topLevelDirect) {
        if (auto* block = dynamic_cast<Block*>(&stmt)) {
            rewriteBlock(*block);
            return;
        }
        if (auto* assign = dynamic_cast<AssignStmt*>(&stmt)) {
            auto* targetVar = dynamic_cast<VarExpr*>(assign->target.get());
            const bool isLocalDecl = targetVar != nullptr && !topLevelDirect &&
                                     (assign->kind == AssignKind::Declare ||
                                      assign->kind == AssignKind::SharedDeclare ||
                                      assign->kind == AssignKind::SharedUninitialized);
            rewriteExpr(assign->value);
            if (isLocalDecl) {
                if (!scopes_.empty()) scopes_.back().insert(targetVar->name);
            } else if (targetVar != nullptr && topLevelDirect) {
                targetVar->name = qualify(targetVar->name);
            } else {
                rewriteExpr(assign->target);
            }
            return;
        }
        if (auto* decl = dynamic_cast<TypedDeclStmt*>(&stmt)) {
            rewriteExpr(decl->init);
            if (topLevelDirect) {
                decl->name = qualify(decl->name);
            } else if (!scopes_.empty()) {
                scopes_.back().insert(decl->name);
            }
            return;
        }
        if (auto* decl = dynamic_cast<AutofreeDeclStmt*>(&stmt)) {
            rewriteExpr(decl->init);
            if (topLevelDirect) {
                decl->name = qualify(decl->name);
            } else if (!scopes_.empty()) {
                scopes_.back().insert(decl->name);
            }
            return;
        }
        if (auto* fn = dynamic_cast<FuncDeclStmt*>(&stmt)) {
            if (topLevelDirect) fn->name = qualify(fn->name);
            if (markSourcePath_) fn->sourcePath = sourcePath_;
            std::set<std::string> params;
            for (const auto& p : fn->params) params.insert(p.name);
            pushScope(std::move(params));
            for (auto& inner : fn->body->statements) rewriteStmt(*inner, false);
            popScope();
            return;
        }
        if (auto* ret = dynamic_cast<ReturnStmt*>(&stmt)) {
            rewriteExpr(ret->value);
            return;
        }
        if (auto* exprStmt = dynamic_cast<ExprStmt*>(&stmt)) {
            rewriteExpr(exprStmt->expr);
            return;
        }
        if (auto* ifStmt = dynamic_cast<IfStmt*>(&stmt)) {
            rewriteExpr(ifStmt->cond);
            rewriteBlock(*ifStmt->thenBlock);
            if (ifStmt->elseBranch) {
                if (auto* elseBlock = dynamic_cast<Block*>(ifStmt->elseBranch.get())) {
                    rewriteBlock(*elseBlock);
                } else {
                    rewriteStmt(*ifStmt->elseBranch, false);
                }
            }
            return;
        }
        if (auto* whileStmt = dynamic_cast<WhileStmt*>(&stmt)) {
            rewriteExpr(whileStmt->cond);
            rewriteBlock(*whileStmt->body);
            return;
        }
        if (auto* forC = dynamic_cast<ForCStmt*>(&stmt)) {
            rewriteExpr(forC->init);
            pushScope({forC->var, forC->updateVar});
            rewriteExpr(forC->cond);
            rewriteExpr(forC->update);
            for (auto& inner : forC->body->statements) rewriteStmt(*inner, false);
            popScope();
            return;
        }
        if (auto* forIn = dynamic_cast<ForInStmt*>(&stmt)) {
            rewriteExpr(forIn->collection);
            rewriteExpr(forIn->rangeEnd);
            pushScope({forIn->var});
            for (auto& inner : forIn->body->statements) rewriteStmt(*inner, false);
            popScope();
            return;
        }
        if (auto* forOf = dynamic_cast<ForOfStmt*>(&stmt)) {
            rewriteExpr(forOf->collection);
            pushScope({forOf->var});
            for (auto& inner : forOf->body->statements) rewriteStmt(*inner, false);
            popScope();
            return;
        }
        // Labels, gotos, declarations and imports have no expressions to rewrite.
    }
};

struct LoadedModule {
    std::vector<StmtPtr> statements;
    std::set<std::string> exported;
};

struct ImportLoader {
    std::set<std::string> loaded;
    std::map<std::string, std::set<std::string>> loadedExports;
    std::set<std::string> active;
    bool usedFileImports = false;

    LoadedModule loadFile(const std::string& source, const std::string& sourcePath, bool isRoot,
                          const std::string& prefix) {
        Lexer lexer(source);
        Parser parser(lexer.tokenize());
        Program program = parser.parseProgram();
        if (!isRoot) {
            for (const auto& stmt : program.statements) {
                if (auto* decl = dynamic_cast<SysAccessDecl*>(stmt.get())) {
                    throw RahaError(ErrorPhase::Syntax, decl->line, decl->col,
                                    "sysAccess is only allowed in the main program file");
                }
                if (auto* mem = dynamic_cast<AccessibleMemoryDecl*>(stmt.get())) {
                    throw RahaError(ErrorPhase::Syntax, mem->line, mem->col,
                                    "accessibleMemory is only allowed in the main program file");
                }
            }
        }

        std::set<std::string> directNames;
        collectTopLevelNames(program, directNames);
        std::set<std::string> qualifiable = directNames;
        std::map<std::string, std::string> aliases;
        std::vector<std::vector<StmtPtr>> expansions(program.statements.size());

        for (size_t i = 0; i < program.statements.size(); ++i) {
            auto* import = dynamic_cast<ImportStmt*>(program.statements[i].get());
            if (import == nullptr || !import->isPath) continue;
            usedFileImports = true;
            if (import->target.empty()) {
                throw RahaError(ErrorPhase::Syntax, import->line, import->col,
                                "import path must not be empty");
            }
            std::filesystem::path resolved =
                resolveImportPath(import->target, sourcePath);
            std::string key = resolved.generic_string();
            if (active.find(key) != active.end()) {
                throw RahaError(ErrorPhase::Syntax, import->line, import->col,
                                "circular import of '" + import->target + "'");
            }
            std::string childPrefix = prefix;
            if (!import->alias.empty()) {
                childPrefix = prefix + import->alias + ".";
                aliases[import->alias] = childPrefix;
            }
            const std::string moduleKey = key + "|" + childPrefix;
            LoadedModule child;
            auto loadedIt = loaded.find(moduleKey);
            if (loadedIt != loaded.end()) {
                child.exported = loadedExports[moduleKey];
            } else {
                std::string importedSource;
                if (!readSourceFile(key, importedSource)) {
                    throw RahaError(ErrorPhase::Syntax, import->line, import->col,
                                    "cannot import file '" + import->target + "'");
                }
                active.insert(key);
                try {
                    child = loadFile(importedSource, key, false, childPrefix);
                } catch (...) {
                    active.erase(key);
                    throw;
                }
                active.erase(key);
                loaded.insert(moduleKey);
                loadedExports[moduleKey] = child.exported;
            }
            if (import->alias.empty()) {
                qualifiable.insert(child.exported.begin(), child.exported.end());
            }
            expansions[i] = std::move(child.statements);
        }

        LoadedModule result;
        NamespaceRewriter rewriter(prefix, qualifiable, aliases, !isRoot, sourcePath);
        for (size_t i = 0; i < program.statements.size(); ++i) {
            auto* import = dynamic_cast<ImportStmt*>(program.statements[i].get());
            if (import != nullptr && import->isPath) {
                for (auto& expanded : expansions[i]) {
                    result.statements.push_back(std::move(expanded));
                }
                continue;
            }
            rewriter.rewriteTopLevel(*program.statements[i]);
            result.statements.push_back(std::move(program.statements[i]));
        }
        result.exported = directNames;
        for (const auto& name : qualifiable) {
            if (directNames.find(name) == directNames.end()) result.exported.insert(name);
        }
        return result;
    }
};

}  // namespace

Program parseProgramWithImports(const std::string& source, const std::string& sourcePath,
                                bool* usedFileImports) {
    ImportLoader loader;
    LoadedModule loaded = loader.loadFile(source, sourcePath, true, "");
    Program program;
    program.statements = std::move(loaded.statements);
    program.mainSourcePath = sourcePath;
    if (usedFileImports != nullptr) *usedFileImports = loader.usedFileImports;
    return program;
}

}  // namespace raha
