// Expression parser: primary expressions (literals, names, parentheses, `new`, lambdas, struct
// literals, if/while/for expressions). The lambda/call distinction and struct literal rules are
// DECIDED in issue #311 step 3.
#include "frontend/ForeignWordHints.h"
#include "frontend/FrontendMutation.h"
#include "frontend/Parser.h"
#include "support/CompilerMutation.h"

#include <optional>

namespace saqut::frontend {

namespace {

// Tokens that are not consumed in an expression context: they stay as the caller's recovery point
// (step 5).
bool isRecoveryBoundary(TokenKind kind) {
    switch (kind) {
    case TokenKind::EndOfFile:
    case TokenKind::RightParen:
    case TokenKind::RightBracket:
    case TokenKind::RightBrace:
    case TokenKind::Semicolon:
    case TokenKind::Comma:
    case TokenKind::Colon:
    case TokenKind::Let:
    case TokenKind::Const:
    case TokenKind::Struct:
    case TokenKind::Class:
    case TokenKind::Enum:
    case TokenKind::Export:
    case TokenKind::Import:
    case TokenKind::Return:
    case TokenKind::Yield:
    case TokenKind::Break:
    case TokenKind::Continue:
    case TokenKind::Else:
        return true;
    default:
        return false;
    }
}

} // namespace

// The depth counter is kept where recursion is created (parseBinary, unary chains, blocks, types,
// statements); a primary expression does not count separately: `((((a))))` adds one level per
// nesting.
const SyntaxNode *Parser::parsePrimary() {
    switch (current().kind) {
    case TokenKind::IntegerLiteral:
        return parseLiteral(NodeKind::Integer);
    case TokenKind::DoubleLiteral:
        return parseLiteral(NodeKind::Double);
    case TokenKind::StringLiteral:
        return parseLiteral(NodeKind::String);
    case TokenKind::True:
    case TokenKind::False:
        return parseLiteral(NodeKind::Bool);
    case TokenKind::Null:
        return parseLiteral(NodeKind::Null);
    case TokenKind::This:
        return parseLiteral(NodeKind::This);
    case TokenKind::Super: // `super(...)`: the checker allows it only in a constructor
        return parseLiteral(NodeKind::Super);
    case TokenKind::LeftParen: {
        size_t begin = advance().span.begin;
        const SyntaxNode *inner = parseExpression();
        expect(TokenKind::RightParen, "parenthesis closing");
        SyntaxNode *node = makeNode(NodeKind::Paren, begin);
        node->children = {inner};
        return node;
    }
    case TokenKind::LeftBrace:
        return parseStructLiteral();
    case TokenKind::LeftBracket:
        return parseArrayLiteral();
    case TokenKind::New:
        return parseNew();
    case TokenKind::If:
        return parseIf(true);
    case TokenKind::While:
        return parseWhile(true);
    case TokenKind::For:
        return parseFor(true);
    case TokenKind::Switch:
        return parseSwitch(true);
    case TokenKind::Move:
    case TokenKind::Copy:
        return parseMoveCopyMisplaced();
    case TokenKind::Ellipsis:
        return parseSpreadMisplaced();
    case TokenKind::Is:
    case TokenKind::Match:
    case TokenKind::Union:
    case TokenKind::Abstract:
    case TokenKind::Constructor:
    case TokenKind::Async:
    case TokenKind::Await:
    case TokenKind::Try:
    case TokenKind::Throw:
    case TokenKind::Finally:
    case TokenKind::Operator:
    case TokenKind::Typeof:
    case TokenKind::Instanceof:
    case TokenKind::Macro:
    case TokenKind::Defer:
        return parseLaterWord();
    case TokenKind::Weak: // `weak(x)` builds a weak reference (docs/ADR.md ADR-5); any other use
                          // stays reserved
        if (lookahead(1).kind == TokenKind::Less && isLambdaStart())
            return parseLambda();
        if (lookahead(1).kind == TokenKind::LeftParen) {
            Token name = advance();
            return makeNodeSpan(NodeKind::Name, name.span, name.text);
        }
        return parsePrimaryError();
    case TokenKind::Identifier:
    case TokenKind::Void:
    case TokenKind::Bool:
    case TokenKind::Byte:
    case TokenKind::Int:
    case TokenKind::Uint:
    case TokenKind::Long:
    case TokenKind::Ulong:
    case TokenKind::Double:
    case TokenKind::Decimal:
    case TokenKind::String:
        // before `channel<T>(...)`: a lambda may return one
        if (isLambdaStart())
            return parseLambda();
        // `channel` is a keyword only as `channel<T>(...)`; elsewhere it stays a name
        if ((current().text == "channel" || current().text == "mutex" ||
             current().text == "atomic") &&
            lookahead(1).kind == TokenKind::Less)
            return parseChannelCreation();
        // `share x` / `share {...}`: `share` is not reserved either
        if (current().text == "share" && (lookahead(1).kind == TokenKind::Identifier ||
                                          lookahead(1).kind == TokenKind::LeftBrace ||
                                          lookahead(1).kind == TokenKind::LeftBracket)) {
            size_t begin = advance().span.begin;
            const SyntaxNode *value = parseUnary();
            SyntaxNode *node = makeNode(NodeKind::ShareArgument, begin);
            node->children = {value};
            return node;
        }
        // `int.create(n)`, `int.max`: a member of a type (DECISIONS.md L-10.2). The type keyword
        // becomes a Name; the checker resolves it.
        if (current().kind != TokenKind::Identifier && current().kind != TokenKind::Void &&
            lookahead(1).kind == TokenKind::Dot && frontendMutation() != 49) {
            Token name = advance();
            return makeNodeSpan(NodeKind::Name, name.span, name.text);
        }
        if (current().kind != TokenKind::Identifier) {
            if (lookahead(1).kind == TokenKind::LeftParen) {
                error(DiagnosticCode::TypeKeywordCall, spanOf(current()),
                      "`" + std::string(current().text) +
                          "(...)` cannot be a call: a type keyword "
                          "is not a function",
                      "for a conversion write `value as " + std::string(current().text) +
                          "`; for a lambda write "
                          "`" +
                          std::string(current().text) + "(name : type) { ... }`");
            } else {
                return parsePrimaryError();
            }
        }
        {
            Token name = advance();
            return makeNodeSpan(NodeKind::Name, name.span, name.text);
        }
    default:
        return parsePrimaryError();
    }
}

const SyntaxNode *Parser::parseLiteral(NodeKind kind) {
    Token token = advance();
    SyntaxNode *node = makeNodeSpan(kind, token.span, token.text);
    node->integerValue = token.integerValue;
    node->wide = token.wide;
    node->doubleValue = token.doubleValue;
    return node;
}

// No expression where one was expected: boundary tokens are left alone, others are swallowed one at
// a time (progress guarantee).
const SyntaxNode *Parser::parsePrimaryError() {
    size_t begin = current().span.begin;
    if (current().kind == TokenKind::Error) {
        advance(); // the Lexer already reported it: no second diagnostic
        return makeNode(NodeKind::ErrorExpression, begin);
    }
    error(DiagnosticCode::ExpectedExpression, spanOf(current()),
          "an expression was expected, found: " + describe(current()));
    if (!isRecoveryBoundary(current().kind))
        advance();
    return makeNode(NodeKind::ErrorExpression, begin);
}

// `copy x` is a deep copy and may stand wherever a value does (DECISIONS.md K-105: `let n : T =
// copy a.b;`). `move` is valid only on call arguments; elsewhere a diagnostic is reported and the
// operand is kept.
const SyntaxNode *Parser::parseMoveCopyMisplaced() {
    Token modifier = advance();
    if (modifier.kind == TokenKind::Move && frontendMutation() != 32)
        error(DiagnosticCode::MoveCopyOutsideArgument, modifier.span,
              "`" + std::string(modifier.text) + "` can only be used on a call argument",
              "write `channel.send(" + std::string(modifier.text) + " value)`");
    const SyntaxNode *value = parseUnary();
    SyntaxNode *node =
        makeNode(modifier.kind == TokenKind::Move ? NodeKind::MoveArgument : NodeKind::CopyArgument,
                 modifier.span.begin);
    node->children = {value};
    return node;
}

// `...array` is valid only as a call argument (DECISIONS.md L-4.7, #309 round 6).
const SyntaxNode *Parser::parseSpreadMisplaced() {
    Token spread = advance();
    error(DiagnosticCode::InvalidVariadic, spread.span,
          "`...` spreads an array only as a call argument", "`sum(...numbers)`");
    SyntaxNode *node = makeNode(NodeKind::SpreadArgument, spread.span.begin);
    node->children = {parseUnary()};
    node->span = spanFrom(spread.span.begin);
    return node;
}

const SyntaxNode *Parser::parseNew() {
    size_t begin = advance().span.begin;
    SyntaxNode *node = makeNode(NodeKind::New, begin);
    node->children.push_back(
        parseType(false)); // after `new` we are in type position: `new List<int>(1)`
    if (expect(TokenKind::LeftParen, "`new Type(...)` arguments")) {
        if (!at(TokenKind::RightParen)) {
            do {
                node->children.push_back(parseExpression());
            } while (accept(TokenKind::Comma));
        }
        expect(TokenKind::RightParen, "`new` call closing");
    }
    node->span = spanFrom(begin);
    return node;
}

// `channel<T>(capacity)`: created without `new` (DECISIONS.md K-120/13). A New node with the text
// "channel".
const SyntaxNode *Parser::parseChannelCreation() {
    size_t begin = current().span.begin;
    Token keyword = current();
    SyntaxNode *node = makeNodeSpan(NodeKind::New, keyword.span, keyword.text);
    node->children.push_back(parseType(false));
    if (expect(TokenKind::LeftParen, "`channel<T>(capacity)` arguments")) {
        if (!at(TokenKind::RightParen)) {
            do {
                node->children.push_back(parseExpression());
            } while (accept(TokenKind::Comma));
        }
        expect(TokenKind::RightParen, "`channel<T>(capacity)` closing");
    }
    node->span = spanFrom(begin);
    return node;
}

// The tokens of the return type in front of a lambda's parameter list: a name or type keyword,
// optional `<...>` type arguments, any number of `[]`. Returns where the `(` has to be, or 0.
// Only type syntax is skipped, so `a < b && c > (d)` is never taken for a type.
size_t Parser::lambdaParenthesis(bool &generic) const {
    constexpr size_t kLongestType = 512; // bounds the scan of a long `a < b, c < d, ...` list
    auto kindAt = [&](size_t i) { return lookahead(i).kind; };
    size_t index = 1;
    generic = kindAt(index) == TokenKind::Less;
    if (generic) {
        size_t angles = 0, parentheses = 0;
        for (;; ++index) {
            TokenKind kind = kindAt(index);
            if (index > kLongestType)
                return 0;
            if (kind == TokenKind::Less) {
                ++angles;
            } else if (kind == TokenKind::Greater) {
                if (--angles == 0 || compilerMutation() == 631) // mutation 631: `>>` ends once
                    break;
            } else if (kind == TokenKind::LeftParen) { // a function type: `Box<bool(int)>`
                ++parentheses;
            } else if (kind == TokenKind::RightParen) {
                if (parentheses-- == 0)
                    return 0;
            } else if (kind != TokenKind::Identifier && kind != TokenKind::Void &&
                       kind != TokenKind::Weak && kind != TokenKind::Comma &&
                       kind != TokenKind::LeftBracket && kind != TokenKind::RightBracket &&
                       !isTypeKeyword(kind)) {
                return 0;
            }
        }
        ++index;
    }
    // mutation 632: an array is not a return type
    while (kindAt(index) == TokenKind::LeftBracket &&
           kindAt(index + 1) == TokenKind::RightBracket && compilerMutation() != 632)
        index += 2;
    return kindAt(index) == TokenKind::LeftParen ? index : 0;
}

// Lambda: after `Type(` comes either `name :` (or `...name :`) or an immediate `)` + `{` (otherwise
// it is a call).
bool Parser::isLambdaStart() const {
    bool generic = false;
    size_t open = lambdaParenthesis(generic);
    // mutation 630: a return type is a single word
    if (open == 0 || (compilerMutation() == 630 && open != 1))
        return false;
    auto after = [&](size_t i) -> const Token & { return lookahead(open + i); };
    const Token &first = after(1);
    if (first.kind == TokenKind::Identifier && after(2).kind == TokenKind::Colon)
        return true;
    // `Type(...name :` (reported: a lambda has no variadic parameter); `f(...xs)` stays a call
    if (first.kind == TokenKind::Ellipsis && after(2).kind == TokenKind::Identifier &&
        after(3).kind == TokenKind::Colon)
        return true;
    if (frontendMutation() == 28)
        return false; // mutation 28: a parameterless lambda is not recognized
    // `channel<T>(...)` creates one: only a typed or empty parameter list makes it a lambda
    bool creation = generic && (current().text == "channel" || current().text == "mutex" ||
                                current().text == "atomic");
    if (first.kind == TokenKind::RightParen && after(2).kind == TokenKind::LeftBrace)
        return true;
    // `Type(a, b) {`: only bare names inside the parentheses and a block right after them is a
    // lambda whose parameters forgot their types (reported by parseParameterList).
    if (frontendMutation() == 57)
        return false; // mutation 57: untyped-parameter lambdas are not recognized
    if (creation && compilerMutation() != 633) // mutation 633: a creation may be a lambda
        return false;
    // `elif (ready) {` of another language is not a lambda whose parameter lacks its type
    if (current().text == "elif" && !declaresWord(tokens_, "elif"))
        return false;
    size_t index = 1;
    while (after(index).kind == TokenKind::Identifier &&
           (after(index + 1).kind == TokenKind::Comma ||
            after(index + 1).kind == TokenKind::RightParen)) {
        if (after(index + 1).kind == TokenKind::RightParen)
            return after(index + 2).kind == TokenKind::LeftBrace;
        index += 2;
    }
    return false;
}

const SyntaxNode *Parser::parseLambda() {
    size_t begin = current().span.begin;
    const SyntaxNode *returnType = parseType(false); // the next `(` is the parameter list
    const SyntaxNode *parameters = parseParameterList(true);
    const SyntaxNode *body = parseBlockOrRecover();
    SyntaxNode *node = makeNode(NodeKind::Lambda, begin);
    node->children = {returnType, parameters, body};
    return node;
}

// `(name : type, ...)`; an untyped parameter is diagnosed but still enters the list.
const SyntaxNode *Parser::parseParameterList(bool isLambda) {
    size_t begin = current().span.begin;
    SyntaxNode *list = makeNodeSpan(NodeKind::ParameterList, point(begin));
    if (!expect(TokenKind::LeftParen, "parameter list"))
        return list;
    if (!at(TokenKind::RightParen)) {
        do {
            std::optional<Token> spread;
            if (at(TokenKind::Ellipsis))
                spread = advance();
            size_t typeTokens = 0; // `int n`: the type written before the name, as in C
            if (skipTypeTokens(typeTokens) &&
                lookahead(typeTokens).kind == TokenKind::Identifier) {
                SourceSpan typeSpan = spanOf(current());
                const Token &name = lookahead(typeTokens);
                typeSpan.end = lookahead(typeTokens - 1).span.end;
                std::string written(
                    file_.text().substr(typeSpan.begin, typeSpan.end - typeSpan.begin));
                error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
                      "the parameter name comes before its type",
                      "write `" + std::string(name.text) + " : " + written + "`");
                size_t typeBegin = current().span.begin;
                const SyntaxNode *type = parseType();
                Token parameterName = advance();
                // the span covers the type, which is a child written before the name
                SyntaxNode *parameter =
                    makeNode(NodeKind::Parameter, typeBegin, parameterName.text);
                parameter->children = {type};
                list->children.push_back(parameter);
                continue;
            }
            if (!at(TokenKind::Identifier)) {
                error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
                      "a parameter name was expected, found: " + describe(current()));
                break;
            }
            Token name = advance();
            SyntaxNode *parameter = nullptr;
            if (accept(TokenKind::Colon)) {
                const SyntaxNode *type = parseType();
                parameter = makeNode(NodeKind::Parameter, name.span.begin, name.text);
                parameter->children = {type};
            } else {
                if (isLambda)
                    error(DiagnosticCode::MissingTypeAnnotation, name.span,
                          "lambda parameter needs a type: " + std::string(name.text) + " : int",
                          "write `" + std::string(name.text) + " : type`");
                else
                    error(DiagnosticCode::MissingTypeAnnotation, name.span,
                          "parameter `" + std::string(name.text) + "` has no type",
                          "`" + std::string(name.text) + " : type`");
                parameter = makeNode(NodeKind::Parameter, name.span.begin, name.text);
                parameter->children = {makeMissing()};
            }
            if (spread) {
                parameter->variadic = true;
                parameter->span.begin = spread->span.begin;
                if (isLambda)
                    error(DiagnosticCode::InvalidVariadic, spread->span,
                          "a lambda cannot have a variadic parameter");
            }
            list->children.push_back(parameter);
        } while (accept(TokenKind::Comma));
    }
    expect(TokenKind::RightParen, "parameter list closing");
    list->span = spanFrom(begin);
    checkVariadicPlacement(*list);
    return list;
}

