#pragma once
#include "ast.hpp"
#include "token.hpp"
#include <stdexcept>
#include <vector>

namespace lailang {

class ParseError : public std::runtime_error {
public:
    int line;
    ParseError(const std::string& msg, int line)
        : std::runtime_error(msg), line(line) {}
};

class Parser {
public:
    explicit Parser(std::vector<Token> tokens);
    std::vector<StmtPtr> parse();

private:
    std::vector<Token> tokens_;
    size_t current_ = 0;

    bool is_at_end() const;
    const Token& peek() const;
    const Token& previous() const;
    const Token& advance();
    bool check(TokenType type) const;
    bool match(TokenType type);
    const Token& consume(TokenType type, const std::string& msg);
    void skip_newlines();

    StmtPtr parse_statement();
    std::vector<StmtPtr> parse_block();
    StmtPtr parse_if();
    StmtPtr parse_while();
    StmtPtr parse_for();
    std::unique_ptr<FuncDefStmt> parse_func_def();
    StmtPtr parse_class_def();
    StmtPtr parse_try();
    StmtPtr parse_return();
    StmtPtr parse_raise();
    StmtPtr parse_import();
    StmtPtr parse_from_import();

    ExprPtr parse_expression();
    ExprPtr parse_or();
    ExprPtr parse_and();
    ExprPtr parse_not();
    ExprPtr parse_comparison();
    ExprPtr parse_term();
    ExprPtr parse_factor();
    ExprPtr parse_unary();
    ExprPtr parse_postfix();
    ExprPtr parse_primary();
};

}  // namespace lailang
