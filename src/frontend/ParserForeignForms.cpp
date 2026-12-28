// Declarations written as other languages write them (`int x = 5;`, `main() {`): one diagnostic
// that says what saQut writes, and the tree of what was meant so that nothing else is reported.
#include "frontend/ForeignWordHints.h"
#include "frontend/Parser.h"

#include <string>

namespace saqut::frontend {

namespace {

// `String`, `boolean` and their like, as saQut spells them.
std::string saqutTypeName(std::string written) {
    static constexpr std::pair<std::string_view, std::string_view> kNames[] = {
        {"String", "string"}, {"Integer", "int"},   {"boolean", "bool"},
        {"Boolean", "bool"},  {"Double", "double"},
    };
    for (const auto &[other, own] : kNames)
        if (written.starts_with(other) &&
            (written.size() == other.size() || written[other.size()] == '['))
            return std::string(own) + written.substr(other.size());
    return written;
}

} // namespace

bool Parser::headerHasRange() const {
    size_t depth = 0;
    for (size_t i = 0; lookahead(i).kind != TokenKind::EndOfFile; ++i) {
        const Token &token = lookahead(i);
        if (token.kind == TokenKind::LeftParen)
            ++depth;
        else if (token.kind == TokenKind::RightParen && depth-- == 0)
            break;
        else if (token.kind == TokenKind::LeftBrace)
            break;
        else if (token.kind == TokenKind::Error && !token.text.empty() && token.text[0] >= '0' &&
                 token.text[0] <= '9' && token.text.find("..") != std::string_view::npos)
            return true;
    }
    return false;
}

const SyntaxNode *Parser::parseRangeLoop(const Token &keyword, bool isExpression) {
    for (size_t depth = 0; !atEnd() && !at(TokenKind::LeftBrace); advance()) {
        if (at(TokenKind::LeftParen)) {
            ++depth;
        } else if (at(TokenKind::RightParen) && depth-- == 0) {
            advance();
            break;
        }
    }
    SyntaxNode *node = makeNode(isExpression ? NodeKind::ForExpression : NodeKind::ForStatement,
                                keyword.span.begin);
    node->children = {makeMissing(), makeMissing(), makeMissing(), parseBlockOrRecover()};
    node->span = spanFrom(keyword.span.begin);
    return node;
}

// `Type name =`, `Type name;` or `Type name,` on one line: no saQut statement starts like that.
bool Parser::looksLikeTypedVariable() const {
    size_t index = 0;
    if (!skipTypeTokens(index) || lookahead(index - 1).kind == TokenKind::RightParen)
        return false;
    const Token &name = lookahead(index);
    bool generic = lookahead(1).kind == TokenKind::Less; // `a < b > c;` is a comparison
    TokenKind after = lookahead(index + 1).kind;
    return name.kind == TokenKind::Identifier && !name.newlineBefore &&
           declarationKeywordFor(current().text).empty() &&
           (after == TokenKind::Equal ||
            (!generic && (after == TokenKind::Semicolon || after == TokenKind::Comma)));
}

// The `let` that was meant, for the hint: the value is shown when it is short.
std::string Parser::letWrittenFor() const {
    size_t index = 0;
    skipTypeTokens(index);
    auto source = [&](size_t from, size_t to) {
        size_t begin = lookahead(from).span.begin;
        return std::string(file_.text().substr(begin, lookahead(to).span.end - begin));
    };
    std::string written = "let " + std::string(lookahead(index).text) + " : " +
                          saqutTypeName(source(0, index - 1));
    if (lookahead(index + 1).kind != TokenKind::Equal)
        return written + ";";
    size_t last = index + 1;
    while (lookahead(last + 1).kind != TokenKind::Semicolon &&
           lookahead(last + 1).kind != TokenKind::EndOfFile && !lookahead(last + 1).newlineBefore)
        ++last;
    std::string value = last > index + 1 ? source(index + 2, last) : std::string();
    return written + " = " + (value.empty() || value.size() > 40 ? "..." : value) + ";";
}

SyntaxNode *Parser::parseTypedVariable(bool requireSemicolon) {
    size_t begin = current().span.begin;
    error(DiagnosticCode::UnsupportedSyntax, spanOf(current()),
          "a type cannot come before the variable name", "write `" + letWrittenFor() + "`");
    const SyntaxNode *type = parseType();
    SyntaxNode *declaration = makeNode(NodeKind::Let, begin);
    do {
        if (!at(TokenKind::Identifier))
            break;
        Token name = advance();
        const SyntaxNode *initializer = accept(TokenKind::Equal) ? parseExpression() : nullptr;
        size_t start = declaration->children.empty() ? begin : name.span.begin;
        SyntaxNode *declarator = makeNode(NodeKind::Declarator, start, name.text);
        declarator->children.push_back(declaration->children.empty() ? type : makeMissing());
        if (initializer != nullptr)
            declarator->children.push_back(initializer);
        declaration->children.push_back(declarator);
    } while (accept(TokenKind::Comma));
    if (requireSemicolon)
        expectSemicolon();
    declaration->span = spanFrom(begin);
    return declaration;
}

// `name() {` or `name(a : int) {` at file level. `lock (m as x) {` is the statement.
bool Parser::looksLikeFunctionWithoutType() const {
    if (!at(TokenKind::Identifier) || current().text == "lock" ||
        lookahead(1).kind != TokenKind::LeftParen)
        return false;
    size_t index = 2;
    bool parameters = lookahead(index).kind == TokenKind::RightParen ||
                      lookahead(index + 1).kind == TokenKind::Colon;
    if (!parameters)
        parameters =
            skipTypeTokens(index) && lookahead(index).kind == TokenKind::Identifier;
    if (!parameters)
        return false;
    size_t depth = 0;
    for (size_t i = 1; lookahead(i).kind != TokenKind::EndOfFile; ++i) {
        if (lookahead(i).kind == TokenKind::LeftParen)
            ++depth;
        else if (lookahead(i).kind == TokenKind::RightParen && --depth == 0)
            return lookahead(i + 1).kind == TokenKind::LeftBrace;
    }
    return false;
}

SyntaxNode *Parser::parseFunctionWithoutType() {
    size_t begin = current().span.begin;
    Token name = advance();
    std::string written(name.text);
    error(DiagnosticCode::MissingTypeAnnotation, name.span, "`" + written + "` has no return type",
          written == "main"
              ? "write the type before the name: `int main() { ... }` or `void main() { ... }`"
              : "write the type before the name: `int " + written + "(...)`, or `void " +
                    written + "(...)` if it returns nothing");
    const SyntaxNode *returnType = makeMissing();
    const SyntaxNode *parameters = parseParameterList();
    const SyntaxNode *body = parseBody();
    SyntaxNode *function = makeNode(NodeKind::Function, begin, name.text);
    function->children = {returnType, parameters, body};
    return function;
}

} // namespace saqut::frontend
