// Parser helpers: token access, node creation, diagnostics, depth and progress guards
// (issue #311 steps 3, 5). The file entry points (parseSourceUnit/parseSingleExpression) live here.
#include "frontend/ForeignWordHints.h"
#include "frontend/FrontendMutation.h"
#include "frontend/Parser.h"
#include "frontend/ReservedNames.h"
#include "frontend/ReservedWordHints.h"

#include <algorithm>

namespace saqut::frontend {

Parser::Parser(const SourceFile &file, DiagnosticSink &sink, std::vector<Token> allTokens)
    : file_(file), sink_(&sink), tokens_(std::move(allTokens)) {
    std::erase_if(tokens_, [](const Token &token) { return token.isTrivia(); });
    if (tokens_.empty() || tokens_.back().kind != TokenKind::EndOfFile)
        tokens_.push_back(Token{});
    memberWords_ = readLaterWordNames(tokens_, sink);
    genericNames_ = readGenericNames(tokens_);
}

const Token &Parser::lookahead(size_t distance) const {
    size_t index = position_ + distance;
    return tokens_[index < tokens_.size() ? index : tokens_.size() - 1];
}

void Parser::splitGreaterEqual() {
    Token &greater = tokens_[position_];
    Token equal = greater;
    size_t begin = greater.span.begin;
    greater.kind = TokenKind::Greater;
    greater.span = file_.span(begin, begin + 1);
    greater.text = greater.text.substr(0, 1);
    equal.kind = TokenKind::Equal;
    equal.span = file_.span(begin + 1, equal.span.end);
    equal.text = equal.text.substr(1);
    equal.newlineBefore = false;
    tokens_.insert(tokens_.begin() + static_cast<long>(position_) + 1, equal);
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

std::string Parser::hintOfCurrent() const {
    std::string hint(reservedWordHint(current().kind));
    if (memberWords_.count(current().kind) != 0)
        hint += "; the member is reached as `this." + std::string(current().text) + "`";
    return hint;
}

std::string Parser::describe(const Token &token) const {
    if (token.kind == TokenKind::EndOfFile)
        return "end of file";
    return "`" + std::string(token.text) + "`";
}

bool Parser::expect(TokenKind kind, const char *context) {
    if (accept(kind))
        return true;
    std::string wanted = "`" + std::string(tokenKindSpelling(kind)) + "`";
    if (kind == TokenKind::Identifier)
        wanted = "identifier";
    error(DiagnosticCode::ExpectedToken, spanOf(current()),
          wanted + " expected (" + context + "), found: " + describe(current()));
    return false;
}

SyntaxNode *Parser::makeNode(NodeKind kind, size_t begin, std::string_view text) {
    size_t end = previousEnd_ < begin ? begin : previousEnd_;
    return arena_.create(kind, file_.span(begin, end), text);
}

SyntaxNode *Parser::makeNodeSpan(NodeKind kind, SourceSpan span, std::string_view text) {
    return arena_.create(kind, span, text);
}

// Placeholders sit right after the last consumed token, which is inside any parent finished later.
SyntaxNode *Parser::makeMissing() { return arena_.create(NodeKind::Missing, point(previousEnd_)); }

SyntaxNode *Parser::makeError(NodeKind kind, size_t begin) { return makeNode(kind, begin); }

// No second diagnostic at the same position: cuts the flood a single mistake would cause (step 5).
void Parser::error(DiagnosticCode code, SourceSpan span, std::string message,
                   std::string suggestion, SourceSpan fixSpan, std::string_view fixText) {
    if (stoppedByDepth_) // the jump to the end leaves every open construct unfinished
        return;
    // The lexer reports into the same sink, so its last diagnostic counts as well.
    bool sinkHasSameOffset =
        !sink_->diagnostics().empty() && sink_->diagnostics().back().span.begin == span.begin;
    if ((span.begin == lastDiagnosticOffset_ || sinkHasSameOffset) && frontendMutation() != 40)
        return;
    lastDiagnosticOffset_ = span.begin;
    if (code == DiagnosticCode::ExpectedToken || code == DiagnosticCode::ExpectedSemicolon) {
        // `a and b`: the word stands where the expression before it should have ended
        if (isForeignOperator(position_)) {
            suggestion = foreignOperatorHint(current().text);
            fixSpan = current().span;
            fixText = operatorOrBranchFor(current().text);
        } else if (position_ > 0 && isForeignOperator(position_ - 1)) {
            suggestion.clear(); // what follows the word is not a missing `;`
            fixSpan = {};
            fixText = {};
        }
    }
    sink_->report({Severity::Error, code, span, std::move(message), std::move(suggestion), fixSpan,
                   std::string(fixText)});
}

// `and` or `or` of another language, behind an expression on the same line.
bool Parser::isForeignOperator(size_t index) const {
    const Token &token = tokens_[index];
    return index > 0 && token.kind == TokenKind::Identifier && !token.newlineBefore &&
           (token.text == "and" || token.text == "or") && !declaresWord(tokens_, token.text);
}

void Parser::warning(DiagnosticCode code, SourceSpan span, std::string message) {
    sink_->warning(code, span, std::move(message));
}

// Recursion depth limit: when exceeded a diagnostic is reported and parsing jumps to the end of the
// file (the stack cannot overflow).
bool Parser::enterDepth() {
    ++depth_;
    if (depth_ > statistics_.maxDepth)
        statistics_.maxDepth = depth_;
    size_t limit = frontendMutation() == 41 ? static_cast<size_t>(1) << 40 : kMaxNestingDepth;
    if (depth_ <= limit)
        return true;
    if (stoppedByDepth_)
        return false;
    stoppedByDepth_ = true;
    bool chain = elseIfDepth_ > kMaxNestingDepth / 2;
    // Reported directly: the same-offset dedup must never swallow this diagnostic.
    sink_->error(DiagnosticCode::NestingTooDeep, spanOf(current()),
                 "nesting is too deep (limit " + std::to_string(kMaxNestingDepth) +
                     " levels); parsing stops here",
                 chain ? "every `else if` is one level deeper: use `switch`, or a function "
                         "that returns from each `if`"
                       : "split the expression or block into smaller parts");
    jumpToEnd();
    return false;
}

void Parser::ensureProgress(size_t mark) {
    if (position_ != mark || atEnd())
        return;
    ++statistics_.progressGuardTrips;
    advance();
}

// Zero-width nodes (Missing, empty Error nodes, empty lists) have no tokens of their own, so their
// position is only a hint; it is clamped into the parent span. Nodes with width are never touched:
// if one lies outside its parent, that is a parser bug and the fuzz invariants must see it.
void Parser::clampEmptyNodes(const SyntaxNode *root) {
    std::vector<SyntaxNode *> stack{const_cast<SyntaxNode *>(root)};
    while (!stack.empty()) {
        SyntaxNode *parent = stack.back();
        stack.pop_back();
        for (const SyntaxNode *constChild : parent->children) {
            SyntaxNode *child = const_cast<SyntaxNode *>(constChild);
            if (child->span.begin == child->span.end && frontendMutation() != 55) {
                size_t position =
                    std::min(std::max(child->span.begin, parent->span.begin), parent->span.end);
                child->span.begin = child->span.end = position;
            }
            stack.push_back(child);
        }
    }
}

SyntaxTree parseSourceUnit(const SourceFile &file, DiagnosticSink &sink, bool deferBodies) {
    auto parser = std::make_shared<Parser>(file, sink, lexSignificant(file, sink));
    if (deferBodies)
        parser->deferBodies();
    SyntaxTree tree;
    tree.root = parser->parseSourceUnit();
    parser->clampEmptyNodes(tree.root);
    tree.arena = parser->takeArena();
    tree.progressGuardTrips = parser->statistics().progressGuardTrips;
    tree.maxDepth = parser->statistics().maxDepth;
    if (deferBodies)
        tree.deferred = std::move(parser);
    return tree;
}

void SyntaxTree::parseBody(const SyntaxNode &block) {
    if (block.deferred && deferred)
        deferred->parseDeferred(const_cast<SyntaxNode &>(block));
}

const SyntaxNode *Parser::parseBody() {
    if (!deferBodies_ || !at(TokenKind::LeftBrace))
        return parseBlockOrRecover();
    size_t begin = current().span.begin;
    skipGroup();
    SyntaxNode *block = makeNode(NodeKind::Block, begin);
    block->deferred = true;
    return block;
}

// The token is found by its place in the text: a split `>=` moves the ones behind it. The nodes go
// to the arena of this parser, which lives as long as the tree.
void Parser::parseDeferred(SyntaxNode &block) {
    auto found = std::lower_bound(
        tokens_.begin(), tokens_.end(), block.span.begin,
        [](const Token &token, size_t offset) { return token.span.begin < offset; });
    position_ = static_cast<size_t>(found - tokens_.begin());
    depth_ = 0;
    // a mistake here is one of the library itself; the test that checks all of std reports it
    DiagnosticSink unused;
    sink_ = &unused;
    block.children = parseBlock()->children;
    block.deferred = false;
    clampEmptyNodes(&block);
    sink_ = nullptr;
}

SyntaxTree parseSingleExpression(const SourceFile &file, DiagnosticSink &sink) {
    std::vector<Token> tokens = lexAll(file, sink);
    Parser parser(file, sink, tokens);
    SyntaxTree tree;
    tree.root = parser.parseSingleExpression();
    parser.clampEmptyNodes(tree.root);
    tree.arena = parser.takeArena();
    tree.progressGuardTrips = parser.statistics().progressGuardTrips;
    tree.maxDepth = parser.statistics().maxDepth;
    return tree;
}

const SyntaxNode *Parser::parseSingleExpression() {
    const SyntaxNode *expression = parseExpression();
    if (!atEnd())
        error(DiagnosticCode::UnexpectedToken, spanOf(current()),
              "unexpected token after the expression: " + describe(current()));
    return expression;
}

} // namespace saqut::frontend
