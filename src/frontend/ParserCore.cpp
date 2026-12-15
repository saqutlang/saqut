// Ayrıştırıcı araçları: token erişimi, düğüm üretimi, tanı, derinlik ve ilerleme koruması
// (issue #311 adım 3, 5). Dosya girişleri (parseSourceUnit/parseSingleExpression) burada.
#include "frontend/FrontendMutation.h"
#include "frontend/Parser.h"

namespace saqut::frontend {

Parser::Parser(const SourceFile &file, DiagnosticSink &sink, const std::vector<Token> &allTokens)
    : file_(file), sink_(sink) {
    for (const Token &token : allTokens)
        if (!token.isTrivia())
            tokens_.push_back(token);
    if (tokens_.empty() || tokens_.back().kind != TokenKind::EndOfFile)
        tokens_.push_back(Token{});
}

const Token &Parser::lookahead(size_t distance) const {
    size_t index = position_ + distance;
    return tokens_[index < tokens_.size() ? index : tokens_.size() - 1];
}

Token Parser::advance() {
    Token token = tokens_[position_];
    if (!atEnd()) {
        previousEnd_ = token.span.end;
        ++position_;
    }
    return token;
}

bool Parser::accept(TokenKind kind) {
    if (!at(kind))
        return false;
    advance();
    return true;
}

std::string Parser::describe(const Token &token) const {
    if (token.kind == TokenKind::EndOfFile)
        return "dosya sonu";
    return "`" + std::string(token.text) + "`";
}

bool Parser::expect(TokenKind kind, const char *context) {
    if (accept(kind))
        return true;
    std::string wanted = "`" + std::string(tokenKindSpelling(kind)) + "`";
    if (kind == TokenKind::Identifier)
        wanted = "tanımlayıcı";
    error(DiagnosticCode::ExpectedToken, spanOf(current()),
          wanted + " bekleniyordu (" + context + "), bulunan: " + describe(current()));
    return false;
}

SyntaxNode *Parser::makeNode(NodeKind kind, size_t begin, std::string_view text) {
    size_t end = previousEnd_ < begin ? begin : previousEnd_;
    return arena_.create(kind, file_.span(begin, end), text);
}

SyntaxNode *Parser::makeNodeSpan(NodeKind kind, SourceSpan span, std::string_view text) {
    return arena_.create(kind, span, text);
}

SyntaxNode *Parser::makeMissing() {
    size_t offset = current().span.begin;
    return arena_.create(NodeKind::Missing, point(offset));
}

SyntaxNode *Parser::makeError(NodeKind kind, size_t begin) { return makeNode(kind, begin); }

// Aynı konumda ikinci tanı basılmaz: bir hatanın yol açtığı art arda tanı yağmurunu keser (adım 5).
void Parser::error(DiagnosticCode code, SourceSpan span, std::string message,
                   std::string suggestion) {
    // The lexer reports into the same sink, so its last diagnostic counts as well.
    bool sinkHasSameOffset =
        !sink_.diagnostics().empty() && sink_.diagnostics().back().span.begin == span.begin;
    if ((span.begin == lastDiagnosticOffset_ || sinkHasSameOffset) && frontendMutation() != 40)
        return;
    lastDiagnosticOffset_ = span.begin;
    sink_.error(code, span, std::move(message), std::move(suggestion));
}

void Parser::warning(DiagnosticCode code, SourceSpan span, std::string message) {
    sink_.warning(code, span, std::move(message));
}

// Özyineleme derinliği sınırı: aşılırsa tanı yazılır ve ayrıştırma dosya sonuna atlar (yığın
// taşmaz).
bool Parser::enterDepth() {
    ++depth_;
    if (depth_ > statistics_.maxDepth)
        statistics_.maxDepth = depth_;
    size_t limit = frontendMutation() == 41 ? static_cast<size_t>(1) << 40 : kMaxNestingDepth;
    if (depth_ <= limit)
        return true;
    // Reported directly: the same-offset dedup must never swallow this diagnostic.
    sink_.error(DiagnosticCode::NestingTooDeep, spanOf(current()),
                "nesting is too deep (limit " + std::to_string(kMaxNestingDepth) +
                    " levels); parsing stops here",
                "split the expression or block into smaller parts");
    jumpToEnd();
    return false;
}

void Parser::ensureProgress(size_t mark) {
    if (position_ != mark || atEnd())
        return;
    ++statistics_.progressGuardTrips;
    advance();
}

SyntaxTree parseSourceUnit(const SourceFile &file, DiagnosticSink &sink) {
    std::vector<Token> tokens = lexAll(file, sink);
    Parser parser(file, sink, tokens);
    SyntaxTree tree;
    tree.root = parser.parseSourceUnit();
    tree.arena = parser.takeArena();
    tree.progressGuardTrips = parser.statistics().progressGuardTrips;
    tree.maxDepth = parser.statistics().maxDepth;
    return tree;
}

SyntaxTree parseSingleExpression(const SourceFile &file, DiagnosticSink &sink) {
    std::vector<Token> tokens = lexAll(file, sink);
    Parser parser(file, sink, tokens);
    SyntaxTree tree;
    tree.root = parser.parseSingleExpression();
    tree.arena = parser.takeArena();
    tree.progressGuardTrips = parser.statistics().progressGuardTrips;
    tree.maxDepth = parser.statistics().maxDepth;
    return tree;
}

const SyntaxNode *Parser::parseSingleExpression() {
    const SyntaxNode *expression = parseExpression();
    if (!atEnd())
        error(DiagnosticCode::UnexpectedToken, spanOf(current()),
              "ifadeden sonra beklenmeyen " + describe(current()));
    return expression;
}

} // namespace saqut::frontend
