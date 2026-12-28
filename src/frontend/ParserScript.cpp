// The script form (Parser.h, parseScript): top-level declarations mixed with statements. Nothing
// new in the language: every piece is parsed as it is inside a file or a body.
#include "frontend/Parser.h"

namespace saqut::frontend {

namespace {

// Whether the statement gives a value: a `yield` of its own, not one of a construct inside it.
bool yields(const SyntaxNode &node) {
    for (const SyntaxNode *child : node.children) {
        switch (child->kind) {
        case NodeKind::Yield:
            return true;
        case NodeKind::Block:
        case NodeKind::IfStatement:
        case NodeKind::SwitchCase:
        case NodeKind::WhileStatement:
        case NodeKind::ForStatement:
        case NodeKind::ForEachStatement:
        case NodeKind::SwitchStatement:
            if (yields(*child))
                return true;
            break;
        default:
            break;
        }
    }
    return false;
}

} // namespace

bool Parser::startsDeclaration() const {
    switch (current().kind) {
    case TokenKind::Export:
    case TokenKind::Import:
    case TokenKind::Struct:
    case TokenKind::Class:
    case TokenKind::Interface:
    case TokenKind::Enum:
    case TokenKind::Public:
    case TokenKind::Private:
        return true;
    default:
        return looksLikeExternBlock() || looksLikeFunction() || looksLikeGenericFunction() ||
               looksLikeFunctionWithoutType();
    }
}

bool Parser::onlySemicolonsLeft() const {
    size_t distance = 0;
    while (lookahead(distance).kind == TokenKind::Semicolon)
        ++distance;
    return lookahead(distance).kind == TokenKind::EndOfFile;
}

const SyntaxNode *Parser::parseScriptStatement() {
    size_t position = position_, previousEnd = previousEnd_;
    size_t begin = current().span.begin;
    TokenKind kind = current().kind;
    const SyntaxNode *statement = parseStatement();
    bool control = statement->kind == NodeKind::IfStatement ||
                   statement->kind == NodeKind::WhileStatement ||
                   statement->kind == NodeKind::ForStatement ||
                   statement->kind == NodeKind::ForEachStatement ||
                   statement->kind == NodeKind::SwitchStatement;
    if (!control || !onlySemicolonsLeft() || !yields(*statement))
        return statement;
    position_ = position; // once more, as the value it is
    previousEnd_ = previousEnd;
    const SyntaxNode *value = kind == TokenKind::If       ? parseIf(true)
                              : kind == TokenKind::While  ? parseWhile(true)
                              : kind == TokenKind::Switch ? parseSwitch(true)
                                                          : parseFor(true);
    SyntaxNode *wrapper = makeNode(NodeKind::ExpressionStatement, begin);
    wrapper->children = {value};
    return wrapper;
}

const SyntaxNode *Parser::parseScript(std::vector<const SyntaxNode *> &statements) {
    script_ = true;
    SyntaxNode *unit = makeNodeSpan(NodeKind::SourceUnit, file_.span(0, file_.size()));
    while (!atEnd()) {
        size_t mark = progressMark();
        if (accept(TokenKind::Semicolon))
            continue; // `if (...) { };` is how a value is ended
        if (startsDeclaration())
            unit->children.push_back(parseTopLevelItem());
        else
            statements.push_back(parseScriptStatement());
        ensureProgress(mark);
    }
    return unit;
}

Script parseScript(const SourceFile &file, DiagnosticSink &sink) {
    std::vector<Token> tokens = lexAll(file, sink);
    Parser parser(file, sink, tokens);
    Script script;
    script.tree.root = parser.parseScript(script.statements);
    parser.clampEmptyNodes(script.tree.root);
    for (const SyntaxNode *statement : script.statements)
        parser.clampEmptyNodes(statement);
    script.tree.arena = parser.takeArena();
    return script;
}

} // namespace saqut::frontend
