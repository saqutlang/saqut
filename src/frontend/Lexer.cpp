// Lexer çekirdeği: token dağıtımı, trivia (boşluk/yorum), tanımlayıcı, operatör (issue #311 adım
// 2). Sayılar LexerNumber.cpp'de, stringler LexerString.cpp'de.
#include "frontend/Lexer.h"

#include "frontend/FrontendMutation.h"
#include "frontend/Utf8.h"

namespace saqut::frontend {

namespace {

bool isIdentifierStart(int c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
bool isDigit(int c) { return c >= '0' && c <= '9'; }
bool isIdentifierPart(int c) { return isIdentifierStart(c) || isDigit(c); }
bool isWhitespace(int c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

struct OperatorSpelling {
    std::string_view text;
    TokenKind kind;
};

// En uzun eşleşme için uzundan kısaya sıralı. `>>` yoktur: `>` tek karakterli token.
constexpr OperatorSpelling kOperators[] = {
    {"<<", TokenKind::ShiftLeft},
    {"&&", TokenKind::AmpersandAmpersand},
    {"||", TokenKind::PipePipe},
    {"==", TokenKind::EqualEqual},
    {"!=", TokenKind::BangEqual},
    {"<=", TokenKind::LessEqual},
    {">=", TokenKind::GreaterEqual},
    {"+=", TokenKind::PlusEqual},
    {"-=", TokenKind::MinusEqual},
    {"*=", TokenKind::StarEqual},
    {"/=", TokenKind::SlashEqual},
    {"%=", TokenKind::PercentEqual},
    {"??", TokenKind::QuestionQuestion},
    {"+", TokenKind::Plus},
    {"-", TokenKind::Minus},
    {"*", TokenKind::Star},
    {"/", TokenKind::Slash},
    {"%", TokenKind::Percent},
    {"&", TokenKind::Ampersand},
    {"|", TokenKind::Pipe},
    {"^", TokenKind::Caret},
    {"~", TokenKind::Tilde},
    {"!", TokenKind::Bang},
    {"<", TokenKind::Less},
    {">", TokenKind::Greater},
    {"=", TokenKind::Equal},
    {".", TokenKind::Dot},
    {",", TokenKind::Comma},
    {";", TokenKind::Semicolon},
    {":", TokenKind::Colon},
    {"(", TokenKind::LeftParen},
    {")", TokenKind::RightParen},
    {"{", TokenKind::LeftBrace},
    {"}", TokenKind::RightBrace},
    {"[", TokenKind::LeftBracket},
    {"]", TokenKind::RightBracket},
    {"?", TokenKind::Question},
};

// Dilde olmayan ama yaygın yazımlar: ayrı tanı verilir, hata token'ı döner (adım 2).
struct UnsupportedOperator {
    std::string_view text;
    DiagnosticCode code;
    std::string_view message;
    std::string_view suggestion;
};

constexpr UnsupportedOperator kUnsupportedOperators[] = {
    {"===", DiagnosticCode::UnknownOperator, "`===` operatörü yok", "`==` kullan"},
    {"++", DiagnosticCode::UnsupportedSyntax, "`++` operatörü yok", "`+= 1` kullan"},
    {"--", DiagnosticCode::UnsupportedSyntax, "`--` operatörü yok", "`-= 1` kullan"},
    {"->", DiagnosticCode::UnknownOperator, "`->` operatörü yok",
     "fonksiyon tipi `bool(int)` biçiminde yazılır"},
    {"=>", DiagnosticCode::UnknownOperator, "`=>` operatörü yok",
     "lambda `Tip(isim : tip) { ... }` biçiminde yazılır"},
};

} // namespace

Lexer::Lexer(const SourceFile &file, DiagnosticSink &sink)
    : file_(file), text_(file.text()), sink_(sink) {}

int Lexer::peek(size_t offset) const {
    size_t index = position_ + offset;
    return index < text_.size() ? static_cast<unsigned char>(text_[index]) : -1;
}

Token Lexer::make(TokenKind kind, size_t begin) const {
    Token token;
    token.kind = kind;
    token.span = file_.span(begin, position_);
    token.text = text_.substr(begin, position_ - begin);
    return token;
}

void Lexer::report(DiagnosticCode code, size_t begin, size_t end, std::string message,
                   std::string suggestion) {
    sink_.error(code, file_.span(begin, end), std::move(message), std::move(suggestion));
}

Token Lexer::next() {
    if (position_ >= text_.size()) {
        Token end = make(TokenKind::EndOfFile, text_.size());
        end.newlineBefore = newlineSeen_;
        return end;
    }
    size_t startPosition = position_;
    int c = peek();
    Token token;
    if (isWhitespace(c))
        token = lexWhitespace();
    else if (c == '/' && peek(1) == '/')
        token = lexLineComment();
    else if (c == '/' && peek(1) == '*')
        token = lexBlockComment();
    else if (isIdentifierStart(c))
        token = lexIdentifier();
    else if (isDigit(c) || (c == '.' && isDigit(peek(1))))
        token = lexNumber();
    else if (c == '"')
        token = lexString();
    else
        token = lexOperator();
    if (position_ == startPosition) {
        // Koruma: her çağrı en az 1 bayt ilerler; ilerlemeyen bir yol olsa bile akış biter.
        ++guardTrips_;
        ++position_;
        token = make(TokenKind::Error, startPosition);
    }
    if (token.isTrivia()) {
        if (token.text.find_first_of("\r\n") != std::string_view::npos)
            newlineSeen_ = true;
    } else {
        token.newlineBefore = newlineSeen_ && frontendMutation() != 13;
        newlineSeen_ = false;
    }
    return token;
}

Token Lexer::lexWhitespace() {
    size_t begin = position_;
    while (isWhitespace(peek()))
        ++position_;
    return make(TokenKind::Whitespace, begin);
}

Token Lexer::lexLineComment() {
    size_t begin = position_;
    while (peek() >= 0 && peek() != '\n' && peek() != '\r')
        ++position_;
    Token token = make(TokenKind::LineComment, begin);
    // `///` belge yorumu; `////` sıradan yorum (neden: ayraç çizgileri belge sayılmasın).
    token.documentation = token.text.starts_with("///") && !token.text.starts_with("////");
    if (frontendMutation() == 16)
        token.documentation = false;
    return token;
}

// İç içe `/* */`: derinlik sayacı (özyineleme yok, derin girdide yığın taşmaz).
Token Lexer::lexBlockComment() {
    size_t begin = position_;
    position_ += 2;
    size_t depth = 1;
    while (depth > 0) {
        int c = peek();
        if (c < 0) {
            report(DiagnosticCode::UnterminatedBlockComment, begin, begin + 2,
                   "kapanmamış `/*` yorumu; `*/` bekleniyordu", "yorumu `*/` ile kapat");
            break;
        }
        if (c == '/' && peek(1) == '*') {
            if (frontendMutation() != 9)
                ++depth;
            position_ += 2;
        } else if (c == '*' && peek(1) == '/') {
            --depth;
            position_ += 2;
        } else {
            ++position_;
        }
    }
    return make(TokenKind::BlockComment, begin);
}

Token Lexer::lexIdentifier() {
    size_t begin = position_;
    while (isIdentifierPart(peek()))
        ++position_;
    return make(keywordKind(text_.substr(begin, position_ - begin)), begin);
}

Token Lexer::lexOperator() {
    size_t begin = position_;
    std::string_view rest = text_.substr(position_);
    for (const UnsupportedOperator &unsupported : kUnsupportedOperators) {
        if (!rest.starts_with(unsupported.text))
            continue;
        position_ += unsupported.text.size();
        report(unsupported.code, begin, position_, std::string(unsupported.message),
               std::string(unsupported.suggestion));
        return make(TokenKind::Error, begin);
    }
    for (const OperatorSpelling &spelling : kOperators) {
        if (!rest.starts_with(spelling.text))
            continue;
        // Mutasyon 17: `??` en uzun eşleşme yerine iki `?`.
        if (frontendMutation() == 17 && spelling.kind == TokenKind::QuestionQuestion)
            continue;
        position_ += spelling.text.size();
        Token token = make(spelling.kind, begin);
        if (spelling.kind == TokenKind::Greater)
            token.joinedGreater = peek() == '>' && frontendMutation() != 12;
        return token;
    }
    return lexUnexpected();
}

// Tanınmayan bayt/karakter: bütün UTF-8 karakter tek hata token'ıdır; en az 1 bayt ilerler.
// Geçersiz UTF-8 ve NUL için tanı SourceFile::load'da verilmiştir, burada tekrarlanmaz.
Token Lexer::lexUnexpected() {
    size_t begin = position_;
    int c = peek();
    size_t length = utf8SequenceLength(text_, position_);
    if (length == 0) {
        length = 1;
        while (position_ + length < text_.size() &&
               (static_cast<unsigned char>(text_[position_ + length]) & 0xC0) == 0x80)
            ++length;
        position_ += length;
        return make(TokenKind::Error, begin);
    }
    position_ += frontendMutation() == 20 ? 0 : length; // mutasyon 20: ilerlemez
    if (c == 0) {
        // NUL: load tanıladı.
    } else if (c == '\'') {
        report(DiagnosticCode::UnsupportedSyntax, begin, position_,
               "`char` sabiti yok; `'` kullanılamaz", "tek karakterlik değer için string kullan");
    } else if (c >= 0x80) {
        report(DiagnosticCode::UnexpectedCharacter, begin, position_,
               "tanımlayıcı ve operatörlerde yalnız ASCII karakter kullanılır; beklenmeyen "
               "karakter",
               "ASCII dışı karakter yalnız string ve yorum içinde olabilir");
    } else {
        report(DiagnosticCode::UnexpectedCharacter, begin, position_,
               "beklenmeyen karakter `" + std::string(text_.substr(begin, 1)) + "`");
    }
    return make(TokenKind::Error, begin);
}

std::vector<Token> lexAll(const SourceFile &file, DiagnosticSink &sink) {
    Lexer lexer(file, sink);
    std::vector<Token> tokens;
    for (;;) {
        Token token = lexer.next();
        bool end = token.kind == TokenKind::EndOfFile;
        tokens.push_back(token);
        if (end)
            break;
    }
    return tokens;
}

} // namespace saqut::frontend
