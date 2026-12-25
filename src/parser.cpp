#include "parser.hpp"
#include <cstdlib>

namespace lailang {

Parser::Parser(std::vector<Token> tokens) : tokens_(std::move(tokens)) {}

bool Parser::is_at_end() const { return peek().type == TokenType::END_OF_FILE; }
const Token& Parser::peek() const { return tokens_[current_]; }
const Token& Parser::previous() const { return tokens_[current_ - 1]; }

const Token& Parser::advance() {
    if (!is_at_end()) current_++;
    return previous();
}

bool Parser::check(TokenType type) const {
    if (is_at_end()) return false;
    return peek().type == type;
}

bool Parser::match(TokenType type) {
    if (check(type)) { advance(); return true; }
    return false;
}

const Token& Parser::consume(TokenType type, const std::string& msg) {
    if (check(type)) return advance();
    throw ParseError(msg + " (f sster " + std::to_string(peek().line) + ")", peek().line);
}

void Parser::skip_newlines() {
    while (match(TokenType::NEWLINE)) {}
}

std::vector<StmtPtr> Parser::parse() {
    std::vector<StmtPtr> statements;
    skip_newlines();
    while (!is_at_end()) {
        statements.push_back(parse_statement());
        skip_newlines();
    }
    return statements;
}

std::vector<StmtPtr> Parser::parse_block() {
    consume(TokenType::COLON, "Khas ':' qbel l-block");
    consume(TokenType::NEWLINE, "Khas ster jdid b3d ':'");
    consume(TokenType::INDENT, "Khas masafa (indentation) dakhil l-block");

    std::vector<StmtPtr> body;
    skip_newlines();
    while (!check(TokenType::DEDENT) && !is_at_end()) {
        body.push_back(parse_statement());
        skip_newlines();
    }
    consume(TokenType::DEDENT, "Khas rjou3 l-masafa (dedent) f akhir l-block");
    return body;
}

StmtPtr Parser::parse_statement() {
    if (match(TokenType::KW_ILA)) return parse_if();
    if (match(TokenType::KW_MADAM)) return parse_while();
    if (match(TokenType::KW_KOL)) return parse_for();
    if (match(TokenType::KW_DIR)) return parse_func_def();
    if (match(TokenType::KW_KLAS)) return parse_class_def();
    if (match(TokenType::KW_JAREB)) return parse_try();
    if (match(TokenType::KW_RD)) return parse_return();
    if (match(TokenType::KW_ARMI)) return parse_raise();
    if (match(TokenType::KW_JIB)) return parse_import();
    if (match(TokenType::KW_MN)) return parse_from_import();

    if (match(TokenType::KW_HBAS)) {
        auto s = std::make_unique<BreakStmt>();
        s->line = previous().line;
        if (!is_at_end()) match(TokenType::NEWLINE);
        return s;
    }
    if (match(TokenType::KW_KML)) {
        auto s = std::make_unique<ContinueStmt>();
        s->line = previous().line;
        if (!is_at_end()) match(TokenType::NEWLINE);
        return s;
    }
    if (match(TokenType::KW_DOZ)) {
        auto s = std::make_unique<PassStmt>();
        s->line = previous().line;
        if (!is_at_end()) match(TokenType::NEWLINE);
        return s;
    }

    int ln = peek().line;
    ExprPtr expr = parse_expression();

    if (match(TokenType::PLUS_ASSIGN) || match(TokenType::MINUS_ASSIGN) ||
        match(TokenType::STAR_ASSIGN) || match(TokenType::SLASH_ASSIGN)) {
        TokenType op_type = previous().type;
        ExprPtr rhs = parse_expression();
        if (!is_at_end()) match(TokenType::NEWLINE);
        TokenType bin_op = TokenType::PLUS;
        if (op_type == TokenType::MINUS_ASSIGN) bin_op = TokenType::MINUS;
        else if (op_type == TokenType::STAR_ASSIGN) bin_op = TokenType::STAR;
        else if (op_type == TokenType::SLASH_ASSIGN) bin_op = TokenType::SLASH;

        if (auto* var = dynamic_cast<VariableExpr*>(expr.get())) {
            auto lhs_copy = std::make_unique<VariableExpr>();
            lhs_copy->line = ln; lhs_copy->name = var->name;
            auto bin = std::make_unique<BinaryExpr>();
            bin->line = ln; bin->left = std::move(lhs_copy); bin->op = bin_op; bin->right = std::move(rhs);
            auto s = std::make_unique<AssignStmt>();
            s->line = ln; s->name = var->name; s->value = std::move(bin);
            return s;
        }
        if (auto* attr = dynamic_cast<GetAttrExpr*>(expr.get())) {
            auto obj_copy = std::make_unique<VariableExpr>();
            if (auto* v = dynamic_cast<VariableExpr*>(attr->object.get())) {
                obj_copy->line = ln; obj_copy->name = v->name;
                auto lhs_attr = std::make_unique<GetAttrExpr>();
                lhs_attr->line = ln; lhs_attr->object = std::move(obj_copy); lhs_attr->name = attr->name;
                auto bin = std::make_unique<BinaryExpr>();
                bin->line = ln; bin->left = std::move(lhs_attr); bin->op = bin_op; bin->right = std::move(rhs);
                auto s = std::make_unique<SetAttrStmt>();
                s->line = ln; s->object = std::move(attr->object); s->name = attr->name; s->value = std::move(bin);
                return s;
            }
        }
        throw ParseError("Ma ymknch tsta3mel +=/-= hna", ln);
    }
    if (match(TokenType::ASSIGN)) {
        ExprPtr val = parse_expression();
        if (!is_at_end()) match(TokenType::NEWLINE);

        if (auto* var = dynamic_cast<VariableExpr*>(expr.get())) {
            auto s = std::make_unique<AssignStmt>();
            s->line = ln;
            s->name = var->name;
            s->value = std::move(val);
            return s;
        }
        if (auto* idx = dynamic_cast<IndexExpr*>(expr.get())) {
            auto s = std::make_unique<IndexAssignStmt>();
            s->line = ln;
            s->target = std::move(idx->target);
            s->index = std::move(idx->index);
            s->value = std::move(val);
            return s;
        }
        if (auto* attr = dynamic_cast<GetAttrExpr*>(expr.get())) {
            auto s = std::make_unique<SetAttrStmt>();
            s->line = ln;
            s->object = std::move(attr->object);
            s->name = attr->name;
            s->value = std::move(val);
            return s;
        }
        throw ParseError("Ma ymknch t-assigni l had l-3ibara", ln);
    }

    if (!is_at_end() && !check(TokenType::DEDENT)) {
        consume(TokenType::NEWLINE, "Khas ster jdid b3d l-3ibara");
    }
    auto s = std::make_unique<ExprStmt>();
    s->line = ln;
    s->expr = std::move(expr);
    return s;
}

StmtPtr Parser::parse_if() {
    auto stmt = std::make_unique<IfStmt>();
    stmt->line = previous().line;

    IfBranch first;
    first.condition = parse_expression();
    first.body = parse_block();
    stmt->branches.push_back(std::move(first));

    skip_newlines();
    while (match(TokenType::KW_AWLA)) {
        IfBranch branch;
        branch.condition = parse_expression();
        branch.body = parse_block();
        stmt->branches.push_back(std::move(branch));
        skip_newlines();
    }

    if (match(TokenType::KW_WLA)) {
        stmt->else_body = parse_block();
    }
    return stmt;
}

StmtPtr Parser::parse_while() {
    auto stmt = std::make_unique<WhileStmt>();
    stmt->line = previous().line;
    stmt->condition = parse_expression();
    stmt->body = parse_block();
    return stmt;
}

StmtPtr Parser::parse_for() {
    auto stmt = std::make_unique<ForStmt>();
    stmt->line = previous().line;
    const Token& var = consume(TokenType::IDENTIFIER, "Khas smiyat motaghayir b3d 'kol'");
    stmt->var_name = var.lexeme;
    consume(TokenType::KW_F, "Khas kilmat 'f' b3d l-motaghayir");
    stmt->iterable = parse_expression();
    stmt->body = parse_block();
    return stmt;
}

std::unique_ptr<FuncDefStmt> Parser::parse_func_def() {
    auto stmt = std::make_unique<FuncDefStmt>();
    stmt->line = previous().line;
    const Token& name = consume(TokenType::IDENTIFIER, "Khas smiyat l-wadifa b3d 'dir'");
    stmt->name = name.lexeme;
    consume(TokenType::LPAREN, "Khas '(' b3d smiyat l-wadifa");
    if (!check(TokenType::RPAREN)) {
        do {
            if (match(TokenType::STAR)) {
                if (match(TokenType::STAR)) {
                    stmt->kwarg = consume(TokenType::IDENTIFIER, "Khas smiya b3d '**'").lexeme;
                } else {
                    stmt->vararg = consume(TokenType::IDENTIFIER, "Khas smiya b3d '*'").lexeme;
                }
                continue;
            }
            const Token& param = consume(TokenType::IDENTIFIER, "Khas smiyat l-parameter");
            stmt->params.push_back(param.lexeme);
            if (match(TokenType::ASSIGN)) stmt->defaults.push_back(parse_expression());
            else stmt->defaults.push_back(nullptr);
        } while (match(TokenType::COMMA));
    }
    consume(TokenType::RPAREN, "Khas ')' b3d l-parameters");
    stmt->body = parse_block();
    return stmt;
}

StmtPtr Parser::parse_class_def() {
    auto stmt = std::make_unique<ClassDefStmt>();
    stmt->line = previous().line;
    const Token& name = consume(TokenType::IDENTIFIER, "Khas smiyat l-klas b3d 'klas'");
    stmt->name = name.lexeme;
    if (match(TokenType::LPAREN)) {
        stmt->parent_name = consume(TokenType::IDENTIFIER, "Khas smiyat l-klas l-ab").lexeme;
        consume(TokenType::RPAREN, "Khas ')' b3d smiyat l-klas l-ab");
    }
    consume(TokenType::COLON, "Khas ':' b3d smiyat l-klas");
    consume(TokenType::NEWLINE, "Khas ster jdid b3d ':'");
    consume(TokenType::INDENT, "Khas indentation dakhil l-klas");

    skip_newlines();
    while (!check(TokenType::DEDENT) && !is_at_end()) {
        if (match(TokenType::KW_DOZ)) {
            if (!is_at_end()) match(TokenType::NEWLINE);
        } else {
            consume(TokenType::KW_DIR, "Khas 'dir' bash t3raf wadifa dakhil l-klas");
            stmt->methods.push_back(parse_func_def());
        }
        skip_newlines();
    }
    consume(TokenType::DEDENT, "Khas dedent f akhir l-klas");
    return stmt;
}

StmtPtr Parser::parse_try() {
    auto stmt = std::make_unique<TryStmt>();
    stmt->line = previous().line;
    stmt->try_body = parse_block();
    skip_newlines();
    consume(TokenType::KW_KHATA, "Khas 'khata' b3d 'jareb'");
    if (check(TokenType::IDENTIFIER)) {
        stmt->err_var = advance().lexeme;
    }
    stmt->catch_body = parse_block();
    return stmt;
}

StmtPtr Parser::parse_return() {
    auto stmt = std::make_unique<ReturnStmt>();
    stmt->line = previous().line;
    if (!check(TokenType::NEWLINE) && !check(TokenType::DEDENT) && !is_at_end()) {
        stmt->value = parse_expression();
    }
    if (!is_at_end() && !check(TokenType::DEDENT)) match(TokenType::NEWLINE);
    return stmt;
}

StmtPtr Parser::parse_raise() {
    auto stmt = std::make_unique<RaiseStmt>();
    stmt->line = previous().line;
    stmt->message = parse_expression();
    if (!is_at_end() && !check(TokenType::DEDENT)) match(TokenType::NEWLINE);
    return stmt;
}

StmtPtr Parser::parse_import() {
    auto stmt = std::make_unique<ImportStmt>();
    stmt->line = previous().line;
    stmt->module_name = consume(TokenType::IDENTIFIER, "Khas smiyat l-maktaba b3d 'jib'").lexeme;
    if (match(TokenType::KW_BHAL)) {
        stmt->alias = consume(TokenType::IDENTIFIER, "Khas smiyat alias b3d 'bhal'").lexeme;
    }
    if (!is_at_end() && !check(TokenType::DEDENT)) match(TokenType::NEWLINE);
    return stmt;
}

StmtPtr Parser::parse_from_import() {
    auto stmt = std::make_unique<ImportStmt>();
    stmt->line = previous().line;
    stmt->module_name = consume(TokenType::IDENTIFIER, "Khas smiyat l-maktaba b3d 'mn'").lexeme;
    consume(TokenType::KW_JIB, "Khas 'jib' b3d smiyat l-maktaba");
    do {
        stmt->items.push_back(consume(TokenType::IDENTIFIER, "Khas smiyat l-3onsor").lexeme);
    } while (match(TokenType::COMMA));
    if (!is_at_end() && !check(TokenType::DEDENT)) match(TokenType::NEWLINE);
    return stmt;
}

ExprPtr Parser::parse_expression() { return parse_or(); }

ExprPtr Parser::parse_or() {
    ExprPtr expr = parse_and();
    while (match(TokenType::KW_AW)) {
        Token op = previous();
        ExprPtr right = parse_and();
        auto bin = std::make_unique<BinaryExpr>();
        bin->line = op.line;
        bin->left = std::move(expr);
        bin->op = op.type;
        bin->right = std::move(right);
        expr = std::move(bin);
    }
    return expr;
}

ExprPtr Parser::parse_and() {
    ExprPtr expr = parse_not();
    while (match(TokenType::KW_W)) {
        Token op = previous();
        ExprPtr right = parse_not();
        auto bin = std::make_unique<BinaryExpr>();
        bin->line = op.line;
        bin->left = std::move(expr);
        bin->op = op.type;
        bin->right = std::move(right);
        expr = std::move(bin);
    }
    return expr;
}

ExprPtr Parser::parse_not() {
    if (match(TokenType::KW_MACHI)) {
        Token op = previous();
        auto un = std::make_unique<UnaryExpr>();
        un->line = op.line;
        un->op = op.type;
        un->right = parse_not();
        return un;
    }
    return parse_comparison();
}

ExprPtr Parser::parse_comparison() {
    ExprPtr expr = parse_term();
    while (match(TokenType::EQ) || match(TokenType::NEQ) ||
           match(TokenType::LT) || match(TokenType::LTE) ||
           match(TokenType::GT) || match(TokenType::GTE)) {
        Token op = previous();
        ExprPtr right = parse_term();
        auto bin = std::make_unique<BinaryExpr>();
        bin->line = op.line;
        bin->left = std::move(expr);
        bin->op = op.type;
        bin->right = std::move(right);
        expr = std::move(bin);
    }
    return expr;
}

ExprPtr Parser::parse_term() {
    ExprPtr expr = parse_factor();
    while (match(TokenType::PLUS) || match(TokenType::MINUS)) {
        Token op = previous();
        ExprPtr right = parse_factor();
        auto bin = std::make_unique<BinaryExpr>();
        bin->line = op.line;
        bin->left = std::move(expr);
        bin->op = op.type;
        bin->right = std::move(right);
        expr = std::move(bin);
    }
    return expr;
}

ExprPtr Parser::parse_factor() {
    ExprPtr expr = parse_unary();
    while (match(TokenType::STAR) || match(TokenType::SLASH) || match(TokenType::PERCENT)) {
        Token op = previous();
        ExprPtr right = parse_unary();
        auto bin = std::make_unique<BinaryExpr>();
        bin->line = op.line;
        bin->left = std::move(expr);
        bin->op = op.type;
        bin->right = std::move(right);
        expr = std::move(bin);
    }
    return expr;
}

ExprPtr Parser::parse_unary() {
    if (match(TokenType::MINUS)) {
        Token op = previous();
        auto un = std::make_unique<UnaryExpr>();
        un->line = op.line;
        un->op = op.type;
        un->right = parse_unary();
        return un;
    }
    return parse_postfix();
}

ExprPtr Parser::parse_postfix() {
    ExprPtr expr = parse_primary();
    while (true) {
        if (match(TokenType::LPAREN)) {
            int ln = previous().line;
            std::vector<ExprPtr> args;
            std::vector<std::pair<std::string, ExprPtr>> kwargs;
            if (!check(TokenType::RPAREN)) {
                do {
                    if (check(TokenType::IDENTIFIER) && current_ + 1 < tokens_.size() &&
                        tokens_[current_ + 1].type == TokenType::ASSIGN) {
                        std::string kname = advance().lexeme;
                        advance();  // '='
                        kwargs.emplace_back(kname, parse_expression());
                    } else {
                        args.push_back(parse_expression());
                    }
                } while (match(TokenType::COMMA));
            }
            consume(TokenType::RPAREN, "Khas ')' b3d arguments");
            auto call = std::make_unique<CallExpr>();
            call->line = ln;
            call->callee = std::move(expr);
            call->args = std::move(args);
            call->kwargs = std::move(kwargs);
            expr = std::move(call);
        } else if (match(TokenType::LBRACKET)) {
            int ln = previous().line;
            ExprPtr idx = parse_expression();
            consume(TokenType::RBRACKET, "Khas ']' b3d l-index");
            auto idx_expr = std::make_unique<IndexExpr>();
            idx_expr->line = ln;
            idx_expr->target = std::move(expr);
            idx_expr->index = std::move(idx);
            expr = std::move(idx_expr);
        } else if (match(TokenType::DOT)) {
            int ln = previous().line;
            const Token& name = consume(TokenType::IDENTIFIER, "Khas smiya b3d '.'");
            auto attr = std::make_unique<GetAttrExpr>();
            attr->line = ln;
            attr->object = std::move(expr);
            attr->name = name.lexeme;
            expr = std::move(attr);
        } else {
            break;
        }
    }
    return expr;
}

ExprPtr Parser::parse_primary() {
    if (match(TokenType::NUMBER)) {
        auto lit = std::make_unique<LiteralExpr>();
        lit->line = previous().line;
        lit->kind = LiteralExpr::Kind::NUMBER;
        try { lit->num_val = std::stod(previous().lexeme); }
        catch (...) { throw ParseError("Raqm machi salih: " + previous().lexeme, previous().line); }
        return lit;
    }
    if (match(TokenType::STRING)) {
        auto lit = std::make_unique<LiteralExpr>();
        lit->line = previous().line;
        lit->kind = LiteralExpr::Kind::STRING;
        lit->str_val = previous().lexeme;
        return lit;
    }
    if (match(TokenType::KW_SAH)) {
        auto lit = std::make_unique<LiteralExpr>();
        lit->line = previous().line;
        lit->kind = LiteralExpr::Kind::BOOL;
        lit->bool_val = true;
        return lit;
    }
    if (match(TokenType::KW_GHALAT)) {
        auto lit = std::make_unique<LiteralExpr>();
        lit->line = previous().line;
        lit->kind = LiteralExpr::Kind::BOOL;
        lit->bool_val = false;
        return lit;
    }
    if (match(TokenType::KW_WALO)) {
        auto lit = std::make_unique<LiteralExpr>();
        lit->line = previous().line;
        lit->kind = LiteralExpr::Kind::NONE;
        return lit;
    }
    if (match(TokenType::IDENTIFIER)) {
        auto var = std::make_unique<VariableExpr>();
        var->line = previous().line;
        var->name = previous().lexeme;
        return var;
    }
    if (match(TokenType::LPAREN)) {
        ExprPtr expr = parse_expression();
        consume(TokenType::RPAREN, "Khas ')'");
        return expr;
    }
    if (match(TokenType::LBRACKET)) {
        auto list = std::make_unique<ListExpr>();
        list->line = previous().line;
        if (!check(TokenType::RBRACKET)) {
            do { list->elements.push_back(parse_expression()); } while (match(TokenType::COMMA));
        }
        consume(TokenType::RBRACKET, "Khas ']'");
        return list;
    }
    if (match(TokenType::LBRACE)) {
        auto dict = std::make_unique<DictExpr>();
        dict->line = previous().line;
        if (!check(TokenType::RBRACE)) {
            do {
                ExprPtr k = parse_expression();
                consume(TokenType::COLON, "Khas ':' bin l-key w l-value");
                ExprPtr v = parse_expression();
                dict->entries.emplace_back(std::move(k), std::move(v));
            } while (match(TokenType::COMMA));
        }
        consume(TokenType::RBRACE, "Khas '}'");
        return dict;
    }

    throw ParseError("3ibara ghir motawa9a3a '" + peek().lexeme + "'", peek().line);
}

}  // namespace lailang
