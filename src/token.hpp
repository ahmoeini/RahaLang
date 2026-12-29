#pragma once

#include <string>

namespace raha {

enum class TokenKind {
    IntLit, FloatLit, StringLit, Ident,
    KwIf, KwElse, KwWhile, KwFor, KwIn, KwOf, KwForeach, KwFunction, KwReturn,
    KwAnd, KwOr, KwNot, KwShared, KwFixed, KwInt, KwUnsigned, KwFloat, KwBool, KwArray,
    KwTrue, KwFalse, KwGoto, KwLabel, KwPtr, KwStartPoint,
    KwHandle, KwAccessibleMemory, KwAutofree, KwString, KwSysAccess, KwImport,
    KwMap, KwFunc, KwAs,
    Plus, PlusEq, Minus, Star, Slash, Percent, Amp,
    Eq, EqEq, NotEq, Lt, Gt, Le, Ge,
    ColonEq, Colon, Semicolon, Comma, DotDot, Dot,
    LParen, RParen, LBracket, RBracket, LBrace, RBrace,
    Newline, Eof
};

struct Token {
    TokenKind kind = TokenKind::Eof;
    std::string lexeme;
    int line = 1;
    int col = 1;
    int indent = 1;
};

const char* tokenKindName(TokenKind kind);
std::string describeToken(const Token& token);

}
