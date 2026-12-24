#include "lexer.hpp"
#include <cctype>
#include <unordered_map>

namespace lailang {

namespace {
const std::unordered_map<std::string, TokenType> kKeywords = {
    {"ila", TokenType::KW_ILA},
    {"awla", TokenType::KW_AWLA},
    {"wla_ila", TokenType::KW_AWLA},
    {"fi", TokenType::KW_F},
    {"rja3", TokenType::KW_RD},
    {"wa", TokenType::KW_W},
    {"dalla", TokenType::KW_DIR},
    {"wla", TokenType::KW_WLA},
    {"madam", TokenType::KW_MADAM},
    {"kol", TokenType::KW_KOL},
    {"f", TokenType::KW_F},
    {"dir", TokenType::KW_DIR},
    {"rd", TokenType::KW_RD},
    {"klas", TokenType::KW_KLAS},
    {"jib", TokenType::KW_JIB},
    {"mn", TokenType::KW_MN},
    {"bhal", TokenType::KW_BHAL},
    {"sah", TokenType::KW_SAH},
    {"ghalat", TokenType::KW_GHALAT},
    {"walo", TokenType::KW_WALO},
    {"w", TokenType::KW_W},
    {"aw", TokenType::KW_AW},
    {"machi", TokenType::KW_MACHI},
    {"hbas", TokenType::KW_HBAS},
    {"kml", TokenType::KW_KML},
    {"jareb", TokenType::KW_JAREB},
    {"khata", TokenType::KW_KHATA},
    {"doz", TokenType::KW_DOZ},
    {"armi", TokenType::KW_ARMI},
    // === Tri-Mode: English aliases ===
    {"if", TokenType::KW_ILA},
    {"elif", TokenType::KW_AWLA},
    {"else", TokenType::KW_WLA},
    {"while", TokenType::KW_MADAM},
    {"for", TokenType::KW_KOL},
    {"in", TokenType::KW_F},
    {"def", TokenType::KW_DIR},
    {"function", TokenType::KW_DIR},
    {"return", TokenType::KW_RD},
    {"class", TokenType::KW_KLAS},
    {"import", TokenType::KW_JIB},
    {"from", TokenType::KW_MN},
    {"as", TokenType::KW_BHAL},
    {"true", TokenType::KW_SAH},
    {"True", TokenType::KW_SAH},
    {"false", TokenType::KW_GHALAT},
    {"False", TokenType::KW_GHALAT},
    {"none", TokenType::KW_WALO},
    {"None", TokenType::KW_WALO},
    {"null", TokenType::KW_WALO},
    {"and", TokenType::KW_W},
    {"or", TokenType::KW_AW},
    {"not", TokenType::KW_MACHI},
    {"break", TokenType::KW_HBAS},
    {"continue", TokenType::KW_KML},
    {"try", TokenType::KW_JAREB},
    {"except", TokenType::KW_KHATA},
    {"catch", TokenType::KW_KHATA},
    {"pass", TokenType::KW_DOZ},
    {"raise", TokenType::KW_ARMI},
    {"throw", TokenType::KW_ARMI},
    // === Tri-Mode: French aliases ===
    {"si", TokenType::KW_ILA},
    {"sinon_si", TokenType::KW_AWLA},
    {"sinon", TokenType::KW_WLA},
    {"tantque", TokenType::KW_MADAM},
    {"pour", TokenType::KW_KOL},
    {"dans", TokenType::KW_F},
    {"fonction", TokenType::KW_DIR},
    {"retourner", TokenType::KW_RD},
    {"classe", TokenType::KW_KLAS},
    {"importer", TokenType::KW_JIB},
    {"depuis", TokenType::KW_MN},
    {"comme", TokenType::KW_BHAL},
    {"vrai", TokenType::KW_SAH},
    {"faux", TokenType::KW_GHALAT},
    {"rien", TokenType::KW_WALO},
    {"nul", TokenType::KW_WALO},
    {"et", TokenType::KW_W},
    {"ou", TokenType::KW_AW},
    {"non", TokenType::KW_MACHI},
    {"arreter", TokenType::KW_HBAS},
    {"continuer", TokenType::KW_KML},
    {"essayer", TokenType::KW_JAREB},
    {"attraper", TokenType::KW_KHATA},
    {"passer", TokenType::KW_DOZ},
    {"lever", TokenType::KW_ARMI},
};
}  // namespace

Lexer::Lexer(std::string source) : source_(std::move(source)) {}

bool Lexer::is_at_end() const { return pos_ >= source_.size(); }

char Lexer::peek(size_t offset) const {
    if (pos_ + offset >= source_.size()) return '\0';
    return source_[pos_ + offset];
}

char Lexer::advance() {
    char c = source_[pos_++];
    if (c == '\n') {
        line_++;
        col_ = 1;
    } else {
        col_++;
    }
    return c;
}

void Lexer::skip_comment() {
    while (!is_at_end() && peek() != '\n') advance();
}

Token Lexer::read_number() {
    int start_line = line_, start_col = col_;
    std::string num;
    bool has_dot = false;
    while (!is_at_end()) {
        char c = peek();
        if (std::isdigit(static_cast<unsigned char>(c))) {
            num += advance();
        } else if (c == '.' && !has_dot && std::isdigit(static_cast<unsigned char>(peek(1)))) {
            has_dot = true;
            num += advance();
        } else {
            break;
        }
    }
    return {TokenType::NUMBER, num, start_line, start_col};
}

Token Lexer::read_string(char quote) {
    int start_line = line_, start_col = col_;
    advance();
    bool multiline = false;
    if (!is_at_end() && peek(0) == quote && peek(1) == quote) {
        advance();
        advance();
        multiline = true;
    }
    std::string out;
    while (!is_at_end()) {
        if (multiline) {
            if (peek(0) == quote && peek(1) == quote && peek(2) == quote) {
                advance();
                advance();
                advance();
                return {TokenType::STRING, out, start_line, start_col};
            }
        } else {
            if (peek() == quote) break;
            if (peek() == '\n') {
                throw LexerError("Nas (String) ma msdodch f sster " + std::to_string(start_line), start_line, start_col);
            }
        }
        if (peek() == '\\') {
            advance();
            if (is_at_end()) break;
            char esc = advance();
            switch (esc) {
                case 'n': out += '\n'; break;
                case 't': out += '\t'; break;
                case '\\': out += '\\'; break;
                case '"': out += '"'; break;
                case '\'': out += '\''; break;
                case 'e': out += '\x1b'; break;
                default: out += esc; break;
            }
        } else {
            out += advance();
        }
    }
    if (is_at_end()) {
        throw LexerError("Nas (String) ma msdodch f sster " + std::to_string(start_line), start_line, start_col);
    }
    advance();
    return {TokenType::STRING, out, start_line, start_col};
}

Token Lexer::read_identifier_or_keyword() {
    int start_line = line_, start_col = col_;
    std::string id;
    while (!is_at_end()) {
        unsigned char c = static_cast<unsigned char>(peek());
        if (std::isalnum(c) || c == '_') {
            id += advance();
        } else {
            break;
        }
    }
    auto it = kKeywords.find(id);
    if (it != kKeywords.end()) return {it->second, id, start_line, start_col};
    return {TokenType::IDENTIFIER, id, start_line, start_col};
}

std::vector<Token> Lexer::tokenize() {
    std::vector<Token> tokens;
    bool at_line_start = true;
    int bracket_depth = 0;

    while (!is_at_end()) {
        if (at_line_start && bracket_depth == 0) {
            int spaces = 0;
            while (!is_at_end()) {
                char c = peek();
                if (c == ' ') { spaces++; advance(); }
                else if (c == '\t') { spaces += 4; advance(); }
                else if (c == '\r') { advance(); }
                else break;
            }
            if (is_at_end()) break;
            if (peek() == '\n') { advance(); continue; }
            if (peek() == '#') {
                skip_comment();
                if (!is_at_end() && peek() == '\n') advance();
                continue;
            }

            int current_indent = indent_stack_.back();
            if (spaces > current_indent) {
                indent_stack_.push_back(spaces);
                tokens.push_back({TokenType::INDENT, "", line_, 1});
            } else if (spaces < current_indent) {
                while (!indent_stack_.empty() && indent_stack_.back() > spaces) {
                    indent_stack_.pop_back();
                    tokens.push_back({TokenType::DEDENT, "", line_, 1});
                }
                if (indent_stack_.empty() || indent_stack_.back() != spaces) {
                    throw LexerError("Khata f l-masafat (Indentation) f sster " + std::to_string(line_), line_, 1);
                }
            }
            at_line_start = false;
        }

        if (is_at_end()) break;
        char c = peek();

        if (c == ' ' || c == '\t' || c == '\r') { advance(); continue; }
        if (c == '#') { skip_comment(); continue; }
        if (c == '\n') {
            int ln = line_, cl = col_;
            advance();
            if (bracket_depth == 0) {
                if (!tokens.empty() && tokens.back().type != TokenType::NEWLINE &&
                    tokens.back().type != TokenType::INDENT && tokens.back().type != TokenType::DEDENT) {
                    tokens.push_back({TokenType::NEWLINE, "\\n", ln, cl});
                }
                at_line_start = true;
            }
            continue;
        }

        if (std::isdigit(static_cast<unsigned char>(c))) { tokens.push_back(read_number()); continue; }
        if (c == '"' || c == '\'') { tokens.push_back(read_string(c)); continue; }
        if (std::isalpha(static_cast<unsigned char>(c)) || c == '_') {
            tokens.push_back(read_identifier_or_keyword());
            continue;
        }

        int ln = line_, cl = col_;
        advance();
        switch (c) {
            case '+': if (peek() == '=') { advance(); tokens.push_back({TokenType::PLUS_ASSIGN, "+=", ln, cl}); } else tokens.push_back({TokenType::PLUS, "+", ln, cl}); break;
            case '-': if (peek() == '=') { advance(); tokens.push_back({TokenType::MINUS_ASSIGN, "-=", ln, cl}); } else tokens.push_back({TokenType::MINUS, "-", ln, cl}); break;
            case '*': if (peek() == '=') { advance(); tokens.push_back({TokenType::STAR_ASSIGN, "*=", ln, cl}); } else tokens.push_back({TokenType::STAR, "*", ln, cl}); break;
            case '/': if (peek() == '=') { advance(); tokens.push_back({TokenType::SLASH_ASSIGN, "/=", ln, cl}); } else tokens.push_back({TokenType::SLASH, "/", ln, cl}); break;
            case '%': tokens.push_back({TokenType::PERCENT, "%", ln, cl}); break;
            case '(': bracket_depth++; tokens.push_back({TokenType::LPAREN, "(", ln, cl}); break;
            case ')': if (bracket_depth > 0) bracket_depth--; tokens.push_back({TokenType::RPAREN, ")", ln, cl}); break;
            case '[': bracket_depth++; tokens.push_back({TokenType::LBRACKET, "[", ln, cl}); break;
            case ']': if (bracket_depth > 0) bracket_depth--; tokens.push_back({TokenType::RBRACKET, "]", ln, cl}); break;
            case '{': bracket_depth++; tokens.push_back({TokenType::LBRACE, "{", ln, cl}); break;
            case '}': if (bracket_depth > 0) bracket_depth--; tokens.push_back({TokenType::RBRACE, "}", ln, cl}); break;
            case ':': tokens.push_back({TokenType::COLON, ":", ln, cl}); break;
            case ',': tokens.push_back({TokenType::COMMA, ",", ln, cl}); break;
            case '.': tokens.push_back({TokenType::DOT, ".", ln, cl}); break;
            case '=':
                if (peek() == '=') { advance(); tokens.push_back({TokenType::EQ, "==", ln, cl}); }
                else tokens.push_back({TokenType::ASSIGN, "=", ln, cl});
                break;
            case '!':
                if (peek() == '=') { advance(); tokens.push_back({TokenType::NEQ, "!=", ln, cl}); }
                else throw LexerError("Ramz ghir mafhoum '!' f sster " + std::to_string(ln), ln, cl);
                break;
            case '<':
                if (peek() == '=') { advance(); tokens.push_back({TokenType::LTE, "<=", ln, cl}); }
                else tokens.push_back({TokenType::LT, "<", ln, cl});
                break;
            case '>':
                if (peek() == '=') { advance(); tokens.push_back({TokenType::GTE, ">=", ln, cl}); }
                else tokens.push_back({TokenType::GT, ">", ln, cl});
                break;
            default:
                throw LexerError(std::string("Ramz ghir mafhoum '") + c + "' f sster " + std::to_string(ln), ln, cl);
        }
    }

    if (!tokens.empty() && tokens.back().type != TokenType::NEWLINE && tokens.back().type != TokenType::DEDENT) {
        tokens.push_back({TokenType::NEWLINE, "\\n", line_, col_});
    }
    while (indent_stack_.size() > 1) {
        indent_stack_.pop_back();
        tokens.push_back({TokenType::DEDENT, "", line_, col_});
    }
    tokens.push_back({TokenType::END_OF_FILE, "", line_, col_});
    return tokens;
}

}  // namespace lailang