// Statement parser: blocks, let/const, assignment, return/yield/break/continue, if/while/for.
// Rules DECIDED in issue #311 steps 3-4: bodies are always braced blocks, assignment is a
// statement, not an expression, no `;` is needed after a statement ending in `}`, a missing `;`
// points at the end of the previous token.
#include "frontend/ForeignWordHints.h"
#include "frontend/FrontendMutation.h"
#include "frontend/Parser.h"
#include "frontend/ReservedWordHints.h"
#include "support/CompilerMutation.h"

namespace saqut::frontend {

namespace {

bool isAssignmentOperator(TokenKind kind) {
    switch (kind) {
    case TokenKind::Equal:
    case TokenKind::PlusEqual:
    case TokenKind::MinusEqual:
    case TokenKind::StarEqual:
    case TokenKind::SlashEqual:
    case TokenKind::PercentEqual:
        return true;
    default:
        return false;
    }
}

bool isAssignable(const SyntaxNode &target) {
    return target.kind == NodeKind::Name || target.kind == NodeKind::Member ||
           target.kind == NodeKind::Index || target.kind == NodeKind::ErrorExpression;
}

} // namespace

void Parser::expectSemicolon(const std::string &hint, SourceSpan fixSpan,
                             std::string_view fixText) {
    if (script_ && atEnd())
        return;
    if (accept(TokenKind::Semicolon) ||
        frontendMutation() == 45) // mutation 45: missing ';' is silent
        return;
    error(DiagnosticCode::ExpectedSemicolon, point(previousEnd_),
          "`;` expected (end of statement), found: " + describe(current()),
          hint.empty() ? "add `;` at the end of the statement" : hint, fixSpan, fixText);
    // Junk on the same line is skipped so it does not produce a second diagnostic per token.
    if (!at(TokenKind::RightBrace) && !atEnd() && !current().newlineBefore)
        skipToStatementBoundary();
}

// Recovery: skips to the end of the broken statement. Consumes a `;` at nesting level 0; stops
// before a `}` or end of file at level 0 and before a token that starts a new line at level 0.
void Parser::skipToStatementBoundary() {
    size_t nesting = 0;
    bool first = true;
    while (!atEnd()) {
        TokenKind kind = current().kind;
        if (nesting == 0 && !first && current().newlineBefore && frontendMutation() != 47)
            return;
        first = false;
        if (kind == TokenKind::LeftParen || kind == TokenKind::LeftBracket ||
            kind == TokenKind::LeftBrace) {
            ++nesting;
        } else if (kind == TokenKind::RightParen || kind == TokenKind::RightBracket ||
                   kind == TokenKind::RightBrace) {
            if (nesting == 0) {
                if (kind == TokenKind::RightBrace)
                    return;
            } else {
                --nesting;
            }
        } else if (kind == TokenKind::Semicolon && nesting == 0) {
            advance();
            return;
        }
        advance();
    }
}

// `lock` is not reserved: `lock (...) {` is the statement, anything else a call of a function
// `lock`.
bool Parser::isLockStart() const {
    if (current().kind != TokenKind::Identifier || current().text != "lock" ||
        lookahead(1).kind != TokenKind::LeftParen)
        return false;
    int depth = 0;
    for (size_t i = 1; lookahead(i).kind != TokenKind::EndOfFile; ++i) {
        if (lookahead(i).kind == TokenKind::LeftParen)
            ++depth;
        else if (lookahead(i).kind == TokenKind::RightParen && --depth == 0)
            return lookahead(i + 1).kind == TokenKind::LeftBrace;
    }
    return false;
}

// `lock (mutex as name) { ... }` (DECISIONS.md K-120/6): the node text is the name.
const SyntaxNode *Parser::parseLock() {
    size_t begin = current().span.begin;
    advance();                              // lock
    advance();                              // (
    const SyntaxNode *mutex = parseUnary(); // not parseExpression: `as` is not a cast here
    std::string_view name;
    if (expect(TokenKind::As, "`lock (mutex as name)`") && at(TokenKind::Identifier))
        name = advance().text;
    else
        expect(TokenKind::Identifier, "`lock (mutex as name)`");
    expect(TokenKind::RightParen, "`lock (mutex as name)`");
    SyntaxNode *node = makeNode(NodeKind::LockStatement, begin, name);
    node->children = {mutex, parseBlockOrRecover()};
    node->span = spanFrom(begin);
    return node;
}

const SyntaxNode *Parser::parseBlock() {
    DepthScope depth(*this);
    size_t begin = current().span.begin;
    if (!depth.ok())
        return makeNodeSpan(NodeKind::Block, point(begin));
    advance(); // {
    SyntaxNode *block = makeNode(NodeKind::Block, begin);
    while (!at(TokenKind::RightBrace) && !atEnd()) {
        size_t mark = progressMark();
        block->children.push_back(parseStatement());
        ensureProgress(mark);
    }
    expect(TokenKind::RightBrace, "block closing");
    block->span = spanFrom(begin);
    return block;
}

// A body must be a braced block: otherwise a diagnostic is reported and the single statement is
// wrapped in a block to keep the tree.
const SyntaxNode *Parser::parseBlockOrRecover() {
    if (at(TokenKind::LeftBrace))
        return parseBlock();
    size_t begin = current().span.begin;
    error(DiagnosticCode::ExpectedBlock, spanOf(current()),
          "a braced block `{ ... }` was expected, found: " + describe(current()),
          "a body is always written inside a braced block");
    SyntaxNode *block = makeNodeSpan(NodeKind::Block, point(begin));
    DepthScope depth(*this); // `if (a) if (a) ...` without braces recurses here
    if (!depth.ok())
        return block;
    switch (current().kind) {
    case TokenKind::EndOfFile:
    case TokenKind::RightBrace:
    case TokenKind::RightParen:
    case TokenKind::Semicolon:
    case TokenKind::Else:
        return block;
    default:
        break;
    }
    block->children.push_back(parseStatement());
    block->span = spanFrom(begin);
    return block;
}

const SyntaxNode *Parser::parseStatement() {
    size_t begin = current().span.begin;
    switch (current().kind) {
    case TokenKind::RightParen:
    case TokenKind::RightBracket:
    case TokenKind::RightBrace:
    case TokenKind::Comma:
    case TokenKind::Colon:
    case TokenKind::Else:
    case TokenKind::Case:
    case TokenKind::Default:
        // A statement cannot start here: report once, drop the token, keep parsing siblings.
        error(DiagnosticCode::UnexpectedToken, spanOf(current()),
              "unexpected " + describe(current()) + " at the start of a statement");
        advance();
        return makeNode(NodeKind::ErrorStatement, begin);
    default:
        break;
    }
    if (at(TokenKind::Defer))
        return parseDefer();
    bool usable =
        at(TokenKind::Super) || at(TokenKind::Interface); // super(...); a misplaced interface
    if (isReservedKeyword(current().kind) && !usable)
        return parseUnsupported("`" + std::string(current().text) + "` is reserved and");
    if (isLockStart())
        return parseLock();
    if (looksLikeTypedVariable())
        return parseTypedVariable(true);
    if (SyntaxNode *declaration = parseDeclaration(false))
        return declaration;
    switch (current().kind) {
    case TokenKind::LeftBrace:
        return parseBlock();
    case TokenKind::Let:
    case TokenKind::Const:
        return parseLetOrConst(true);
    case TokenKind::If:
        return parseIf(false);
    case TokenKind::While:
        return parseWhile(false);
    case TokenKind::For:
        return parseFor(false);
    case TokenKind::Switch:
        return parseSwitch(false);
    case TokenKind::Return:
    case TokenKind::Yield:
        return parseReturnOrYield();
    case TokenKind::Spawn: { // `spawn f(args);` (DECISIONS.md K-120/1)
        advance();
        SyntaxNode *spawn = makeNode(NodeKind::SpawnStatement, begin);
        spawn->children.push_back(parseExpression());
        expectSemicolon();
        spawn->span = spanFrom(begin);
        return spawn;
    }
    case TokenKind::Break:
    case TokenKind::Continue: {
        Token keyword = advance();
        expectSemicolon();
        return makeNode(keyword.kind == TokenKind::Break ? NodeKind::Break : NodeKind::Continue,
                        begin);
    }
    case TokenKind::Semicolon:
        advance();
        warning(DiagnosticCode::RedundantSemicolon, spanFrom(begin),
                "redundant semicolon (empty statement)");
        return makeNode(NodeKind::EmptyStatement, begin);
    default:
        return parseSimpleStatement(true);
    }
}

// `defer call(...);` or `defer { ... }`. The node is shaped like a lambda without parameters
// ([Missing, Missing, block]); a lone call gets a block of its own around it.
const SyntaxNode *Parser::parseDefer() {
    size_t begin = advance().span.begin;
    const SyntaxNode *body = nullptr;
    if (at(TokenKind::LeftBrace)) {
        body = parseBlock();
    } else {
        // `defer();` is a method of that name written without `this.`
        if (at(TokenKind::LeftParen) && lookahead(1).kind == TokenKind::RightParen) {
            error(DiagnosticCode::UnexpectedToken, current().span,
                  "`defer` takes a call or a block", "a member is reached as `this.defer()`");
            advance();
            advance();
            expectSemicolon();
            return makeNode(NodeKind::EmptyStatement, begin);
        }
        size_t start = current().span.begin;
        const SyntaxNode *expression = parseExpression();
        const SyntaxNode *inner = expression;
        while (inner->kind == NodeKind::Paren)
            inner = inner->children[0];
        if (inner->kind != NodeKind::Call && inner->kind != NodeKind::ErrorExpression)
            error(DiagnosticCode::UnexpectedToken, expression->span,
                  "`defer` takes a call or a block", "`defer file.close();` or `defer { ... }`");
        expectSemicolon();
        SyntaxNode *statement = makeNode(NodeKind::ExpressionStatement, start);
        statement->children = {expression};
        statement->span = spanFrom(start);
        SyntaxNode *block = makeNode(NodeKind::Block, start);
        block->children = {statement};
        block->span = spanFrom(start);
        body = block;
    }
    SyntaxNode *node = makeNode(NodeKind::Defer, begin);
    node->children = {makeMissing(), makeMissing(), body};
    node->span = spanFrom(begin);
    return node;
}

SyntaxNode *Parser::parseLetOrConst(bool requireSemicolon) {
    size_t begin = current().span.begin;
    bool isConst = advance().kind == TokenKind::Const;
    SyntaxNode *declaration = makeNode(isConst ? NodeKind::Const : NodeKind::Let, begin);
    do {
        declaration->children.push_back(parseDeclarator(isConst));
    } while (accept(TokenKind::Comma));
    if (requireSemicolon)
        expectSemicolon();
    declaration->span = spanFrom(begin);
    return declaration;
}

// `name [: type] [= expression]`. With an initializer the type may be missing here: the type
// checker decides which initializers show it (L-1.1). Without both, MissingTypeAnnotation is
// reported.
const SyntaxNode *Parser::parseDeclarator(bool isConst) {
    size_t begin = current().span.begin;
    if (!at(TokenKind::Identifier)) {
        error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
              "a variable name was expected, found: " + describe(current()));
        return makeNodeSpan(NodeKind::Declarator, point(begin));
    }
    Token name = advance();
    SyntaxNode *declarator = nullptr;
    const SyntaxNode *type = nullptr;
    if (accept(TokenKind::Colon)) {
        type = parseType();
    } else {
        type = makeMissing();
        if (!at(TokenKind::Equal) || frontendMutation() == 67) // mutation 67: an initializer too
            error(DiagnosticCode::MissingTypeAnnotation, name.span,
                  "`" + std::string(name.text) +
                      "` has no type: only a literal or `new T(...)` lets you leave it out",
                  "write `" + std::string(name.text) + " : type`");
    }
    const SyntaxNode *initializer = nullptr;
    if (accept(TokenKind::Equal)) {
        initializer = parseExpression();
    } else if (isConst) {
        error(DiagnosticCode::ConstWithoutInitializer, name.span,
              "`const " + std::string(name.text) + "` cannot be without an initializer",
              "add `= value` or use `let`");
    }
    declarator = makeNode(NodeKind::Declarator, begin, name.text);
    declarator->children.push_back(type);
    if (initializer != nullptr)
        declarator->children.push_back(initializer);
    return declarator;
}

