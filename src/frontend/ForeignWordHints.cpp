// See ForeignWordHints.h.
#include "frontend/ForeignWordHints.h"

#include "support/CompilerMutation.h"

namespace saqut::frontend {

namespace {

// Whether the value behind `=` shows its type itself (L-1.1: a literal or `new T(...)`).
bool showsItsType(const std::vector<Token> &tokens, size_t value) {
    auto at = [&](size_t i) -> const Token & {
        return tokens[i < tokens.size() ? i : tokens.size() - 1];
    };
    if (at(value).kind == TokenKind::New)
        return true;
    if (at(value).kind == TokenKind::Minus)
        ++value;
    TokenKind kind = at(value).kind;
    bool literal =
        kind == TokenKind::IntegerLiteral || kind == TokenKind::StringLiteral ||
        kind == TokenKind::True || kind == TokenKind::False ||
        (kind == TokenKind::DoubleLiteral && at(value).text.find('.') != std::string_view::npos);
    const Token &next = at(value + 1);
    return literal && (next.kind == TokenKind::Semicolon || next.kind == TokenKind::Comma ||
                       next.kind == TokenKind::EndOfFile || next.kind == TokenKind::RightBrace ||
                       next.newlineBefore);
}

} // namespace

std::string_view declarationKeywordFor(std::string_view word) {
    if (word == "var" || word == "auto")
        return "let";
    if (word == "final" || word == "val")
        return "const";
    return {};
}

ForeignDeclarationHint foreignDeclarationHint(std::string_view word,
                                              const std::vector<Token> &tokens, size_t name) {
    auto kindAt = [&](size_t i) { return tokens[i < tokens.size() ? i : tokens.size() - 1].kind; };
    std::string_view keyword = declarationKeywordFor(word);
    bool typed = kindAt(name + 1) == TokenKind::Colon;
    bool initialized = kindAt(name + 1) == TokenKind::Equal;
    if (!typed && !initialized)
        keyword = "let"; // a `const` cannot be without a value
    std::string written = std::string(keyword) + " " + std::string(tokens[name].text);
    // mutation 641: the type is asked for even where the value shows it
    bool needsType =
        !typed && !(initialized && showsItsType(tokens, name + 2) && compilerMutation() != 641);
    if (typed || needsType)
        written += " : type";
    if (initialized || typed)
        written += " = ...";
    return {"`" + std::string(word) + "` is not a saQut keyword: write `" + written + ";`",
            keyword};
}

bool isForeignFunctionWord(std::string_view word) {
    return word == "func" || word == "function" || word == "def";
}

std::string_view foreignFunctionHint() {
    return "a function starts with its return type: `int f(a : int) { ... }`";
}

} // namespace saqut::frontend
