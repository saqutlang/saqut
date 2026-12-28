// `extern "libfoo.so" { ... }`: the functions of a C library, declared without bodies
// (DECISIONS.md K-164, K-170). `extern`, `out` and the words of the block are ordinary names
// everywhere else. What later versions add is named here and refused.
#include "frontend/Parser.h"
#include "support/CompilerMutation.h"

namespace saqut::frontend {

namespace {

constexpr std::string_view kLater = " is not in this version of saQut";

} // namespace

bool Parser::looksLikeExternBlock() const {
    if (!at(TokenKind::Identifier) || current().text != "extern")
        return false;
    const Token &next = lookahead(1);
    if (next.kind == TokenKind::StringLiteral ||
        (next.kind == TokenKind::Identifier && next.text == "optional"))
        return true;
    // `extern libz {`: the quotes are missing
    return next.kind == TokenKind::Identifier &&
           (lookahead(2).kind == TokenKind::LeftBrace || lookahead(2).kind == TokenKind::Dot);
}

SyntaxNode *Parser::parseExternBlock() {
    size_t begin = advance().span.begin; // `extern`
    SyntaxNode *block = makeNode(NodeKind::ExternBlock, begin);
    if (at(TokenKind::Identifier) && current().text != "optional") {
        error(DiagnosticCode::ExpectedToken, spanOf(current()),
              "a library name in quotes was expected, found: " + describe(current()),
              "`extern \"libz.so.1\" { ... }`");
        while (!at(TokenKind::LeftBrace) && !atEnd())
            advance();
        skipGroup();
        block->span = spanFrom(begin);
        return block;
    }
    bool optional = at(TokenKind::Identifier); // looksLikeExternBlock saw `optional`
    if (optional)
        advance();
    do {
        if (!at(TokenKind::StringLiteral)) {
            error(DiagnosticCode::ExpectedToken, spanOf(current()),
                  "a library name in quotes was expected, found: " + describe(current()));
            break;
        }
        block->children.push_back(parseLiteral(NodeKind::String));
    } while (accept(TokenKind::Comma));
    if (optional) { // `as name`: `name.load()` loads the block
        if (accept(TokenKind::As) && at(TokenKind::Identifier))
            block->text = advance().text;
        else
            error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
                  "an `extern optional` block has a name: `as name`",
                  "`extern optional \"library\" as name { ... }`");
    }
    if (expect(TokenKind::LeftBrace, "`extern \"library\" { ... }`")) {
        while (!at(TokenKind::RightBrace) && !atEnd()) {
            size_t mark = progressMark();
            if (const SyntaxNode *function = parseExternItem())
                block->children.push_back(function);
            ensureProgress(mark);
        }
        expect(TokenKind::RightBrace, "the end of an `extern` block");
    }
    block->span = spanFrom(begin);
    return block;
}

// Refuses what starts at the current token and skips it: to its `;` or past its braces.
const SyntaxNode *Parser::rejectExternItem(const std::string &what, const std::string &hint) {
    error(DiagnosticCode::NotSupportedYet, spanOf(current()), what + std::string(kLater), hint);
    while (!atEnd() && !at(TokenKind::RightBrace)) {
        if (at(TokenKind::LeftBrace)) {
            skipGroup();
            accept(TokenKind::Semicolon);
            break;
        }
        if (at(TokenKind::LeftParen)) {
            skipGroup();
            continue;
        }
        if (advance().kind == TokenKind::Semicolon)
            break;
    }
    return nullptr;
}

// A C pointer type written as C writes it: one diagnostic, the declaration is skipped.
const SyntaxNode *Parser::rejectPointer(const std::string &written) {
    bool text = written == "char" || written == "const char";
    error(DiagnosticCode::UnsupportedSyntax, spanOf(current()), "C pointer types are not written",
          text ? "`char*` is written `string`" : "write a `handle`, or an array such as `byte[]`");
    skipExternRest();
    return nullptr;
}

