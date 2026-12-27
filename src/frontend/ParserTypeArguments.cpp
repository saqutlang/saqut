// Explicit type arguments of a generic function call, `name<int, Box<int>>(x)` (DECISIONS.md
// K-157). Comparisons do not chain, so `a < b > (c)` has no other reading. One shape is also two
// comparisons: `f(a < b, c > (d))`. A list with a top level comma that could also be expressions
// (no type keyword, no `[]`, no `>,`) is read as types only when the name is a generic function of
// this file or an imported name.
#include "frontend/Parser.h"
#include "support/CompilerMutation.h"

namespace saqut::frontend {

namespace {

bool isTypeWord(TokenKind kind) {
    return kind == TokenKind::Identifier || kind == TokenKind::Void || isTypeKeyword(kind);
}

// `tokens[at]` is `<`: the index behind the `>` that closes it, 0 when no type list stands there.
// `expressions` answers whether the list could also be read as expressions.
size_t typeListEnd(const std::vector<Token> &tokens, size_t at, bool &expressions) {
    constexpr size_t kLongestList = 512; // bounds the scan of a long `a < b, c < d, ...` list
    size_t angles = 0, parentheses = 0;
    bool comma = false, onlyNames = true;
    for (size_t i = at; i < tokens.size() && i - at < kLongestList; ++i) {
        TokenKind kind = tokens[i].kind;
        if (kind == TokenKind::Less) {
            ++angles;
        } else if (kind == TokenKind::Greater) {
            // `>,` ends no expression
            if (angles > 1 && i + 1 < tokens.size() && tokens[i + 1].kind == TokenKind::Comma)
                onlyNames = false;
            if (--angles == 0) {
                expressions = comma && onlyNames;
                return parentheses == 0 ? i + 1 : 0;
            }
        } else if (kind == TokenKind::LeftParen) { // a function type: `f<int(int)>(g)`
            ++parentheses;
        } else if (kind == TokenKind::RightParen) {
            if (parentheses-- == 0)
                return 0;
        } else if (kind == TokenKind::LeftBracket) {
            if (i + 1 >= tokens.size() || tokens[i + 1].kind != TokenKind::RightBracket)
                return 0;
            onlyNames = false;
        } else if (isTypeWord(kind) || kind == TokenKind::Weak) {
            if (isTypeWord(tokens[i - 1].kind))
                return 0; // two words in a row are not a type list
            onlyNames = onlyNames && kind == TokenKind::Identifier;
        } else if (kind == TokenKind::Comma) {
            comma = comma || (angles == 1 && parentheses == 0);
        } else if (kind != TokenKind::RightBracket) {
            return 0;
        }
    }
    return 0;
}

} // namespace

std::unordered_set<std::string_view> readGenericNames(const std::vector<Token> &tokens) {
    std::unordered_set<std::string_view> names;
    for (size_t i = 0; i < tokens.size(); ++i) {
        if (tokens[i].kind == TokenKind::Import) {
            for (++i;
                 i < tokens.size() && tokens[i].kind != TokenKind::From &&
                 tokens[i].kind != TokenKind::Semicolon && tokens[i].kind != TokenKind::EndOfFile;
                 ++i)
                if (tokens[i].kind == TokenKind::Identifier)
                    names.insert(tokens[i].text);
            continue;
        }
        // `Type name<...>(`: a generic function declaration
        if (i == 0 || i + 1 >= tokens.size() || tokens[i].kind != TokenKind::Identifier ||
            tokens[i + 1].kind != TokenKind::Less)
            continue;
        TokenKind before = tokens[i - 1].kind;
        if (!isTypeWord(before) && before != TokenKind::RightBracket &&
            before != TokenKind::Greater)
            continue;
        size_t angles = 0;
        for (size_t j = i + 1; j + 1 < tokens.size() && tokens[j].kind != TokenKind::Semicolon;
             ++j) {
            if (tokens[j].kind == TokenKind::Less)
                ++angles;
            else if (tokens[j].kind == TokenKind::Greater && --angles == 0) {
                if (tokens[j + 1].kind == TokenKind::LeftParen)
                    names.insert(tokens[i].text);
                break;
            }
        }
    }
    return names;
}

bool Parser::atExplicitTypeArguments(std::string_view name) const {
    bool expressions = false;
    size_t end = typeListEnd(tokens_, position_, expressions);
    if (end == 0 || end >= tokens_.size())
        return false;
    // `Box<int>.empty()`: no comparison goes on with `.`, so this has one reading
    if (tokens_[end].kind == TokenKind::Dot)
        return true;
    if (tokens_[end].kind != TokenKind::LeftParen)
        return false;
    // mutation 970: two comparisons are read as type arguments
    return !expressions || genericNames_.count(name) != 0 || compilerMutation() == 970;
}

// The types become the children of the name; the name's span covers them.
const SyntaxNode *Parser::parseExplicitTypeArguments(const SyntaxNode *name) {
    SyntaxNode *generic = makeNodeSpan(NodeKind::Name, name->span, name->text);
    parseTypeArguments(generic);
    return at(TokenKind::Dot) ? generic : parseCallArguments(generic);
}

} // namespace saqut::frontend