// #309 round 6: `...` only on the last parameter, at most once.
void Parser::checkVariadicPlacement(const SyntaxNode &list) {
    bool seen = false;
    for (size_t i = 0; i < list.children.size(); ++i) {
        const SyntaxNode &parameter = *list.children[i];
        if (!parameter.variadic)
            continue;
        if (seen && frontendMutation() != 63) // mutation 63: two variadic parameters are accepted
            error(DiagnosticCode::InvalidVariadic, parameter.span,
                  "only one variadic parameter is allowed");
        else if (i + 1 != list.children.size())
            error(DiagnosticCode::InvalidVariadic, parameter.span,
                  "the variadic parameter must be the last one");
        seen = true;
    }
}

// Array literal `[a, b, c]` (DECISIONS.md L-9.2); `[]` is an empty literal. One comma may follow
// the last element (K-165); a comma with no element before it is an error.
const SyntaxNode *Parser::parseArrayLiteral() {
    size_t begin = advance().span.begin;
    SyntaxNode *node = makeNode(NodeKind::ArrayLiteral, begin);
    while (!at(TokenKind::RightBracket)) {
        if (at(TokenKind::Comma)) {
            rejectExtraComma(DiagnosticCode::ExpectedExpression, "an array element");
            continue;
        }
        node->children.push_back(parseExpression());
        if (!accept(TokenKind::Comma))
            break;
    }
    expect(TokenKind::RightBracket, "array literal closing");
    node->span = spanFrom(begin);
    return node;
}

