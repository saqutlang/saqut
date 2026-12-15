// Komut ayrıştırıcı: blok, let/const, atama, return/yield/break/continue, if/while/for.
// Kurallar issue #311 adım 3–4 KARAR: gövde her zaman süslü blok, atama ifade değil komuttur,
// `}` ile biten komuttan sonra `;` gerekmez, eksik `;` önceki token'ın sonunu işaretler.
#include "frontend/FrontendMutation.h"
#include "frontend/Parser.h"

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

void Parser::expectSemicolon() {
    if (accept(TokenKind::Semicolon) ||
        frontendMutation() == 45) // mutation 45: missing ';' is silent
        return;
    error(DiagnosticCode::ExpectedSemicolon, point(previousEnd_),
          "`;` bekleniyordu (komut sonu), bulunan: " + describe(current()),
          "komutun sonuna `;` ekle");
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
    expect(TokenKind::RightBrace, "blok kapanışı");
    block->span = file_.span(begin, previousEnd_);
    return block;
}

// Gövde süslü blok olmalı: değilse tanı verir, yazılan tek komutu bloğa sararak ağacı korur.
const SyntaxNode *Parser::parseBlockOrRecover() {
    if (at(TokenKind::LeftBrace))
        return parseBlock();
    size_t begin = current().span.begin;
    error(DiagnosticCode::ExpectedBlock, spanOf(current()),
          "süslü blok `{ ... }` bekleniyordu, bulunan: " + describe(current()),
          "gövde her zaman süslü blok içinde yazılır");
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
    block->span = file_.span(begin, previousEnd_);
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
        // A statement cannot start here: report once, drop the token, keep parsing siblings.
        error(DiagnosticCode::UnexpectedToken, spanOf(current()),
              "unexpected " + describe(current()) + " at the start of a statement");
        advance();
        return makeNode(NodeKind::ErrorStatement, begin);
    default:
        break;
    }
    if (isReservedKeyword(current().kind) || looksLikeGenericFunction())
        return parseUnsupported(isReservedKeyword(current().kind)
                                    ? "`" + std::string(current().text) + "` is a reserved word"
                                    : "generic function declarations");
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
    case TokenKind::Return:
    case TokenKind::Yield:
        return parseReturnOrYield();
    case TokenKind::Break:
    case TokenKind::Continue: {
        Token keyword = advance();
        expectSemicolon();
        return makeNode(keyword.kind == TokenKind::Break ? NodeKind::Break : NodeKind::Continue,
                        begin);
    }
    case TokenKind::Semicolon:
        advance();
        warning(DiagnosticCode::RedundantSemicolon, file_.span(begin, previousEnd_),
                "gereksiz noktalı virgül (boş komut)");
        return makeNode(NodeKind::EmptyStatement, begin);
    default:
        return parseSimpleStatement(true);
    }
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
    declaration->span = file_.span(begin, previousEnd_);
    return declaration;
}

// `isim : tip [= ifade]`. Tip yazılmadıysa MissingTypeAnnotation tanısı verilir, ayrıştırma sürer.
const SyntaxNode *Parser::parseDeclarator(bool isConst) {
    size_t begin = current().span.begin;
    if (!at(TokenKind::Identifier)) {
        error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
              "değişken adı bekleniyordu, bulunan: " + describe(current()));
        return makeNodeSpan(NodeKind::Declarator, point(begin));
    }
    Token name = advance();
    SyntaxNode *declarator = nullptr;
    const SyntaxNode *type = nullptr;
    if (accept(TokenKind::Colon)) {
        type = parseType();
    } else {
        error(DiagnosticCode::MissingTypeAnnotation, name.span,
              "`" + std::string(name.text) + "` için tip yazılmadı (tip çıkarımı yok)",
              "`" + std::string(name.text) + " : tip` biçiminde yaz");
        type = makeMissing();
    }
    const SyntaxNode *initializer = nullptr;
    if (accept(TokenKind::Equal)) {
        initializer = parseExpression();
    } else if (isConst) {
        error(DiagnosticCode::ConstWithoutInitializer, name.span,
              "`const " + std::string(name.text) + "` başlatıcısız olamaz",
              "`= değer` ekle ya da `let` kullan");
    }
    declarator = makeNode(NodeKind::Declarator, begin, name.text);
    declarator->children.push_back(type);
    if (initializer != nullptr)
        declarator->children.push_back(initializer);
    return declarator;
}

// İfade komutu ya da atama (`hedef = ifade;`, `+= -= *= /= %=`). Atama ifade değildir,
// zincirlenmez.
const SyntaxNode *Parser::parseSimpleStatement(bool requireSemicolon) {
    size_t begin = current().span.begin;
    const SyntaxNode *expression = parseExpression();
    SyntaxNode *statement = nullptr;
    if (isAssignmentOperator(current().kind)) {
        Token op = advance();
        if (!isAssignable(*expression))
            error(DiagnosticCode::InvalidAssignmentTarget, expression->span,
                  "atamanın solu değişken, alan ya da indeks olmalı",
                  "`ad = değer`, `nesne.alan = değer` ya da `dizi[i] = değer`");
        const SyntaxNode *value = parseExpression();
        if (isAssignmentOperator(current().kind) && frontendMutation() != 33) {
            error(DiagnosticCode::ChainedAssignment, spanOf(current()),
                  "atama zincirlenemez (`a = b = c`): atama ifade değil komuttur",
                  "her atamayı ayrı komut yaz");
            advance();
            parseExpression();
        }
        statement = makeNode(NodeKind::Assignment, begin, op.text);
        statement->children = {expression, value};
    } else {
        statement = makeNode(NodeKind::ExpressionStatement, begin);
        statement->children = {expression};
    }
    if (requireSemicolon)
        expectSemicolon();
    statement->span = file_.span(begin, previousEnd_);
    return statement;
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
                  "`yield` sonrasında ifade bekleniyordu, bulunan: " + describe(current()));
        else
            value = parseExpression();
    }
    expectSemicolon();
    node = makeNode(isReturn ? NodeKind::Return : NodeKind::Yield, keyword.span.begin);
    if (value != nullptr)
        node->children.push_back(value);
    return node;
}

