// Top-level parsing: SourceUnit, function, struct, class, enum, import, export (issue #311
// step 4, #309 round 2). Function vs. expression is decided by a token scan (the `Type name (`
// pattern).
#include "frontend/ForeignWordHints.h"
#include "frontend/FrontendMutation.h"
#include "frontend/Parser.h"
#include "support/CompilerMutation.h"

namespace saqut::frontend {

namespace {

bool isTypeStart(TokenKind kind) {
    return kind == TokenKind::Identifier || kind == TokenKind::Void || isTypeKeyword(kind);
}

} // namespace

const SyntaxNode *Parser::parseSourceUnit() {
    SyntaxNode *unit = makeNodeSpan(NodeKind::SourceUnit, file_.span(0, file_.size()));
    while (!atEnd()) {
        size_t mark = progressMark();
        unit->children.push_back(parseTopLevelItem());
        ensureProgress(mark);
    }
    return unit;
}

const SyntaxNode *Parser::parseTopLevelItem() {
    if (at(TokenKind::Public) || at(TokenKind::Private)) {
        Token modifier = advance();
        error(DiagnosticCode::AccessModifierMisplaced, modifier.span,
              "`" + std::string(modifier.text) + "` is only used inside a class",
              "module-level visibility is given with `export`");
    }
    if (looksLikeFunctionWithoutType())
        return parseFunctionWithoutType();
    if (SyntaxNode *declaration = parseDeclaration(true))
        return declaration;
    return parseStatement();
}

// Skips type tokens (`List<Dict<int, string>>`, `T[]`); returns true if they form a valid type.
bool Parser::skipTypeTokens(size_t &index) const {
    auto kindAt = [&](size_t i) { return lookahead(i).kind; };
    if (!isTypeStart(kindAt(index)) &&
        !(kindAt(index) == TokenKind::Weak && kindAt(index + 1) == TokenKind::Less))
        return false; // `weak<T>` is a type (docs/ADR.md ADR-5)
    ++index;
    if (kindAt(index) == TokenKind::Less) {
        size_t angle = 0;
        for (;; ++index) {
            TokenKind kind = kindAt(index);
            if (kind == TokenKind::Less)
                ++angle;
            else if (kind == TokenKind::Greater) {
                if (--angle == 0) {
                    ++index;
                    break;
                }
            } else if (!isTypeStart(kind) && kind != TokenKind::Weak && kind != TokenKind::Comma &&
                       kind != TokenKind::LeftBracket && kind != TokenKind::RightBracket &&
                       kind != TokenKind::LeftParen && kind != TokenKind::RightParen)
                return false;
        }
    }
    // `T[]` and function type `bool(int, string)` suffixes (a return type may be a function type).
    for (;;) {
        if (kindAt(index) == TokenKind::LeftBracket &&
            kindAt(index + 1) == TokenKind::RightBracket) {
            index += 2;
        } else if (kindAt(index) == TokenKind::LeftParen) {
            size_t parenthesis = 0;
            for (;; ++index) {
                TokenKind kind = kindAt(index);
                if (kind == TokenKind::LeftParen)
                    ++parenthesis;
                else if (kind == TokenKind::RightParen && --parenthesis == 0) {
                    ++index;
                    break;
                } else if (!isTypeStart(kind) && kind != TokenKind::Comma &&
                           kind != TokenKind::LeftBracket && kind != TokenKind::RightBracket &&
                           kind != TokenKind::Less && kind != TokenKind::Greater)
                    return false;
            }
        } else {
            return true;
        }
    }
}

// At statement start `Type name (` is a function definition; otherwise it is an expression (`a < b
// > c;` stays an expression).
bool Parser::looksLikeFunction() const {
    if (frontendMutation() == 44)
        return false; // mutation 44: functions are never recognized
    size_t index = 0;
    if (!skipTypeTokens(index))
        return false;
    if (lookahead(index).kind == TokenKind::Copy) // `copy(self : T, ...)`, a std member (K-198)
        return lookahead(index + 1).kind == TokenKind::LeftParen &&
               lookahead(index + 2).text == "self";
    return lookahead(index).kind == TokenKind::Identifier &&
           lookahead(index + 1).kind == TokenKind::LeftParen;
}

// `Type name<T, U>(`: generic function declaration, out of scope (step 6).
bool Parser::looksLikeGenericFunction() const {
    size_t index = 0;
    if (!skipTypeTokens(index) || lookahead(index).kind != TokenKind::Identifier ||
        lookahead(index + 1).kind != TokenKind::Less)
        return false;
    for (index += 1;; ++index) {
        TokenKind kind = lookahead(index).kind;
        if (kind == TokenKind::Greater)
            return lookahead(index + 1).kind == TokenKind::LeftParen;
        if (kind != TokenKind::Less && kind != TokenKind::Identifier && kind != TokenKind::Comma &&
            kind != TokenKind::Colon && !isTypeStart(kind)) // `<T : Equatable>`
            return false;
    }
}

SyntaxNode *Parser::parseDeclaration(bool topLevel) {
    switch (current().kind) {
    case TokenKind::Export:
        return parseExport(topLevel);
    case TokenKind::Struct:
    case TokenKind::Class:
    case TokenKind::Interface:
    case TokenKind::Enum:
    case TokenKind::Import:
        break;
    default:
        if (looksLikeExternBlock()) {
            if (!topLevel)
                error(DiagnosticCode::MisplacedDeclaration, spanOf(current()),
                      "`extern` blocks are only allowed at file level");
            return parseExternBlock();
        }
        if (!looksLikeFunction() && !looksLikeGenericFunction())
            return nullptr;
        break;
    }
    size_t begin = current().span.begin;
    TokenKind kind = current().kind;
    if (!topLevel) {
        bool isFunction = kind != TokenKind::Struct && kind != TokenKind::Class &&
                          kind != TokenKind::Interface && kind != TokenKind::Enum &&
                          kind != TokenKind::Import;
        if (isFunction)
            error(DiagnosticCode::NestedFunction, spanOf(lookahead(1)),
                  "function definitions are not allowed inside a block (nested functions are not "
                  "supported)",
                  "pass a lambda as a call argument instead: `apply(xs, bool(a : int) { ... })`");
        else
            error(DiagnosticCode::MisplacedDeclaration, spanOf(current()),
                  "`" + std::string(current().text) +
                      "` declarations are only allowed at file level");
    }
    switch (kind) {
    case TokenKind::Struct:
        return parseStruct();
    case TokenKind::Class:
        return parseClass();
    case TokenKind::Interface:
        return parseInterface();
    case TokenKind::Enum:
        return parseEnum();
    case TokenKind::Import:
        return parseImport();
    default:
        return parseFunction(begin,
                             current().kind == TokenKind::Identifier && current().text == "fn");
    }
}

// `export` may precede a function, struct, class, enum, let and const.
SyntaxNode *Parser::parseExport(bool topLevel) {
    Token keyword = advance();
    SyntaxNode *declaration = nullptr;
    if (at(TokenKind::Let) || at(TokenKind::Const)) {
        declaration = parseLetOrConst(true);
        if (!topLevel)
            error(DiagnosticCode::MisplacedDeclaration, keyword.span,
                  "`export` is only allowed at file level");
    } else if (at(TokenKind::Import) || at(TokenKind::Export)) {
        error(DiagnosticCode::InvalidExport, keyword.span,
              "`export` " + std::string(at(TokenKind::Import) ? "import" : "export") +
                  " cannot follow `export`",
              "`export` precedes a function, struct, class, enum, let or const");
        declaration = parseDeclaration(topLevel);
    } else {
        declaration = parseDeclaration(topLevel);
        if (declaration != nullptr && declaration->kind == NodeKind::ExternBlock) {
            error(DiagnosticCode::InvalidExport, keyword.span,
                  "an `extern` block cannot be exported",
                  "export a function or class of this file that calls it");
            return declaration;
        }
        if (declaration == nullptr) {
            error(DiagnosticCode::InvalidExport, keyword.span,
                  "a declaration was expected after `export`, found: " + describe(current()),
                  "`export` precedes a function, struct, class, enum, let or const");
            return makeNode(NodeKind::ErrorStatement, keyword.span.begin);
        }
    }
    declaration->exported = frontendMutation() != 43;
    declaration->span.begin = keyword.span.begin;
    return declaration;
}

// `def name(...)` and its like with a header saQut cannot read: the errors below would not say
// why. A readable header is left to the type checker, `def` may be the name of a struct.
void Parser::checkForeignFunctionHeader() {
    if (!at(TokenKind::Identifier) || !isForeignFunctionWord(current().text) ||
        lookahead(1).kind != TokenKind::Identifier || lookahead(2).kind != TokenKind::LeftParen ||
        compilerMutation() == 642) // mutation 642: a foreign function header gets no hint
        return;
    size_t depth = 0, index = 2;
    bool typed = true, colon = false, empty = true;
    for (; lookahead(index).kind != TokenKind::EndOfFile; ++index) {
        TokenKind kind = lookahead(index).kind;
        if (depth == 1 && (kind == TokenKind::Comma || kind == TokenKind::RightParen)) {
            typed = typed && (colon || empty);
            colon = false;
            empty = true;
        } else if (depth >= 1) {
            empty = false;
            colon = colon || (depth == 1 && kind == TokenKind::Colon);
        }
        if (kind == TokenKind::LeftParen)
            ++depth;
        else if (kind == TokenKind::RightParen && --depth == 0)
            break;
    }
    if (typed && depth == 0 && lookahead(index + 1).kind == TokenKind::LeftBrace)
        return;
    error(DiagnosticCode::LegacyFunctionSyntax, spanOf(current()),
          "`" + std::string(current().text) + "` does not start a saQut function",
          std::string(foreignFunctionHint()));
}

// `Type name(name : type, ...) { }`; `legacy` is the old `fn name() : type { }` spelling
// (diagnostic + hint, the tree is still built).
SyntaxNode *Parser::parseFunction(size_t begin, bool legacy) {
    const SyntaxNode *returnType = nullptr;
    if (legacy) {
        Token keyword = advance();
        error(DiagnosticCode::LegacyFunctionSyntax, keyword.span,
              "the `fn` spelling was removed: functions are written C++ style",
              "`ReturnType name(parameter : type) { ... }`");
    } else {
        checkForeignFunctionHeader();
        returnType = parseType();
    }
    Token name = advance(); // looksLikeFunction Identifier guaranteed it
    const SyntaxNode *typeParameters = at(TokenKind::Less) ? parseTypeParameters() : nullptr;
    const SyntaxNode *parameters = parseParameterList();
    if (legacy) {
        returnType = accept(TokenKind::Colon) ? parseType() : makeMissing();
    }
    const SyntaxNode *body = !legacy && at(TokenKind::Colon) ? parseForeignBody() : parseBody();
    SyntaxNode *function = makeNode(NodeKind::Function, begin, name.text);
    function->children = {returnType, parameters, body};
    if (typeParameters != nullptr)
        function->children.push_back(typeParameters);
    return function;
}

// `: symbol from "source";` in place of a block: the body is C++ (DECISIONS.md K-129).
const SyntaxNode *Parser::parseForeignBody() {
    size_t begin = advance().span.begin; // `:`
    std::string_view symbol;
    if (at(TokenKind::Identifier))
        symbol = advance().text;
    else
        error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
              "the C symbol of the function was expected, found: " + describe(current()),
              "`int name() : symbol from \"runtime\";`");
    SyntaxNode *body = makeNode(NodeKind::ForeignBody, begin, symbol);
    if (expect(TokenKind::From, "`: symbol from \"source\"`")) {
        if (at(TokenKind::StringLiteral))
            body->children.push_back(parseLiteral(NodeKind::String));
        else
            error(DiagnosticCode::UnsupportedSyntax, spanOf(current()),
                  "a string naming the source was expected, found: " + describe(current()));
    }
    expect(TokenKind::Semicolon, "`;` after a function without a body");
    body->span = spanFrom(begin);
    return body;
}

