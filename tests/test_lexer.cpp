#include "test_util.hpp"

#include <string>
#include <vector>

using namespace raha;

namespace {

std::vector<Token> lexAll(const std::string& source) {
    Lexer lexer(source);
    return lexer.tokenize();
}

void expectLexError(const std::string& source, int line, const std::string& substr) {
    try {
        Lexer lexer(source);
        lexer.tokenize();
        ::raha_test::reportFailure(__FILE__, __LINE__, "expected a lexer error");
    } catch (const RahaError& error) {
        if (error.phase() != ErrorPhase::Syntax) {
            ::raha_test::reportFailure(__FILE__, __LINE__, "lexer error phase must be Syntax");
        }
        if (error.line() != line) {
            ::raha_test::reportFailure(__FILE__, __LINE__,
                                       "wrong lexer error line number: " +
                                           std::to_string(error.line()));
        }
        if (error.message().find(substr) == std::string::npos) {
            ::raha_test::reportFailure(__FILE__, __LINE__,
                                       "lexer error message does not contain '" + substr + "': " +
                                           error.message());
        }
    }
}

}

TEST_CASE(lexer_numbers_range_and_float) {
    auto tokens = lexAll("a = 0..10\nb = 2.5\nc = .5\n");
    std::vector<TokenKind> kinds;
    for (const auto& t : tokens) kinds.push_back(t.kind);
    std::vector<TokenKind> expected = {
        TokenKind::Ident, TokenKind::Eq, TokenKind::IntLit, TokenKind::DotDot, TokenKind::IntLit,
        TokenKind::Newline,
        TokenKind::Ident, TokenKind::Eq, TokenKind::FloatLit,
        TokenKind::Newline,
        TokenKind::Ident, TokenKind::Eq, TokenKind::FloatLit,
        TokenKind::Newline,
        TokenKind::Eof
    };
    CHECK(kinds == expected);
    CHECK(tokens[2].lexeme == "0");
    CHECK(tokens[3].lexeme == "..");
    CHECK(tokens[4].lexeme == "10");
    CHECK(tokens[8].lexeme == "2.5");
    CHECK(tokens[12].lexeme == ".5");
}

TEST_CASE(lexer_newline_continuation_and_parentheses) {
    auto tokens = lexAll("x = 1 +\n    2\ny = (1 +\n2)\nz = 1 and\n    2\n");
    int newlines = 0;
    for (const auto& t : tokens) {
        if (t.kind == TokenKind::Newline) ++newlines;
    }
    CHECK_EQ(newlines, 3);
    std::vector<TokenKind> kinds;
    for (const auto& t : tokens) {
        if (t.kind != TokenKind::Newline) kinds.push_back(t.kind);
    }
    std::vector<TokenKind> expected = {
        TokenKind::Ident, TokenKind::Eq, TokenKind::IntLit, TokenKind::Plus, TokenKind::IntLit,
        TokenKind::Ident, TokenKind::Eq, TokenKind::LParen, TokenKind::IntLit, TokenKind::Plus,
        TokenKind::IntLit, TokenKind::RParen,
        TokenKind::Ident, TokenKind::Eq, TokenKind::IntLit, TokenKind::KwAnd, TokenKind::IntLit,
        TokenKind::Eof
    };
    CHECK(kinds == expected);
}

TEST_CASE(lexer_comments) {
    auto tokens = lexAll("x = 1 // comment\n/* block */ y = 2\n");
    std::vector<TokenKind> kinds;
    for (const auto& t : tokens) kinds.push_back(t.kind);
    std::vector<TokenKind> expected = {
        TokenKind::Ident, TokenKind::Eq, TokenKind::IntLit, TokenKind::Newline,
        TokenKind::Ident, TokenKind::Eq, TokenKind::IntLit, TokenKind::Newline,
        TokenKind::Eof
    };
    CHECK(kinds == expected);
}

TEST_CASE(lexer_keywords_and_operators) {
    auto tokens = lexAll("x := 5 == 5 != 6 <= 7 >= 8 < 9 > 0 and or not true false\n");
    std::vector<TokenKind> kinds;
    for (const auto& t : tokens) {
        if (t.kind != TokenKind::Newline) kinds.push_back(t.kind);
    }
    std::vector<TokenKind> expected = {
        TokenKind::Ident, TokenKind::ColonEq, TokenKind::IntLit,
        TokenKind::EqEq, TokenKind::IntLit, TokenKind::NotEq, TokenKind::IntLit,
        TokenKind::Le, TokenKind::IntLit, TokenKind::Ge, TokenKind::IntLit,
        TokenKind::Lt, TokenKind::IntLit, TokenKind::Gt, TokenKind::IntLit,
        TokenKind::KwAnd, TokenKind::KwOr, TokenKind::KwNot,
        TokenKind::KwTrue, TokenKind::KwFalse, TokenKind::Eof
    };
    CHECK(kinds == expected);
}

