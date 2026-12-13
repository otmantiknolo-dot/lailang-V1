#pragma once
#include <string>

namespace lailang {

enum class TokenType {
    IDENTIFIER,
    NUMBER,
    STRING,

    // Core Keywords (Simple Darija in Latin script)
    KW_ILA,      // if
    KW_AWLA,     // elif
    KW_WLA,      // else
    KW_MADAM,    // while
    KW_KOL,      // for
    KW_F,        // in
    KW_DIR,      // def
    KW_RD,       // return
    KW_KLAS,     // class
    KW_JIB,      // import
    KW_MN,       // from
    KW_BHAL,     // as
    KW_SAH,      // True
    KW_GHALAT,   // False
    KW_WALO,     // None
    KW_W,        // and
    KW_AW,       // or
    KW_MACHI,    // not
    KW_HBAS,     // break
    KW_KML,      // continue
    KW_JAREB,    // try
    KW_KHATA,    // except
    KW_DOZ,      // pass
    KW_ARMI,     // raise

    // Operators
    PLUS,        // +
    MINUS,       // -
    STAR,        // *
    SLASH,       // /
    PERCENT,     // %
    ASSIGN,      // =
    PLUS_ASSIGN, // +=
    MINUS_ASSIGN,// -=
    STAR_ASSIGN, // *=
    SLASH_ASSIGN,// /=
    EQ,          // ==
    NEQ,         // !=
    LT,          // <
    LTE,         // <=
    GT,          // >
    GTE,         // >=

    // Delimiters
    LPAREN,      // (
    RPAREN,      // )
    LBRACKET,    // [
    RBRACKET,    // ]
    LBRACE,      // {
    RBRACE,      // }
    COLON,       // :
    COMMA,       // ,
    DOT,         // .

    // Indentation & EOF
    NEWLINE,
    INDENT,
    DEDENT,
    END_OF_FILE
};

struct Token {
    TokenType type;
    std::string lexeme;
    int line;
    int column;
};

}  // namespace lailang