// `<T, U : Equatable>` after a declared name (DECISIONS.md L-7.7, 7.10).
const SyntaxNode *Parser::parseTypeParameters() {
    SyntaxNode *list = makeNode(NodeKind::TypeParameters, advance().span.begin);
    do {
        size_t begin = current().span.begin;
        if (!at(TokenKind::Identifier)) {
            error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
                  "a type parameter name was expected, found: " + describe(current()));
            break;
        }
        SyntaxNode *parameter = makeNode(NodeKind::TypeParameter, begin, advance().text);
        if (accept(TokenKind::Colon)) {
            const SyntaxNode *constraint = parseType(false);
            if (frontendMutation() != 66) // mutation 66: the constraint is dropped
                parameter->children.push_back(constraint);
        }
        parameter->span = spanFrom(begin);
        list->children.push_back(parameter);
    } while (accept(TokenKind::Comma));
    expect(TokenKind::Greater, "type parameter list closing");
    list->span = spanFrom(list->span.begin);
    return list;
}

// `struct Name { field : type; ... }`: fields only; methods and initializers are out of scope (step
// 6).
SyntaxNode *Parser::parseStruct() {
    size_t begin = advance().span.begin;
    std::string_view name;
    if (at(TokenKind::Identifier))
        name = advance().text;
    else
        error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
              "a struct name was expected, found: " + describe(current()));
    SyntaxNode *node = makeNode(NodeKind::Struct, begin, name);
    if (at(TokenKind::Less))
        node->children.push_back(parseTypeParameters());
    if (expect(TokenKind::LeftBrace, "struct body")) {
        while (!at(TokenKind::RightBrace) && !atEnd()) {
            size_t mark = progressMark();
            size_t memberBegin = current().span.begin;
            if (at(TokenKind::Static)) {
                node->children.push_back(
                    parseUnsupported("`static` in a struct is",
                                     "a struct has no `static` members: write it in a class"));
            } else if (isReservedKeyword(current().kind)) {
                node->children.push_back(
                    parseUnsupported("`" + std::string(current().text) + "` is reserved and"));
            } else if (at(TokenKind::Identifier) && lookahead(1).kind == TokenKind::LeftParen) {
                node->children.push_back(parseMethod(memberBegin, ""));
                error(DiagnosticCode::UnsupportedSyntax, node->children.back()->span,
                      "methods/constructors cannot be defined inside a struct (a struct only holds "
                      "fields)",
                      "write the method inside a class or use a plain function");
            } else if (looksLikeFunction()) {
                node->children.push_back(parseMethod(memberBegin, ""));
                error(DiagnosticCode::UnsupportedSyntax, node->children.back()->span,
                      "methods cannot be defined inside a struct (a struct only holds fields)",
                      "write the method inside a class or use a plain function");
            } else {
                node->children.push_back(parseField(memberBegin, "", false));
            }
            ensureProgress(mark);
        }
        expect(TokenKind::RightBrace, "struct closing");
    }
    node->span = spanFrom(begin);
    return node;
}