const SyntaxNode *Parser::parseExternItem() {
    size_t begin = current().span.begin;
    bool borrowed = false;
    if (at(TokenKind::Struct))
        return parseExternStruct();
    if (at(TokenKind::Identifier)) { // no C type has these names
        if (current().text == "handle")
            return parseExternHandle();
        if (current().text == "borrowed") {
            advance();
            borrowed = true;
        }
    }
    if (at(TokenKind::Const))
        return rejectPointer("const " + std::string(lookahead(1).text));
    std::string written(current().text);
    const SyntaxNode *returnType = parseType(false);
    if (returnType->kind != NodeKind::Missing && at(TokenKind::Star))
        return rejectPointer(written);
    if (returnType->kind == NodeKind::Missing || !at(TokenKind::Identifier)) {
        if (returnType->kind != NodeKind::Missing)
            error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
                  "the name of the C function was expected, found: " + describe(current()),
                  "`int name(value : int);`");
        skipExternRest();
        return nullptr;
    }
    Token name = advance();
    SyntaxNode *function = makeNode(NodeKind::Function, begin, name.text);
    function->borrowed = borrowed;
    const SyntaxNode *parameters = parseExternParameters();
    if (at(TokenKind::Identifier) && current().text == "frees") { // `string f() frees free;`
        advance();
        if (at(TokenKind::Identifier))
            function->modifier = advance().text;
        else
            error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
                  "`frees` names the C function that gives the text back");
    }
    if (at(TokenKind::LeftBrace)) {
        error(DiagnosticCode::UnsupportedSyntax, spanOf(current()),
              "a function of an `extern` block has no body",
              "end the declaration with `;`: the code is in the library");
        skipGroup();
    } else {
        expect(TokenKind::Semicolon, "`;` after a function of an `extern` block");
    }
    SyntaxNode *body = makeNode(NodeKind::ForeignBody, previousEnd_, name.text);
    function->children = {returnType, parameters, body};
    function->span = spanFrom(begin);
    return function;
}

// `handle Ad;` or `handle Ad close(x) { ... }`: the closer is kept as a function `void close(x :
// Ad)`.
const SyntaxNode *Parser::parseExternHandle() {
    size_t begin = advance().span.begin; // `handle`
    if (!at(TokenKind::Identifier)) {
        error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
              "the name of the handle was expected, found: " + describe(current()), "`handle Name;`");
        skipExternRest();
        return nullptr;
    }
    Token name = advance();
    SyntaxNode *handle = makeNode(NodeKind::ExternHandle, begin, name.text);
    if (!accept(TokenKind::Semicolon)) {
        bool named = at(TokenKind::Identifier) && current().text == "close" &&
                     lookahead(1).kind == TokenKind::LeftParen &&
                     lookahead(2).kind == TokenKind::Identifier;
        if (!named) {
            error(DiagnosticCode::ExpectedToken, spanOf(current()),
                  "`;` or `close(name) { ... }` was expected, found: " + describe(current()));
            skipExternRest();
            return nullptr;
        }
        size_t closerBegin = advance().span.begin; // `close`
        SyntaxNode *closer = makeNode(NodeKind::Function, closerBegin, "close");
        SyntaxNode *list = makeNode(NodeKind::ParameterList, current().span.begin);
        advance(); // `(`
        size_t parameterBegin = current().span.begin;
        SyntaxNode *parameter = makeNode(NodeKind::Parameter, parameterBegin, advance().text);
        parameter->children = {makeNode(NodeKind::NamedType, parameterBegin, name.text)};
        parameter->span = spanFrom(parameterBegin);
        list->children.push_back(parameter);
        expect(TokenKind::RightParen, "`close(name)`");
        list->span = spanFrom(list->span.begin);
        SyntaxNode *result = makeNode(NodeKind::NamedType, closerBegin, "void");
        const SyntaxNode *body = parseBlock();
        closer->children = {result, list, body};
        closer->span = spanFrom(closerBegin);
        handle->children = {closer};
    }
    handle->span = spanFrom(begin);
    return handle;
}

// `struct Ad { field : type; ... }`: the fields in the order C holds them.
const SyntaxNode *Parser::parseExternStruct() {
    size_t begin = advance().span.begin; // `struct`
    if (!at(TokenKind::Identifier)) {
        error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
              "the name of the struct was expected, found: " + describe(current()));
        skipExternRest();
        return nullptr;
    }
    Token name = advance();
    SyntaxNode *node = makeNode(NodeKind::Struct, begin, name.text);
    if (at(TokenKind::Less)) {
        error(DiagnosticCode::NotSupportedYet, spanOf(current()),
              "a generic struct in an `extern` block" + std::string(kLater));
        while (!at(TokenKind::LeftBrace) && !atEnd())
            advance();
    }
    if (accept(TokenKind::LeftParen)) { // `struct Ad(128)`: the size in bytes
        parseExternNumber(*node, "the size of the struct in bytes");
        expect(TokenKind::RightParen, "`struct Name(size)`");
    }
    if (!expect(TokenKind::LeftBrace, "`struct Name { field : type; }`"))
        return node;
    while (!at(TokenKind::RightBrace) && !atEnd()) {
        size_t mark = progressMark();
        parseExternField(*node);
        ensureProgress(mark);
    }
    expect(TokenKind::RightBrace, "the end of a `struct`");
    accept(TokenKind::Semicolon);
    node->span = spanFrom(begin);
    return node;
}

