// Type parser: `int`, `List<int>`, `opt<string>`, `T[]`, function type `bool(int)`.
// Type arguments appear only in type position, never in expressions (DECIDED in issue #311 step 3).
#include "frontend/FrontendMutation.h"
#include "frontend/Parser.h"
#include "support/CompilerMutation.h"

namespace saqut::frontend {

const SyntaxNode *Parser::parseType(bool allowFunctionType) {
    DepthScope depth(*this);
    size_t begin = current().span.begin;
    if (!depth.ok())
        return makeMissing();
    const bool weakType = at(TokenKind::Weak) && lookahead(1).kind == TokenKind::Less; // `weak<T>`
    if (at(TokenKind::Weak) && !weakType) {
        if (frontendMutation() != 51) // mutation 51: `weak` ignored silently
            error(DiagnosticCode::UnsupportedSyntax, spanOf(current()),
                  // mutation 625: the old message of `weak Node`
                  compilerMutation() == 625
                      ? "`weak` references are not supported yet; the modifier is ignored"
                      : "the type is written `weak<Node>`; the modifier is ignored",
                  "write the type as `weak<Node>`, not `weak Node`");
        advance();
    }
    SyntaxNode *named = nullptr;
    if (weakType || isTypeKeyword(current().kind) || at(TokenKind::Void) ||
        at(TokenKind::Identifier)) {
        Token name = advance();
        named = makeNodeSpan(NodeKind::NamedType, name.span, name.text);
        if (at(TokenKind::Less))
            parseTypeArguments(named);
    } else {
        error(DiagnosticCode::ExpectedType, spanOf(current()),
              "a type was expected, found: " + describe(current()));
        return makeMissing();
    }
    const SyntaxNode *type = named;
    for (;;) {
        size_t mark = progressMark();
        if (at(TokenKind::LeftBracket) && lookahead(1).kind == TokenKind::RightBracket) {
            advance();
            advance();
            SyntaxNode *array = makeNode(NodeKind::ArrayType, begin);
            array->children = {type};
            type = array;
        } else if (allowFunctionType && at(TokenKind::LeftParen)) {
            advance();
            SyntaxNode *function = makeNode(NodeKind::FunctionType, begin);
            function->children.push_back(type);
            if (!at(TokenKind::RightParen)) {
                do {
                    function->children.push_back(parseType());
                } while (accept(TokenKind::Comma));
            }
            expect(TokenKind::RightParen, "function type closing");
            function->span = spanFrom(begin);
            type = function;
        } else {
            break;
        }
        ensureProgress(mark);
    }
    return type;
}

// `<type, type>`: the lexer emits `>` as a single character, so `>>` is already split in two.
const SyntaxNode *Parser::parseTypeArguments(SyntaxNode *named) {
    advance(); // <
    do {
        named->children.push_back(parseType());
    } while (accept(TokenKind::Comma));
    // `Box<int>= v`: the lexer reads `>=`; here it is the closing `>` and the `=` after it
    if (at(TokenKind::GreaterEqual) && compilerMutation() != 763) // mutation 763: not split
        splitGreaterEqual();
    expect(TokenKind::Greater, "type argument closing `>`");
    named->span = spanFrom(named->span.begin);
    return named;
}

} // namespace saqut::frontend
