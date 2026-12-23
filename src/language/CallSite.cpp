// See CallSite.h.
#include "language/CallSite.h"

#include "frontend/Lexer.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cctype>

namespace saqut::language {

using frontend::Token;
using frontend::TokenKind;

namespace {

bool isWord(const Token &token) {
    return !token.text.empty() && (std::isalpha(static_cast<unsigned char>(token.text.front())) ||
                                   token.text.front() == '_');
}

struct Open {
    TokenKind kind;
    size_t token;      // its index
    size_t commas = 0; // directly inside it
};

// The words after which `name(` is a call and not a declaration of `name`.
bool beginsExpression(std::string_view word) {
    static constexpr std::string_view kWords[] = {"return", "yield", "new",   "as",   "else",
                                                  "spawn",  "case",  "catch", "copy", "share"};
    return std::find(std::begin(kWords), std::end(kWords), word) != std::end(kWords);
}

// `end` is a `>`: the index of the `<` that opens it when only type syntax lies between, else
// `tokens.size()`.
size_t typeArgumentsStart(const std::vector<Token> &tokens, size_t end) {
    int depth = 0;
    for (size_t i = end + 1; i-- > 0;) {
        TokenKind kind = tokens[i].kind;
        if (kind == TokenKind::Greater)
            ++depth;
        else if (kind == TokenKind::Less) {
            if (--depth == 0)
                return i;
        } else if (!isWord(tokens[i]) && kind != TokenKind::Comma &&
                   kind != TokenKind::LeftBracket && kind != TokenKind::RightBracket)
            break;
    }
    return tokens.size();
}

// The call whose `(` is token `open`; false when it opens something else.
bool callAt(const std::vector<Token> &tokens, size_t open, CallSite &call) {
    if (open == 0)
        return false;
    size_t name = open - 1;
    if (tokens[name].kind == TokenKind::Greater) { // `channel<int>(`, `new Box<int>(`
        size_t start = typeArgumentsStart(tokens, name);
        if (start == tokens.size() || start == 0)
            return false;
        name = start - 1;
    }
    TokenKind kind = tokens[name].kind;
    bool member = name > 0 && tokens[name - 1].kind == TokenKind::Dot; // `Color.from(`
    if (kind != TokenKind::Identifier && kind != TokenKind::Super && kind != TokenKind::Weak &&
        !(member && isWord(tokens[name])))
        return false;
    call.name = std::string(tokens[name].text);
    call.nameBegin = tokens[name].span.begin;
    call.nameEnd = tokens[name].span.end;
    call.kind = kind == TokenKind::Super ? CallSite::Kind::Super : CallSite::Kind::Name;
    if (name == 0)
        return true;
    const Token &before = tokens[name - 1];
    if (before.kind == TokenKind::Dot)
        call.kind = CallSite::Kind::Member;
    else if (before.kind == TokenKind::New)
        call.kind = CallSite::Kind::New;
    else if (isWord(before))
        return beginsExpression(before.text); // else `int name(`: a declaration
    else if (before.kind == TokenKind::RightBracket)
        return false; // `int[] name(`
    else if (before.kind == TokenKind::Greater)
        return typeArgumentsStart(tokens, name - 1) == tokens.size(); // `opt<int> name(`
    return true;
}

void closeTo(std::vector<Open> &stack, TokenKind opener) {
    auto match = std::find_if(stack.rbegin(), stack.rend(),
                              [&](const Open &open) { return open.kind == opener; });
    if (match != stack.rend())
        stack.erase(match.base() - 1, stack.end());
}

} // namespace

std::vector<CallSite> callsAround(const frontend::SourceFile &file, size_t offset) {
    // only what stands before the cursor: an unterminated string is one token
    frontend::SourceFile head("signature",
                              std::string(file.text().substr(0, std::min(offset, file.size()))));
    frontend::DiagnosticSink sink;
    std::vector<Token> tokens;
    for (const Token &token : frontend::lexAll(head, sink))
        if (!token.isTrivia() && token.kind != TokenKind::EndOfFile)
            tokens.push_back(token);

    std::vector<Open> stack;
    for (size_t i = 0; i < tokens.size(); ++i) {
        switch (tokens[i].kind) {
        case TokenKind::LeftParen:
        case TokenKind::LeftBracket:
        case TokenKind::LeftBrace:
            stack.push_back({tokens[i].kind, i});
            break;
        case TokenKind::RightParen:
            closeTo(stack, TokenKind::LeftParen);
            break;
        case TokenKind::RightBracket:
            closeTo(stack, TokenKind::LeftBracket);
            break;
        case TokenKind::RightBrace:
            closeTo(stack, TokenKind::LeftBrace);
            break;
        case TokenKind::Semicolon: // a statement ended: what it left open was never closed
            while (!stack.empty() && stack.back().kind != TokenKind::LeftBrace &&
                   compilerMutation() != 548) // mutation 548: an open call outlives its statement
                stack.pop_back();
            break;
        case TokenKind::Comma:
            if (compilerMutation() == 549) { // mutation 549: commas of arrays and blocks count
                for (Open &open : stack)
                    ++open.commas;
            } else if (!stack.empty()) {
                ++stack.back().commas; // read for parentheses only
            }
            break;
        case TokenKind::Less: { // `f(new Pair<int, int>(`: those commas separate types
            bool generic = i >= 2 && tokens[i - 2].kind == TokenKind::New;
            generic = generic ||
                      (i >= 1 && (tokens[i - 1].text == "channel" ||
                                  tokens[i - 1].text == "mutex" || tokens[i - 1].text == "atomic"));
            int depth = generic && compilerMutation() != 550 ? 1 : 0; // mutation 550
            while (depth > 0 && ++i < tokens.size()) {
                depth += tokens[i].kind == TokenKind::Less;
                depth -= tokens[i].kind == TokenKind::Greater;
                depth -= tokens[i].text == ">>" ? 2 : 0;
            }
            break;
        }
        default:
            break;
        }
    }

    std::vector<CallSite> calls;
    for (size_t i = stack.size(); i-- > 0;) {
        CallSite call;
        if (stack[i].kind == TokenKind::LeftParen && callAt(tokens, stack[i].token, call)) {
            call.argument = stack[i].commas;
            calls.push_back(std::move(call));
        }
    }
    return calls;
}

} // namespace saqut::language
