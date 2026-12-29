#include "parser.hpp"

#include "diagnostic.hpp"

#include <cerrno>
#include <charconv>
#include <cstdlib>
#include <limits>
#include <memory>

namespace raha {

Parser::Parser(std::vector<Token> tokens) : tokens_(std::move(tokens)) {}

const Token& Parser::peek(size_t offset) const {
    size_t idx = pos_ + offset;
    if (idx >= tokens_.size()) return tokens_.back();
    return tokens_[idx];
}

const Token& Parser::advance() {
    const Token& t = peek();
    if (pos_ < tokens_.size()) ++pos_;
    return t;
}

bool Parser::check(TokenKind kind) const { return peek().kind == kind; }

bool Parser::match(TokenKind kind) {
    if (!check(kind)) return false;
    advance();
    return true;
}

bool Parser::atEnd() const { return check(TokenKind::Eof); }

const Token& Parser::expect(TokenKind kind, const std::string& what) {
    if (!check(kind)) {
        error(peek(), "expected " + what + ", but got " + describeToken(peek()));
    }
    return advance();
}

void Parser::error(const Token& token, const std::string& message) const {
    throw RahaError(ErrorPhase::Syntax, token.line, token.col, message);
}

void Parser::mixingError(const Token& token) const {
    error(token,
          "mixing block styles is not allowed: using both '{' and ':' in the same block is a syntax error");
}

void Parser::skipNewlines() {
    while (check(TokenKind::Newline)) advance();
}

Program Parser::parseProgram() {
    Program program;
    skipNewlines();
    while (!atEnd()) {
        if (check(TokenKind::RBrace)) {
            error(peek(), "unexpected '}' without an open block, or mixed block styles");
        }
        if (check(TokenKind::Colon)) mixingError(peek());
        program.statements.push_back(parseStmt());

        if (check(TokenKind::Newline)) {
            skipNewlines();
        } else if (match(TokenKind::Semicolon)) {
            skipNewlines();
        } else if (!atEnd()) {
            if (check(TokenKind::RBrace)) {
                error(peek(), "unexpected '}' without an open block, or mixed block styles");
            }
            if (check(TokenKind::LBrace) || check(TokenKind::Colon)) mixingError(peek());
            error(peek(), "expected end of statement (newline or ';'), but got " +
                              describeToken(peek()));
        }
    }
    return program;
}

StmtPtr Parser::parseStmt() {
    switch (peek().kind) {
        case TokenKind::KwIf: return parseIf();
        case TokenKind::KwWhile: return parseWhile();
        case TokenKind::KwFor: return parseFor();
        case TokenKind::KwForeach: return parseForeach();
        case TokenKind::KwFunction: return parseFunction();
        case TokenKind::KwReturn: return parseReturn();
        case TokenKind::KwShared: return parseShared();
        case TokenKind::KwFixed:
        case TokenKind::KwInt:
        case TokenKind::KwUnsigned:
        case TokenKind::KwFloat:
        case TokenKind::KwBool:
        case TokenKind::KwArray:
        case TokenKind::KwMap:
        case TokenKind::KwFunc:
        case TokenKind::KwPtr:
        case TokenKind::KwHandle:
        case TokenKind::KwString:
            return parseTypedDecl();
        case TokenKind::Ident: return parseIdentStmt();
        case TokenKind::KwLabel: return parseLabel();
        case TokenKind::KwGoto: return parseGoto();
        case TokenKind::KwStartPoint: return parseStartPoint();
        case TokenKind::KwAccessibleMemory: return parseAccessibleMemory();
        case TokenKind::KwSysAccess: return parseSysAccess();
        case TokenKind::KwImport: return parseImport();
        case TokenKind::KwAutofree: return parseAutofree();
        case TokenKind::Star: return parseDerefAssign();
        case TokenKind::KwElse:
            error(peek(), "else without matching if");
        case TokenKind::Colon:
            mixingError(peek());
        case TokenKind::RBrace:
            error(peek(), "unexpected '}'");
        default:
            error(peek(), "invalid start of statement: " + describeToken(peek()));
    }
}

StmtPtr Parser::parseIf() {
    const Token ifTok = advance();
    ExprPtr cond = parseExpr();
    BlockPtr thenBlock = parseBlockAfterHeader(ifTok.indent, "if");

    StmtPtr elseBranch;
    size_t save = pos_;
    skipNewlines();
    if (check(TokenKind::KwElse)) {
        const Token& elseTok = peek();
        bool canAttach = (thenBlock->style == BlockStyle::Brace) ||
                         (elseTok.indent == ifTok.indent);
        if (canAttach) {
            advance();
            if (check(TokenKind::KwIf)) {
                elseBranch = parseIf();
            } else if (check(TokenKind::LBrace) || check(TokenKind::Colon)) {
                BlockPtr eb = parseBlockAfterHeader(elseTok.indent, "else");
                elseBranch = std::move(eb);
            } else {
                error(peek(), "expected 'if' or a block '{' / ':' after else");
            }
        } else {
            pos_ = save;
        }
    } else {
        pos_ = save;
    }

    auto stmt = std::make_unique<IfStmt>();
    stmt->line = ifTok.line;
    stmt->col = ifTok.col;
    stmt->cond = std::move(cond);
    stmt->thenBlock = std::move(thenBlock);
    stmt->elseBranch = std::move(elseBranch);
    return stmt;
}

StmtPtr Parser::parseWhile() {
    const Token whileTok = advance();
    ExprPtr cond = parseExpr();
    BlockPtr body = parseBlockAfterHeader(whileTok.indent, "while");
    auto stmt = std::make_unique<WhileStmt>();
    stmt->line = whileTok.line;
    stmt->col = whileTok.col;
    stmt->cond = std::move(cond);
    stmt->body = std::move(body);
    return stmt;
}

StmtPtr Parser::parseFor() {
    const Token forTok = advance();
    const Token nameTok = expect(TokenKind::Ident, "loop variable name after for");

    if (match(TokenKind::Eq)) {
        ExprPtr init = parseExpr();
        expect(TokenKind::Semicolon, "';' after for initializer");
        ExprPtr cond = parseExpr();
        expect(TokenKind::Semicolon, "';' after for condition");
        const Token updateName = expect(TokenKind::Ident, "variable name in for update");
        expect(TokenKind::Eq, "'=' in for update");
        ExprPtr update = parseExpr();
        BlockPtr body = parseBlockAfterHeader(forTok.indent, "for");

        auto stmt = std::make_unique<ForCStmt>();
        stmt->line = forTok.line;
        stmt->col = forTok.col;
        stmt->var = nameTok.lexeme;
        stmt->init = std::move(init);
        stmt->cond = std::move(cond);
        stmt->updateVar = updateName.lexeme;
        stmt->update = std::move(update);
        stmt->body = std::move(body);
        return stmt;
    }

    if (match(TokenKind::KwIn)) {
        ExprPtr first = parseExpr();
        ExprPtr rangeEnd;
        if (match(TokenKind::DotDot)) {
            rangeEnd = parseExpr();
        }
        BlockPtr body = parseBlockAfterHeader(forTok.indent, "for");
        auto stmt = std::make_unique<ForInStmt>();
        stmt->line = forTok.line;
        stmt->col = forTok.col;
        stmt->var = nameTok.lexeme;
        stmt->collection = std::move(first);
        stmt->rangeEnd = std::move(rangeEnd);
        stmt->body = std::move(body);
        return stmt;
    }

    if (match(TokenKind::KwOf)) {
        ExprPtr collection = parseExpr();
        BlockPtr body = parseBlockAfterHeader(forTok.indent, "for");
        auto stmt = std::make_unique<ForOfStmt>();
        stmt->line = forTok.line;
        stmt->col = forTok.col;
        stmt->var = nameTok.lexeme;
        stmt->collection = std::move(collection);
        stmt->body = std::move(body);
        stmt->viaForeach = false;
        return stmt;
    }

    error(peek(), "expected '=', 'in', or 'of' after variable name in for");
}

StmtPtr Parser::parseForeach() {
    const Token tok = advance();
    const Token nameTok = expect(TokenKind::Ident, "variable name after foreach");
    expect(TokenKind::KwIn, "'in' after foreach variable");
    ExprPtr collection = parseExpr();
    BlockPtr body = parseBlockAfterHeader(tok.indent, "foreach");
    auto stmt = std::make_unique<ForOfStmt>();
    stmt->line = tok.line;
    stmt->col = tok.col;
    stmt->var = nameTok.lexeme;
    stmt->collection = std::move(collection);
    stmt->body = std::move(body);
    stmt->viaForeach = true;
    return stmt;
}

StmtPtr Parser::parseFunction() {
    const Token funcTok = advance();
    auto isTypeKeyword = [](TokenKind k) {
        return k == TokenKind::KwInt || k == TokenKind::KwFloat || k == TokenKind::KwBool ||
               k == TokenKind::KwArray || k == TokenKind::KwMap || k == TokenKind::KwFunc ||
               k == TokenKind::KwFixed || k == TokenKind::KwUnsigned ||
               k == TokenKind::KwPtr || k == TokenKind::KwHandle || k == TokenKind::KwString;
    };
    if (isTypeKeyword(peek().kind)) {
        error(peek(), "function return types are not supported in this stage");
    }
    const Token nameTok = expect(TokenKind::Ident, "function name after function");
    expect(TokenKind::LParen, "'(' after function name");
    std::vector<Param> params;
    if (!check(TokenKind::RParen)) {
        while (true) {
            Param param;
            const Token start = peek();
            param.line = start.line;
            param.col = start.col;
            if (isTypeKeyword(start.kind)) {
                param.hasType = true;
                if (match(TokenKind::KwFixed)) {
                    param.fixed = true;
                    if (check(TokenKind::Ident)) {
                        error(peek(), "fixed without an explicit type is not supported in this stage (for example: fixed int x = 5)");
                    }
                }
                if (match(TokenKind::KwPtr)) {
                    param.type = DeclaredTypeKind::Ptr;
                    param.pointerDepth = 1;
                    while (match(TokenKind::KwPtr)) ++param.pointerDepth;
                } else if (match(TokenKind::KwInt)) {
                    param.type = DeclaredTypeKind::Int;
                } else if (match(TokenKind::KwUnsigned)) {
                    if (!match(TokenKind::KwInt)) {
                        error(peek(), "only int is allowed after unsigned (unsigned int)");
                    }
                    param.type = DeclaredTypeKind::UnsignedInt;
                } else if (match(TokenKind::KwFloat)) {
                    param.type = DeclaredTypeKind::Float;
                } else if (match(TokenKind::KwBool)) {
                    param.type = DeclaredTypeKind::Bool;
                } else if (match(TokenKind::KwArray)) {
                    param.type = DeclaredTypeKind::Array;
                } else if (match(TokenKind::KwMap)) {
                    param.type = DeclaredTypeKind::Map;
                } else if (match(TokenKind::KwFunc)) {
                    param.type = DeclaredTypeKind::Function;
                } else if (match(TokenKind::KwHandle)) {
                    param.type = DeclaredTypeKind::Handle;
                } else if (match(TokenKind::KwString)) {
                    param.type = DeclaredTypeKind::String;
                } else {
                    error(peek(), "invalid type in typed parameter; allowed types: int, unsigned int, float, bool, array, map, func, ptr, Handle, string");
                }
            }
            if (!check(TokenKind::Ident)) {
                if (param.hasType) {
                    error(peek(), "expected a parameter name after parameter type");
                }
                error(peek(), "function parameter name");
            }
            param.name = advance().lexeme;
            params.push_back(std::move(param));
            if (!match(TokenKind::Comma)) break;
        }
    }
    expect(TokenKind::RParen, "')' after function parameters");
    if (isTypeKeyword(peek().kind)) {
        error(peek(), "function return types are not supported in this stage");
    }
    BlockPtr body = parseBlockAfterHeader(funcTok.indent, "function");

    auto stmt = std::make_unique<FuncDeclStmt>();
    stmt->line = funcTok.line;
    stmt->col = funcTok.col;
    stmt->name = nameTok.lexeme;
    stmt->params = std::move(params);
    stmt->body = std::move(body);
    return stmt;
}

StmtPtr Parser::parseReturn() {
    const Token tok = advance();
    auto stmt = std::make_unique<ReturnStmt>();
    stmt->line = tok.line;
    stmt->col = tok.col;
    TokenKind k = peek().kind;
    if (k == TokenKind::Newline || k == TokenKind::Semicolon || k == TokenKind::RBrace ||
        k == TokenKind::Eof) {
        stmt->value = nullptr;
    } else {
        stmt->value = parseExpr();
    }
    return stmt;
}

StmtPtr Parser::parseShared() {
    const Token tok = advance();
    if (!check(TokenKind::Ident)) {
        error(peek(), "expected a variable name after shared (combining shared with typed declarations is not supported in this stage)");
    }
    const Token nameTok = advance();
    AssignKind kind;
    ExprPtr value;
    if (match(TokenKind::ColonEq)) {
        kind = AssignKind::SharedDeclare;
        value = parseExpr();
    } else if (match(TokenKind::Eq)) {
        kind = AssignKind::SharedAssign;
        value = parseExpr();
    } else if (check(TokenKind::Newline) || check(TokenKind::Semicolon) ||
               check(TokenKind::RBrace) || check(TokenKind::Eof)) {
        kind = AssignKind::SharedUninitialized;
    } else {
        error(peek(), "expected '=', ':=', or end of statement after variable name in shared");
    }
    auto target = std::make_unique<VarExpr>();
    target->line = nameTok.line;
    target->col = nameTok.col;
    target->name = nameTok.lexeme;
    auto stmt = std::make_unique<AssignStmt>();
    stmt->line = tok.line;
    stmt->col = tok.col;
    stmt->target = std::move(target);
    stmt->kind = kind;
    stmt->value = std::move(value);
    return stmt;
}

StmtPtr Parser::parseTypedDecl() {
    const Token start = peek();
    bool fixed = false;
    if (match(TokenKind::KwFixed)) {
        fixed = true;
        if (check(TokenKind::Ident)) {
            error(peek(), "fixed without an explicit type is not supported in this stage (for example: fixed int x = 5)");
        }
    }

    DeclaredTypeKind type = DeclaredTypeKind::Int;
    int pointerDepth = 0;
    if (match(TokenKind::KwPtr)) {
        type = DeclaredTypeKind::Ptr;
        pointerDepth = 1;
        while (match(TokenKind::KwPtr)) ++pointerDepth;
    } else if (match(TokenKind::KwInt)) {
        type = DeclaredTypeKind::Int;
    } else if (match(TokenKind::KwUnsigned)) {
        if (!match(TokenKind::KwInt)) {
            error(peek(), "only int is allowed after unsigned (unsigned int)");
        }
        type = DeclaredTypeKind::UnsignedInt;
    } else if (match(TokenKind::KwFloat)) {
        type = DeclaredTypeKind::Float;
    } else if (match(TokenKind::KwBool)) {
        type = DeclaredTypeKind::Bool;
    } else if (match(TokenKind::KwArray)) {
        type = DeclaredTypeKind::Array;
    } else if (match(TokenKind::KwMap)) {
        type = DeclaredTypeKind::Map;
    } else if (match(TokenKind::KwFunc)) {
        type = DeclaredTypeKind::Function;
    } else if (match(TokenKind::KwHandle)) {
        type = DeclaredTypeKind::Handle;
    } else if (match(TokenKind::KwString)) {
        type = DeclaredTypeKind::String;
    } else {
        error(peek(), "invalid type in typed declaration; allowed types: int, unsigned int, float, bool, array, map, func, ptr, Handle, string");
    }

    if (!check(TokenKind::Ident)) {
        error(peek(), "expected a variable name in typed declaration");
    }
    const Token nameTok = advance();
    if (check(TokenKind::ColonEq)) {
        error(peek(), "use '=' in typed declarations, not ':='");
    }
    if (!match(TokenKind::Eq)) {
        error(peek(), "typed declarations must have an initializer: <type> <name> = <expr>");
    }
    ExprPtr init = parseExpr();

    auto stmt = std::make_unique<TypedDeclStmt>();
    stmt->line = start.line;
    stmt->col = start.col;
    stmt->fixed = fixed;
    stmt->type = type;
    stmt->pointerDepth = pointerDepth;
    stmt->name = nameTok.lexeme;
    stmt->init = std::move(init);
    return stmt;
}

StmtPtr Parser::parseIdentStmt() {
    const Token id = advance();
    if (check(TokenKind::Eq) || check(TokenKind::ColonEq) || check(TokenKind::PlusEq)) {
        AssignKind kind = AssignKind::Assign;
        if (check(TokenKind::ColonEq)) kind = AssignKind::Declare;
        else if (check(TokenKind::PlusEq)) kind = AssignKind::AddAssign;
        advance();
        ExprPtr value = parseExpr();
        auto target = std::make_unique<VarExpr>();
        target->line = id.line;
        target->col = id.col;
        target->name = id.lexeme;
        auto stmt = std::make_unique<AssignStmt>();
        stmt->line = id.line;
        stmt->col = id.col;
        stmt->target = std::move(target);
        stmt->kind = kind;
        stmt->value = std::move(value);
        return stmt;
    }
    if (check(TokenKind::LParen) || check(TokenKind::LBracket) || check(TokenKind::Dot)) {
        ExprPtr expr;
        if (check(TokenKind::LParen)) {
            expr = parseCallAfterIdent(id);
        } else {
            auto var = std::make_unique<VarExpr>();
            var->line = id.line;
            var->col = id.col;
            var->name = id.lexeme;
            expr = std::move(var);
        }
        expr = parsePostfixTail(std::move(expr));
        if (check(TokenKind::Eq) || check(TokenKind::PlusEq) || check(TokenKind::ColonEq)) {
            if (check(TokenKind::ColonEq)) {
                error(peek(), "invalid index declaration; use '=' to assign a map entry or array element");
            }
            AssignKind kind = check(TokenKind::PlusEq) ? AssignKind::AddAssign : AssignKind::Assign;
            advance();
            ExprPtr value = parseExpr();
            auto stmt = std::make_unique<AssignStmt>();
            stmt->line = id.line;
            stmt->col = id.col;
            stmt->target = std::move(expr);
            stmt->kind = kind;
            stmt->value = std::move(value);
            return stmt;
        }
        if (!dynamic_cast<CallExpr*>(expr.get())) {
            error(id, "only function calls can be used as statements");
        }
        auto stmt = std::make_unique<ExprStmt>();
        stmt->line = id.line;
        stmt->col = id.col;
        stmt->expr = std::move(expr);
        return stmt;
    }
    error(peek(), "invalid statement: expected '=', ':=', '+=', or '(' after variable name '" +
                      id.lexeme + "'");
}

StmtPtr Parser::parseLabel() {
    const Token tok = advance();
    const Token nameTok = expect(TokenKind::Ident, "label name after label");
    expect(TokenKind::Colon, "':' after label name");
    auto stmt = std::make_unique<LabelStmt>();
    stmt->line = tok.line;
    stmt->col = tok.col;
    stmt->name = nameTok.lexeme;
    return stmt;
}

StmtPtr Parser::parseGoto() {
    const Token tok = advance();
    const Token nameTok = expect(TokenKind::Ident, "label name after goto");
    auto stmt = std::make_unique<GotoStmt>();
    stmt->line = tok.line;
    stmt->col = tok.col;
    stmt->name = nameTok.lexeme;
    return stmt;
}

StmtPtr Parser::parseStartPoint() {
    const Token tok = advance();
    expect(TokenKind::Eq, "'=' after startPoint");
    const Token nameTok = expect(TokenKind::Ident, "function name after startPoint =");
    auto stmt = std::make_unique<StartPointDecl>();
    stmt->line = tok.line;
    stmt->col = tok.col;
    stmt->name = nameTok.lexeme;
    return stmt;
}

StmtPtr Parser::parseAccessibleMemory() {
    const Token tok = advance();
    expect(TokenKind::Eq, "'=' after accessibleMemory");
    auto stmt = std::make_unique<AccessibleMemoryDecl>();
    stmt->line = tok.line;
    stmt->col = tok.col;
    if (match(TokenKind::KwTrue)) {
        stmt->value = true;
    } else if (match(TokenKind::KwFalse)) {
        stmt->value = false;
    } else {
        error(peek(), "expected 'true' or 'false' after accessibleMemory =");
    }
    return stmt;
}

StmtPtr Parser::parseSysAccess() {
    const Token tok = advance();
    expect(TokenKind::Eq, "'=' after sysAccess");
    auto stmt = std::make_unique<SysAccessDecl>();
    stmt->line = tok.line;
    stmt->col = tok.col;
    if (match(TokenKind::KwTrue)) {
        stmt->value = true;
    } else if (match(TokenKind::KwFalse)) {
        stmt->value = false;
    } else {
        error(peek(), "expected 'true' or 'false' after sysAccess =");
    }
    return stmt;
}

StmtPtr Parser::parseImport() {
    const Token tok = advance();
    auto stmt = std::make_unique<ImportStmt>();
    stmt->line = tok.line;
    stmt->col = tok.col;
    if (check(TokenKind::StringLit)) {
        stmt->isPath = true;
        stmt->target = advance().lexeme;
    } else if (check(TokenKind::Ident)) {
        stmt->isPath = false;
        stmt->target = advance().lexeme;
    } else {
        error(peek(), "expected a built-in module name or a string path after import");
    }
    if (match(TokenKind::KwAs)) {
        if (!check(TokenKind::Ident)) {
            error(peek(), "expected a namespace name after 'as'");
        }
        stmt->alias = advance().lexeme;
    }
    return stmt;
}

StmtPtr Parser::parseAutofree() {
    const Token tok = advance();
    if (!check(TokenKind::Ident)) {
        error(peek(), "expected a variable name after autofree");
    }
    const Token nameTok = advance();
    if (check(TokenKind::ColonEq)) {
        error(peek(), "use '=' in autofree declarations, not ':='");
    }
    if (!match(TokenKind::Eq)) {
        error(peek(), "autofree declarations must have an alloc initializer: autofree <name> = alloc(<size>)");
    }
    ExprPtr init = parseExpr();
    auto stmt = std::make_unique<AutofreeDeclStmt>();
    stmt->line = tok.line;
    stmt->col = tok.col;
    stmt->name = nameTok.lexeme;
    stmt->init = std::move(init);
    return stmt;
}

StmtPtr Parser::parseDerefAssign() {
    ExprPtr target = parseUnary();
    if (check(TokenKind::ColonEq)) {
        error(peek(), "use '=' when assigning through a dereferenced pointer, not ':='");
    }
    AssignKind kind = AssignKind::Assign;
    if (check(TokenKind::PlusEq)) {
        kind = AssignKind::AddAssign;
        advance();
    } else {
        expect(TokenKind::Eq, "'=' after dereferenced pointer target");
    }
    ExprPtr value = parseExpr();
    auto stmt = std::make_unique<AssignStmt>();
    stmt->line = target->line;
    stmt->col = target->col;
    stmt->kind = kind;
    stmt->target = std::move(target);
    stmt->value = std::move(value);
    return stmt;
}

BlockPtr Parser::parseBlockAfterHeader(int headerIndent, const std::string& what) {
    if (check(TokenKind::LBrace)) return parseBraceBlock();
    if (check(TokenKind::Colon)) return parseColonBlock(headerIndent);
    error(peek(), "expected '{' or ':' to start a block after " + what + ", but got " +
                      describeToken(peek()));
}

BlockPtr Parser::parseBraceBlock() {
    const Token open = advance();
    auto block = std::make_unique<Block>();
    block->line = open.line;
    block->col = open.col;
    block->style = BlockStyle::Brace;

    skipNewlines();
    while (true) {
        const Token& t = peek();
        if (t.kind == TokenKind::RBrace) {
            advance();
            break;
        }
        if (t.kind == TokenKind::Eof) error(t, "unclosed '{' block");
        if (t.kind == TokenKind::Colon) mixingError(t);

        block->statements.push_back(parseStmt());

        if (check(TokenKind::Newline)) {
            skipNewlines();
        } else if (match(TokenKind::Semicolon)) {
            skipNewlines();
        } else if (check(TokenKind::RBrace)) {
        } else if (check(TokenKind::Eof)) {
            error(peek(), "unclosed '{' block");
        } else if (check(TokenKind::Colon)) {
            mixingError(peek());
        } else {
            error(peek(), "expected end of statement (newline, ';', or '}'), but got " +
                              describeToken(peek()));
        }
    }
    return block;
}

BlockPtr Parser::parseColonBlock(int headerIndent) {
    const Token colon = advance();
    if (check(TokenKind::LBrace)) mixingError(peek());
    if (check(TokenKind::Eof)) error(colon, "':' block is empty or unclosed");
    if (!check(TokenKind::Newline)) {
        error(peek(), "expected a newline and an indented body after ':' (a statement cannot start on the same line)");
    }
    skipNewlines();

    const Token& first = peek();
    if (first.kind == TokenKind::Eof) error(first, "':' block is empty");
    if (first.kind == TokenKind::LBrace) {
        if (first.indent > headerIndent) mixingError(first);
        error(first, "':' block must be indented (indentation must be greater than the header line)");
    }
    if (first.indent <= headerIndent) {
        error(first, "':' block must be indented (indentation must be greater than the header line)");
    }
    if (first.kind == TokenKind::RBrace) mixingError(first);

    int bodyIndent = first.indent;
    auto block = std::make_unique<Block>();
    block->line = colon.line;
    block->col = colon.col;
    block->style = BlockStyle::Indent;
    size_t lastStmtEnd = pos_;

    while (true) {
        const Token& t = peek();
        if (t.kind == TokenKind::Eof) {
            pos_ = lastStmtEnd;
            break;
        }
        if (t.kind == TokenKind::RBrace && t.indent > headerIndent) mixingError(t);
        if (t.indent < bodyIndent) {
            if (t.indent > headerIndent) {
                error(t, "invalid indentation: does not align with any indentation level");
            }
            pos_ = lastStmtEnd;
            break;
        }
        if (t.indent > bodyIndent) {
            error(t, "unexpected indentation in ':' block; not aligned with the first statement of the block");
        }
        if (t.kind == TokenKind::LBrace) mixingError(t);
        if (t.kind == TokenKind::RBrace) mixingError(t);
        if (t.kind == TokenKind::Colon) mixingError(t);

        block->statements.push_back(parseStmt());
        lastStmtEnd = pos_;

        if (check(TokenKind::Newline)) {
            skipNewlines();
        } else if (match(TokenKind::Semicolon)) {
            if (check(TokenKind::Newline)) skipNewlines();
        } else if (check(TokenKind::Eof)) {
            pos_ = lastStmtEnd;
            break;
        } else if (check(TokenKind::RBrace) || check(TokenKind::Colon)) {
            mixingError(peek());
        } else {
            error(peek(), "expected end of statement (newline or ';'), but got " +
                              describeToken(peek()));
        }
    }
    return block;
}

ExprPtr Parser::parseExpr() { return parseOr(); }

ExprPtr Parser::makeBinary(BinaryOp op, ExprPtr left, ExprPtr right, const Token& opTok) {
    auto e = std::make_unique<BinaryExpr>(op);
    e->line = opTok.line;
    e->col = opTok.col;
    e->left = std::move(left);
    e->right = std::move(right);
    return e;
}

ExprPtr Parser::parseOr() {
    ExprPtr left = parseAnd();
    while (check(TokenKind::KwOr)) {
        const Token op = advance();
        ExprPtr right = parseAnd();
        left = makeBinary(BinaryOp::Or, std::move(left), std::move(right), op);
    }
    return left;
}

ExprPtr Parser::parseAnd() {
    ExprPtr left = parseNot();
    while (check(TokenKind::KwAnd)) {
        const Token op = advance();
        ExprPtr right = parseNot();
        left = makeBinary(BinaryOp::And, std::move(left), std::move(right), op);
    }
    return left;
}

ExprPtr Parser::parseNot() {
    if (check(TokenKind::KwNot)) {
        const Token op = advance();
        auto e = std::make_unique<UnaryExpr>();
        e->line = op.line;
        e->col = op.col;
        e->op = UnaryOp::Not;
        e->operand = parseNot();
        return e;
    }
    return parseComparison();
}

ExprPtr Parser::parseComparison() {
    ExprPtr left = parseAdditive();
    while (true) {
        BinaryOp op;
        switch (peek().kind) {
            case TokenKind::EqEq: op = BinaryOp::Eq; break;
            case TokenKind::NotEq: op = BinaryOp::Ne; break;
            case TokenKind::Lt: op = BinaryOp::Lt; break;
            case TokenKind::Gt: op = BinaryOp::Gt; break;
            case TokenKind::Le: op = BinaryOp::Le; break;
            case TokenKind::Ge: op = BinaryOp::Ge; break;
            default: return left;
        }
        const Token opTok = advance();
        ExprPtr right = parseAdditive();
        left = makeBinary(op, std::move(left), std::move(right), opTok);
    }
}

ExprPtr Parser::parseAdditive() {
    ExprPtr left = parseMultiplicative();
    while (check(TokenKind::Plus) || check(TokenKind::Minus)) {
        const Token opTok = advance();
        BinaryOp op = (opTok.kind == TokenKind::Plus) ? BinaryOp::Add : BinaryOp::Sub;
        ExprPtr right = parseMultiplicative();
        left = makeBinary(op, std::move(left), std::move(right), opTok);
    }
    return left;
}

ExprPtr Parser::parseMultiplicative() {
    ExprPtr left = parseUnary();
    while (check(TokenKind::Star) || check(TokenKind::Slash) || check(TokenKind::Percent)) {
        const Token opTok = advance();
        BinaryOp op = BinaryOp::Mul;
        if (opTok.kind == TokenKind::Slash) op = BinaryOp::Div;
        if (opTok.kind == TokenKind::Percent) op = BinaryOp::Mod;
        ExprPtr right = parseUnary();
        left = makeBinary(op, std::move(left), std::move(right), opTok);
    }
    return left;
}

ExprPtr Parser::parseUnary() {
    if (check(TokenKind::Minus)) {
        const Token op = advance();
        auto e = std::make_unique<UnaryExpr>();
        e->line = op.line;
        e->col = op.col;
        e->op = UnaryOp::Neg;
        e->operand = parseUnary();
        return e;
    }
    if (check(TokenKind::Star)) {
        const Token op = advance();
        auto e = std::make_unique<DerefExpr>();
        e->line = op.line;
        e->col = op.col;
        e->operand = parseUnary();
        return e;
    }
    if (check(TokenKind::Amp)) {
        const Token op = advance();
        auto e = std::make_unique<AddressOfExpr>();
        e->line = op.line;
        e->col = op.col;
        e->operand = parseUnary();
        return e;
    }
    return parsePostfix();
}

ExprPtr Parser::parsePostfix() {
    ExprPtr expr = parsePrimary();
    return parsePostfixTail(std::move(expr));
}

ExprPtr Parser::parsePostfixTail(ExprPtr expr) {
    while (true) {
        if (check(TokenKind::LBracket)) {
            const Token br = advance();
            ExprPtr index = parseExpr();
            expect(TokenKind::RBracket, "']' to close array index");
            auto ix = std::make_unique<IndexExpr>();
            ix->line = br.line;
            ix->col = br.col;
            ix->target = std::move(expr);
            ix->index = std::move(index);
            expr = std::move(ix);
            continue;
        }
        if (check(TokenKind::Dot)) {
            const Token dot = advance();
            if (!check(TokenKind::Ident)) {
                error(peek(), "expected a member name after '.'");
            }
            const Token name = advance();
            auto member = std::make_unique<MemberExpr>();
            member->line = dot.line;
            member->col = dot.col;
            member->object = std::move(expr);
            member->name = name.lexeme;
            expr = std::move(member);
            continue;
        }
        if (check(TokenKind::LParen)) {
            const Token lp = advance();
            auto call = std::make_unique<CallExpr>();
            call->line = expr->line;
            call->col = expr->col;
            call->calleeExpr = std::move(expr);
            if (!check(TokenKind::RParen)) {
                while (true) {
                    call->args.push_back(parseExpr());
                    if (match(TokenKind::Comma)) continue;
                    break;
                }
            }
            expect(TokenKind::RParen, "')' to close function arguments");
            (void)lp;
            expr = std::move(call);
            continue;
        }
        break;
    }
    return expr;
}

ExprPtr Parser::parseCallAfterIdent(const Token& id) {
    expect(TokenKind::LParen, "'('");
    auto call = std::make_unique<CallExpr>();
    call->line = id.line;
    call->col = id.col;
    call->callee = id.lexeme;
    if (!check(TokenKind::RParen)) {
        while (true) {
            call->args.push_back(parseExpr());
            if (match(TokenKind::Comma)) continue;
            break;
        }
    }
    expect(TokenKind::RParen, "')' to close function arguments");
    return call;
}

ExprPtr Parser::parsePrimary() {
    const Token t = peek();
    switch (t.kind) {
        case TokenKind::IntLit: {
            advance();
            long long value = 0;
            const char* begin = t.lexeme.data();
            const char* end = begin + t.lexeme.size();
            auto res = std::from_chars(begin, end, value);
            if (res.ec != std::errc() || res.ptr != end) {
                error(t, "integer '" + t.lexeme + "' is outside the int64 range");
            }
            auto e = std::make_unique<IntLitExpr>();
            e->line = t.line;
            e->col = t.col;
            e->value = value;
            return e;
        }
        case TokenKind::FloatLit: {
            advance();
            errno = 0;
            char* endPtr = nullptr;
            double value = std::strtod(t.lexeme.c_str(), &endPtr);
            if (endPtr != t.lexeme.c_str() + t.lexeme.size() || errno == ERANGE) {
                error(t, "float literal '" + t.lexeme + "' is invalid or out of range");
            }
            auto e = std::make_unique<FloatLitExpr>();
            e->line = t.line;
            e->col = t.col;
            e->value = value;
            return e;
        }
        case TokenKind::StringLit: {
            advance();
            auto e = std::make_unique<StringLitExpr>();
            e->line = t.line;
            e->col = t.col;
            e->value = t.lexeme;
            return e;
        }
        case TokenKind::KwTrue:
        case TokenKind::KwFalse: {
            advance();
            auto e = std::make_unique<BoolLitExpr>();
            e->line = t.line;
            e->col = t.col;
            e->value = (t.kind == TokenKind::KwTrue);
            return e;
        }
        case TokenKind::Ident: {
            advance();
            if (check(TokenKind::LParen)) {
                return parseCallAfterIdent(t);
            }
            auto e = std::make_unique<VarExpr>();
            e->line = t.line;
            e->col = t.col;
            e->name = t.lexeme;
            return e;
        }
        case TokenKind::LParen: {
            advance();
            ExprPtr inner = parseExpr();
            expect(TokenKind::RParen, "')' to close parenthesized expression");
            return inner;
        }
        case TokenKind::LBracket: {
            advance();
            auto arr = std::make_unique<ArrayLitExpr>();
            arr->line = t.line;
            arr->col = t.col;
            if (!check(TokenKind::RBracket)) {
                while (true) {
                    arr->elements.push_back(parseExpr());
                    if (match(TokenKind::Comma)) {
                        if (check(TokenKind::RBracket)) {
                            error(peek(), "trailing comma in array literal is not allowed");
                        }
                        continue;
                    }
                    break;
                }
            }
            expect(TokenKind::RBracket, "']' to close array literal");
            return arr;
        }
        default:
            error(t, "expected an expression, but got " + describeToken(t));
    }
}

}
