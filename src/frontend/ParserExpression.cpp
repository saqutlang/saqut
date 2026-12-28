// Expression parser (Pratt): binary operators, `as`, unary, postfix (`.` `()` `[]` `?` `catch`
// `else`). The precedence table (high to low) is DECIDED in issue #311 step 3; associativity and
// chaining rules are there too.
#include "frontend/FrontendMutation.h"
#include "frontend/Parser.h"
#include "frontend/ReservedNames.h"
#include "support/CompilerMutation.h"

namespace saqut::frontend {

namespace {

struct BinaryOperator {
    bool valid = false;
    int precedence = 0;
    bool rightAssociative = false;
    bool nonAssociative = false; // comparison/equality do not chain
    size_t tokenCount = 1;
    std::string_view text;
};

// Low to high: ?? || && ==/!= </<=/>/>= | ^ & shift +- */%
BinaryOperator binaryOperatorOf(const Token &token, const Token &following) {
    auto make = [&](int precedence, bool right = false, bool nonAssociative = false) {
        return BinaryOperator{true, precedence, right, nonAssociative, 1, token.text};
    };
    int additive =
        frontendMutation() == 22 ? 11 : 10; // mutation 22: `+ -` and `* / %` on the same level
    switch (token.kind) {
    case TokenKind::QuestionQuestion:
        return make(1, frontendMutation() != 24); // mutation 24: left associative
    case TokenKind::PipePipe:
        return make(2);
    case TokenKind::AmpersandAmpersand:
        return make(3);
    case TokenKind::EqualEqual:
    case TokenKind::BangEqual:
        return make(4, false, true);
    case TokenKind::Less:
    case TokenKind::LessEqual:
    case TokenKind::GreaterEqual:
        return make(5, false, true);
    case TokenKind::Greater: {
        bool shift = following.kind == TokenKind::Greater &&
                     (token.joinedGreater || frontendMutation() == 27);
        if (!shift)
            return make(5, false, true);
        BinaryOperator op = make(9);
        op.tokenCount = 2;
        op.text = ">>";
        return op;
    }
    case TokenKind::Pipe:
        return make(6);
    case TokenKind::Caret:
        return make(7);
    case TokenKind::Ampersand:
        return make(frontendMutation() == 23 ? 4
                                             : 8); // mutation 23: `&` binds looser than equality
    case TokenKind::ShiftLeft:
        return make(9);
    case TokenKind::Plus:
    case TokenKind::Minus:
        return make(additive);
    case TokenKind::Star:
    case TokenKind::Slash:
    case TokenKind::Percent:
        return make(11);
    default:
        return {};
    }
}

bool isCastMode(std::string_view name) {
    return name == "wrap" || name == "clamp" || name == "truncate" || name == "round" ||
           name == "floor" || name == "ceil" || name == "hexadecimal" || name == "binary";
}

} // namespace

const SyntaxNode *Parser::parseExpression() { return parseBinary(1); }

const SyntaxNode *Parser::parseBinary(int minimumPrecedence) {
    DepthScope depth(*this);
    if (!depth.ok())
        return makeError(NodeKind::ErrorExpression, current().span.begin);
    const SyntaxNode *left = parseCast();
    for (;;) {
        BinaryOperator op = binaryOperatorOf(current(), lookahead(1));
        if (!op.valid || op.precedence < minimumPrecedence)
            break;
        size_t mark = progressMark();
        Token operatorToken = current();
        for (size_t i = 0; i < op.tokenCount; ++i)
            advance();
        const SyntaxNode *right =
            parseBinary(op.rightAssociative ? op.precedence : op.precedence + 1);
        SyntaxNode *node = makeNode(NodeKind::Binary, left->span.begin, op.text);
        node->children = {left, right};
        left = node;
        if (op.nonAssociative && frontendMutation() != 25) {
            BinaryOperator next = binaryOperatorOf(current(), lookahead(1));
            if (next.valid && next.precedence == op.precedence)
                error(DiagnosticCode::ComparisonChain, spanOf(current()),
                      "comparisons do not chain: `" + std::string(operatorToken.text) + "` and `" +
                          std::string(current().text) + "` cannot be written together",
                      "use parentheses: `(a < b) == c`");
        }
        ensureProgress(mark);
    }
    return left;
}

// `as` and `as<mode>`: looser than unary, tighter than multiplication; left associative.
const SyntaxNode *Parser::parseCast() {
    const SyntaxNode *operand = parseUnary();
    while (at(TokenKind::As))
        operand = parseCastSuffix(operand);
    return operand;
}

const SyntaxNode *Parser::parseCastSuffix(const SyntaxNode *operand) {
    advance(); // as
    std::string_view mode;
    if (at(TokenKind::Less)) {
        advance();
        if (at(TokenKind::Identifier)) {
            Token name = advance();
            mode = name.text;
            if (!isCastMode(mode) && frontendMutation() != 36)
                error(DiagnosticCode::InvalidCastMode, name.span,
                      "unknown cast mode `" + std::string(mode) + "`",
                      "modes: wrap clamp truncate round floor ceil hexadecimal binary");
        } else {
            error(DiagnosticCode::InvalidCastMode, spanOf(current()),
                  "a cast mode was expected after `as<`, found: " + describe(current()),
                  "modes: wrap clamp truncate round floor ceil hexadecimal binary");
        }
        expect(TokenKind::Greater, "`as<mode>` closing");
    }
    // Target: a type keyword or (for enums) an identifier, then any number of `[]`; it takes no
    // type arguments.
    SyntaxNode *target = nullptr;
    if (isTypeKeyword(current().kind) || at(TokenKind::Identifier)) {
        Token name = advance();
        target = makeNodeSpan(NodeKind::NamedType, name.span, name.text);
        // `s as byte[]`: an array target (DECISIONS.md L-3.10); `[` counts only when `]` follows
        while (at(TokenKind::LeftBracket) && lookahead(1).kind == TokenKind::RightBracket) {
            advance();
            advance();
            SyntaxNode *array = makeNode(NodeKind::ArrayType, target->span.begin);
            array->children = {target};
            target = array;
        }
    } else {
        error(DiagnosticCode::ExpectedType, spanOf(current()),
              "a type was expected after `as`, found: " + describe(current()));
        target = makeMissing();
    }
    SyntaxNode *node = makeNode(NodeKind::Cast, operand->span.begin, mode);
    node->children = {operand, target};
    return node;
}

const SyntaxNode *Parser::parseUnary() {
    if (at(TokenKind::Minus) || at(TokenKind::Bang) || at(TokenKind::Tilde)) {
        DepthScope depth(*this); // a `!!!!...` chain is recursive
        if (!depth.ok())
            return makeError(NodeKind::ErrorExpression, current().span.begin);
        Token op = advance();
        // Mutation 26: unary binds looser than `as` (`-(x as byte)`).
        const SyntaxNode *operand = frontendMutation() == 26 ? parseCast() : parseUnary();
        SyntaxNode *node = makeNode(NodeKind::Unary, op.span.begin, op.text);
        node->children = {operand};
        return node;
    }
    return parsePostfix();
}

const SyntaxNode *Parser::parsePostfix() {
    const SyntaxNode *expression = parsePrimary();
    for (;;) {
        size_t mark = progressMark();
        if (at(TokenKind::Dot)) {
            advance();
            // `from` is a keyword of `import`, but after `.` it names a member: `Color.from(n)`
            // (DECISIONS.md L-7.8)
            // The words of K-150 are free after a dot (mutation 882: a member name is refused)
            bool member = at(TokenKind::Identifier) || at(TokenKind::From) ||
                          (at(TokenKind::Copy) && compilerMutation() != 1454) || // `.copy` (K-198)
                          (isLaterWord(current().kind) && compilerMutation() != 882);
            if (!member) {
                error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
                      "a field name was expected after `.`, found: " + describe(current()));
                SyntaxNode *node = makeNode(NodeKind::Member, expression->span.begin);
                node->children = {expression};
                expression = node;
                break;
            }
            Token name = advance();
            SyntaxNode *node = makeNode(NodeKind::Member, expression->span.begin, name.text);
            node->children = {expression};
            expression = node;
        } else if (at(TokenKind::Less) && expression->kind == NodeKind::Name &&
                   atExplicitTypeArguments(expression->text)) {
            expression = parseExplicitTypeArguments(expression);
        } else if (at(TokenKind::LeftParen)) {
            expression = parseCallArguments(expression);
        } else if (at(TokenKind::LeftBracket)) {
            advance();
            const SyntaxNode *index = parseExpression();
            expect(TokenKind::RightBracket, "index closing");
            SyntaxNode *node = makeNode(NodeKind::Index, expression->span.begin);
            node->children = {expression, index};
            expression = node;
        } else if (at(TokenKind::Question)) {
            expression = parseQuestionSuffix(expression);
            if (expression->kind == NodeKind::ErrorExpression)
                break;
        } else if (atTypeTest()) {
            expression = parseTypeTest(expression);
        } else if (at(TokenKind::Catch) || at(TokenKind::Else)) {
            expression = parseHandlerSuffix(expression);
            if (frontendMutation() == 31)
                break; // mutation 31: handlers do not chain
        } else {
            break;
        }
        ensureProgress(mark);
    }
    return expression;
}

