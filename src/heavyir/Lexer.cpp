// .hir sözcük çözümleyicisi (Lexer.h). Satır/sütun 1 tabanlıdır; hatalar ParseError ile bildirilir.
#include "heavyir/Lexer.h"

#include <cstring>

namespace saqut::hir::detail {

bool isDigit(char c) { return c >= '0' && c <= '9'; }

namespace {

bool isIdentifierStart(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool isIdentifierChar(char c) { return isIdentifierStart(c) || isDigit(c) || c == '.'; }

int hexValue(char c) {
    if (isDigit(c))
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

class Lexer {
  public:
    explicit Lexer(const std::string &source) : source_(source) {}

    std::vector<Token> run() {
        while (index_ < source_.size())
            lexNext();
        push(TokenKind::Newline, "", line_, column_);
        tokens_.push_back({TokenKind::EndOfFile, "", line_, column_});
        return std::move(tokens_);
    }

  private:
    const std::string &source_;
    std::vector<Token> tokens_;
    size_t index_ = 0;
    unsigned line_ = 1;
    unsigned column_ = 1;

    // Art arda satır sonları ve baştaki satır sonu tek token'a iner
    void push(TokenKind kind, std::string text, unsigned line, unsigned column) {
        bool redundantNewline = kind == TokenKind::Newline &&
                                (tokens_.empty() || tokens_.back().kind == TokenKind::Newline);
        if (redundantNewline)
            return;
        tokens_.push_back({kind, std::move(text), line, column});
    }

    void advance() {
        if (source_[index_] == '\n') {
            ++line_;
            column_ = 1;
        } else {
            ++column_;
        }
        ++index_;
    }

    bool hasNext(size_t offset = 1) const { return index_ + offset < source_.size(); }

    void lexNext() {
        char c = source_[index_];
        unsigned line = line_, column = column_;
        if (c == '\n') {
            push(TokenKind::Newline, "", line, column);
            advance();
        } else if (c == ' ' || c == '\t' || c == '\r') {
            advance();
        } else if (c == ';') {
            while (index_ < source_.size() && source_[index_] != '\n')
                advance();
        } else if (c == '%' || c == '@' || c == '$') {
            lexSigilName(c, line, column);
        } else if (c == '"') {
            lexString(line, column);
        } else if (c == '-' && hasNext() && source_[index_ + 1] == '>') {
            push(TokenKind::Punctuation, "->", line, column);
            advance();
            advance();
        } else if (isDigit(c) || (c == '-' && hasNext() && isDigit(source_[index_ + 1]))) {
            lexNumber(line, column);
        } else if (isIdentifierStart(c)) {
            push(TokenKind::Identifier, takeIdentifierText(), line, column);
        } else if (std::strchr("=,()[]{}:?#<>", c)) {
            push(TokenKind::Punctuation, std::string(1, c), line, column);
            advance();
        } else {
            throw ParseError{line, column, std::string("beklenmeyen karakter '") + c + "'"};
        }
    }

    std::string takeIdentifierText() {
        std::string text;
        while (index_ < source_.size() && isIdentifierChar(source_[index_])) {
            text += source_[index_];
            advance();
        }
        return text;
    }

    // %yerel, $değişken, @global
    void lexSigilName(char sigil, unsigned line, unsigned column) {
        advance();
        std::string text = takeIdentifierText();
        if (text.empty())
            throw ParseError{line, column,
                             std::string("'") + sigil + "' sonrasında isim bekleniyor"};
        TokenKind kind = sigil == '%'   ? TokenKind::Local
                         : sigil == '$' ? TokenKind::Variable
                                        : TokenKind::Global;
        push(kind, text, line, column);
    }

    // "..." içinde \XX iki hane onaltılık bayt; \ sonrası başka karakter olduğu gibi alınır
    void lexString(unsigned line, unsigned column) {
        advance();
        std::string text;
        while (true) {
            if (index_ >= source_.size() || source_[index_] == '\n')
                throw ParseError{line, column, "kapanmamış string"};
            if (source_[index_] == '"') {
                advance();
                break;
            }
            if (source_[index_] == '\\') {
                advance();
                lexEscape(text);
                continue;
            }
            text += source_[index_];
            advance();
        }
        push(TokenKind::String, text, line, column);
    }

    void lexEscape(std::string &text) {
        bool hexPair = hasNext(0) && hasNext() && hexValue(source_[index_]) >= 0 &&
                       hexValue(source_[index_ + 1]) >= 0;
        if (hexPair) {
            text += (char)(hexValue(source_[index_]) * 16 + hexValue(source_[index_ + 1]));
            advance();
            advance();
        } else if (index_ < source_.size()) {
            text += source_[index_];
            advance();
        }
    }

    void lexNumber(unsigned line, unsigned column) {
        std::string text(1, source_[index_]);
        advance();
        while (index_ < source_.size()) {
            char d = source_[index_];
            bool exponentSign =
                (d == '+' || d == '-') && (text.back() == 'e' || text.back() == 'E');
            bool part = isDigit(d) || d == '.' || d == '_' || d == 'e' || d == 'E' || exponentSign;
            if (!part)
                break;
            text += d;
            advance();
        }
        push(TokenKind::Number, text, line, column);
    }
};

} // namespace

std::vector<Token> tokenize(const std::string &source) { return Lexer(source).run(); }

} // namespace saqut::hir::detail