// The number of a `struct` of a block, kept on `node`. What stands there instead is skipped, up to
// the `)` or `;` after it.
void Parser::parseExternNumber(SyntaxNode &node, const std::string &what) {
    if (!at(TokenKind::IntegerLiteral) || current().wide) {
        error(DiagnosticCode::ExpectedToken, spanOf(current()),
              what + " was expected, found: " + describe(current()), "a whole number such as `24`");
        while (!at(TokenKind::RightParen) && !at(TokenKind::Semicolon) &&
               !at(TokenKind::LeftBrace) && !at(TokenKind::RightBrace) && !atEnd())
            advance();
        return;
    }
    node.integerValue = advance().integerValue;
    node.hasValue = true;
}

void Parser::parseExternField(SyntaxNode &structure) {
    if (!at(TokenKind::Identifier) || lookahead(1).kind != TokenKind::Colon) {
        error(DiagnosticCode::ExpectedToken, spanOf(current()),
              "a field of a C struct is written `name : type;`, found: " + describe(current()));
        skipExternRest();
        return;
    }
    size_t begin = current().span.begin;
    SyntaxNode *field = makeNode(NodeKind::Field, begin, advance().text);
    advance(); // `:`
    field->children = {parseType()};
    if (at(TokenKind::LeftBracket)) { // `byte[16]`
        error(DiagnosticCode::NotSupportedYet, spanOf(current()),
              "a fixed-size array field" + std::string(kLater));
        skipExternRest();
        return;
    }
    if (at(TokenKind::Identifier) && current().text == "at") { // `key : uint at 24;`
        advance();
        parseExternNumber(*field, "the offset of the field in bytes");
    }
    expect(TokenKind::Semicolon, "`;` after a field");
    field->span = spanFrom(begin);
    structure.children.push_back(field);
}

void Parser::skipExternRest() {
    while (!atEnd() && !at(TokenKind::RightBrace)) {
        if (at(TokenKind::LeftParen) || at(TokenKind::LeftBrace)) {
            skipGroup();
            continue;
        }
        if (advance().kind == TokenKind::Semicolon)
            break;
    }
}

const SyntaxNode *Parser::parseExternParameters() {
    SyntaxNode *list = makeNode(NodeKind::ParameterList, current().span.begin);
    if (!expect(TokenKind::LeftParen, "parameter list"))
        return list;
    if (!at(TokenKind::RightParen)) {
        do {
            size_t begin = current().span.begin;
            bool out = false, closes = false;
            if (at(TokenKind::Void) && lookahead(1).kind == TokenKind::RightParen) {
                error(DiagnosticCode::UnsupportedSyntax, spanOf(current()),
                      "`void` is not written in a parameter list", "`int f();`");
                advance();
                break;
            }
            if (at(TokenKind::Ellipsis)) {
                error(DiagnosticCode::NotSupportedYet, spanOf(current()),
                      "a variadic C function" + std::string(kLater));
                advance();
                continue;
            }
            if (at(TokenKind::Identifier) && lookahead(1).kind == TokenKind::Identifier) {
                if (current().text == "closes") {
                    advance();
                    closes = true;
                } else if (current().text == "out") {
                    advance();
                    out = true;
                }
            }
            if (!at(TokenKind::Identifier)) {
                error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
                      "a parameter name was expected, found: " + describe(current()),
                      "write `name : type`");
                break;
            }
            SyntaxNode *parameter = makeNode(NodeKind::Parameter, begin, advance().text);
            parameter->modifier = out ? "out" : closes ? "closes" : "";
            if (expect(TokenKind::Colon, "`name : type`"))
                parameter->children = {parseType()};
            else
                parameter->children = {makeMissing()};
            parameter->span = spanFrom(begin);
            list->children.push_back(parameter);
        } while (accept(TokenKind::Comma));
    }
    expect(TokenKind::RightParen, "parameter list closing");
    list->span = spanFrom(list->span.begin);
    return list;
}

} // namespace saqut::frontend
