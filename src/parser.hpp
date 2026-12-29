#pragma once

#include "ast.hpp"
#include "token.hpp"

#include <string>
#include <vector>

namespace raha {

class Parser {
public:
    explicit Parser(std::vector<Token> tokens);

    Program parseProgram();

private:
    std::vector<Token> tokens_;
    size_t pos_ = 0;

    const Token& peek(size_t offset = 0) const;
    const Token& advance();
    bool check(TokenKind kind) const;
    bool match(TokenKind kind);
    bool atEnd() const;
    const Token& expect(TokenKind kind, const std::string& what);

    [[noreturn]] void error(const Token& token, const std::string& message) const;
    [[noreturn]] void mixingError(const Token& token) const;
    void skipNewlines();

    StmtPtr parseStmt();
    StmtPtr parseIf();
    StmtPtr parseWhile();
    StmtPtr parseFor();
    StmtPtr parseForeach();
    StmtPtr parseFunction();
    StmtPtr parseReturn();
    StmtPtr parseShared();
    StmtPtr parseTypedDecl();
    StmtPtr parseIdentStmt();
    StmtPtr parseLabel();
    StmtPtr parseGoto();
    StmtPtr parseStartPoint();
    StmtPtr parseAccessibleMemory();
    StmtPtr parseSysAccess();
    StmtPtr parseImport();
    StmtPtr parseAutofree();
    StmtPtr parseDerefAssign();

    BlockPtr parseBlockAfterHeader(int headerIndent, const std::string& what);
    BlockPtr parseBraceBlock();
    BlockPtr parseColonBlock(int headerIndent);

    ExprPtr parseExpr();
    ExprPtr parseOr();
    ExprPtr parseAnd();
    ExprPtr parseNot();
    ExprPtr parseComparison();
    ExprPtr parseAdditive();
    ExprPtr parseMultiplicative();
    ExprPtr parseUnary();
    ExprPtr parsePostfix();
    ExprPtr parsePrimary();
    ExprPtr parsePostfixTail(ExprPtr expr);
    ExprPtr parseCallAfterIdent(const Token& id);
    ExprPtr makeBinary(BinaryOp op, ExprPtr left, ExprPtr right, const Token& opTok);
};

}