// `name : type [= expression];`
SyntaxNode *Parser::parseField(size_t begin, std::string_view access, bool allowInitializer) {
    if (!at(TokenKind::Identifier)) {
        error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
              "a field name was expected, found: " + describe(current()));
        if (!at(TokenKind::RightBrace) && !at(TokenKind::Semicolon))
            advance();
        accept(TokenKind::Semicolon);
        SyntaxNode *broken = makeNode(NodeKind::Field, begin);
        broken->access = access;
        return broken;
    }
    Token name = advance();
    const SyntaxNode *type = nullptr;
    if (accept(TokenKind::Colon)) {
        type = parseType();
    } else {
        error(DiagnosticCode::MissingTypeAnnotation, name.span,
              "field `" + std::string(name.text) + "` has no type",
              "`" + std::string(name.text) + " : type;`");
        type = makeMissing();
    }
    const SyntaxNode *initializer = nullptr;
    if (at(TokenKind::Equal)) {
        Token equal = advance();
        if (!allowInitializer)
            error(DiagnosticCode::UnsupportedSyntax, equal.span,
                  "a struct field cannot have a default value (initializers are only for class "
                  "fields)");
        initializer = parseExpression();
    }
    expectSemicolon();
    SyntaxNode *field = makeNode(NodeKind::Field, begin, name.text);
    field->access = access;
    field->children.push_back(type);
    if (initializer != nullptr)
        field->children.push_back(initializer);
    return field;
}

