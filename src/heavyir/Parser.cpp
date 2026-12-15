// .hir ayrıştırıcısı: genel parse() işlevi, geçiş sürücüsü ve token yardımcıları.
// Biçim örneği:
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
// Sınıf bildirimi HeavyIrParser.h'de; gerçekleştirme ParserDebug/Declarations/Instructions.cpp'de.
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

// ---------------------------------------------------------------- token yardımcıları

std::string HeavyIrParser::describe(const Token &token) {
    switch (token.kind) {
    case TokenKind::EndOfFile:
        return "dosya sonu";
    case TokenKind::Newline:
        return "satır sonu";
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
        fail(std::string("'") + text + "' bekleniyor, '" + describe(current()) + "' bulundu");
    ++position_;
}

void HeavyIrParser::expectIdentifier(const char *text) {
    if (!atIdentifier(text))
        fail(std::string("'") + text + "' bekleniyor, '" + describe(current()) + "' bulundu");
    ++position_;
}

std::string HeavyIrParser::expectIdentifierName() {
    if (!at(TokenKind::Identifier))
        fail("isim bekleniyor, '" + describe(current()) + "' bulundu");
    return next().text;
}

void HeavyIrParser::expectEndOfLine() {
    if (!at(TokenKind::Newline) && !at(TokenKind::EndOfFile))
        fail("satır sonu bekleniyor, '" + describe(current()) + "' bulundu");
    skipNewlines();
}

uint64_t HeavyIrParser::expectUnsigned() {
    if (!at(TokenKind::Number))
        fail("sayı bekleniyor, '" + describe(current()) + "' bulundu");
    Token token = next();
    char *end = nullptr;
    uint64_t value = std::strtoull(token.text.c_str(), &end, 10);
    if (*end)
        fail(token, "geçersiz tamsayı '" + token.text + "'");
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
            fail("kapanmamış '{'");
        ++position_;
    } while (depth > 0);
}

bool HeavyIrParser::atLocation() const {
    return at(TokenKind::Global) && peekPunctuation(":") &&
           std::all_of(current().text.begin(), current().text.end(), isDigit);
}

// @dosya:satır:sütun; dosya numarası metindeki `file #N` ile tanımlı olmalı
SrcLoc HeavyIrParser::parseLocation() {
    Token fileToken = next();
    unsigned id = (unsigned)std::strtoul(fileToken.text.c_str(), nullptr, 10);
    auto found = fileIds_.find(id);
    if (found == fileIds_.end())
        fail(fileToken, "tanımsız dosya #" + fileToken.text + " (modül başında 'file #" +
                            fileToken.text + " \"...\"' gerekli)");
    expectPunctuation(":");
    SrcLoc location;
    location.file = found->second;
    location.line = (unsigned)expectUnsigned();
    expectPunctuation(":");
    location.col = (unsigned)expectUnsigned();
    return location;
}

// ---------------------------------------------------------------- üst seviye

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
    } else if (atIdentifier("func") || atIdentifier("extern")) {
        if (pass == 3) {
            parseFunctionHeader(true);
            skipLine();
        } else if (pass == 4)
            parseFunction();
        else
            skipLine();
    } else {
        fail("üst seviyede beklenmeyen '" + describe(current()) +
             "' (file/struct/obj/func/extern bekleniyor)");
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
        fail("dosya yolu bekleniyor");
    if (fileIds_.count(id))
        fail(idToken, "dosya #" + std::to_string(id) + " iki kez tanımlandı");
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
        fail(nameToken, "'" + name + "' tip adı olarak kullanılamaz");
    if (builder_.findType(name))
        fail(nameToken, "tip " + name + " iki kez tanımlandı");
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
