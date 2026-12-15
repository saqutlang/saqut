// İfade ayrıştırıcı (Pratt): ikili işleçler, `as`, tekli, sonek (`.` `()` `[]` `?` `catch` `else`).
// Öncelik tablosu (yüksekten alçağa) issue #311 adım 3 KARAR; birleşim ve zincir kuralları orada.
#include "frontend/FrontendMutation.h"
#include "frontend/Parser.h"

namespace saqut::frontend {

namespace {

struct BinaryOperator {
    bool valid = false;
    int precedence = 0;
    bool rightAssociative = false;
    bool nonAssociative = false; // karşılaştırma/eşitlik zincirlenmez
    size_t tokenCount = 1;
    std::string_view text;
};

// Düşükten yükseğe: ?? || && ==/!= </<=/>/>= | ^ & kaydırma +- */%
BinaryOperator binaryOperatorOf(const Token &token, const Token &following) {
    auto make = [&](int precedence, bool right = false, bool nonAssociative = false) {
        return BinaryOperator{true, precedence, right, nonAssociative, 1, token.text};
    };
    int additive = frontendMutation() == 22 ? 11 : 10; // mutasyon 22: `+ -` ve `* / %` aynı düzey
    switch (token.kind) {
    case TokenKind::QuestionQuestion:
        return make(1, frontendMutation() != 24); // mutasyon 24: sol birleşimli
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
        return make(frontendMutation() == 23 ? 4 : 8); // mutasyon 23: `&` eşitlikten gevşek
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
           name == "floor" || name == "ceil";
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
                      "karşılaştırma zincirlenmez: `" + std::string(operatorToken.text) + "` ve `" +
                          std::string(current().text) + "` birlikte yazılamaz",
                      "parantez kullan: `(a < b) == c`");
        }
        ensureProgress(mark);
    }
    return left;
}

// `as` ve `as<kip>`: tekliden gevşek, çarpmadan sıkı; sol birleşimli.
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
                      "bilinmeyen dönüşüm kipi `" + std::string(mode) + "`",
                      "kipler: wrap clamp truncate round floor ceil");
        } else {
            error(DiagnosticCode::InvalidCastMode, spanOf(current()),
                  "`as<` sonrasında dönüşüm kipi bekleniyordu, bulunan: " + describe(current()),
                  "kipler: wrap clamp truncate round floor ceil");
        }
        expect(TokenKind::Greater, "`as<kip>` kapanışı");
    }
    // Hedef: yalnız tip anahtar kelimesi ya da (enum için) tanımlayıcı; tip bağımsız değişkeni
    // almaz.
    SyntaxNode *target = nullptr;
    if (isTypeKeyword(current().kind) || at(TokenKind::Identifier)) {
        Token name = advance();
        target = makeNodeSpan(NodeKind::NamedType, name.span, name.text);
    } else {
        error(DiagnosticCode::ExpectedType, spanOf(current()),
              "`as` sonrasında tip bekleniyordu, bulunan: " + describe(current()));
        target = makeMissing();
    }
    SyntaxNode *node = makeNode(NodeKind::Cast, operand->span.begin, mode);
    node->children = {operand, target};
    return node;
}

const SyntaxNode *Parser::parseUnary() {
    if (at(TokenKind::Minus) || at(TokenKind::Bang) || at(TokenKind::Tilde)) {
        DepthScope depth(*this); // `!!!!...` zinciri özyinelemelidir
        if (!depth.ok())
            return makeError(NodeKind::ErrorExpression, current().span.begin);
        Token op = advance();
        // Mutasyon 26: tekli işleç `as`'tan gevşek olur (`-(x as byte)`).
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
            if (!at(TokenKind::Identifier)) {
                error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
                      "`.` sonrasında alan adı bekleniyordu, bulunan: " + describe(current()));
                SyntaxNode *node = makeNode(NodeKind::Member, expression->span.begin);
                node->children = {expression};
                expression = node;
                break;
            }
            Token name = advance();
            SyntaxNode *node = makeNode(NodeKind::Member, expression->span.begin, name.text);
            node->children = {expression};
            expression = node;
        } else if (at(TokenKind::LeftParen)) {
            expression = parseCallArguments(expression);
        } else if (at(TokenKind::LeftBracket)) {
            advance();
            const SyntaxNode *index = parseExpression();
            expect(TokenKind::RightBracket, "indeks kapanışı");
            SyntaxNode *node = makeNode(NodeKind::Index, expression->span.begin);
            node->children = {expression, index};
            expression = node;
        } else if (at(TokenKind::Question)) {
            expression = parseQuestionSuffix(expression);
            if (expression->kind == NodeKind::ErrorExpression)
                break;
        } else if (at(TokenKind::Catch) || at(TokenKind::Else)) {
            expression = parseHandlerSuffix(expression);
            if (frontendMutation() == 31)
                break; // mutasyon 31: işleyici zincirlenmez
        } else {
            break;
        }
        ensureProgress(mark);
    }
    return expression;
}

const SyntaxNode *Parser::parseCallArguments(const SyntaxNode *callee) {
    advance(); // (
    SyntaxNode *call = makeNode(NodeKind::Call, callee->span.begin);
    call->children.push_back(callee);
    if (!at(TokenKind::RightParen)) {
        do {
            size_t mark = progressMark();
            if (at(TokenKind::Move) || at(TokenKind::Copy)) {
                Token modifier = advance();
                const SyntaxNode *value = parseExpression();
                SyntaxNode *argument =
                    makeNode(modifier.kind == TokenKind::Move ? NodeKind::MoveArgument
                                                              : NodeKind::CopyArgument,
                             modifier.span.begin);
                argument->children = {value};
                call->children.push_back(argument);
            } else {
                call->children.push_back(parseExpression());
            }
            ensureProgress(mark);
        } while (accept(TokenKind::Comma));
    }
    expect(TokenKind::RightParen, "çağrı kapanışı");
    call->span = file_.span(call->span.begin, previousEnd_);
    return call;
}

// `?` sonrası aynı satırda ifade başlıyorsa üçlü koşul denenmiştir: tek tanı, tüm yazım tek hata
// düğümü.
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
          "üçlü koşul (`a ? b : c`) yok; `?` yalnız hata iletmek için kullanılır",
          "if ifadesi kullan: `if (koşul) { yield b; } else { yield c; }`");
    SyntaxNode *node = makeNode(NodeKind::ErrorExpression, operand->span.begin);
    node->children.push_back(operand);
    node->children.push_back(parseExpression());
    if (accept(TokenKind::Colon))
        node->children.push_back(parseExpression());
    node->span = file_.span(operand->span.begin, previousEnd_);
    return node;
}

// `catch e { }` (Result) ve `else { }` (opt): hemen soldaki sonek ifadeye bağlanır.
const SyntaxNode *Parser::parseHandlerSuffix(const SyntaxNode *operand) {
    bool isCatch = at(TokenKind::Catch);
    advance();
    std::string_view binding;
    if (isCatch) {
        if (at(TokenKind::Identifier))
            binding = advance().text;
        else
            error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
                  "`catch` sonrasında hata değişkeninin adı bekleniyordu, bulunan: " +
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