// An expression statement or an assignment (`target = expression;`, `+= -= *= /= %=`). Assignment
// is not an expression, it does not chain.
const SyntaxNode *Parser::parseSimpleStatement(bool requireSemicolon) {
    size_t begin = current().span.begin;
    const SyntaxNode *expression = parseExpression();
    SyntaxNode *statement = nullptr;
    if (isAssignmentOperator(current().kind)) {
        Token op = advance();
        if (!isAssignable(*expression))
            error(DiagnosticCode::InvalidAssignmentTarget, expression->span,
                  "the left side of an assignment must be a variable, field or index",
                  "`name = value`, `object.field = value` or `array[i] = value`");
        const SyntaxNode *value = parseExpression();
        if (isAssignmentOperator(current().kind) && frontendMutation() != 33) {
            error(DiagnosticCode::ChainedAssignment, spanOf(current()),
                  "assignments cannot be chained (`a = b = c`): assignment is a statement, not an "
                  "expression",
                  "write each assignment as its own statement");
            advance();
            parseExpression();
        }
        statement = makeNode(NodeKind::Assignment, begin, op.text);
        statement->children = {expression, value};
    } else {
        statement = makeNode(NodeKind::ExpressionStatement, begin);
        statement->children = {expression};
    }
    if (requireSemicolon &&
        !reportForeignDeclaration(*statement->children[0], DiagnosticCode::ExpectedSemicolon,
                                  "end of statement"))
        expectSemicolon();
    statement->span = spanFrom(begin);
    return statement;
}

