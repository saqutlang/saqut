// Lexer core: token dispatch, trivia (whitespace/comments), identifiers, operators (issue #311 step
// 2). Numbers live in LexerNumber.cpp, strings in LexerString.cpp.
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

// Ordered longest first for longest-match lexing. There is no `>>` token: `>` is always a single
// character.
constexpr OperatorSpelling kOperators[] = {
    {"...", TokenKind::Ellipsis},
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

// Spellings that are not in the language but are common: each gets its own diagnostic and an Error
// token (step 2).
struct UnsupportedOperator {
    std::string_view text;
    DiagnosticCode code;
    std::string_view message;
    std::string_view suggestion;
};

constexpr UnsupportedOperator kUnsupportedOperators[] = {
    {"===", DiagnosticCode::UnknownOperator, "there is no `===` operator", "use `==`"},
    {"++", DiagnosticCode::UnsupportedSyntax, "there is no `++` operator", "use `+= 1`"},
    {"--", DiagnosticCode::UnsupportedSyntax, "there is no `--` operator", "use `-= 1`"},
    {"->", DiagnosticCode::UnknownOperator, "there is no `->` operator",
     "a function type is written as `bool(int)`"},
    {"=>", DiagnosticCode::UnknownOperator, "there is no `=>` operator",
     "a lambda is written as `Type(name : type) { ... }`"},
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
        // Guard: every call advances at least 1 byte; even if some path did not advance, the stream
        // still ends.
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
    // `///` is a documentation comment; `////` is an ordinary comment (so divider lines are not
    // treated as docs).
    token.documentation = token.text.starts_with("///") && !token.text.starts_with("////");
    if (frontendMutation() == 16)
        token.documentation = false;
    return token;
}

// Nested `/* */`: a depth counter (no recursion, so deep input cannot overflow the stack).
Token Lexer::lexBlockComment() {
    size_t begin = position_;
    position_ += 2;
    size_t depth = 1;
    while (depth > 0) {
        int c = peek();
        if (c < 0) {
            report(DiagnosticCode::UnterminatedBlockComment, begin, begin + 2,
                   "unterminated `/*` comment; `*/` expected", "close the comment with `*/`");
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
        if (unsupported.text[0] != rest[0] || !rest.starts_with(unsupported.text))
            continue;
        position_ += unsupported.text.size();
        report(unsupported.code, begin, position_, std::string(unsupported.message),
               std::string(unsupported.suggestion));
        return make(TokenKind::Error, begin);
    }
    for (const OperatorSpelling &spelling : kOperators) {
        if (spelling.text[0] != rest[0] || !rest.starts_with(spelling.text))
            continue;
        // Mutation 17: `??` lexed as two `?` instead of the longest match.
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

// Unknown byte/character: a whole UTF-8 character is one Error token; advances at least 1 byte.
// Invalid UTF-8 and NUL were already diagnosed in SourceFile::load, so they are not repeated here.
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
    position_ += frontendMutation() == 20 ? 0 : length; // mutation 20: does not advance
    if (c == 0) {
        // NUL: load already reported it.
    } else if (c == '\'') {
        report(DiagnosticCode::UnsupportedSyntax, begin, position_,
               "there is no `char` literal; `'` cannot be used",
               "use a string for a single-character value");
    } else if (c >= 0x80) {
        report(DiagnosticCode::UnexpectedCharacter, begin, position_,
               "only ASCII characters are allowed in identifiers and operators; unexpected "
               "character",
               "non-ASCII characters may appear only inside strings and comments");
    } else {
        report(DiagnosticCode::UnexpectedCharacter, begin, position_,
               "unexpected character `" + std::string(text_.substr(begin, 1)) + "`");
    }
    return make(TokenKind::Error, begin);
}

// `perToken`: the bytes of source for which room is made, so that the vector rarely grows.
static std::vector<Token> lexStream(const SourceFile &file, DiagnosticSink &sink, bool trivia,
                                    size_t perToken) {
    Lexer lexer(file, sink);
    std::vector<Token> tokens;
    tokens.reserve(file.size() / perToken + 1);
    for (;;) {
        Token token = lexer.next();
        bool end = token.kind == TokenKind::EndOfFile;
        if (trivia || !token.isTrivia())
            tokens.push_back(token);
        if (end)
            break;
    }
    return tokens;
}

std::vector<Token> lexAll(const SourceFile &file, DiagnosticSink &sink) {
    return lexStream(file, sink, true, 3);
}

std::vector<Token> lexSignificant(const SourceFile &file, DiagnosticSink &sink) {
    return lexStream(file, sink, false, 6);
}

} // namespace saqut::frontend