// `Type name(...) { }` (class method); the constructor `Name(...) { }` has a Missing return type
// (DECISIONS.md L-7.5); an interface method `Type name(...);` has a Missing body (7.9).
SyntaxNode *Parser::parseMethod(size_t begin, std::string_view access) {
    const SyntaxNode *returnType = nullptr;
    if (at(TokenKind::Identifier) && lookahead(1).kind == TokenKind::LeftParen) {
        returnType = makeMissing();
    } else {
        returnType = parseType();
    }
    Token name = advance();
    const SyntaxNode *parameters = parseParameterList();
    const SyntaxNode *body = accept(TokenKind::Semicolon) ? makeMissing() : parseBody();
    SyntaxNode *method = makeNode(NodeKind::Method, begin, name.text);
    method->access = access;
    method->children = {returnType, parameters, body};
    return method;
}

// `public { ... }` / `private { ... }`: members of a group do not carry their own access modifier.
SyntaxNode *Parser::parseMemberGroup() {
    Token access = advance();
    advance(); // {
    SyntaxNode *group = makeNode(NodeKind::MemberGroup, access.span.begin);
    group->access = frontendMutation() == 46 ? std::string_view{} : access.text; // mutation 46
    while (!at(TokenKind::RightBrace) && !atEnd()) {
        size_t mark = progressMark();
        group->children.push_back(parseClassMember(true));
        ensureProgress(mark);
    }
    expect(TokenKind::RightBrace, "member group closing");
    group->span = spanFrom(access.span.begin);
    return group;
}