bool Parser::startsOutOperand() const {
    switch (lookahead(1).kind) {
    case TokenKind::Identifier:
    case TokenKind::IntegerLiteral:
    case TokenKind::DoubleLiteral:
    case TokenKind::StringLiteral:
    case TokenKind::True:
    case TokenKind::False:
    case TokenKind::Null:
    case TokenKind::This:
        return true;
    default:
        return false;
    }
}

const SyntaxNode *Parser::parseCallArguments(const SyntaxNode *callee) {
    advance(); // (
    SyntaxNode *call = makeNode(NodeKind::Call, callee->span.begin);
    call->children.push_back(callee);
    if (!at(TokenKind::RightParen)) {
        do {
            if (at(TokenKind::Move) || at(TokenKind::Copy)) {
                Token modifier = advance();
                const SyntaxNode *value = parseExpression();
                SyntaxNode *argument =
                    makeNode(modifier.kind == TokenKind::Move ? NodeKind::MoveArgument
                                                              : NodeKind::CopyArgument,
                             modifier.span.begin);
                argument->children = {value};
                call->children.push_back(argument);
            } else if (at(TokenKind::Identifier) && current().text == "out" &&
                       startsOutOperand()) { // `f(out x)`: an `extern` function writes `x`
                size_t outBegin = advance().span.begin;
                const SyntaxNode *value = parseExpression();
                SyntaxNode *argument = makeNode(NodeKind::OutArgument, outBegin);
                argument->children = {value};
                call->children.push_back(argument);
            } else if (at(TokenKind::Ellipsis)) { // `sum(...numbers)`
                size_t spreadBegin = advance().span.begin;
                const SyntaxNode *value = parseExpression();
                SyntaxNode *argument = makeNode(NodeKind::SpreadArgument, spreadBegin);
                argument->children = {value};
                call->children.push_back(argument);
            } else {
                call->children.push_back(parseExpression());
            }
        } while (accept(TokenKind::Comma));
    }
    expect(TokenKind::RightParen, "call closing");
    call->span = spanFrom(call->span.begin);
    return call;
}

