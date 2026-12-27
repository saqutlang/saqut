// See CursorContext.h.
#include "language/CursorContext.h"

#include "frontend/Lexer.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <string_view>
#include <vector>

namespace saqut::language {

using frontend::Token;
using frontend::TokenKind;

namespace {

bool isWordByte(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

std::vector<Token> tokensOf(const frontend::SourceFile &file) {
    frontend::DiagnosticSink sink;
    return frontend::lexAll(file, sink);
}

bool isString(const Token &token) { return !token.text.empty() && token.text.front() == '"'; }

bool isTerminatedString(std::string_view text) {
    if (text.size() < 2 || text.back() != '"')
        return false;
    size_t escapes = 0;
    while (escapes + 2 < text.size() && text[text.size() - 2 - escapes] == '\\')
        ++escapes;
    return escapes % 2 == 0;
}

bool isUnterminated(const Token &token) {
    if (isString(token))
        return !isTerminatedString(token.text);
    return token.text.substr(0, 2) == "/*" &&
           (token.text.size() < 4 || token.text.substr(token.text.size() - 2) != "*/");
}

// The tokens that are not trivia and end at or before `limit`.
std::vector<Token> significantBefore(const std::vector<Token> &tokens, size_t limit) {
    std::vector<Token> result;
    for (const Token &token : tokens)
        if (!token.isTrivia() && token.kind != TokenKind::EndOfFile && token.span.end <= limit)
            result.push_back(token);
    return result;
}

bool isImportListToken(TokenKind kind) {
    return kind == TokenKind::Identifier || kind == TokenKind::Comma ||
           kind == TokenKind::LeftBrace || kind == TokenKind::RightBrace || kind == TokenKind::As ||
           kind == TokenKind::From;
}

// The place after `before`, the tokens in front of the cursor's word.
ImportPlace placeAfter(const std::vector<Token> &before) {
    size_t start = before.size();
    while (start > 0 && isImportListToken(before[start - 1].kind))
        --start;
    if (start == 0 || before[start - 1].kind != TokenKind::Import)
        return ImportPlace::None;
    if (start == before.size())
        return ImportPlace::Nothing;
    bool closed = false;
    for (size_t i = start; i < before.size(); ++i)
        closed = closed || before[i].kind == TokenKind::RightBrace;
    TokenKind last = before.back().kind;
    if (!closed)
        return last == TokenKind::LeftBrace || last == TokenKind::Comma ? ImportPlace::Names
                                                                        : ImportPlace::Nothing;
    if (last == TokenKind::RightBrace)
        return ImportPlace::From;
    return last == TokenKind::From ? ImportPlace::Nothing : ImportPlace::None;
}

size_t wordBegin(std::string_view text, size_t offset) {
    while (offset > 0 && isWordByte(text[offset - 1]))
        --offset;
    return offset;
}

} // namespace

ImportPlace importPlace(const frontend::SourceFile &file, size_t offset) {
    return placeAfter(significantBefore(tokensOf(file), wordBegin(file.text(), offset)));
}

bool afterNew(const frontend::SourceFile &file, size_t offset) {
    std::vector<Token> tokens = tokensOf(file);
    std::vector<Token> before = significantBefore(tokens, wordBegin(file.text(), offset));
    return !before.empty() && before.back().kind == TokenKind::New;
}

bool namesSomethingNew(const frontend::SourceFile &file, size_t offset) {
    std::vector<Token> tokens = tokensOf(file);
    size_t begin = wordBegin(file.text(), offset);
    std::vector<Token> before = significantBefore(tokens, begin);
    if (before.empty())
        return false;
    std::string_view last = before.back().text;
    // another line: the word starts something of its own
    if (file.text().substr(before.back().span.end, begin - before.back().span.end).find('\n') !=
        std::string_view::npos)
        return false;
    if (last == "]") // `int[] name`
        return true;
    if (last.empty() || !isWordByte(last.front()) || (last.front() >= '0' && last.front() <= '9'))
        return false;
    // the words after which a name is used, not declared
    static constexpr std::string_view kUsing[] = {
        "return", "yield",   "new",     "as",        "else",       "spawn",
        "case",   "in",      "extends", "export",    "implements", "copy",
        "share",  "private", "public",  "protected", "virtual",    "override",
        "static"};
    return std::find(std::begin(kUsing), std::end(kUsing), last) == std::end(kUsing);
}

bool inCommentOrString(const frontend::SourceFile &file, size_t offset) {
    for (const Token &token : tokensOf(file)) {
        bool comment = token.kind == TokenKind::LineComment;
        bool open = comment || isUnterminated(token);
        if (compilerMutation() ==
            424) // mutation 424: an unterminated string does not reach its end
            open = comment;
        bool inside = offset > token.span.begin &&
                      (offset < token.span.end || (open && offset == token.span.end));
        if (!inside)
            continue;
        if (comment || token.kind == TokenKind::BlockComment || isString(token) ||
            token.text.substr(0, 2) == "/*")
            return true;
    }
    return false;
}

std::optional<PathString> importPathAt(const frontend::SourceFile &file, size_t offset) {
    std::vector<Token> tokens = tokensOf(file);
    for (const Token &token : tokens) {
        if (!isString(token) || offset <= token.span.begin || offset > token.span.end)
            continue;
        bool terminated = isTerminatedString(token.text);
        if (terminated && offset == token.span.end)
            return std::nullopt;
        std::vector<Token> before = significantBefore(tokens, token.span.begin);
        if (before.empty() || before.back().kind != TokenKind::From ||
            placeAfter(before) != ImportPlace::Nothing)
            return std::nullopt;
        return PathString{token.span.begin + 1, terminated ? token.span.end - 1 : offset,
                          terminated};
    }
    return std::nullopt;
}

} // namespace saqut::language
