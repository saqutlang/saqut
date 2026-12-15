// Tip ayrıştırıcı: `int`, `List<int>`, `opt<string>`, `T[]`, fonksiyon tipi `bool(int)`.
// Tip bağımsız değişkeni yalnız tip yerinde olur; ifadede asla (issue #311 adım 3 KARAR).
#include "frontend/FrontendMutation.h"
#include "frontend/Parser.h"

namespace saqut::frontend {

const SyntaxNode *Parser::parseType(bool allowFunctionType) {
    DepthScope depth(*this);
    size_t begin = current().span.begin;
    if (!depth.ok())
        return makeMissing();
    if (at(TokenKind::Weak)) {
        if (frontendMutation() != 51) // mutation 51: `weak` ignored silently
            error(DiagnosticCode::UnsupportedSyntax, spanOf(current()),
                  "`weak` references are not supported yet; the modifier is ignored");
        advance();
    }
    SyntaxNode *named = nullptr;
    if (isTypeKeyword(current().kind) || at(TokenKind::Void) || at(TokenKind::Identifier)) {
        Token name = advance();
        named = makeNodeSpan(NodeKind::NamedType, name.span, name.text);
        if (at(TokenKind::Less))
            parseTypeArguments(named);
    } else {
        error(DiagnosticCode::ExpectedType, spanOf(current()),
              "tip bekleniyordu, bulunan: " + describe(current()));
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
            expect(TokenKind::RightParen, "fonksiyon tipi kapanışı");
            function->span = file_.span(begin, previousEnd_);
            type = function;
        } else {
            break;
        }
        ensureProgress(mark);
    }
    return type;
}

// `<tip, tip>`: lexer `>`'ı tek karakterli verdiğinden `>>` kendiliğinden ikiye ayrılmıştır.
const SyntaxNode *Parser::parseTypeArguments(SyntaxNode *named) {
    advance(); // <
    do {
        named->children.push_back(parseType());
    } while (accept(TokenKind::Comma));
    expect(TokenKind::Greater, "tip bağımsız değişken kapanışı `>`");
    named->span = file_.span(named->span.begin, previousEnd_);
    return named;
}

} // namespace saqut::frontend
