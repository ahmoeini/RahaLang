#include "lexer.hpp"

#include "diagnostic.hpp"

#include <cctype>

namespace raha {

const char* tokenKindName(TokenKind kind) {
    switch (kind) {
        case TokenKind::IntLit: return "INT";
        case TokenKind::FloatLit: return "FLOAT";
        case TokenKind::StringLit: return "STRING";
        case TokenKind::Ident: return "IDENT";
        case TokenKind::KwIf: return "if";
        case TokenKind::KwElse: return "else";
        case TokenKind::KwWhile: return "while";
        case TokenKind::KwFor: return "for";
        case TokenKind::KwIn: return "in";
        case TokenKind::KwOf: return "of";
        case TokenKind::KwForeach: return "foreach";
        case TokenKind::KwFunction: return "function";
        case TokenKind::KwReturn: return "return";
        case TokenKind::KwAnd: return "and";
        case TokenKind::KwOr: return "or";
        case TokenKind::KwNot: return "not";
        case TokenKind::KwShared: return "shared";
        case TokenKind::KwFixed: return "fixed";
        case TokenKind::KwInt: return "int";
        case TokenKind::KwUnsigned: return "unsigned";
        case TokenKind::KwFloat: return "float";
        case TokenKind::KwBool: return "bool";
        case TokenKind::KwArray: return "array";
        case TokenKind::KwTrue: return "true";
        case TokenKind::KwFalse: return "false";
        case TokenKind::KwGoto: return "goto";
        case TokenKind::KwLabel: return "label";
        case TokenKind::KwPtr: return "ptr";
        case TokenKind::KwStartPoint: return "startPoint";
        case TokenKind::KwHandle: return "Handle";
        case TokenKind::KwAccessibleMemory: return "accessibleMemory";
        case TokenKind::KwAutofree: return "autofree";
        case TokenKind::KwString: return "string";
        case TokenKind::KwSysAccess: return "sysAccess";
        case TokenKind::KwImport: return "import";
        case TokenKind::KwMap: return "map";
        case TokenKind::KwFunc: return "func";
        case TokenKind::KwAs: return "as";
        case TokenKind::Plus: return "+";
        case TokenKind::PlusEq: return "+=";
        case TokenKind::Minus: return "-";
        case TokenKind::Star: return "*";
        case TokenKind::Slash: return "/";
        case TokenKind::Percent: return "%";
        case TokenKind::Amp: return "&";
        case TokenKind::Eq: return "=";
        case TokenKind::EqEq: return "==";
        case TokenKind::NotEq: return "!=";
        case TokenKind::Lt: return "<";
        case TokenKind::Gt: return ">";
        case TokenKind::Le: return "<=";
        case TokenKind::Ge: return ">=";
        case TokenKind::ColonEq: return ":=";
        case TokenKind::Colon: return ":";
        case TokenKind::Semicolon: return ";";
        case TokenKind::Comma: return ",";
        case TokenKind::DotDot: return "..";
        case TokenKind::Dot: return ".";
        case TokenKind::LParen: return "(";
        case TokenKind::RParen: return ")";
        case TokenKind::LBracket: return "[";
        case TokenKind::RBracket: return "]";
        case TokenKind::LBrace: return "{";
        case TokenKind::RBrace: return "}";
        case TokenKind::Newline: return "NEWLINE";
        case TokenKind::Eof: return "EOF";
    }
    return "?";
}

std::string describeToken(const Token& token) {
    if (token.kind == TokenKind::Eof) return "end of file";
    if (token.kind == TokenKind::Newline) return "newline";
    return std::string("'") + token.lexeme + "'";
}

namespace {

bool isDigit(char c) { return c >= '0' && c <= '9'; }
bool isIdentStart(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
bool isIdentPart(char c) { return isIdentStart(c) || isDigit(c); }

bool isContinuationOp(TokenKind kind) {
    switch (kind) {
        case TokenKind::Plus:
        case TokenKind::PlusEq:
        case TokenKind::Minus:
        case TokenKind::Star:
        case TokenKind::Slash:
        case TokenKind::Percent:
        case TokenKind::EqEq:
        case TokenKind::NotEq:
        case TokenKind::Lt:
        case TokenKind::Gt:
        case TokenKind::Le:
        case TokenKind::Ge:
        case TokenKind::KwAnd:
        case TokenKind::KwOr:
            return true;
        default:
            return false;
    }
}

bool lookupWord(const std::string& word, TokenKind& kind, std::string& err) {
    if (word == "if") { kind = TokenKind::KwIf; return true; }
    if (word == "else") { kind = TokenKind::KwElse; return true; }
    if (word == "while") { kind = TokenKind::KwWhile; return true; }
    if (word == "for") { kind = TokenKind::KwFor; return true; }
    if (word == "in") { kind = TokenKind::KwIn; return true; }
    if (word == "of") { kind = TokenKind::KwOf; return true; }
    if (word == "foreach") { kind = TokenKind::KwForeach; return true; }
    if (word == "function") { kind = TokenKind::KwFunction; return true; }
    if (word == "return") { kind = TokenKind::KwReturn; return true; }
    if (word == "and") { kind = TokenKind::KwAnd; return true; }
    if (word == "or") { kind = TokenKind::KwOr; return true; }
    if (word == "not") { kind = TokenKind::KwNot; return true; }
    if (word == "shared") { kind = TokenKind::KwShared; return true; }
    if (word == "fixed") { kind = TokenKind::KwFixed; return true; }
    if (word == "int") { kind = TokenKind::KwInt; return true; }
    if (word == "unsigned") { kind = TokenKind::KwUnsigned; return true; }
    if (word == "float") { kind = TokenKind::KwFloat; return true; }
    if (word == "bool") { kind = TokenKind::KwBool; return true; }
    if (word == "array") { kind = TokenKind::KwArray; return true; }
    if (word == "true") { kind = TokenKind::KwTrue; return true; }
    if (word == "false") { kind = TokenKind::KwFalse; return true; }
    if (word == "goto") { kind = TokenKind::KwGoto; return true; }
    if (word == "label") { kind = TokenKind::KwLabel; return true; }
    if (word == "ptr") { kind = TokenKind::KwPtr; return true; }
    if (word == "startPoint") { kind = TokenKind::KwStartPoint; return true; }
    if (word == "Handle") { kind = TokenKind::KwHandle; return true; }
    if (word == "accessibleMemory") { kind = TokenKind::KwAccessibleMemory; return true; }
    if (word == "autofree") { kind = TokenKind::KwAutofree; return true; }
    if (word == "string") { kind = TokenKind::KwString; return true; }
    if (word == "sysAccess") { kind = TokenKind::KwSysAccess; return true; }
    if (word == "import") { kind = TokenKind::KwImport; return true; }
    if (word == "map") { kind = TokenKind::KwMap; return true; }
    if (word == "func") { kind = TokenKind::KwFunc; return true; }
    if (word == "as") { kind = TokenKind::KwAs; return true; }

    if (word == "struct") { err = "struct is not supported in this stage"; return true; }
    if (word == "enum") {
        err = "enum is not supported in this version (planned for a later version)";
        return true;
    }
    if (word == "char") {
        err = "char type is not supported in this version (planned for a later version)";
        return true;
    }
    if (word == "startFrom") {
        err = "startFrom is not supported in this stage (use startPoint)";
        return true;
    }
    if (word == "new" || word == "delete" || word == "malloc" || word == "calloc" ||
        word == "realloc") {
        err = "dynamic memory allocation ('" + word + "') is not supported in this stage";
        return true;
    }
    if (word == "const" || word == "static" || word == "extern" || word == "register" ||
        word == "volatile" || word == "signed" || word == "long" || word == "short" ||
        word == "double" || word == "void" || word == "auto") {
        err = "modifier/type '" + word + "' is not supported in this stage";
        return true;
    }
    if (word == "class" || word == "virtual" || word == "public" || word == "private" ||
        word == "protected" || word == "typedef" || word == "namespace" || word == "template" ||
        word == "override" || word == "union") {
        err = "high-level feature '" + word + "' is not supported in this stage";
        return true;
    }
    if (word == "switch" || word == "case" || word == "default" || word == "do" ||
        word == "break" || word == "continue" || word == "try" || word == "catch" ||
        word == "throw" || word == "sizeof" || word == "finally") {
        err = "statement/operator '" + word + "' is not supported in this stage";
        return true;
    }
    return false;
}

}

Lexer::Lexer(std::string source) : src_(std::move(source)) {
    if (src_.size() >= 3 && static_cast<unsigned char>(src_[0]) == 0xEF &&
        static_cast<unsigned char>(src_[1]) == 0xBB &&
        static_cast<unsigned char>(src_[2]) == 0xBF) {
        src_.erase(0, 3);
    }
}

char Lexer::cur() const {
    if (pos_ >= src_.size()) return '\0';
    return src_[pos_];
}

char Lexer::peek(size_t offset) const {
    if (pos_ + offset >= src_.size()) return '\0';
    return src_[pos_ + offset];
}

bool Lexer::atEnd() const { return pos_ >= src_.size(); }

void Lexer::advanceRaw() {
    if (atEnd()) return;
    char c = src_[pos_++];
    if (c == '\t') {
        col_ = ((col_ - 1) / 4 + 1) * 4 + 1;
    } else {
        ++col_;
    }
}

void Lexer::fail(int line, int col, const std::string& message) const {
    throw RahaError(ErrorPhase::Syntax, line, col, message);
}

void Lexer::makeToken(std::vector<Token>& out, TokenKind kind, const std::string& lexeme,
                      int startLine, int startCol) {
    bool startsLine = false;
    if (kind != TokenKind::Newline && kind != TokenKind::Eof) {
        if (!lineHasToken_) {
            currentLineIndent_ = startCol;
            lineHasToken_ = true;
            startsLine = true;
        }
    }
    (void)startsLine;
    Token t;
    t.kind = kind;
    t.lexeme = lexeme;
    t.line = startLine;
    t.col = startCol;
    t.indent = currentLineIndent_;
    out.push_back(std::move(t));
}

void Lexer::handleNewline(std::vector<Token>& out, int bracketDepth) {
    bool continuation = !out.empty() && isContinuationOp(out.back().kind);
    int oldLine = line_;
    int oldCol = col_;
    if (cur() == '\n') ++pos_;
    ++line_;
    col_ = 1;
    lineHasToken_ = false;
    currentLineIndent_ = 1;
    if (bracketDepth == 0 && !continuation) {
        Token t;
        t.kind = TokenKind::Newline;
        t.lexeme = "\n";
        t.line = oldLine;
        t.col = oldCol;
        t.indent = oldCol;
        out.push_back(std::move(t));
    }
}

void Lexer::skipLineComment() {
    while (!atEnd() && cur() != '\n') {
        if (cur() == '\r') {
            ++pos_;
            continue;
        }
        advanceRaw();
    }
}

void Lexer::skipBlockComment(std::vector<Token>& out, int bracketDepth, int startLine,
                             int startCol) {
    while (!atEnd()) {
        if (cur() == '*' && peek(1) == '/') {
            advanceRaw();
            advanceRaw();
            return;
        }
        if (cur() == '\n') {
            handleNewline(out, bracketDepth);
            continue;
        }
        if (cur() == '\r') {
            ++pos_;
            continue;
        }
        advanceRaw();
    }
    fail(startLine, startCol, "unclosed block comment");
}

std::vector<Token> Lexer::tokenize() {
    std::vector<Token> out;
    int bracketDepth = 0;

    auto pushSimple = [&](TokenKind kind, size_t len, int sl, int sc) {
        std::string lex = src_.substr(pos_, len);
        for (size_t i = 0; i < len; ++i) advanceRaw();
        makeToken(out, kind, lex, sl, sc);
        if (kind == TokenKind::LParen || kind == TokenKind::LBracket) ++bracketDepth;
        if ((kind == TokenKind::RParen || kind == TokenKind::RBracket) && bracketDepth > 0) {
            --bracketDepth;
        }
    };

    while (!atEnd()) {
        char c = cur();

        if (c == ' ' || c == '\t') {
            advanceRaw();
            continue;
        }
        if (c == '\r') {
            ++pos_;
            continue;
        }
        if (c == '\n') {
            handleNewline(out, bracketDepth);
            continue;
        }

        if (c == '/' && peek(1) == '/') {
            advanceRaw();
            advanceRaw();
            skipLineComment();
            continue;
        }
        if (c == '/' && peek(1) == '*') {
            int sl = line_, sc = col_;
            advanceRaw();
            advanceRaw();
            skipBlockComment(out, bracketDepth, sl, sc);
            continue;
        }

        int sl = line_;
        int sc = col_;

        if (isDigit(c) || (c == '.' && isDigit(peek(1)))) {
            size_t start = pos_;
            bool isFloat = false;
            if (c == '.') {
                isFloat = true;
                advanceRaw();
                while (isDigit(cur())) advanceRaw();
            } else {
                while (isDigit(cur())) advanceRaw();
                if (cur() == '.' && peek(1) != '.') {
                    if (isDigit(peek(1))) {
                        isFloat = true;
                        advanceRaw();
                        while (isDigit(cur())) advanceRaw();
                    }
                }
            }
            std::string lex = src_.substr(start, pos_ - start);
            makeToken(out, isFloat ? TokenKind::FloatLit : TokenKind::IntLit, lex, sl, sc);
            continue;
        }

        if (isIdentStart(c)) {
            size_t start = pos_;
            while (isIdentPart(cur())) advanceRaw();
            std::string word = src_.substr(start, pos_ - start);
            TokenKind kind;
            std::string err;
            if (lookupWord(word, kind, err)) {
                if (!err.empty()) fail(sl, sc, err);
                makeToken(out, kind, word, sl, sc);
            } else {
                makeToken(out, TokenKind::Ident, word, sl, sc);
            }
            continue;
        }

        if (c == ':' && peek(1) == '=') { pushSimple(TokenKind::ColonEq, 2, sl, sc); continue; }
        if (c == '=' && peek(1) == '=') { pushSimple(TokenKind::EqEq, 2, sl, sc); continue; }
        if (c == '!' && peek(1) == '=') { pushSimple(TokenKind::NotEq, 2, sl, sc); continue; }
        if (c == '<' && peek(1) == '=') { pushSimple(TokenKind::Le, 2, sl, sc); continue; }
        if (c == '>' && peek(1) == '=') { pushSimple(TokenKind::Ge, 2, sl, sc); continue; }
        if (c == '.' && peek(1) == '.') { pushSimple(TokenKind::DotDot, 2, sl, sc); continue; }
        if (c == '+' && peek(1) == '=') { pushSimple(TokenKind::PlusEq, 2, sl, sc); continue; }
        if (c == '-' && peek(1) == '>') {
            fail(sl, sc, "pointer operator '->' is not supported in this stage");
        }

        if (c == '"') {
            advanceRaw();
            std::string value;
            bool closed = false;
            while (!atEnd()) {
                char ch = cur();
                if (ch == '"') {
                    advanceRaw();
                    closed = true;
                    break;
                }
                if (ch == '\n' || ch == '\r') {
                    fail(sl, sc, "unclosed string literal");
                }
                if (ch == '\\') {
                    advanceRaw();
                    if (atEnd()) fail(sl, sc, "unclosed string literal");
                    char esc = cur();
                    advanceRaw();
                    switch (esc) {
                        case 'n': value.push_back('\n'); break;
                        case 'r': value.push_back('\r'); break;
                        case 't': value.push_back('\t'); break;
                        case '0': value.push_back('\0'); break;
                        case '\\': value.push_back('\\'); break;
                        case '"': value.push_back('"'); break;
                        case '\'': value.push_back('\''); break;
                        case 'x': {
                            auto hexVal = [](char h) -> int {
                                if (h >= '0' && h <= '9') return h - '0';
                                if (h >= 'a' && h <= 'f') return h - 'a' + 10;
                                if (h >= 'A' && h <= 'F') return h - 'A' + 10;
                                return -1;
                            };
                            int hi = hexVal(cur());
                            int lo = hexVal(peek(1));
                            if (hi < 0 || lo < 0) {
                                fail(sl, sc, "invalid \\x escape in string literal (expected two hex digits)");
                            }
                            advanceRaw();
                            advanceRaw();
                            value.push_back(static_cast<char>((hi << 4) | lo));
                            break;
                        }
                        default:
                            fail(sl, sc, std::string("unsupported escape sequence '\\") + esc +
                                              "' in string literal");
                    }
                    continue;
                }
                value.push_back(ch);
                advanceRaw();
            }
            if (!closed) fail(sl, sc, "unclosed string literal");
            makeToken(out, TokenKind::StringLit, value, sl, sc);
            continue;
        }

        switch (c) {
            case '+': pushSimple(TokenKind::Plus, 1, sl, sc); continue;
            case '-': pushSimple(TokenKind::Minus, 1, sl, sc); continue;
            case '*': pushSimple(TokenKind::Star, 1, sl, sc); continue;
            case '&': pushSimple(TokenKind::Amp, 1, sl, sc); continue;
            case '/': pushSimple(TokenKind::Slash, 1, sl, sc); continue;
            case '%': pushSimple(TokenKind::Percent, 1, sl, sc); continue;
            case '=': pushSimple(TokenKind::Eq, 1, sl, sc); continue;
            case '<': pushSimple(TokenKind::Lt, 1, sl, sc); continue;
            case '>': pushSimple(TokenKind::Gt, 1, sl, sc); continue;
            case ':': pushSimple(TokenKind::Colon, 1, sl, sc); continue;
            case ';': pushSimple(TokenKind::Semicolon, 1, sl, sc); continue;
            case ',': pushSimple(TokenKind::Comma, 1, sl, sc); continue;
            case '(': pushSimple(TokenKind::LParen, 1, sl, sc); continue;
            case ')': pushSimple(TokenKind::RParen, 1, sl, sc); continue;
            case '[': pushSimple(TokenKind::LBracket, 1, sl, sc); continue;
            case ']': pushSimple(TokenKind::RBracket, 1, sl, sc); continue;
            case '{': pushSimple(TokenKind::LBrace, 1, sl, sc); continue;
            case '}': pushSimple(TokenKind::RBrace, 1, sl, sc); continue;
            case '.':
                pushSimple(TokenKind::Dot, 1, sl, sc);
                continue;
            case '|':
                fail(sl, sc, "operator '|' is not supported in this stage; use or for logical or");
            case '!':
                fail(sl, sc, "operator '!' is not supported in this stage; use not for negation");
            case '\'':
                fail(sl, sc, "char type is not supported in this version (planned for a later version)");
            case '#':
                fail(sl, sc, "macros ('#') are not supported in this stage");
            default: {
                std::string ch(1, c);
                fail(sl, sc, "character or operator '" + ch + "' is not supported in this stage");
            }
        }
    }

    Token eof;
    eof.kind = TokenKind::Eof;
    eof.lexeme = "";
    eof.line = line_;
    eof.col = col_;
    eof.indent = currentLineIndent_;
    out.push_back(std::move(eof));
    return out;
}

}
