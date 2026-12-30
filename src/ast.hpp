#pragma once

#include "types.hpp"

#include <memory>
#include <string>
#include <vector>

namespace raha {

enum class BinaryOp { Add, Sub, Mul, Div, Mod, Eq, Ne, Lt, Gt, Le, Ge, And, Or };
enum class UnaryOp { Neg, Not };

const char* binaryOpName(BinaryOp op);
const char* unaryOpName(UnaryOp op);

struct Expr {
    int line = 0;
    int col = 0;
    virtual ~Expr();
    virtual std::string dump(int indent = 0) const = 0;
};
using ExprPtr = std::unique_ptr<Expr>;

struct IntLitExpr : Expr {
    long long value = 0;
    std::string dump(int indent = 0) const override;
};

struct FloatLitExpr : Expr {
    double value = 0.0;
    std::string dump(int indent = 0) const override;
};

struct BoolLitExpr : Expr {
    bool value = false;
    std::string dump(int indent = 0) const override;
};

struct StringLitExpr : Expr {
    std::string value;
    std::string dump(int indent = 0) const override;
};

struct VarExpr : Expr {
    std::string name;
    int slot = -1;
    int depth = 0;
    std::string dump(int indent = 0) const override;
};

struct ArrayLitExpr : Expr {
    std::vector<ExprPtr> elements;
    std::string dump(int indent = 0) const override;
};

struct UnaryExpr : Expr {
    UnaryOp op = UnaryOp::Neg;
    ExprPtr operand;
    std::string dump(int indent = 0) const override;
};

struct AddressOfExpr : Expr {
    ExprPtr operand;
    std::string dump(int indent = 0) const override;
};

struct DerefExpr : Expr {
    ExprPtr operand;
    std::string dump(int indent = 0) const override;
};

struct BinaryExpr : Expr {
    explicit BinaryExpr(BinaryOp o = BinaryOp::Add) : op(o) {}
    BinaryOp op = BinaryOp::Add;
    ExprPtr left;
    ExprPtr right;
    std::string dump(int indent = 0) const override;
};

struct IndexExpr : Expr {
    ExprPtr target;
    ExprPtr index;
    std::string dump(int indent = 0) const override;
};

struct MemberExpr : Expr {
    ExprPtr object;
    std::string name;
    std::string dump(int indent = 0) const override;
};

struct CallExpr : Expr {
    std::string callee;
    ExprPtr calleeExpr;
    std::vector<ExprPtr> args;
    std::string dump(int indent = 0) const override;
};

struct Stmt {
    int line = 0;
    int col = 0;
    virtual ~Stmt();
    virtual std::string dump(int indent = 0) const = 0;
};
using StmtPtr = std::unique_ptr<Stmt>;

enum class BlockStyle { Brace, Indent };

struct Block : Stmt {
    BlockStyle style = BlockStyle::Brace;
    std::vector<StmtPtr> statements;
    std::string dump(int indent = 0) const override;
};
using BlockPtr = std::unique_ptr<Block>;

enum class AssignKind { Assign, AddAssign, Declare, SharedAssign, SharedDeclare, SharedUninitialized };

struct AssignStmt : Stmt {
    AssignKind kind = AssignKind::Assign;
    ExprPtr target;
    ExprPtr value;
    std::string dump(int indent = 0) const override;
};

struct TypedDeclStmt : Stmt {
    bool fixed = false;
    DeclaredTypeKind type = DeclaredTypeKind::Int;
    int pointerDepth = 0;
    std::string name;
    ExprPtr init;
    int slot = -1;
    std::string dump(int indent = 0) const override;
};

struct IfStmt : Stmt {
    ExprPtr cond;
    BlockPtr thenBlock;
    StmtPtr elseBranch;
    std::string dump(int indent = 0) const override;
};

struct WhileStmt : Stmt {
    ExprPtr cond;
    BlockPtr body;
    std::string dump(int indent = 0) const override;
};

struct ForCStmt : Stmt {
    std::string var;
    ExprPtr init;
    ExprPtr cond;
    std::string updateVar;
    ExprPtr update;
    BlockPtr body;
    int varSlot = -1;
    int updateSlot = -1;
    int updateDepth = 0;
    std::string dump(int indent = 0) const override;
};

struct ForInStmt : Stmt {
    std::string var;
    ExprPtr collection;
    ExprPtr rangeEnd;
    BlockPtr body;
    int varSlot = -1;
    bool isRange() const { return rangeEnd != nullptr; }
    std::string dump(int indent = 0) const override;
};

struct ForOfStmt : Stmt {
    std::string var;
    ExprPtr collection;
    BlockPtr body;
    bool viaForeach = false;
    int varSlot = -1;
    std::string dump(int indent = 0) const override;
};

struct FuncDeclStmt : Stmt {
    std::string name;
    std::vector<Param> params;
    BlockPtr body;
    bool trustedStdlib = false;
    // Canonical path of the imported file that declared this function, or
    // empty for functions declared in the main program and injected stdlib.
    std::string sourcePath;
    std::string dump(int indent = 0) const override;
};

struct ReturnStmt : Stmt {
    ExprPtr value;
    std::string dump(int indent = 0) const override;
};

struct ExprStmt : Stmt {
    ExprPtr expr;
    std::string dump(int indent = 0) const override;
};

struct LabelStmt : Stmt {
    std::string name;
    std::string dump(int indent = 0) const override;
};

struct GotoStmt : Stmt {
    std::string name;
    std::string dump(int indent = 0) const override;
};

struct AutofreeDeclStmt : Stmt {
    std::string name;
    ExprPtr init;
    int slot = -1;
    std::string dump(int indent = 0) const override;
};

struct AccessibleMemoryDecl : Stmt {
    bool value = true;
    std::string dump(int indent = 0) const override;
};

struct SysAccessDecl : Stmt {
    bool value = false;
    std::string dump(int indent = 0) const override;
};

struct StartPointDecl : Stmt {
    std::string name;
    std::string dump(int indent = 0) const override;
};

struct ImportStmt : Stmt {
    bool isPath = false;
    std::string target;
    std::string alias;
    std::string dump(int indent = 0) const override;
};

struct Program {
    std::vector<StmtPtr> statements;
    bool stdlibInjected = false;
    bool netModuleInjected = false;
    bool termModuleInjected = false;
    bool sqliteModuleInjected = false;
    bool mysqlModuleInjected = false;
    bool postgresModuleInjected = false;
    bool mongoModuleInjected = false;
    std::string mainSourcePath;
    std::string dump() const;
    std::string startPointName() const;
};

}