// Reports like the missing `;` it is, with what to write instead as the hint; recovery is the
// same as for any missing `;`.
bool Parser::reportForeignDeclaration(const SyntaxNode &expression, DiagnosticCode code,
                                      const char *context) {
    if (expression.kind == NodeKind::Call && code == DiagnosticCode::ExpectedSemicolon &&
        expression.children[0]->text == "elif" && at(TokenKind::LeftBrace) &&
        !declaresWord(tokens_, "elif")) {
        expectSemicolon(foreignOperatorHint("elif"), expression.children[0]->span, "else if");
        return true;
    }
    if (expression.kind != NodeKind::Name || !at(TokenKind::Identifier) ||
        current().newlineBefore || declarationKeywordFor(expression.text).empty() ||
        compilerMutation() == 640) // mutation 640: `var x` gets no hint
        return false;
    ForeignDeclarationHint hint = foreignDeclarationHint(expression.text, tokens_, position_);
    if (code == DiagnosticCode::ExpectedSemicolon) {
        expectSemicolon(hint.text, expression.span, hint.keyword);
    } else {
        error(code, spanOf(current()),
              "`;` expected (" + std::string(context) + "), found: " + describe(current()),
              hint.text, expression.span, hint.keyword);
    }
    return true;
}

const SyntaxNode *Parser::parseReturnOrYield() {
    Token keyword = advance();
    bool isReturn = keyword.kind == TokenKind::Return;
    SyntaxNode *node = nullptr;
    const SyntaxNode *value = nullptr;
    bool hasValue = !at(TokenKind::Semicolon) && !at(TokenKind::RightBrace) && !atEnd();
    if (hasValue || !isReturn) {
        if (!hasValue)
            error(DiagnosticCode::ExpectedExpression, spanOf(current()),
                  "an expression was expected after `yield`, found: " + describe(current()));
        else
            value = parseExpression();
    }
    expectSemicolon();
    node = makeNode(isReturn ? NodeKind::Return : NodeKind::Yield, keyword.span.begin);
    if (value != nullptr)
        node->children.push_back(value);
    return node;
}

