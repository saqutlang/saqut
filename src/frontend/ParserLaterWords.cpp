// The words kept for later (DECISIONS.md K-150) inside an expression: each is reported once and
// what stands around it is read on, so that the statement needs no second diagnostic.
#include "frontend/Parser.h"
#include "frontend/ReservedWordHints.h"
#include "support/CompilerMutation.h"

namespace saqut::frontend {

namespace {

bool endsExpression(TokenKind kind) {
    return kind == TokenKind::Semicolon || kind == TokenKind::Comma ||
           kind == TokenKind::RightParen || kind == TokenKind::RightBracket ||
           kind == TokenKind::RightBrace || kind == TokenKind::EndOfFile;
}

} // namespace

const SyntaxNode *Parser::parseLaterWord() {
    size_t begin = current().span.begin;
    error(DiagnosticCode::UnsupportedSyntax, spanOf(current()),
          skippedMessage("`" + std::string(current().text) + "` is reserved and", current()),
          hintOfCurrent());
    Token word = advance();
    if (word.kind == TokenKind::Match) { // the subject and the arms are not saQut
        if (at(TokenKind::LeftParen))
            skipGroup();
        if (at(TokenKind::LeftBrace))
            skipGroup();
        return makeError(NodeKind::ErrorExpression, begin);
    }
    DepthScope depth(*this); // `await await ...` is recursive
    if (!depth.ok() || endsExpression(current().kind))
        return makeError(NodeKind::ErrorExpression, begin);
    return parseUnary(); // `await f()`: the operand is ordinary
}

void Parser::skipGroup() {
    size_t nesting = 0;
    do {
        TokenKind kind = advance().kind;
        if (kind == TokenKind::LeftParen || kind == TokenKind::LeftBrace)
            ++nesting;
        else if (kind == TokenKind::RightParen || kind == TokenKind::RightBrace)
            --nesting;
    } while (nesting > 0 && !atEnd());
}

bool Parser::atTypeTest() const {
    return (at(TokenKind::Is) || at(TokenKind::Instanceof)) && !current().newlineBefore;
}

const SyntaxNode *Parser::parseTypeTest(const SyntaxNode *operand) {
    error(DiagnosticCode::UnsupportedSyntax, spanOf(current()),
          skippedMessage("`" + std::string(current().text) + "` is reserved and", current()),
          hintOfCurrent());
    advance();
    if (at(TokenKind::Identifier) || at(TokenKind::Void) || isTypeKeyword(current().kind))
        parseType(false);
    else
        accept(TokenKind::Null);
    return operand;
}

} // namespace saqut::frontend
