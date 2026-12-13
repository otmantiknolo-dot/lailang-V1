#pragma once
#include "token.hpp"
#include <stdexcept>
#include <string>
#include <vector>

namespace lailang {

class LexerError : public std::runtime_error {
public:
    int line;
    int column;
    LexerError(const std::string& msg, int line, int col)
        : std::runtime_error(msg), line(line), column(col) {}
};

class Lexer {
public:
    explicit Lexer(std::string source);
    std::vector<Token> tokenize();

private:
    std::string source_;
    size_t pos_ = 0;
    int line_ = 1;
    int col_ = 1;
    std::vector<int> indent_stack_ = {0};

    bool is_at_end() const;
    char peek(size_t offset = 0) const;
    char advance();
    void skip_comment();
    Token read_number();
    Token read_string(char quote);
    Token read_identifier_or_keyword();
};

}  // namespace lailang