// `switch (subject) { case 1, 2: ... default: ... }` (DECISIONS.md L-6.6): no fallthrough;
// the statements of a case run until the next `case` / `default` / `}`.
const SyntaxNode *Parser::parseSwitch(bool isExpression) {
    Token keyword = advance();
    bool hasParen = expect(TokenKind::LeftParen, "`switch (value)` parentheses");
    const SyntaxNode *subject = parseExpression();
    if (hasParen)
        expect(TokenKind::RightParen, "`switch` value closing");
    SyntaxNode *node = makeNode(
        isExpression ? NodeKind::SwitchExpression : NodeKind::SwitchStatement, keyword.span.begin);
    node->children.push_back(subject);
    if (!expect(TokenKind::LeftBrace, "`switch` body"))
        return node;
    while (!at(TokenKind::RightBrace) && !atEnd()) {
        size_t mark = progressMark();
        size_t begin = current().span.begin;
        SyntaxNode *item = makeNode(NodeKind::SwitchCase, begin);
        if (accept(TokenKind::Default)) {
            item->text = "default";
        } else if (accept(TokenKind::Case)) {
            do {
                const SyntaxNode *value = parseExpression();
                if (item->children.empty() || frontendMutation() != 62) // mutation 62
                    item->children.push_back(value);
            } while (accept(TokenKind::Comma));
        } else {
            error(DiagnosticCode::ExpectedToken, spanOf(current()),
                  "`case` or `default` was expected in a switch, found: " + describe(current()));
            advance();
            ensureProgress(mark);
            continue;
        }
        expect(TokenKind::Colon, "`case value:`");
        SyntaxNode *body = makeNode(NodeKind::Block, current().span.begin);
        while (!at(TokenKind::Case) && !at(TokenKind::Default) && !at(TokenKind::RightBrace) &&
               !atEnd()) {
            size_t statementMark = progressMark();
            body->children.push_back(parseStatement());
            ensureProgress(statementMark);
        }
        body->span = spanFrom(body->span.begin);
        item->children.push_back(body);
        item->span = spanFrom(begin);
        node->children.push_back(item);
        ensureProgress(mark);
    }
    expect(TokenKind::RightBrace, "`switch` closing");
    node->span = spanFrom(keyword.span.begin);
    return node;
}

