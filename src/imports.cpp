#include "imports.hpp"

#include "diagnostic.hpp"
#include "lexer.hpp"
#include "parser.hpp"

#include <filesystem>
#include <fstream>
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

struct ImportLoader {
    std::set<std::string> loaded;
    std::set<std::string> active;
    bool usedFileImports = false;

    void loadInto(const std::string& source, const std::string& sourcePath,
                  std::vector<StmtPtr>& out, bool isRoot = true) {
        Lexer lexer(source);
        Parser parser(lexer.tokenize());
        Program program = parser.parseProgram();
        for (auto& stmt : program.statements) {
            if (!isRoot) {
                if (auto* fn = dynamic_cast<FuncDeclStmt*>(stmt.get())) {
                    fn->sourcePath = sourcePath;
                }
                if (auto* decl = dynamic_cast<SysAccessDecl*>(stmt.get())) {
                    throw RahaError(ErrorPhase::Syntax, decl->line, decl->col,
                                    "sysAccess is only allowed in the main program file");
                }
                if (auto* mem = dynamic_cast<AccessibleMemoryDecl*>(stmt.get())) {
                    throw RahaError(ErrorPhase::Syntax, mem->line, mem->col,
                                    "accessibleMemory is only allowed in the main program file");
                }
            }
            auto* import = dynamic_cast<ImportStmt*>(stmt.get());
            if (import == nullptr || !import->isPath) {
                out.push_back(std::move(stmt));
                continue;
            }
            usedFileImports = true;
            if (import->target.empty()) {
                throw RahaError(ErrorPhase::Syntax, import->line, import->col,
                                "import path must not be empty");
            }
            std::filesystem::path resolved = resolveImportPath(import->target, sourcePath);
            std::string key = resolved.generic_string();
            if (active.find(key) != active.end()) {
                throw RahaError(ErrorPhase::Syntax, import->line, import->col,
                                "circular import of '" + import->target + "'");
            }
            if (loaded.find(key) != loaded.end()) continue;
            std::string importedSource;
            if (!readSourceFile(key, importedSource)) {
                throw RahaError(ErrorPhase::Syntax, import->line, import->col,
                                "cannot import file '" + import->target + "'");
            }
            active.insert(key);
            loadInto(importedSource, key, out, false);
            active.erase(key);
            loaded.insert(key);
        }
    }
};

}  // namespace

Program parseProgramWithImports(const std::string& source, const std::string& sourcePath,
                                bool* usedFileImports) {
    ImportLoader loader;
    Program program;
    loader.loadInto(source, sourcePath, program.statements);
    program.mainSourcePath = sourcePath;
    if (usedFileImports != nullptr) *usedFileImports = loader.usedFileImports;
    return program;
}

}  // namespace raha
