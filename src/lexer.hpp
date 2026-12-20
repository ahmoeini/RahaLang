#pragma once

#include "token.hpp"

#include <string>
#include <vector>

namespace raha {

class Lexer {
public:
    explicit Lexer(std::string source);

    std::vector<Token> tokenize();

private:
    std::string src_;
    size_t pos_ = 0;
    int line_ = 1;
    int col_ = 1;
    int currentLineIndent_ = 1;
    bool lineHasToken_ = false;

    char cur() const;
    char peek(size_t offset) const;
    bool atEnd() const;
    void advanceRaw();
    void handleNewline(std::vector<Token>& out, int bracketDepth);
    void makeToken(std::vector<Token>& out, TokenKind kind, const std::string& lexeme,
                   int startLine, int startCol);
    void skipLineComment();
    void skipBlockComment(std::vector<Token>& out, int bracketDepth, int startLine, int startCol);
    [[noreturn]] void fail(int line, int col, const std::string& message) const;
};

}
