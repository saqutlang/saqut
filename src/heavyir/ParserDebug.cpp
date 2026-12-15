// The .hir parser: debug tag lines (docs/heavyir-debug.md). Tags are separate from semantics;
// all of them are written through the Builder's debug functions:
//   debug type T name "..." kind "..."  |  debug field T.f name "..."
//   debug func @f name|kind|owner|self ...  |  debug var @f $v name "..." artificial
#include "heavyir/HeavyIrParser.h"

namespace saqut::hir::detail {

std::string HeavyIrParser::debugText(const char *key) {
    if (!at(TokenKind::String))
        fail(std::string("'") + key + "' expects a \"text\"");
    Token token = next();
    if (token.text.empty())
        fail(token, std::string("'") + key + "' cannot be empty");
    return token.text;
}

void HeavyIrParser::rejectDuplicateDebug(bool alreadyTagged, const Token &where,
                                         const std::string &name) {
    if (alreadyTagged)
        fail(where, "the debug tag for " + name + " was given twice");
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
    fail(keywordToken, "debug: expected 'type', 'field', 'func' or 'var'");
}

void HeavyIrParser::parseDebugType(const Token &typeToken, const std::string &typeName) {
    TypeDef *definition = builder_.findType(typeName);
    if (!definition)
        fail(typeToken, "debug: undefined type '" + typeName + "'");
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
            fail(key, "debug type: unknown key '" + key.text + "' (name, kind)");
        anyKey = true;
    }
    if (!anyKey)
        fail(typeToken, "debug type needs at least one key");
}

void HeavyIrParser::parseDebugField(const Token &typeToken, const std::string &qualifiedName) {
    auto dot = qualifiedName.find('.');
    if (dot == std::string::npos)
        fail(typeToken, "debug field expects Type.field");
    std::string typeName = qualifiedName.substr(0, dot), fieldName = qualifiedName.substr(dot + 1);
    TypeDef *definition = builder_.findType(typeName);
    if (!definition)
        fail(typeToken, "debug: undefined type '" + typeName + "'");
    int field = definition->fieldIndex(fieldName);
    if (field < 0)
        fail(typeToken, "debug: type " + typeName + " has no field '" + fieldName + "'");
    rejectDuplicateDebug(!definition->fields[field].dbgName.empty(), typeToken,
                         typeName + "." + fieldName);
    expectIdentifier("name");
    builder_.setFieldDebugName(definition, field, debugText("name"));
}

void HeavyIrParser::parseDebugFunctionOrVariable(bool forVariable) {
    if (!at(TokenKind::Global))
        fail("expected a @function");
    Token functionToken = next();
    Function *function = builder_.findFunction(functionToken.text);
    if (!function)
        fail(functionToken, "debug: undefined function @" + functionToken.text);
    if (forVariable)
        parseDebugVariable(function, functionToken);
    else
        parseDebugFunction(function, functionToken);
}

void HeavyIrParser::parseDebugVariable(Function *function, const Token &functionToken) {
    if (!at(TokenKind::Variable))
        fail("expected a $variable");
    Token variableToken = next();
    // A variable of another (not open) function: the Builder's findVariable needs an open function,
    // so it is read directly
    Var *variable = function->getVar(variableToken.text);
    if (!variable)
        fail(variableToken,
             "debug: undefined variable $" + variableToken.text + " in @" + functionToken.text);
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
            fail(key, "debug var: unknown key '" + key.text + "' (name, artificial)");
        anyKey = true;
    }
    if (!anyKey)
        fail(variableToken, "debug var needs at least one key");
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
                fail(ownerToken, "debug: undefined owner type '" + ownerName + "'");
            builder_.setFunctionDebugOwner(function, owner);
        } else if (key.text == "self")
            builder_.setFunctionDebugSelf(function, (int)expectUnsigned());
        else
            fail(key,
                 "debug func: unknown key '" + key.text + "' (name, kind, owner, self)");
        anyKey = true;
    }
    if (!anyKey)
        fail(functionToken, "debug func needs at least one key");
}

} // namespace saqut::hir::detail