const SyntaxNode *Parser::parseIf(bool isExpression) {
    Token keyword = advance();
    const SyntaxNode *condition = nullptr;
    if (at(TokenKind::Let)) {
        // There is no `if let` (DECISIONS.md L-1.9): an opt is opened with `??` or
        // `else { }`. The binding is kept for recovery.
        error(DiagnosticCode::UnsupportedSyntax, spanOf(current()), "there is no `if let`",
              "open an opt with `??` or `else { ... }`: `let v : T = a.b else { return; };`");
        condition = parseLetOrConst(false);
    } else {
        bool hasParen = expect(TokenKind::LeftParen, "`if (condition)` parentheses");
        condition = parseExpression();
        if (hasParen)
            expect(TokenKind::RightParen, "`if` condition closing");
    }
    const SyntaxNode *thenBlock = parseBlockOrRecover();
    SyntaxNode *node =
        makeNode(isExpression ? NodeKind::IfExpression : NodeKind::IfStatement, keyword.span.begin);
    node->children = {condition, thenBlock};
    // A value `if` without `else` is valid: its type is opt<T> (DECISIONS.md L-6.3).
    if (accept(TokenKind::Else)) {
        DepthScope depth(*this); // long `else if` chains recurse
        if (!depth.ok())
            return node;
        bool chained = at(TokenKind::If);
        elseIfDepth_ += chained;
        const SyntaxNode *otherwise = chained ? parseIf(isExpression) : parseBlockOrRecover();
        elseIfDepth_ -= chained;
        if (!(isExpression && frontendMutation() == 34)) // mutation 34: a value if loses its else
            node->children.push_back(otherwise);
    }
    node->span = spanFrom(keyword.span.begin);
    return node;
}

const SyntaxNode *Parser::parseWhile(bool isExpression) {
    Token keyword = advance();
    bool hasParen = expect(TokenKind::LeftParen, "`while (condition)` parentheses");
    const SyntaxNode *condition = parseExpression();
    if (hasParen)
        expect(TokenKind::RightParen, "`while` condition closing");
    const SyntaxNode *body = parseBlockOrRecover();
    SyntaxNode *node = makeNode(isExpression ? NodeKind::WhileExpression : NodeKind::WhileStatement,
                                keyword.span.begin);
    node->children = {condition, body};
    return node;
}

