#pragma once

#include "ast.hpp"
#include "types.hpp"

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace raha {

enum class MemoryAnalysisKind : std::uint8_t { Alloc = 0, Free = 1, Autofree = 2 };

struct MemoryAnalysisRecord {
    MemoryAnalysisKind kind = MemoryAnalysisKind::Alloc;
    std::string functionName;
    int line = 0;
    int col = 0;
    std::string variable;
    std::string detail;
};

std::vector<MemoryAnalysisRecord> collectMemoryAnalysis(const Program& program);

class Analyzer {
public:
    void analyze(const Program& program, bool deferRecoverable = false,
                 bool accessibleMemoryCli = false, bool sysAccessCli = false);

    void validateCliStartTarget(const std::string& name) const;

    const std::vector<MemoryAnalysisRecord>& memoryAnalysis() const {
        return memoryAnalysis_;
    }
    bool accessibleMemory() const { return accessibleMemory_; }

private:
    struct FuncInfo {
        std::vector<Param> params;
        StaticType returnType = unknownType();
    };

    struct VarInfo {
        StaticType type = unknownType();
        bool fixed = false;
        DeclaredTypeKind lock = DeclaredTypeKind::Int;
    };

    struct Symbol {
        bool isFunction = false;
        int slot = -1;
        VarInfo var;
        FuncInfo func;
    };

    enum class ScopeKind { TopLevel, Function, Block };

    struct Scope {
        ScopeKind kind = ScopeKind::Block;
        std::map<std::string, Symbol> symbols;
        int nextSlot = 0;
    };

    struct StartPointRecord {
        std::string name;
        int line = 0;
        int col = 0;
    };

    using Scopes = std::vector<Scope>;

    Scopes scopes_;
    bool deferRecoverable_ = false;
    bool inFunction_ = false;
    bool accessibleMemoryCli_ = false;
    bool accessibleMemory_ = false;
    bool sysAccessCli_ = false;
    bool sysAccess_ = false;
    bool currentTrustedStdlib_ = false;
    std::vector<MemoryAnalysisRecord> memoryAnalysis_;
    std::vector<StaticType> returnTypes_;
    bool hasBareReturn_ = false;

    std::string currentFunctionName_;
    std::map<std::string, std::pair<int, int>> currentLabels_;
    std::vector<StartPointRecord> startPoints_;

    [[noreturn]] void error(int line, int col, const std::string& message) const;

    void pushScope(ScopeKind kind);
    void popScope();
    Symbol* lookup(const std::string& name, size_t* scopeIndex = nullptr);
    Symbol* lookupLocal(const std::string& name);

    void checkBuiltinName(const std::string& name, int line, int col) const;
    void checkCondition(const StaticType& type, int line, int col, const std::string& where) const;
    void checkDeclaredCompatible(DeclaredTypeKind declared, const StaticType& rhs,
                                 const std::string& name, int line, int col,
                                 const std::string& context) const;
    void checkArgumentCompatible(const Param& param, const StaticType& rhs,
                                 const std::string& functionName, size_t index,
                                 int line, int col) const;
    void checkFixedCompatible(const VarInfo& info, const StaticType& rhs,
                              const std::string& name, int line, int col) const;
    void assignToVar(VarInfo& info, const std::string& name, const StaticType& rhs,
                     int line, int col);
    void declareLocal(const std::string& name, const VarInfo& info, int line, int col);
    void assignPlain(const std::string& name, const StaticType& rhs, int line, int col);
    void degradeGlobals();

    void collectLabels(const Stmt& stmt, const std::string& functionName,
                       std::map<std::string, std::pair<int, int>>& labels);
    void validateStartTarget(const std::string& name, int line, int col,
                             const std::string& context) const;

    static StaticType canonicalDeclared(DeclaredTypeKind declared);
    static StaticType joinTypes(const StaticType& a, const StaticType& b);
    static Scopes mergeStates(const Scopes& a, const Scopes& b);

    bool analyzeStmt(Stmt& stmt);
    bool analyzeBlock(Block& block);
    bool analyzeIf(IfStmt& stmt);
    bool analyzeWhile(WhileStmt& stmt);
    bool analyzeForC(ForCStmt& stmt);
    bool analyzeForIn(ForInStmt& stmt);
    bool analyzeForOf(ForOfStmt& stmt);
    bool analyzeFunction(FuncDeclStmt& stmt);
    bool analyzeReturn(ReturnStmt& stmt);
    bool analyzeAssign(AssignStmt& stmt);
    bool analyzeTypedDecl(TypedDeclStmt& stmt);
    bool analyzeAutofree(AutofreeDeclStmt& stmt);
    bool analyzeAccessibleMemory(AccessibleMemoryDecl& stmt);
    bool analyzeSysAccess(SysAccessDecl& stmt);
    bool analyzeImport(ImportStmt& stmt);
    bool analyzeExprStmt(ExprStmt& stmt);
    bool analyzeLabel(LabelStmt& stmt);
    bool analyzeGoto(GotoStmt& stmt);
    bool analyzeStartPoint(StartPointDecl& stmt);

    StaticType analyzeExpr(Expr& expr);
    StaticType analyzeUnary(UnaryExpr& expr);
    StaticType analyzeBinary(BinaryExpr& expr);
    StaticType analyzeIndex(IndexExpr& expr);
    StaticType analyzeCall(CallExpr& expr);
    StaticType analyzeVar(VarExpr& expr);
    StaticType analyzeAddressOf(AddressOfExpr& expr);
    StaticType analyzeDeref(DerefExpr& expr);
};

}
