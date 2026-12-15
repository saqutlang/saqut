// İfade ayrıştırıcı: birincil ifadeler (sabit, ad, parantez, `new`, lambda, struct sabiti,
// if/while/for ifadeleri). Lambda/çağrı ayrımı ve struct sabiti kuralları issue #311 adım 3 KARAR.
#include "frontend/FrontendMutation.h"
#include "frontend/Parser.h"

namespace saqut::frontend {

namespace {

// Ifade bağlamında tüketilmeyen belirteçler: çağıranın kurtarma noktası olarak kalır (adım 5).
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

// Derinlik sayacı özyinelemeyi kuran yerlerde tutulur (parseBinary, tekli zincir, blok, tip,
// komut); birincil ifade ayrıca saymaz: `((((a))))` her düzeyde bir sayaç artırır.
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
    case TokenKind::LeftParen: {
        size_t begin = advance().span.begin;
        const SyntaxNode *inner = parseExpression();
        expect(TokenKind::RightParen, "parantez kapanışı");
        SyntaxNode *node = makeNode(NodeKind::Paren, begin);
        node->children = {inner};
        return node;
    }
    case TokenKind::LeftBrace:
        return parseStructLiteral();
    case TokenKind::LeftBracket: {
        size_t begin = current().span.begin;
        if (frontendMutation() != 49) // mutation 49: array literal skipped without a diagnostic
            error(DiagnosticCode::UnsupportedSyntax, spanOf(current()),
                  "array literals (`[1, 2]`) are not supported yet; the literal is skipped",
                  "build the array with `new` and assign the elements");
        size_t nesting = 0;
        do {
            if (at(TokenKind::LeftBracket))
                ++nesting;
            else if (at(TokenKind::RightBracket))
                --nesting;
            advance();
        } while (nesting > 0 && !atEnd());
        return makeNode(NodeKind::ErrorExpression, begin);
    }
    case TokenKind::New:
        return parseNew();
    case TokenKind::If:
        return parseIf(true);
    case TokenKind::While:
        return parseWhile(true);
    case TokenKind::For:
        return parseFor(true);
    case TokenKind::Move:
    case TokenKind::Copy:
        return parseMoveCopyMisplaced();
    case TokenKind::Identifier:
    case TokenKind::Void:
    case TokenKind::Bool:
    case TokenKind::Byte:
    case TokenKind::Int:
    case TokenKind::Uint:
    case TokenKind::Long:
    case TokenKind::Ulong:
    case TokenKind::Double:
    case TokenKind::String:
        if (lookahead(1).kind == TokenKind::LeftParen && isLambdaStart())
            return parseLambda();
        if (current().kind != TokenKind::Identifier) {
            if (lookahead(1).kind == TokenKind::LeftParen) {
                error(DiagnosticCode::TypeKeywordCall, spanOf(current()),
                      "`" + std::string(current().text) +
                          "(...)` çağrı olamaz: tip anahtar "
                          "kelimesi bir fonksiyon değildir",
                      "dönüşüm için `değer as " + std::string(current().text) +
                          "`; lambda için "
                          "`" +
                          std::string(current().text) + "(isim : tip) { ... }`");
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
    node->doubleValue = token.doubleValue;
    return node;
}

// Beklenen ifade yok: sınır belirteçlerine dokunulmaz, diğerleri tek token yutulur (ilerleme
// garantisi).
const SyntaxNode *Parser::parsePrimaryError() {
    size_t begin = current().span.begin;
    if (current().kind == TokenKind::Error) {
        advance(); // Lexer zaten tanıladı: ikinci tanı yok
        return makeNode(NodeKind::ErrorExpression, begin);
    }
    error(DiagnosticCode::ExpectedExpression, spanOf(current()),
          "ifade bekleniyordu, bulunan: " + describe(current()));
    if (!isRecoveryBoundary(current().kind))
        advance();
    return makeNode(NodeKind::ErrorExpression, begin);
}

// `move`/`copy` yalnız çağrı argümanında geçerli; başka yerde tanı verip işlenen ifadeyi korur.
const SyntaxNode *Parser::parseMoveCopyMisplaced() {
    Token modifier = advance();
    if (frontendMutation() != 32)
        error(DiagnosticCode::MoveCopyOutsideArgument, modifier.span,
              "`" + std::string(modifier.text) + "` yalnız çağrı argümanında kullanılabilir",
              "`kanal.send(" + std::string(modifier.text) + " değer)` biçiminde yaz");
    const SyntaxNode *value = parseUnary();
    SyntaxNode *node =
        makeNode(modifier.kind == TokenKind::Move ? NodeKind::MoveArgument : NodeKind::CopyArgument,
                 modifier.span.begin);
    node->children = {value};
    return node;
}

const SyntaxNode *Parser::parseNew() {
    size_t begin = advance().span.begin;
    SyntaxNode *node = makeNode(NodeKind::New, begin);
    node->children.push_back(parseType(false)); // `new` sonrası tip yerindedir: `new List<int>(1)`
    if (expect(TokenKind::LeftParen, "`new Tip(...)` argümanları")) {
        if (!at(TokenKind::RightParen)) {
            do {
                node->children.push_back(parseExpression());
            } while (accept(TokenKind::Comma));
        }
        expect(TokenKind::RightParen, "`new` çağrı kapanışı");
    }
    node->span = file_.span(begin, previousEnd_);
    return node;
}

// Lambda: `Tip(` sonrası ya `isim :` ya da hemen `)` + `{` (yoksa çağrıdır).
bool Parser::isLambdaStart() const {
    if (lookahead(1).kind != TokenKind::LeftParen)
        return false;
    const Token &first = lookahead(2);
    if (first.kind == TokenKind::Identifier && lookahead(3).kind == TokenKind::Colon)
        return true;
    if (frontendMutation() == 28)
        return false; // mutasyon 28: parametresiz lambda tanınmaz
    return first.kind == TokenKind::RightParen && lookahead(3).kind == TokenKind::LeftBrace;
}

const SyntaxNode *Parser::parseLambda() {
    Token typeName = advance();
    SyntaxNode *returnType = makeNodeSpan(NodeKind::NamedType, typeName.span, typeName.text);
    const SyntaxNode *parameters = parseParameterList();
    const SyntaxNode *body = parseBlockOrRecover();
    SyntaxNode *node = makeNode(NodeKind::Lambda, typeName.span.begin);
    node->children = {returnType, parameters, body};
    return node;
}

// `(isim : tip, ...)`; tipsiz parametre tanıdır ama listeye girer.
const SyntaxNode *Parser::parseParameterList() {
    size_t begin = current().span.begin;
    SyntaxNode *list = makeNodeSpan(NodeKind::ParameterList, point(begin));
    if (!expect(TokenKind::LeftParen, "parametre listesi"))
        return list;
    if (!at(TokenKind::RightParen)) {
        do {
            if (!at(TokenKind::Identifier)) {
                error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
                      "parametre adı bekleniyordu, bulunan: " + describe(current()));
                break;
            }
            Token name = advance();
            SyntaxNode *parameter = nullptr;
            if (accept(TokenKind::Colon)) {
                const SyntaxNode *type = parseType();
                parameter = makeNode(NodeKind::Parameter, name.span.begin, name.text);
                parameter->children = {type};
            } else {
                error(DiagnosticCode::MissingTypeAnnotation, name.span,
                      "parametre `" + std::string(name.text) + "` için tip yazılmadı",
                      "`" + std::string(name.text) + " : tip` biçiminde yaz");
                parameter = makeNode(NodeKind::Parameter, name.span.begin, name.text);
                parameter->children = {makeMissing()};
            }
            list->children.push_back(parameter);
        } while (accept(TokenKind::Comma));
    }
    expect(TokenKind::RightParen, "parametre listesi kapanışı");
    list->span = file_.span(begin, previousEnd_);
    return list;
}

// Struct sabiti `{alan = ifade, ...}`: yalnız ifade yerinde; boş `{}` boş sabittir.
const SyntaxNode *Parser::parseStructLiteral() {
    size_t begin = advance().span.begin;
    SyntaxNode *node = makeNode(NodeKind::StructLiteral, begin);
    if (!at(TokenKind::RightBrace)) {
        do {
            if (!at(TokenKind::Identifier)) {
                error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
                      "struct sabitinde alan adı bekleniyordu (`{alan = değer}`), bulunan: " +
                          describe(current()));
                break;
            }
            Token name = advance();
            SyntaxNode *field = nullptr;
            if (expect(TokenKind::Equal, "struct sabitinde `alan = değer`")) {
                const SyntaxNode *value = parseExpression();
                field = makeNode(NodeKind::FieldInitializer, name.span.begin, name.text);
                field->children = {value};
            } else {
                field = makeNode(NodeKind::FieldInitializer, name.span.begin, name.text);
            }
            node->children.push_back(field);
        } while (accept(TokenKind::Comma));
    }
    expect(TokenKind::RightBrace, "struct sabiti kapanışı");
    node->span = file_.span(begin, previousEnd_);
    return node;
}

} // namespace saqut::frontend
