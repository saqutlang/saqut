// .hir ayrıştırıcısı: debug etiketi satırları (docs/heavyir-debug.md). Etiketler semantikten
// ayrıdır; hepsi Builder'ın debug işlevleriyle yazılır:
//   debug type T name "..." kind "..."  |  debug field T.f name "..."
//   debug func @f name|kind|owner|self ...  |  debug var @f $v name "..." artificial
#include "heavyir/HeavyIrParser.h"

namespace saqut::hir::detail {

std::string HeavyIrParser::debugText(const char *key) {
    if (!at(TokenKind::String))
        fail(std::string("'") + key + "' için \"metin\" bekleniyor");
    Token token = next();
    if (token.text.empty())
        fail(token, std::string("'") + key + "' boş olamaz");
    return token.text;
}

void HeavyIrParser::rejectDuplicateDebug(bool alreadyTagged, const Token &where,
                                         const std::string &name) {
    if (alreadyTagged)
        fail(where, name + " için debug etiketi iki kez verildi");
}

void HeavyIrParser::parseDebug() {
    ++position_;
    Token keywordToken = current();
    std::string what = expectIdentifierName();
    if (what == "type" || what == "field") {
        Token typeToken = current();
        std::string name = expectIdentifierName();
        if (what == "field")
            parseDebugField(typeToken, name);
        else
            parseDebugType(typeToken, name);
        return;
    }
    if (what == "func" || what == "var") {
        parseDebugFunctionOrVariable(what == "var");
        return;
    }
    fail(keywordToken, "debug: 'type', 'field', 'func' veya 'var' bekleniyor");
}

void HeavyIrParser::parseDebugType(const Token &typeToken, const std::string &typeName) {
    TypeDef *definition = builder_.findType(typeName);
    if (!definition)
        fail(typeToken, "debug: tanımsız tip '" + typeName + "'");
    rejectDuplicateDebug(!definition->dbgName.empty() || !definition->dbgKind.empty(), typeToken,
                         typeName);
    bool anyKey = false;
    while (at(TokenKind::Identifier)) {
        Token key = next();
        if (key.text == "name")
            builder_.setTypeDebugName(definition, debugText("name"));
        else if (key.text == "kind")
            builder_.setTypeDebugKind(definition, debugText("kind"));
        else
            fail(key, "debug type: bilinmeyen anahtar '" + key.text + "' (name, kind)");
        anyKey = true;
    }
    if (!anyKey)
        fail(typeToken, "debug type en az bir anahtar ister");
}

void HeavyIrParser::parseDebugField(const Token &typeToken, const std::string &qualifiedName) {
    auto dot = qualifiedName.find('.');
    if (dot == std::string::npos)
        fail(typeToken, "debug field Tip.alan bekleniyor");
    std::string typeName = qualifiedName.substr(0, dot), fieldName = qualifiedName.substr(dot + 1);
    TypeDef *definition = builder_.findType(typeName);
    if (!definition)
        fail(typeToken, "debug: tanımsız tip '" + typeName + "'");
    int field = definition->fieldIndex(fieldName);
    if (field < 0)
        fail(typeToken, "debug: " + typeName + " tipinde '" + fieldName + "' alanı yok");
    rejectDuplicateDebug(!definition->fields[field].dbgName.empty(), typeToken,
                         typeName + "." + fieldName);
    expectIdentifier("name");
    builder_.setFieldDebugName(definition, field, debugText("name"));
}

void HeavyIrParser::parseDebugFunctionOrVariable(bool forVariable) {
    if (!at(TokenKind::Global))
        fail("@fonksiyon bekleniyor");
    Token functionToken = next();
    Function *function = builder_.findFunction(functionToken.text);
    if (!function)
        fail(functionToken, "debug: tanımsız fonksiyon @" + functionToken.text);
    if (forVariable)
        parseDebugVariable(function, functionToken);
    else
        parseDebugFunction(function, functionToken);
}

void HeavyIrParser::parseDebugVariable(Function *function, const Token &functionToken) {
    if (!at(TokenKind::Variable))
        fail("$değişken bekleniyor");
    Token variableToken = next();
    // Başka (açık olmayan) fonksiyonun değişkeni: Builder'ın findVariable'ı açık fonksiyon ister,
    // doğrudan okunur
    Var *variable = function->getVar(variableToken.text);
    if (!variable)
        fail(variableToken,
             "debug: @" + functionToken.text + " içinde tanımsız değişken $" + variableToken.text);
    rejectDuplicateDebug(!variable->dbgName.empty() || variable->dbgArtificial, variableToken,
                         "$" + variableToken.text);
    bool anyKey = false;
    while (at(TokenKind::Identifier)) {
        Token key = next();
        if (key.text == "name")
            builder_.setVariableDebugName(variable, debugText("name"));
        else if (key.text == "artificial")
            builder_.markVariableArtificial(variable);
        else
            fail(key, "debug var: bilinmeyen anahtar '" + key.text + "' (name, artificial)");
        anyKey = true;
    }
    if (!anyKey)
        fail(variableToken, "debug var en az bir anahtar ister");
}

void HeavyIrParser::parseDebugFunction(Function *function, const Token &functionToken) {
    bool alreadyTagged = !function->dbgName.empty() || !function->dbgKind.empty() ||
                         function->dbgOwner || function->dbgSelf >= 0;
    rejectDuplicateDebug(alreadyTagged, functionToken, "@" + functionToken.text);
    bool anyKey = false;
    while (at(TokenKind::Identifier)) {
        Token key = next();
        if (key.text == "name")
            builder_.setFunctionDebugName(function, debugText("name"));
        else if (key.text == "kind")
            builder_.setFunctionDebugKind(function, debugText("kind"));
        else if (key.text == "owner") {
            Token ownerToken = current();
            std::string ownerName = expectIdentifierName();
            TypeDef *owner = builder_.findType(ownerName);
            if (!owner)
                fail(ownerToken, "debug: tanımsız sahip tip '" + ownerName + "'");
            builder_.setFunctionDebugOwner(function, owner);
        } else if (key.text == "self")
            builder_.setFunctionDebugSelf(function, (int)expectUnsigned());
        else
            fail(key,
                 "debug func: bilinmeyen anahtar '" + key.text + "' (name, kind, owner, self)");
        anyKey = true;
    }
    if (!anyKey)
        fail(functionToken, "debug func en az bir anahtar ister");
}

} // namespace saqut::hir::detail