// `for (initializer; condition; step) { }`: C-style three parts; an empty part is a Missing node.
const SyntaxNode *Parser::parseFor(bool isExpression) {
    Token keyword = advance();
    bool hasParen = expect(TokenKind::LeftParen, "`for (...)` parentheses");
    if (hasParen && headerHasRange())
        return parseRangeLoop(keyword, isExpression);
    if (isForEachHeader())
        return parseForEach(keyword, isExpression, hasParen);
    SyntaxNode *node = makeNode(isExpression ? NodeKind::ForExpression : NodeKind::ForStatement,
                                keyword.span.begin);
    if (at(TokenKind::Semicolon))
        node->children.push_back(makeMissing());
    else if (at(TokenKind::Let) || at(TokenKind::Const))
        node->children.push_back(parseLetOrConst(false));
    else if (looksLikeTypedVariable())
        node->children.push_back(parseTypedVariable(false));
    else {
        const SyntaxNode *initializer = parseSimpleStatement(false);
        node->children.push_back(initializer);
        if (initializer->kind == NodeKind::ExpressionStatement) // same offset: `expect` is silent
            reportForeignDeclaration(*initializer->children[0], DiagnosticCode::ExpectedToken,
                                     "after the `for` initializer");
    }
    expect(TokenKind::Semicolon, "after the `for` initializer");
    node->children.push_back(at(TokenKind::Semicolon) ? makeMissing() : parseExpression());
    expect(TokenKind::Semicolon, "after the `for` condition");
    node->children.push_back(at(TokenKind::RightParen) ? makeMissing()
                                                       : parseSimpleStatement(false));
    if (hasParen)
        expect(TokenKind::RightParen, "`for` header closing");
    node->children.push_back(parseBlockOrRecover());
    node->span = spanFrom(keyword.span.begin);
    return node;
}

// The header is a for-each when an `in` appears before the first `;` or the closing `)` at nesting
// level 0, or when it looks like `const|let name : Type <expression>` with `in` forgotten.
bool Parser::isForEachHeader() const {
    if (frontendMutation() == 50)
        return false; // mutation 50: for-each is never recognized
    size_t nesting = 0;
    for (size_t index = 0;; ++index) {
        TokenKind kind = lookahead(index).kind;
        if (kind == TokenKind::EndOfFile)
            break;
        if (kind == TokenKind::LeftParen || kind == TokenKind::LeftBracket ||
            kind == TokenKind::LeftBrace) {
            ++nesting;
        } else if (kind == TokenKind::RightParen || kind == TokenKind::RightBracket ||
                   kind == TokenKind::RightBrace) {
            if (nesting == 0)
                break;
            --nesting;
        } else if (nesting == 0 && kind == TokenKind::In) {
            return true;
        } else if (nesting == 0 && kind == TokenKind::Semicolon) {
            break;
        }
    }
    // `for (const e : int numbers)`: binding and type, then an expression start instead of `=`/`;`.
    if ((at(TokenKind::Const) || at(TokenKind::Let)) &&
        lookahead(1).kind == TokenKind::Identifier && lookahead(2).kind == TokenKind::Colon) {
        size_t index = 3;
        if (!skipTypeTokens(index))
            return false;
        switch (lookahead(index).kind) {
        case TokenKind::Identifier:
        case TokenKind::This:
        case TokenKind::New:
        case TokenKind::StringLiteral:
        case TokenKind::IntegerLiteral:
            return true;
        default:
            return false;
        }
    }
    return false;
}

// `name : Type` followed by `,` after the first binding: the second variable of a two-name walk
// over a class (DECISIONS.md K-161).
const SyntaxNode *Parser::parseForEachValue(bool isConst) {
    size_t begin = current().span.begin;
    std::string_view name;
    if (at(TokenKind::Identifier))
        name = advance().text;
    else
        error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
              "a for-each variable name was expected, found: " + describe(current()));
    const SyntaxNode *type = nullptr;
    if (accept(TokenKind::Colon)) {
        type = parseType();
    } else {
        error(DiagnosticCode::ForEachMissingType, spanOf(current()),
              "for-each variable needs a type: " + std::string(name) + " : int",
              "write both types: for (const k : string, v : int in counts)");
        type = makeMissing();
    }
    SyntaxNode *node = makeNode(NodeKind::ForEachValue, begin, name);
    node->isConst = isConst;
    node->children = {type};
    node->span = spanFrom(begin);
    return node;
}