const SyntaxNode *Parser::parseIf(bool isExpression) {
    Token keyword = advance();
    const SyntaxNode *condition = nullptr;
    if (at(TokenKind::Let)) {
        // `if let v : T = a.b { }` (#309 tur 1/11) için yazım kararı yok: desteklenmiyor, bağlama
        // korunur.
        error(DiagnosticCode::UnsupportedSyntax, spanOf(current()),
              "`if let` bağlaması henüz desteklenmiyor (yazımı karara bağlanmadı)");
        condition = parseLetOrConst(false);
    } else {
        bool hasParen = expect(TokenKind::LeftParen, "`if (koşul)` parantezi");
        condition = parseExpression();
        if (hasParen)
            expect(TokenKind::RightParen, "`if` koşul kapanışı");
    }
    const SyntaxNode *thenBlock = parseBlockOrRecover();
    SyntaxNode *node =
        makeNode(isExpression ? NodeKind::IfExpression : NodeKind::IfStatement, keyword.span.begin);
    node->children = {condition, thenBlock};
    if (accept(TokenKind::Else)) {
        DepthScope depth(*this); // long `else if` chains recurse
        if (!depth.ok())
            return node;
        node->children.push_back(at(TokenKind::If) ? parseIf(isExpression) : parseBlockOrRecover());
    } else if (isExpression && frontendMutation() != 34) {
        error(DiagnosticCode::ExpressionIfMissingElse, keyword.span,
              "değer olarak kullanılan `if` ifadesinde `else` zorunlu",
              "`else { yield değer; }` ekle");
    }
    node->span = file_.span(keyword.span.begin, previousEnd_);
    return node;
}

const SyntaxNode *Parser::parseWhile(bool isExpression) {
    Token keyword = advance();
    bool hasParen = expect(TokenKind::LeftParen, "`while (koşul)` parantezi");
    const SyntaxNode *condition = parseExpression();
    if (hasParen)
        expect(TokenKind::RightParen, "`while` koşul kapanışı");
    const SyntaxNode *body = parseBlockOrRecover();
    SyntaxNode *node = makeNode(isExpression ? NodeKind::WhileExpression : NodeKind::WhileStatement,
                                keyword.span.begin);
    node->children = {condition, body};
    return node;
}

// `for (başlatıcı; koşul; adım) { }`: C tarzı üç parça; boş parça Missing düğümüdür.
const SyntaxNode *Parser::parseFor(bool isExpression) {
    Token keyword = advance();
    SyntaxNode *node = makeNode(isExpression ? NodeKind::ForExpression : NodeKind::ForStatement,
                                keyword.span.begin);
    bool hasParen = expect(TokenKind::LeftParen, "`for (...)` parantezi");
    if (at(TokenKind::Semicolon))
        node->children.push_back(makeMissing());
    else if (at(TokenKind::Let) || at(TokenKind::Const))
        node->children.push_back(parseLetOrConst(false));
    else
        node->children.push_back(parseSimpleStatement(false));
    if (at(TokenKind::In) && frontendMutation() != 50) { // mutation 50: for-each not recognized
        // for-each is out of scope (step 6): skip the rest of the header, keep the body.
        error(DiagnosticCode::UnsupportedSyntax, spanOf(current()),
              "for-each (`for (let x : T in items)`) is not supported yet",
              "use the three-part `for (let i : int = 0; i < n; i += 1) { }`");
        size_t nesting = 0;
        while (!atEnd() && !(nesting == 0 && at(TokenKind::RightParen))) {
            if (at(TokenKind::LeftParen))
                ++nesting;
            else if (at(TokenKind::RightParen))
                --nesting;
            advance();
        }
        node->children.push_back(makeMissing());
        node->children.push_back(makeMissing());
        if (hasParen)
            expect(TokenKind::RightParen, "`for` header end");
        node->children.push_back(parseBlockOrRecover());
        node->span = file_.span(keyword.span.begin, previousEnd_);
        return node;
    }
    expect(TokenKind::Semicolon, "`for` başlatıcı sonrası");
    node->children.push_back(at(TokenKind::Semicolon) ? makeMissing() : parseExpression());
    expect(TokenKind::Semicolon, "`for` koşul sonrası");
    node->children.push_back(at(TokenKind::RightParen) ? makeMissing()
                                                       : parseSimpleStatement(false));
    if (hasParen)
        expect(TokenKind::RightParen, "`for` başlığı kapanışı");
    node->children.push_back(parseBlockOrRecover());
    node->span = file_.span(keyword.span.begin, previousEnd_);
    return node;
}

} // namespace saqut::frontend

namespace saqut::frontend {

SyntaxNode *Parser::parseUnsupported(const std::string &what, const std::string &suggestion) {
    size_t begin = current().span.begin;
    if (frontendMutation() != 48) // mutation 48: unsupported construct is silently accepted
        error(DiagnosticCode::UnsupportedSyntax, spanOf(current()),
              what + " is not supported yet; the construct is skipped", suggestion);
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
    return makeNode(NodeKind::ErrorStatement, begin);
}

} // namespace saqut::frontend
