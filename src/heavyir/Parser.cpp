// The .hir parser: the public parse() function, the pass driver and token helpers.
// Format example:
//
//   file #1 "src/list.sqt"
//   obj Node { val: i64, next: opt<Node> }
//   extern void @print_i64(i64)
//
//   func i64 @sum(Node %head) @1:3:1 {
//     var i64 $s = 0
//     br loop
//     loop { ... }
//   }
//
// The class declaration is in HeavyIrParser.h; the implementation is in
// ParserDebug/Declarations/Instructions.cpp.
#include "heavyir/Parser.h"

#include "heavyir/HeavyIrParser.h"

#include <cstdlib>

namespace saqut::hir {

namespace detail {

void HeavyIrParser::run() {
    for (int pass = 1; pass <= 5; ++pass) {
        position_ = 0;
        while (true) {
            skipNewlines();
            if (at(TokenKind::EndOfFile))
                break;
            parseTopLevel(pass);
        }
    }
}

// ---------------------------------------------------------------- token helpers

std::string HeavyIrParser::describe(const Token &token) {
    switch (token.kind) {
    case TokenKind::EndOfFile:
        return "end of file";
    case TokenKind::Newline:
        return "end of line";
    case TokenKind::Local:
        return "%" + token.text;
    case TokenKind::Variable:
        return "$" + token.text;
    case TokenKind::Global:
        return "@" + token.text;
    case TokenKind::String:
        return "\"" + token.text + "\"";
    default:
        return token.text;
    }
}

void HeavyIrParser::expectPunctuation(const char *text) {
    if (!atPunctuation(text))
        fail(std::string("expected '") + text + "', found '" + describe(current()) + "'");
    ++position_;
}

void HeavyIrParser::expectIdentifier(const char *text) {
    if (!atIdentifier(text))
        fail(std::string("expected '") + text + "', found '" + describe(current()) + "'");
    ++position_;
}

std::string HeavyIrParser::expectIdentifierName() {
    if (!at(TokenKind::Identifier))
        fail("expected a name, found '" + describe(current()) + "'");
    return next().text;
}

void HeavyIrParser::expectEndOfLine() {
    if (!at(TokenKind::Newline) && !at(TokenKind::EndOfFile))
        fail("expected end of line, found '" + describe(current()) + "'");
    skipNewlines();
}

uint64_t HeavyIrParser::expectUnsigned() {
    if (!at(TokenKind::Number))
        fail("expected a number, found '" + describe(current()) + "'");
    Token token = next();
    char *end = nullptr;
    uint64_t value = std::strtoull(token.text.c_str(), &end, 10);
    if (*end)
        fail(token, "invalid integer '" + token.text + "'");
    return value;
}

void HeavyIrParser::skipLine() {
    while (!at(TokenKind::Newline) && !at(TokenKind::EndOfFile)) {
        if (atPunctuation("{")) {
            skipBraces();
            continue;
        }
        ++position_;
    }
}

void HeavyIrParser::skipBraces() {
    int depth = 0;
    do {
        if (atPunctuation("{"))
            ++depth;
        else if (atPunctuation("}"))
            --depth;
        else if (at(TokenKind::EndOfFile))
            fail("unclosed '{'");
        ++position_;
    } while (depth > 0);
}

bool HeavyIrParser::atLocation() const {
    return at(TokenKind::Global) && peekPunctuation(":") &&
           std::all_of(current().text.begin(), current().text.end(), isDigit);
}

// @file:line:column; the file number must be defined by `file #N` in the text
SrcLoc HeavyIrParser::parseLocation() {
    Token fileToken = next();
    unsigned id = (unsigned)std::strtoul(fileToken.text.c_str(), nullptr, 10);
    auto found = fileIds_.find(id);
    if (found == fileIds_.end())
        fail(fileToken, "undefined file #" + fileToken.text + " ('file #" + fileToken.text +
                            " \"...\"' is required at the start of the module)");
    expectPunctuation(":");
    SrcLoc location;
    location.file = found->second;
    location.line = (unsigned)expectUnsigned();
    expectPunctuation(":");
    location.col = (unsigned)expectUnsigned();
    return location;
}

// ---------------------------------------------------------------- top level

void HeavyIrParser::parseTopLevel(int pass) {
    if (atIdentifier("debug")) {
        if (pass == 5)
            parseDebug();
        else
            skipLine();
    } else if (atIdentifier("file")) {
        parseFileDirective(pass);
    } else if (atIdentifier("struct") || atIdentifier("obj")) {
        parseTypeDirective(pass);
    } else if (atIdentifier("acyclic")) { // acyclic Name: the type is left out of the cycle analysis
        if (pass == 2) {
            ++position_;
            Token nameToken = current();
            TypeDef *definition = builder_.findType(expectIdentifierName());
            if (!definition)
                fail(nameToken, "undefined type '" + nameToken.text + "'");
            builder_.setAcyclic(definition);
        }
        skipLine();
    } else if (atIdentifier("fntable")) {
        parseTableDirective(pass);
    } else if (atIdentifier("global")) {
        parseGlobalDirective(pass);
    } else if (atIdentifier("fntables")) {
        if (pass == 4) // after every function header (pass 3)
            parseTableImplementations();
        else
            skipLine();
    } else if (atIdentifier("func") || atIdentifier("extern")) {
        if (pass == 3) {
            parseFunctionHeader(true);
            skipLine();
        } else if (pass == 4)
            parseFunction();
        else
            skipLine();
    } else {
        fail("unexpected '" + describe(current()) +
             "' at top level (expected file/struct/obj/fntable/fntables/global/func/extern)");
    }
    expectEndOfLine();
}

void HeavyIrParser::parseFileDirective(int pass) {
    if (pass != 1) {
        skipLine();
        return;
    }
    ++position_;
    expectPunctuation("#");
    Token idToken = current();
    unsigned id = (unsigned)expectUnsigned();
    if (!at(TokenKind::String))
        fail("expected a file path");
    if (fileIds_.count(id))
        fail(idToken, "file #" + std::to_string(id) + " defined twice");
    fileIds_[id] = builder_.addFile(next().text);
}

void HeavyIrParser::parseTypeDirective(int pass) {
    if (pass == 2) {
        parseFields();
        return;
    }
    if (pass != 1) {
        skipLine();
        return;
    }
    bool isObject = next().text == "obj";
    Token nameToken = current();
    std::string name = expectIdentifierName();
    if (Builder::isReservedTypeName(name))
        fail(nameToken, "'" + name + "' cannot be used as a type name");
    if (builder_.findType(name))
        fail(nameToken, "type " + name + " defined twice");
    TypeDef *definition = isObject ? builder_.declareObject(name) : builder_.declareStruct(name);
    definition->textLine = nameToken.line;
    definition->textCol = nameToken.column;
    skipLine();
}

} // namespace detail

std::unique_ptr<Module> parse(const std::string &text, const ParseOptions &options,
                              std::string &error) {
    auto module = std::make_unique<Module>(options.moduleName);
    try {
        detail::HeavyIrParser parser(detail::tokenize(text), *module);
        parser.run();
    } catch (const detail::ParseError &parseError) {
        error = std::to_string(parseError.line) + ":" + std::to_string(parseError.column) + ": " +
                parseError.message;
        return nullptr;
    }
    return module;
}

} // namespace saqut::hir
