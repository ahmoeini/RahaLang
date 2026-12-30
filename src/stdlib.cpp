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

const std::string& embeddedNetModuleSource() {
    static const std::string source = kEmbeddedNetModuleSource;
    return source;
}

const std::string& embeddedNetModuleHash() {
    static const std::string hash = kEmbeddedNetModuleHash;
    return hash;
}

const std::string& embeddedTermModuleSource() {
    static const std::string source = kEmbeddedTermModuleSource;
    return source;
}

const std::string& embeddedTermModuleHash() {
    static const std::string hash = kEmbeddedTermModuleHash;
    return hash;
}

const std::string& embeddedSqliteModuleSource() {
    static const std::string source = kEmbeddedSqliteModuleSource;
    return source;
}

const std::string& embeddedSqliteModuleHash() {
    static const std::string hash = kEmbeddedSqliteModuleHash;
    return hash;
}

const std::string& embeddedMysqlModuleSource() {
    static const std::string source = kEmbeddedMysqlModuleSource;
    return source;
}

const std::string& embeddedMysqlModuleHash() {
    static const std::string hash = kEmbeddedMysqlModuleHash;
    return hash;
}

const std::string& embeddedPostgresModuleSource() {
    static const std::string source = kEmbeddedPostgresModuleSource;
    return source;
}

const std::string& embeddedPostgresModuleHash() {
    static const std::string hash = kEmbeddedPostgresModuleHash;
    return hash;
}

const std::string& embeddedMongoModuleSource() {
    static const std::string source = kEmbeddedMongoModuleSource;
    return source;
}

const std::string& embeddedMongoModuleHash() {
    static const std::string hash = kEmbeddedMongoModuleHash;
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

namespace {

std::set<std::string> collectTopLevelNames(const Program& program) {
    std::set<std::string> names;
    for (const auto& stmt : program.statements) {
        if (auto* fn = dynamic_cast<const FuncDeclStmt*>(stmt.get())) {
            names.insert(fn->name);
        } else if (auto* decl = dynamic_cast<const TypedDeclStmt*>(stmt.get())) {
            names.insert(decl->name);
        } else if (auto* assign = dynamic_cast<const AssignStmt*>(stmt.get())) {
            if (auto* var = dynamic_cast<const VarExpr*>(assign->target.get())) {
                names.insert(var->name);
            }
        } else if (auto* autofree = dynamic_cast<const AutofreeDeclStmt*>(stmt.get())) {
            names.insert(autofree->name);
        }
    }
    return names;
}

void injectModule(Program& program, const std::string& source) {
    Lexer lexer(source);
    Parser parser(lexer.tokenize());
    Program module = parser.parseProgram();
    const std::set<std::string> existingNames = collectTopLevelNames(program);

    std::vector<StmtPtr> combined;
    combined.reserve(program.statements.size() + module.statements.size());
    for (auto& stmt : module.statements) {
        auto* fn = dynamic_cast<FuncDeclStmt*>(stmt.get());
        if (fn == nullptr) continue;
        if (existingNames.find(fn->name) != existingNames.end()) continue;
        fn->trustedStdlib = true;
        combined.push_back(std::move(stmt));
    }
    for (auto& stmt : program.statements) {
        combined.push_back(std::move(stmt));
    }
    program.statements = std::move(combined);
}

bool programImportsModule(const Program& program, const std::string& moduleName) {
    for (const auto& stmt : program.statements) {
        if (auto* import = dynamic_cast<const ImportStmt*>(stmt.get())) {
            if (!import->isPath && import->target == moduleName) return true;
        }
    }
    return false;
}

}  // namespace

void injectStdlib(Program& program) {
    if (!program.stdlibInjected) {
        injectModule(program, embeddedStdlibSource());
        program.stdlibInjected = true;
    }
    if (!program.netModuleInjected && programImportsModule(program, "net")) {
        injectModule(program, embeddedNetModuleSource());
        program.netModuleInjected = true;
    }
    if (!program.termModuleInjected && programImportsModule(program, "term")) {
        injectModule(program, embeddedTermModuleSource());
        program.termModuleInjected = true;
    }
    if (!program.sqliteModuleInjected && programImportsModule(program, "sqlite")) {
        injectModule(program, embeddedSqliteModuleSource());
        program.sqliteModuleInjected = true;
    }
    if (!program.mysqlModuleInjected && programImportsModule(program, "mysql")) {
        injectModule(program, embeddedMysqlModuleSource());
        program.mysqlModuleInjected = true;
    }
    if (!program.postgresModuleInjected && programImportsModule(program, "postgres")) {
        injectModule(program, embeddedPostgresModuleSource());
        program.postgresModuleInjected = true;
    }
    if (!program.mongoModuleInjected && programImportsModule(program, "mongo")) {
        injectModule(program, embeddedMongoModuleSource());
        program.mongoModuleInjected = true;
    }
}

}  // namespace raha