TEST_CASE(lexer_indentation_columns) {
    auto tokens = lexAll("if x > 0:\n    y = 1\n    if y:\n        z = 2\nw = 3\n");
    auto findToken = [&](int line, const std::string& lexeme) -> const Token* {
        for (const auto& t : tokens) {
            if (t.line == line && t.lexeme == lexeme) return &t;
        }
        return nullptr;
    };
    const Token* topIf = findToken(1, "if");
    const Token* innerY = findToken(2, "y");
    const Token* nestedIf = findToken(3, "if");
    const Token* z = findToken(4, "z");
    const Token* w = findToken(5, "w");
    CHECK(topIf != nullptr && topIf->indent == 1);
    CHECK(innerY != nullptr && innerY->indent == 5 && innerY->col == 5);
    CHECK(nestedIf != nullptr && nestedIf->indent == 5);
    CHECK(z != nullptr && z->indent == 9);
    CHECK(w != nullptr && w->indent == 1);
}

TEST_CASE(lexer_rejects_out_of_scope_constructs) {
    expectLexError("x = \"hello\"\n", 1, "string");
    expectLexError("x = 'a'\n", 1, "char");
    expectLexError("x = a -> b\n", 1, "'->'");
    expectLexError("x = 1 | 2\n", 1, "'|'");
    expectLexError("x = !y\n", 1, "'!'");
    expectLexError("#define A 1\n", 1, "macro");
    expectLexError("x = 1 @ 2\n", 2 - 1, "'@'");
    expectLexError("/* unclosed\n", 1, "comment");
    expectLexError("startFrom = main\n", 1, "startFrom");
    expectLexError("struct S { }\n", 1, "struct");
    expectLexError("x = new int\n", 1, "new");
    expectLexError("enum E { }\n", 1, "enum");
}

TEST_CASE(lexer_stage2_keywords_and_pointer_operators) {
    auto tokens = lexAll("goto done\nlabel done:\nptr p = &x\np = *q\nstartPoint = main\n");
    std::vector<TokenKind> kinds;
    for (const auto& t : tokens) {
        if (t.kind != TokenKind::Newline) kinds.push_back(t.kind);
    }
    std::vector<TokenKind> expected = {
        TokenKind::KwGoto, TokenKind::Ident,
        TokenKind::KwLabel, TokenKind::Ident, TokenKind::Colon,
        TokenKind::KwPtr, TokenKind::Ident, TokenKind::Eq, TokenKind::Amp, TokenKind::Ident,
        TokenKind::Ident, TokenKind::Eq, TokenKind::Star, TokenKind::Ident,
        TokenKind::KwStartPoint, TokenKind::Eq, TokenKind::Ident, TokenKind::Eof
    };
    CHECK(kinds == expected);
    CHECK_EQ(tokens[10].lexeme, "&");
    CHECK_EQ(tokens[15].lexeme, "*");
}

TEST_CASE(lexer_stage9_memory_keywords) {
    auto tokens = lexAll(
        "accessibleMemory = true\n"
        "autofree h = alloc(4)\n"
        "Handle x = h\n"
        "free(x)\n");
    std::vector<TokenKind> kinds;
    for (const auto& t : tokens) {
        if (t.kind != TokenKind::Newline) kinds.push_back(t.kind);
    }
    std::vector<TokenKind> expected = {
        TokenKind::KwAccessibleMemory, TokenKind::Eq, TokenKind::KwTrue,
        TokenKind::KwAutofree, TokenKind::Ident, TokenKind::Eq, TokenKind::Ident,
        TokenKind::LParen, TokenKind::IntLit, TokenKind::RParen,
        TokenKind::KwHandle, TokenKind::Ident, TokenKind::Eq, TokenKind::Ident,
        TokenKind::Ident, TokenKind::LParen, TokenKind::Ident, TokenKind::RParen,
        TokenKind::Eof
    };
    CHECK(kinds == expected);
    CHECK_EQ(tokenKindName(TokenKind::KwHandle), std::string("Handle"));
    CHECK_EQ(tokenKindName(TokenKind::KwAccessibleMemory),
             std::string("accessibleMemory"));
    CHECK_EQ(tokenKindName(TokenKind::KwAutofree), std::string("autofree"));
    bool sawAlloc = false;
    bool sawFree = false;
    for (const auto& t : tokens) {
        if (t.lexeme == "alloc") {
            CHECK(t.kind == TokenKind::Ident);
            sawAlloc = true;
        }
        if (t.lexeme == "free") {
            CHECK(t.kind == TokenKind::Ident);
            sawFree = true;
        }
    }
    CHECK(sawAlloc);
    CHECK(sawFree);
}

TEST_CASE(lexer_unsupported_identifier_is_error_at_right_line) {
    expectLexError("x = 1\ny = 2\nx = \"s\"\n", 3, "string");
}

TEST_CASE(lexer_strips_utf8_bom) {
    auto tokens = lexAll("\xEF\xBB\xBFx = 5\n");
    CHECK(tokens.size() >= 4);
    CHECK(tokens[0].kind == TokenKind::Ident);
    CHECK(tokens[0].lexeme == "x");
    CHECK(tokens[0].line == 1);
    CHECK(tokens[0].col == 1);
}