// Modifiers in this order (DECISIONS.md L-7.9): access, then `virtual` or `override`.
SyntaxNode *Parser::parseClassMember(bool insideGroup) {
    size_t begin = current().span.begin;
    bool modifierWord = at(TokenKind::Protected) || at(TokenKind::Virtual) ||
                        at(TokenKind::Override) || at(TokenKind::Static);
    if ((isReservedKeyword(current().kind) && !modifierWord) || looksLikeGenericFunction())
        return parseUnsupported(isReservedKeyword(current().kind)
                                    ? "`" + std::string(current().text) + "` is reserved and"
                                    : "generic method declarations are");
    std::string_view access;
    if (at(TokenKind::Public) || at(TokenKind::Private) || at(TokenKind::Protected)) {
        if (!insideGroup && lookahead(1).kind == TokenKind::LeftBrace)
            return parseMemberGroup();
        Token modifier = advance();
        access = modifier.text;
        if (insideGroup)
            error(DiagnosticCode::AccessModifierMisplaced, modifier.span,
                  "inside an access group a member does not take `" + std::string(modifier.text) +
                      "`",
                  "move the member out of the group block or remove the modifier");
    }
    std::string_view modifier;
    if (at(TokenKind::Virtual) || at(TokenKind::Override))
        modifier = advance().text;
    if (at(TokenKind::Static)) {
        if (!modifier.empty())
            rejectStaticDispatch(spanOf(current()));
        return parseStaticMember(begin, access);
    }
    if (isReservedKeyword(current().kind))
        return parseUnsupported("`" + std::string(current().text) + "` is reserved and");
    if (at(TokenKind::Identifier) && lookahead(1).kind == TokenKind::LeftParen) {
        SyntaxNode *constructor = parseMethod(begin, access); // the checker matches the name
        constructor->modifier = modifier;
        return constructor;
    }
    if (looksLikeFunction()) {
        SyntaxNode *method = parseMethod(begin, access);
        method->modifier = frontendMutation() == 64 ? std::string_view{} : modifier; // mutation 64
        return method;
    }
    if (!modifier.empty())
        error(DiagnosticCode::UnsupportedSyntax, spanOf(current()),
              "`" + std::string(modifier) + "` is only for methods");
    return parseField(begin, access, true);
}

