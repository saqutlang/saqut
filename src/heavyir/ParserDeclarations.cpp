// The .hir parser: type fields, types, function tables and globals. IR is built only
// through the Builder.
#include "heavyir/HeavyIrParser.h"

#include <cstdlib>

namespace saqut::hir::detail {

// ---------------------------------------------------------------- type fields and types

void HeavyIrParser::parseFields() {
    ++position_;
    TypeDef *definition = builder_.findType(expectIdentifierName());
    if (acceptPunctuation(":")) { // obj Dog : Animal { ... }: the layout prefix
        Token prefixToken = current();
        std::string prefixName = expectIdentifierName();
        TypeDef *prefix = builder_.findType(prefixName);
        if (!prefix)
            fail(prefixToken, "undefined type '" + prefixName + "'");
        builder_.setPrefix(definition, prefix);
    }
    if (current().text == "atomic_rc") { // counted atomically by the runtime
        ++position_;
        definition->atomicRc = true;
    }
    expectPunctuation("{");
    skipNewlines();
    if (!atPunctuation("}"))
        do {
            skipNewlines();
            Token fieldToken = current();
            std::string fieldName = expectIdentifierName();
            expectPunctuation(":");
            Type *fieldType = parseType();
            if (builder_.addField(definition, fieldName, fieldType) < 0)
                fail(fieldToken, "field '" + fieldName + "' defined twice in the type");
            skipNewlines();
        } while (acceptPunctuation(","));
    skipNewlines();
    expectPunctuation("}");
}

// fntable Name { slot: fn(P...) -> R, ... }  (pass 1: the name, pass 2: the slots)
void HeavyIrParser::parseTableDirective(int pass) {
    if (pass != 1 && pass != 2) {
        skipLine();
        return;
    }
    ++position_;
    Token nameToken = current();
    std::string name = expectIdentifierName();
    if (pass == 1) {
        FnTable *table = builder_.declareFunctionTable(name);
        if (!table)
            fail(nameToken, "function table " + name + " defined twice");
        table->textLine = nameToken.line;
        table->textCol = nameToken.column;
        skipLine();
        return;
    }
    FnTable *table = builder_.findFunctionTable(name);
    expectPunctuation("{");
    skipNewlines();
    if (!atPunctuation("}"))
        do {
            skipNewlines();
            Token slotToken = current();
            std::string slot = expectIdentifierName();
            expectPunctuation(":");
            if (builder_.addSlot(table, slot, parseType()) < 0)
                fail(slotToken, "slot '" + slot + "' defined twice in the function table");
            skipNewlines();
        } while (acceptPunctuation(","));
    skipNewlines();
    expectPunctuation("}");
}

// shareable T  (pass 3: types exist)
void HeavyIrParser::parseShareableDirective(int pass) {
    if (pass != 3) {
        skipLine();
        return;
    }
    ++position_;
    Token typeToken = current();
    Type *type = parseType();
    if (!type->isObj() && !type->isArray())
        fail(typeToken, "shareable needs an obj or array type, not " + type->str());
    if (!builder_.markShareable(type))
        fail(typeToken, type->str() + " is marked shareable twice");
}

// global T @name  (pass 3: types exist, every function body comes later)
void HeavyIrParser::parseGlobalDirective(int pass) {
    if (pass != 3) {
        skipLine();
        return;
    }
    ++position_;
    Type *type = parseType();
    if (!at(TokenKind::Global))
        fail("expected a global name (@name)");
    Token nameToken = next();
    GlobalVariable *global = builder_.declareGlobal(nameToken.text, type);
    if (!global)
        fail(nameToken, "global @" + nameToken.text + " defined twice");
    global->textLine = nameToken.line;
    global->textCol = nameToken.column;
}

FnTable *HeavyIrParser::tableReference() {
    Token token = current();
    std::string name = expectIdentifierName();
    FnTable *table = builder_.findFunctionTable(name);
    if (!table)
        fail(token, "undefined function table '" + name + "'");
    return table;
}

// fntables Dog { Animal.virtual: [@a, @b], Speaker: [@c] }
void HeavyIrParser::parseTableImplementations() {
    ++position_;
    Token typeToken = current();
    TypeDef *definition = builder_.findType(expectIdentifierName());
    if (!definition)
        fail(typeToken, "undefined type '" + typeToken.text + "'");
    expectPunctuation("{");
    skipNewlines();
    if (!atPunctuation("}"))
        do {
            skipNewlines();
            FnTable *table = tableReference();
            expectPunctuation(":");
            expectPunctuation("[");
            std::vector<Function *> functions;
            if (!atPunctuation("]"))
                do {
                    if (!at(TokenKind::Global))
                        fail("expected a function name (@name)");
                    Token functionToken = next();
                    Function *function = builder_.findFunction(functionToken.text);
                    if (!function)
                        fail(functionToken, "undefined function @" + functionToken.text);
                    functions.push_back(function);
                } while (acceptPunctuation(","));
            expectPunctuation("]");
            builder_.addTableImplementation(definition, table, functions);
            skipNewlines();
        } while (acceptPunctuation(","));
    skipNewlines();
    expectPunctuation("}");
}

Type *HeavyIrParser::parseType() {
    Token token = current();
    if (!at(TokenKind::Identifier))
        fail("expected a type, found '" + describe(token) + "'");
    ++position_;
    const std::string &name = token.text;
    if (name == "void")
        return builder_.voidType();
    if (name == "bool")
        return builder_.boolType();
    if (name == "string")
        return builder_.stringType();
    if (name == "f32")
        return builder_.floatType(32);
    if (name == "f64")
        return builder_.floatType(64);
    if (name == "dec")
        return builder_.decimalType();
    if (name == "anyobj") {
        expectPunctuation("<");
        FnTable *table = tableReference();
        expectPunctuation(">");
        return builder_.anyObjectType(table);
    }
    if (name == "array" || name == "opt" || name == "stackref") {
        expectPunctuation("<");
        Type *element = parseType();
        expectPunctuation(">");
        if (name == "stackref")
            return builder_.stackRefType(element);
        return name == "array" ? builder_.arrayType(element) : builder_.optType(element);
    }
    if (name == "fn" || name == "bound") {
        expectPunctuation("(");
        std::vector<Type *> parameters;
        if (!atPunctuation(")"))
            do
                parameters.push_back(parseType());
            while (acceptPunctuation(","));
        expectPunctuation(")");
        expectPunctuation("->");
        Type *returnType = parseType();
        if (name == "bound")
            return builder_.boundType(returnType, parameters);
        return builder_.functionType(returnType, parameters);
    }
    bool sizedInteger = name.size() > 1 && (name[0] == 'i' || name[0] == 'u') &&
                        std::all_of(name.begin() + 1, name.end(), isDigit);
    if (sizedInteger) {
        unsigned bits = (unsigned)std::stoul(name.substr(1));
        if (bits == 8 || bits == 16 || bits == 32 || bits == 64)
            return builder_.intType(bits, name[0] == 'i');
    }
    if (TypeDef *definition = builder_.findType(name))
        return definition->type;
    // `weak.Node`: the box type of a weak reference to Node (made on first use)
    if (name.compare(0, 5, "weak.") == 0)
        if (TypeDef *target = builder_.findType(name.substr(5)))
            if (target->isObj)
                return builder_.weakBoxType(target->type);
    fail(token, "undefined type '" + name + "'");
}

} // namespace saqut::hir::detail
