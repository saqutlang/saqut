// See ReservedNames.h. A word is a name where its neighbours allow nothing else; the braces and
// parentheses around it say whether that name is a member.
#include "frontend/ReservedNames.h"

#include "frontend/ReservedWordHints.h"
#include "support/CompilerMutation.h"

#include <string>

namespace saqut::frontend {

namespace {

// What a `(`, `[` or `{` opens: only the lists of members matter.
enum class Scope { Members, Enum, Import, Other };

enum class Use { NotAName, BareName, MemberName };

// The scope opened by the `{` at `brace`, inside `outer`: the words of its header say which.
Scope scopeOfBrace(const std::vector<Token> &tokens, size_t brace, Scope outer) {
    if (outer == Scope::Members && brace > 0) { // `public { ... }`, a group of members
        TokenKind before = tokens[brace - 1].kind;
        if (before == TokenKind::Public || before == TokenKind::Private ||
            before == TokenKind::Protected)
            return Scope::Members;
    }
    for (size_t index = brace; index-- > 0;) {
        switch (tokens[index].kind) {
        case TokenKind::Class:
        case TokenKind::Struct:
        case TokenKind::Interface:
            return Scope::Members;
        case TokenKind::Enum:
            return Scope::Enum;
        case TokenKind::Import:
            return Scope::Import;
        case TokenKind::Semicolon:
        case TokenKind::LeftBrace:
        case TokenKind::RightBrace:
        case TokenKind::LeftParen:
        case TokenKind::RightParen:
        case TokenKind::Equal:
            return Scope::Other;
        default:
            break;
        }
    }
    return Scope::Other;
}

// The last token of a type as it stands in front of the name it declares.
bool endsType(TokenKind kind) {
    return kind == TokenKind::Identifier || kind == TokenKind::Void || isTypeKeyword(kind) ||
           kind == TokenKind::RightBracket || kind == TokenKind::Greater;
}

// `{ match = 1 }`: a `,` or the `}` ends the value before a `;` could.
bool isLiteralField(const std::vector<Token> &tokens, size_t index) {
    TokenKind previous = tokens[index - 1].kind;
    if ((previous != TokenKind::LeftBrace && previous != TokenKind::Comma) ||
        tokens[index + 1].kind != TokenKind::Equal)
        return false;
    size_t nesting = 0;
    for (size_t at = index + 2; tokens[at].kind != TokenKind::EndOfFile; ++at) {
        TokenKind kind = tokens[at].kind;
        if (kind == TokenKind::LeftParen || kind == TokenKind::LeftBracket ||
            kind == TokenKind::LeftBrace) {
            ++nesting;
        } else if (kind == TokenKind::RightParen || kind == TokenKind::RightBracket ||
                   kind == TokenKind::RightBrace) {
            if (nesting-- == 0)
                return kind == TokenKind::RightBrace;
        } else if (nesting == 0 && (kind == TokenKind::Comma || kind == TokenKind::Semicolon)) {
            return kind == TokenKind::Comma;
        }
    }
    return false;
}

Use useOf(const std::vector<Token> &tokens, size_t index, Scope scope) {
    TokenKind previous = index == 0 ? TokenKind::EndOfFile : tokens[index - 1].kind;
    TokenKind next = tokens[index + 1].kind; // the last token is EndOfFile, never a word
    switch (previous) {
    case TokenKind::Dot:
        return Use::NotAName; // the parser reads the member itself
    case TokenKind::Let:
    case TokenKind::Const:
    case TokenKind::Class:
    case TokenKind::Struct:
    case TokenKind::Enum:
    case TokenKind::Interface:
    case TokenKind::As:
    case TokenKind::Catch:
        return Use::BareName;
    case TokenKind::LeftParen: // `catch (e)`
        if (index >= 2 && tokens[index - 2].kind == TokenKind::Catch)
            return Use::BareName;
        break;
    case TokenKind::Less: // a type parameter
        if (next == TokenKind::Greater || next == TokenKind::Comma || next == TokenKind::Colon)
            return Use::BareName;
        break;
    default:
        break;
    }
    if (scope == Scope::Import)
        return Use::BareName;
    if (scope == Scope::Enum)
        return previous == TokenKind::LeftBrace || previous == TokenKind::Comma ? Use::MemberName
                                                                                : Use::NotAName;
    bool member = scope == Scope::Members;
    if (next == TokenKind::Colon)
        return previous == TokenKind::Case ? Use::NotAName
               : member                    ? Use::MemberName
                                           : Use::BareName;
    bool typed = !tokens[index].newlineBefore &&
                 (endsType(previous) || (member && previous == TokenKind::RightParen));
    if (typed &&
        (next == TokenKind::LeftParen || next == TokenKind::Equal || next == TokenKind::Semicolon))
        return member ? Use::MemberName : Use::BareName;
    if (index > 0 && isLiteralField(tokens, index))
        return Use::MemberName;
    return Use::NotAName;
}

// A word of the language (not of K-150) standing where only a declared name can stand. No program
// that compiles has one there, so reading it as a name changes no program.
bool isKeywordName(const std::vector<Token> &tokens, size_t index, Scope scope, bool topLevel) {
    TokenKind kind = tokens[index].kind;
    TokenKind previous = index == 0 ? TokenKind::EndOfFile : tokens[index - 1].kind;
    TokenKind next = tokens[index + 1].kind;
    switch (previous) {
    case TokenKind::Dot:
        return false;
    case TokenKind::Let:
    case TokenKind::Const:
    case TokenKind::Class:
    case TokenKind::Struct:
    case TokenKind::Enum:
    case TokenKind::Interface:
        return true;
    default:
        break;
    }
    // `void copy(self : T, ...)` at file level: a member of `buffer` (K-198). Only std may write a
    // `self` parameter, so no user program gets a function of this name.
    if (kind == TokenKind::Copy && topLevel && next == TokenKind::LeftParen &&
        tokens[index + 2].text == "self" &&
        compilerMutation() != 1455) // mutation 1455: std cannot declare `copy`
        return false;
    bool literal = kind == TokenKind::True || kind == TokenKind::False || kind == TokenKind::Null;
    bool listed = previous == TokenKind::LeftParen || previous == TokenKind::Comma ||
                  previous == TokenKind::Ellipsis; // `case false, true:` lists values
    if (next == TokenKind::Colon && !literal && (listed || scope == Scope::Members))
        return true; // a parameter or a field
    // `Type name(`: only at file level and among members, where no expression can stand
    return (topLevel || scope == Scope::Members) && next == TokenKind::LeftParen && index > 0 &&
           !tokens[index].newlineBefore && endsType(previous);
}

// Whether this later use of a keyword that was declared as a name means that name: only where the
// keyword itself could not be written.
bool isUseOfKeywordName(const std::vector<Token> &tokens, size_t index, bool function) {
    TokenKind kind = tokens[index].kind;
    TokenKind previous = index == 0 ? TokenKind::EndOfFile : tokens[index - 1].kind;
    switch (kind) {
    case TokenKind::This:
    case TokenKind::True:
    case TokenKind::False:
    case TokenKind::Null:
    case TokenKind::Return:
    case TokenKind::Break:
    case TokenKind::Continue:
    case TokenKind::Else:
        return false;
    default:
        break;
    }
    if (isTypeKeyword(kind) && (previous == TokenKind::Colon || previous == TokenKind::As ||
                                previous == TokenKind::Less || previous == TokenKind::New))
        return false;
    switch (tokens[index + 1].kind) {
    case TokenKind::LeftParen:
        return function;
    case TokenKind::Semicolon:
    case TokenKind::RightParen:
    case TokenKind::RightBracket:
    case TokenKind::Comma:
    case TokenKind::Dot:
    case TokenKind::Equal:
    case TokenKind::PlusEqual:
    case TokenKind::MinusEqual:
    case TokenKind::EqualEqual:
    case TokenKind::BangEqual:
    case TokenKind::Less:
    case TokenKind::LessEqual:
    case TokenKind::Plus:
    case TokenKind::Minus:
    case TokenKind::Star:
    case TokenKind::Slash:
        return true;
    default:
        return false;
    }
}

void reportReservedName(const Token &token, std::string hint, DiagnosticSink &sink) {
    sink.error(DiagnosticCode::UnsupportedSyntax, token.span,
               "`" + std::string(token.text) + "` is a reserved word and cannot be a name",
               std::move(hint));
}

} // namespace

bool isLaterWord(TokenKind kind) {
    switch (kind) {
    case TokenKind::Is:
    case TokenKind::Match:
    case TokenKind::Union:
    case TokenKind::Abstract:
    case TokenKind::Constructor:
    case TokenKind::Async:
    case TokenKind::Await:
    case TokenKind::Try:
    case TokenKind::Throw:
    case TokenKind::Finally:
    case TokenKind::Operator:
    case TokenKind::Typeof:
    case TokenKind::Instanceof:
    case TokenKind::Macro:
    case TokenKind::Defer:
        return true;
    default:
        return false;
    }
}

std::unordered_set<TokenKind> readLaterWordNames(std::vector<Token> &tokens, DiagnosticSink &sink) {
    std::unordered_set<TokenKind> bare, members, keywords, functions;
    std::vector<size_t> memberDeclarations, keywordDeclarations;
    std::vector<Scope> scopes;
    for (size_t index = 0; index < tokens.size(); ++index) {
        const Token &token = tokens[index];
        Scope scope = scopes.empty() ? Scope::Other : scopes.back();
        if (token.kind == TokenKind::LeftBrace) {
            scopes.push_back(scopeOfBrace(tokens, index, scope));
        } else if (token.kind == TokenKind::LeftParen || token.kind == TokenKind::LeftBracket) {
            scopes.push_back(Scope::Other);
        } else if ((token.kind == TokenKind::RightBrace || token.kind == TokenKind::RightParen ||
                    token.kind == TokenKind::RightBracket) &&
                   !scopes.empty()) {
            scopes.pop_back();
        }
        if (!isLaterWord(token.kind)) {
            if (token.kind != TokenKind::Identifier && keywordKind(token.text) == token.kind &&
                isKeywordName(tokens, index, scope, scopes.empty())) {
                reportReservedName(token, "the word is reserved: choose another name", sink);
                keywords.insert(token.kind);
                keywordDeclarations.push_back(index);
                if (tokens[index + 1].kind == TokenKind::LeftParen)
                    functions.insert(token.kind);
            }
            continue;
        }
        Use use = useOf(tokens, index, scope);
        if (use == Use::MemberName) {
            members.insert(token.kind);
            memberDeclarations.push_back(index);
        }
        if (use != Use::BareName)
            continue;
        bare.insert(token.kind);
        std::string hint = "the word is reserved: choose another name";
        if (compilerMutation() == 884) // mutation 884: a name is told about the construct
            hint = std::string(reservedWordHint(token.kind));
        reportReservedName(token, std::move(hint), sink);
    }
    for (size_t index = 0; index < tokens.size(); ++index) {
        TokenKind kind = tokens[index].kind;
        if (keywords.count(kind) == 0)
            continue;
        bool afterDot = index > 0 && tokens[index - 1].kind == TokenKind::Dot;
        if (afterDot || isUseOfKeywordName(tokens, index, functions.count(kind) != 0))
            tokens[index].kind = TokenKind::Identifier;
    }
    for (size_t index : keywordDeclarations)
        tokens[index].kind = TokenKind::Identifier;
    for (size_t index : memberDeclarations)
        tokens[index].kind = TokenKind::Identifier;
    if (compilerMutation() == 881) // mutation 881: a reported name stays a reserved word
        return members;
    for (size_t index = 0; index < tokens.size(); ++index)
        if (bare.count(tokens[index].kind) != 0 &&
            (index == 0 || tokens[index - 1].kind != TokenKind::Dot))
            tokens[index].kind = TokenKind::Identifier;
    return members;
}

} // namespace saqut::frontend