void Parser::rejectStaticDispatch(SourceSpan span) {
    error(DiagnosticCode::UnsupportedSyntax, span,
          "a `static` member cannot be `virtual` or `override`: it is not inherited",
          "remove `virtual` / `override`, or remove `static`");
}

// `[access] static Type name(...) { }` and `[access] static const name : type = value;`
// (DECISIONS.md K-188). There is no `static` variable.
SyntaxNode *Parser::parseStaticMember(size_t begin, std::string_view access) {
    Token keyword = advance(); // static
    if (at(TokenKind::Public) || at(TokenKind::Private) || at(TokenKind::Protected)) {
        Token level = advance();
        error(DiagnosticCode::AccessModifierMisplaced, level.span,
              "`static` is written after the access level",
              "write `" + std::string(level.text) + " static`");
        access = level.text;
    }
    if (at(TokenKind::Virtual) || at(TokenKind::Override))
        rejectStaticDispatch(spanOf(advance()));
    if (at(TokenKind::Const)) {
        SyntaxNode *constant = parseLetOrConst(true);
        constant->modifier = "static";
        constant->access = access;
        constant->span.begin = begin;
        return constant;
    }
    if (at(TokenKind::Let) ||
        (at(TokenKind::Identifier) && lookahead(1).kind == TokenKind::Colon)) {
        error(DiagnosticCode::UnsupportedSyntax, keyword.span,
              "a class has no `static` variables, only `static const` and `static` functions",
              "write `static const`, or for a value that changes a file-level `let`");
        skipConstruct();
        return makeNode(NodeKind::ErrorStatement, begin);
    }
    bool constructor = at(TokenKind::Identifier) && lookahead(1).kind == TokenKind::LeftParen;
    if (constructor || looksLikeFunction()) {
        SyntaxNode *method = parseMethod(begin, access); // a `static` constructor: the checker
        method->modifier = "static";
        return method;
    }
    if (looksLikeGenericFunction())
        return parseUnsupported("generic method declarations are");
    error(DiagnosticCode::UnsupportedSyntax, keyword.span,
          "`static` cannot be written here; the construct is skipped",
          "`static` is written before a method or a `const`");
    skipConstruct();
    return makeNode(NodeKind::ErrorStatement, begin);
}

