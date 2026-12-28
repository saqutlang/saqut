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

bool isDeclarationWord(TokenKind kind) {
    return kind == TokenKind::Let || kind == TokenKind::Const || kind == TokenKind::As ||
           kind == TokenKind::Class || kind == TokenKind::Struct || kind == TokenKind::Enum ||
           kind == TokenKind::Interface;
}

// After one of these a word starts a statement: a return type would stand before a declared name.
bool startsStatement(TokenKind before) {
    return before == TokenKind::RightBrace || before == TokenKind::LeftBrace ||
           before == TokenKind::Semicolon || before == TokenKind::EndOfFile;
}

// Whether the `(` at `open` closes right before a `{`: a function header, not a call.
bool opensFunctionBody(const std::vector<Token> &tokens, size_t open) {
    size_t depth = 0;
    for (size_t i = open; i + 1 < tokens.size(); ++i) {
        if (tokens[i].kind == TokenKind::LeftParen)
            ++depth;
        else if (tokens[i].kind == TokenKind::RightParen && --depth == 0)
            return tokens[i + 1].kind == TokenKind::LeftBrace;
    }
    return false;
}

// Whether the name at `index` stands in the braces of an `import`.
bool isImported(const std::vector<Token> &tokens, size_t index) {
    while (index > 0) {
        TokenKind kind = tokens[--index].kind;
        if (kind == TokenKind::LeftBrace)
            return index > 0 && tokens[index - 1].kind == TokenKind::Import;
        if (kind != TokenKind::Identifier && kind != TokenKind::Comma && kind != TokenKind::As)
            return false;
    }
    return false;
}

} // namespace

std::string_view operatorOrBranchFor(std::string_view word) {
    if (word == "and")
        return "&&";
    if (word == "or")
        return "||";
    if (word == "elif")
        return "else if";
    return {};
}

std::string foreignOperatorHint(std::string_view word) {
    return "`" + std::string(word) + "` is not a saQut keyword: write `" +
           std::string(operatorOrBranchFor(word)) + "`";
}

bool declaresWord(const std::vector<Token> &tokens, std::string_view word) {
    for (size_t i = 0; i < tokens.size(); ++i) {
        if (tokens[i].kind != TokenKind::Identifier || tokens[i].text != word)
            continue;
        TokenKind before = i > 0 ? tokens[i - 1].kind : TokenKind::EndOfFile;
        TokenKind after = i + 1 < tokens.size() ? tokens[i + 1].kind : TokenKind::EndOfFile;
        if (isDeclarationWord(before) || after == TokenKind::Colon || isImported(tokens, i) ||
            (after == TokenKind::LeftParen && !startsStatement(before) &&
             opensFunctionBody(tokens, i + 1)))
            return true;
    }
    return false;
}

std::string foreignCallHint(std::string_view function, size_t arguments, std::string_view argument) {
    if (function == "println")
        return "write `print(...)`: it ends the line itself";
    if (function == "len" && arguments == 1)
        return "the length is a member: write `" +
               std::string(argument.empty() ? std::string_view("value") : argument) + ".length`";
    if (function == "parseInt")
        return "write `int.parse(text)`: it returns a `Result<int>`";
    return {};
}

std::string foreignMemberHint(std::string_view type, std::string_view member) {
    struct Other {
        std::string_view member, write;
    };
    static constexpr Other kString[] = {
        {"size", "the length is a member: write `.length`"},
        {"len", "the length is a member: write `.length`"},
        {"substring", "write `.slice(start, stop)`"},
        {"substr", "write `.slice(start, stop)`: the second number is where it stops"},
        {"charAt", "write `.at(index)`"},
        {"toUpperCase", "write `.toUpper()`"},
        {"toLowerCase", "write `.toLower()`"},
        {"includes", "write `.contains(part)`"},
        {"parseInt", "write `int.parse(text)`: it returns a `Result<int>`"},
        {"toBytes", "write `text as byte[]`"},
        {"getBytes", "write `text as byte[]`"},
        {"encode", "write `text as byte[]`"},
    };
    static constexpr Other kArray[] = {
        {"size", "the length is a member: write `.length`"},
        {"len", "the length is a member: write `.length`"},
        {"append", "write `.push(value)`"},
        {"add", "write `.push(value)`"},
        {"includes", "write `.contains(value)`"},
    };
    static constexpr Other kBytes[] = {
        {"decode", "write `bytes as string`"},
        {"asString", "write `bytes as string`"},
        {"toText", "write `bytes as string`"},
        {"getString", "write `bytes as string`"},
    };
    auto find = [&](const auto &table) {
        for (const Other &other : table)
            if (other.member == member)
                return std::string(other.write);
        return std::string();
    };
    if (type == "string")
        return find(kString);
    if (!type.ends_with("[]"))
        return {};
    std::string hint = find(kArray);
    return hint.empty() && type == "byte[]" ? find(kBytes) : hint;
}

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