// If an expression starts on the same line after `?`, a ternary was attempted: one diagnostic, the
// whole text is one error node.
bool Parser::questionStartsTernary() const {
    const Token &next = lookahead(1);
    if (next.newlineBefore && frontendMutation() != 35)
        return false;
    switch (next.kind) {
    case TokenKind::Identifier:
    case TokenKind::IntegerLiteral:
    case TokenKind::DoubleLiteral:
    case TokenKind::StringLiteral:
    case TokenKind::LeftParen:
    case TokenKind::True:
    case TokenKind::False:
    case TokenKind::Null:
    case TokenKind::This:
        return true;
    default:
        return false;
    }
}

const SyntaxNode *Parser::parseQuestionSuffix(const SyntaxNode *operand) {
    bool ternary = questionStartsTernary() && frontendMutation() != 30;
    Token question = advance();
    if (!ternary) {
        SyntaxNode *node = makeNode(NodeKind::Propagate, operand->span.begin);
        node->children = {operand};
        return node;
    }
    error(DiagnosticCode::TernaryNotSupported, question.span,
          "there is no ternary operator (`a ? b : c`); `?` is only used to propagate errors",
          "use an if expression: `if (condition) { yield b; } else { yield c; }`");
    SyntaxNode *node = makeNode(NodeKind::ErrorExpression, operand->span.begin);
    node->children.push_back(operand);
    node->children.push_back(parseExpression());
    if (accept(TokenKind::Colon))
        node->children.push_back(parseExpression());
    node->span = spanFrom(operand->span.begin);
    return node;
}

// `catch e { }` (Result) and `else { }` (opt): they bind to the postfix expression immediately to
// the left.
const SyntaxNode *Parser::parseHandlerSuffix(const SyntaxNode *operand) {
    bool isCatch = at(TokenKind::Catch);
    advance();
    std::string_view binding;
    if (isCatch) {
        if (at(TokenKind::Identifier))
            binding = advance().text;
        else
            error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
                  "the name of the error variable was expected after `catch`, found: " +
                      describe(current()),
                  "`catch e { ... }`");
    }
    const SyntaxNode *block = parseBlockOrRecover();
    SyntaxNode *node =
        makeNode(isCatch ? NodeKind::Catch : NodeKind::Else, operand->span.begin, binding);
    node->children = {operand, block};
    return node;
}

} // namespace saqut::frontend