// `extends Base` (one) and `implements A, B` after the class name.
void Parser::parseClassHeader(SyntaxNode *node) {
    if (at(TokenKind::Extends)) {
        SyntaxNode *base = makeNode(NodeKind::ClassBase, advance().span.begin);
        base->children.push_back(parseType());
        if (at(TokenKind::Comma))
            error(DiagnosticCode::UnsupportedSyntax, spanOf(current()),
                  "a class extends one class only (single inheritance)",
                  "use `implements` for interfaces");
        while (accept(TokenKind::Comma))
            parseType();
        base->span = spanFrom(base->span.begin);
        if (frontendMutation() != 65) // mutation 65: the base class is lost
            node->children.push_back(base);
    }
    if (at(TokenKind::Implements)) {
        SyntaxNode *list = makeNode(NodeKind::ClassInterfaces, advance().span.begin);
        do
            list->children.push_back(parseType());
        while (accept(TokenKind::Comma));
        list->span = spanFrom(list->span.begin);
        node->children.push_back(list);
    }
    if (at(TokenKind::Extends))
        error(DiagnosticCode::UnsupportedSyntax, spanOf(current()),
              "`extends` comes before `implements`");
}

// `interface Name { Type method(parameters); ... }`: bodiless methods only (DECISIONS.md L-7.9).
SyntaxNode *Parser::parseInterface() {
    size_t begin = advance().span.begin;
    std::string_view name;
    if (at(TokenKind::Identifier))
        name = advance().text;
    else
        error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
              "an interface name was expected, found: " + describe(current()));
    SyntaxNode *node = makeNode(NodeKind::Interface, begin, name);
    if (at(TokenKind::Less) || at(TokenKind::Extends))
        error(DiagnosticCode::UnsupportedSyntax, spanOf(current()),
              at(TokenKind::Less) ? "generic interfaces are not supported yet"
                                  : "an interface cannot extend another one yet");
    while (!at(TokenKind::LeftBrace) && !atEnd() && !at(TokenKind::Semicolon) &&
           !at(TokenKind::RightBrace))
        advance();
    if (expect(TokenKind::LeftBrace, "interface body")) {
        while (!at(TokenKind::RightBrace) && !atEnd()) {
            size_t mark = progressMark();
            size_t memberBegin = current().span.begin;
            if (at(TokenKind::Static)) {
                node->children.push_back(parseUnsupported(
                    "`static` in an interface is", "an interface has no `static` members: write it "
                                                   "in a class"));
            } else if (looksLikeFunction()) {
                SyntaxNode *method = parseMethod(memberBegin, "public");
                if (method->children[2]->kind != NodeKind::Missing)
                    error(DiagnosticCode::UnsupportedSyntax, method->span,
                          "an interface method has no body",
                          "`" + std::string(method->text) + "(...);`");
                node->children.push_back(method);
            } else {
                node->children.push_back(parseUnsupported(
                    "only method declarations `Type name(...);` are allowed in an interface; " +
                    describe(current()) + " is"));
            }
            ensureProgress(mark);
        }
        expect(TokenKind::RightBrace, "interface closing");
    }
    node->span = spanFrom(begin);
    return node;
}

SyntaxNode *Parser::parseClass() {
    size_t begin = advance().span.begin;
    std::string_view name;
    if (at(TokenKind::Identifier))
        name = advance().text;
    else
        error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
              "a class name was expected, found: " + describe(current()));
    SyntaxNode *node = makeNode(NodeKind::Class, begin, name);
    if (at(TokenKind::Less))
        node->children.push_back(parseTypeParameters());
    parseClassHeader(node);
    if (expect(TokenKind::LeftBrace, "class body")) {
        while (!at(TokenKind::RightBrace) && !atEnd()) {
            size_t mark = progressMark();
            node->children.push_back(parseClassMember(false));
            ensureProgress(mark);
        }
        expect(TokenKind::RightBrace, "class closing");
    }
    node->span = spanFrom(begin);
    return node;
}