// Children: [type|Missing, sequence expression, body block, ForEachValue?]; text = variable name.
const SyntaxNode *Parser::parseForEach(const Token &keyword, bool isExpression, bool hasParen) {
    bool isConst = false;
    if (at(TokenKind::Const) || at(TokenKind::Let)) {
        isConst = advance().kind == TokenKind::Const && frontendMutation() != 58; // mutation 58
    } else {
        std::string_view keyword = at(TokenKind::Identifier) &&
                                           lookahead(1).kind == TokenKind::Identifier &&
                                           compilerMutation() != 640
                                       ? declarationKeywordFor(current().text)
                                       : std::string_view();
        error(DiagnosticCode::ForEachMissingBinding, spanOf(current()),
              "for-each variable needs `const` or `let`: for (const e : int in numbers)",
              keyword.empty() ? std::string()
                              : "`" + std::string(current().text) +
                                    "` is not a saQut keyword: "
                                    "write `" +
                                    std::string(keyword) + "`",
              spanOf(current()), keyword);
        if (!keyword.empty()) { // read on as the declaration it was meant to be
            isConst = keyword == "const";
            advance();
        }
    }
    if (at(TokenKind::Identifier) && lookahead(1).kind == TokenKind::Comma) {
        if (frontendMutation() != 60) // mutation 60: the index form is accepted silently
            error(DiagnosticCode::ForEachIndexNotSupported, spanOf(current()),
                  "for-each has no index variable",
                  "use a classic `for (let i : int = 0; i < n; i += 1)` loop when you need the "
                  "index");
        advance(); // the index name
        advance(); // the comma
    }
    std::string_view name;
    if (at(TokenKind::Identifier))
        name = advance().text;
    else
        error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
              "a for-each variable name was expected, found: " + describe(current()));
    const SyntaxNode *type = nullptr;
    if (accept(TokenKind::Colon)) {
        type = parseType();
    } else {
        if (frontendMutation() != 59) // mutation 59: a missing type is accepted silently
            error(DiagnosticCode::ForEachMissingType, spanOf(current()),
                  "for-each variable needs a type: " + std::string(name) + " : int",
                  "write the element type: for (const e : int in numbers)");
        type = makeMissing();
    }
    const SyntaxNode *second = nullptr;
    if (type->kind != NodeKind::Missing && accept(TokenKind::Comma))
        second = parseForEachValue(isConst);
    if (!accept(TokenKind::In) && frontendMutation() != 61) // mutation 61: a missing `in` is silent
        error(DiagnosticCode::ForEachMissingIn, spanOf(current()),
              "`in` expected after the for-each variable type, found: " + describe(current()),
              "for (const e : int in numbers)");
    const SyntaxNode *sequence = parseExpression();
    if (hasParen)
        expect(TokenKind::RightParen, "`for` header closing");
    const SyntaxNode *body = parseBlockOrRecover();
    SyntaxNode *node =
        makeNode(isExpression ? NodeKind::ForEachExpression : NodeKind::ForEachStatement,
                 keyword.span.begin, name);
    node->isConst = isConst;
    node->children = {type, sequence, body};
    if (second != nullptr)
        node->children.push_back(second);
    return node;
}

} // namespace saqut::frontend

namespace saqut::frontend {

SyntaxNode *Parser::parseUnsupported(const std::string &what, const std::string &suggestion) {
    size_t begin = current().span.begin;
    bool isTry = at(TokenKind::Try);
    if (frontendMutation() != 48) // mutation 48: unsupported construct is silently accepted
        error(DiagnosticCode::UnsupportedSyntax, spanOf(current()), skippedMessage(what, current()),
              suggestion.empty() ? hintOfCurrent() : suggestion);
    skipConstruct();
    // mutation 883: the `catch` of a `try` is left behind, to be reported on its own
    while (isTry && at(TokenKind::Catch) && compilerMutation() != 883)
        skipConstruct();
    return makeNode(NodeKind::ErrorStatement, begin);
}

// The first token and what belongs to it: to a `;` or the end of its first balanced `{ }`.
void Parser::skipConstruct() {
    size_t nesting = 0;
    bool sawBrace = false;
    advance(); // the first token is always consumed: guarantees progress
    while (!atEnd()) {
        TokenKind kind = current().kind;
        if (kind == TokenKind::Semicolon && nesting == 0) {
            advance();
            break;
        }
        if (kind == TokenKind::LeftParen || kind == TokenKind::LeftBracket ||
            kind == TokenKind::LeftBrace) {
            sawBrace = sawBrace || kind == TokenKind::LeftBrace;
            ++nesting;
        } else if (kind == TokenKind::RightParen || kind == TokenKind::RightBracket ||
                   kind == TokenKind::RightBrace) {
            if (nesting == 0)
                break; // belongs to an enclosing construct
            --nesting;
            if (nesting == 0 && sawBrace && kind == TokenKind::RightBrace) {
                advance();
                break;
            }
        }
        advance();
    }
}

} // namespace saqut::frontend