// The whole run of commas is skipped, so one mistake gives one error.
void Parser::rejectExtraComma(DiagnosticCode code, const char *expected) {
    // mutation 1021: a doubled or lone comma is accepted
    if (compilerMutation() != 1021)
        error(code, spanOf(current()), std::string(expected) + " was expected before `,`",
              "remove the extra `,`: only one comma may follow the last item");
    while (accept(TokenKind::Comma)) {
    }
}

// Struct literal `{field = expression, ...}`: only in expression position; an empty `{}` is an
// empty literal.
const SyntaxNode *Parser::parseStructLiteral() {
    size_t begin = advance().span.begin;
    SyntaxNode *node = makeNode(NodeKind::StructLiteral, begin);
    if (!at(TokenKind::RightBrace)) {
        do {
            if (!at(TokenKind::Identifier)) {
                error(
                    DiagnosticCode::ExpectedIdentifier, spanOf(current()),
                    "a field name was expected in the struct literal (`{field = value}`), found: " +
                        describe(current()));
                break;
            }
            Token name = advance();
            SyntaxNode *field = nullptr;
            if (expect(TokenKind::Equal, "struct literal `field = value`")) {
                const SyntaxNode *value = parseExpression();
                field = makeNode(NodeKind::FieldInitializer, name.span.begin, name.text);
                field->children = {value};
            } else {
                field = makeNode(NodeKind::FieldInitializer, name.span.begin, name.text);
            }
            node->children.push_back(field);
        } while (accept(TokenKind::Comma));
    }
    expect(TokenKind::RightBrace, "struct literal closing");
    node->span = spanFrom(begin);
    return node;
}

} // namespace saqut::frontend