// `enum Name { A, B = 2, C }`: a value is only an integer literal. One comma may follow the last
// member (DECISIONS.md K-165).
SyntaxNode *Parser::parseEnum() {
    size_t begin = advance().span.begin;
    std::string_view name;
    if (at(TokenKind::Identifier))
        name = advance().text;
    else
        error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
              "an enum name was expected, found: " + describe(current()));
    SyntaxNode *node = makeNode(NodeKind::Enum, begin, name);
    if (expect(TokenKind::LeftBrace, "enum body")) {
        while (!at(TokenKind::RightBrace)) {
            if (at(TokenKind::Comma)) {
                rejectExtraComma(DiagnosticCode::ExpectedIdentifier, "an enum member name");
                continue;
            }
            if (!at(TokenKind::Identifier)) {
                error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
                      "an enum member name was expected, found: " + describe(current()));
                break;
            }
            Token member = advance();
            SyntaxNode *item = makeNode(NodeKind::EnumMember, member.span.begin, member.text);
            if (accept(TokenKind::Equal)) {
                if (at(TokenKind::IntegerLiteral)) {
                    if (current().wide)
                        error(DiagnosticCode::NumberTooLarge, spanOf(current()),
                              "number too large (maximum 18446744073709551615)");
                    item->integerValue = advance().integerValue;
                    item->hasValue = true;
                } else {
                    error(DiagnosticCode::InvalidEnumValue, spanOf(current()),
                          "an enum value must be an integer literal, found: " +
                              describe(current()));
                    while (!at(TokenKind::Comma) && !at(TokenKind::RightBrace) && !atEnd())
                        advance();
                }
            }
            item->span = spanFrom(member.span.begin);
            node->children.push_back(item);
            if (!accept(TokenKind::Comma))
                break;
        }
        expect(TokenKind::RightBrace, "enum closing");
    }
    node->span = spanFrom(begin);
    return node;
}

// `import { a, b as B } from "path.sqt";`: there is no nameless or star import.
SyntaxNode *Parser::parseImport() {
    size_t begin = advance().span.begin;
    SyntaxNode *node = makeNode(NodeKind::Import, begin);
    if (!at(TokenKind::LeftBrace)) {
        error(DiagnosticCode::InvalidImport, spanOf(current()),
              "imported names are written inside `{ ... }`; there is no nameless or star import, "
              "found: " +
                  describe(current()),
              "`import { name, other as alias } from \"file.sqt\";`");
        while (!at(TokenKind::Semicolon) && !atEnd() && !at(TokenKind::RightBrace) &&
               !at(TokenKind::Let) && !at(TokenKind::Const) && !at(TokenKind::Export) &&
               !at(TokenKind::Import))
            advance();
        accept(TokenKind::Semicolon);
        node->span = spanFrom(begin);
        return node;
    }
    advance();
    if (!at(TokenKind::RightBrace)) {
        do {
            if (!at(TokenKind::Identifier)) {
                error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
                      "an imported name was expected, found: " + describe(current()));
                break;
            }
            Token name = advance();
            SyntaxNode *specifier = makeNode(NodeKind::ImportSpecifier, name.span.begin, name.text);
            if (accept(TokenKind::As)) {
                if (at(TokenKind::Identifier)) {
                    Token alias = advance();
                    specifier->children.push_back(
                        makeNodeSpan(NodeKind::Name, alias.span, alias.text));
                } else {
                    error(DiagnosticCode::ExpectedIdentifier, spanOf(current()),
                          "an alias was expected after `as`, found: " + describe(current()));
                }
            }
            specifier->span = spanFrom(name.span.begin);
            node->children.push_back(specifier);
        } while (accept(TokenKind::Comma));
    }
    expect(TokenKind::RightBrace, "import list closing");
    if (expect(TokenKind::From, "`import { ... } from \"file\"`")) {
        if (at(TokenKind::StringLiteral)) {
            Token path = advance();
            node->children.push_back(makeNodeSpan(NodeKind::String, path.span, path.text));
        } else {
            error(DiagnosticCode::ExpectedToken, spanOf(current()),
                  "a file path (string) was expected after `from`, found: " + describe(current()));
        }
    }
    expectSemicolon();
    node->span = spanFrom(begin);
    return node;
}

} // namespace saqut::frontend
