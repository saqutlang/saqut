// The .hir parser: instructions on data (objects, fields, globals, strings, arrays, optionals).
#include "heavyir/HeavyIrParser.h"

namespace saqut::hir::detail {

Instruction *HeavyIrParser::buildNew(Op op, const std::string &name) {
    Token typeToken = current();
    Type *type = parseType();
    TypeDef *definition = definitionOf(type, typeToken);
    std::vector<int> fieldOrder;
    expectPunctuation("{");
    if (!atPunctuation("}"))
        do {
            fieldOrder.push_back(fieldReference(definition));
            expectPunctuation(":");
            typedOperand();
        } while (acceptPunctuation(","));
    expectPunctuation("}");
    std::vector<FieldValue> fields;
    for (size_t i = 0; i < fieldOrder.size(); ++i)
        fields.push_back({fieldOrder[i], operands_[i]});
    return op == Op::StructNew ? builder_.structNew(type, fields, name)
                               : builder_.objNew(type, fields, name);
}

Instruction *HeavyIrParser::buildFieldAccess(Op op, const std::string &name) {
    Token typeToken = current();
    Type *type = parseType();
    TypeDef *definition = definitionOf(type, typeToken);
    operand(type);
    expectPunctuation(",");
    int field = fieldReference(definition);
    if (op == Op::FieldGet)
        return builder_.fieldGet(type, operands_[0], field, name);
    expectPunctuation(",");
    typedOperand();
    return builder_.fieldSet(type, operands_[0], field, operands_[1]);
}

// global_load T @name  /  global_store T @name, value
Instruction *HeavyIrParser::buildGlobalAccess(Op op, const std::string &name) {
    Type *type = parseType();
    if (!at(TokenKind::Global))
        fail("expected a global name (@name)");
    Token globalToken = next();
    GlobalVariable *global = builder_.findGlobal(globalToken.text);
    if (!global)
        fail(globalToken, "undefined global @" + globalToken.text);
    if (op == Op::GlobalLoad) {
        if (type != global->type)
            fail(globalToken, "global_load: global @" + global->name + " has type " +
                                  global->type->str() + ", the instruction says " + type->str());
        return builder_.globalLoad(global, name);
    }
    expectPunctuation(",");
    operand(type);
    if (type != global->type)
        fail(globalToken, "global_store: global @" + global->name + " has type " +
                              global->type->str() + ", the instruction says " + type->str());
    return builder_.globalStore(global, operands_[0]);
}

Instruction *HeavyIrParser::buildString(Op op, const std::string &name) {
    Type *text = builder_.stringType();
    if (op == Op::StringConst) {
        if (!at(TokenKind::String))
            fail("expected a string literal (\"...\")");
        return builder_.stringConst(next().text, name);
    }
    if (op == Op::StringNew || op == Op::StringNewUninit) {
        operand(builder_.intType(64, true));
        return op == Op::StringNew ? builder_.stringNew(operands_[0], name)
                                   : builder_.stringNewUninit(operands_[0], name);
    }
    operand(text);
    if (op == Op::StringLen)
        return builder_.stringLen(operands_[0], name);
    if (op == Op::BytesFind) {
        expectPunctuation(",");
        operand(builder_.intType(8, false));
        expectPunctuation(",");
        operand(builder_.intType(64, true));
        return builder_.bytesFind(operands_[0], operands_[1], operands_[2], name);
    }
    if (op == Op::StringLetters)
        return builder_.stringLetters(operands_[0], name);
    if (op == Op::StringSetLetters) {
        expectPunctuation(",");
        operand(builder_.intType(64, true));
        return builder_.stringSetLetters(operands_[0], operands_[1]);
    }
    expectPunctuation(",");
    if (op == Op::StringGet || op == Op::StringGetUnchecked) {
        operand(builder_.intType(64, true));
        return op == Op::StringGet ? builder_.stringGet(operands_[0], operands_[1], name)
                                   : builder_.stringGetUnchecked(operands_[0], operands_[1], name);
    }
    if (op == Op::BytesCopy) {
        operand(builder_.intType(64, true));
        expectPunctuation(",");
        operand(text);
        expectPunctuation(",");
        operand(builder_.intType(64, true));
        expectPunctuation(",");
        operand(builder_.intType(64, true));
        return builder_.bytesCopy(operands_[0], operands_[1], operands_[2], operands_[3],
                                  operands_[4]);
    }
    if (op == Op::StringSetUnchecked) {
        operand(builder_.intType(64, true));
        expectPunctuation(",");
        operand(builder_.intType(8, false));
        return builder_.stringSetUnchecked(operands_[0], operands_[1], operands_[2]);
    }
    operand(text);
    return op == Op::StringConcat ? builder_.stringConcat(operands_[0], operands_[1], name)
                                  : builder_.stringEq(operands_[0], operands_[1], name);
}

Instruction *HeavyIrParser::buildArray(Op op, const std::string &name) {
    Type *element = parseType();
    Type *i64 = builder_.intType(64, true);
    if (op == Op::ArrayNew || op == Op::ArrayNewZero || op == Op::ArrayNewUninit) {
        operand(i64);
        if (op == Op::ArrayNewUninit)
            return builder_.arrayNewUninit(element, operands_[0], name);
        return op == Op::ArrayNew ? builder_.arrayNew(element, operands_[0], name)
                                  : builder_.arrayNewZero(element, operands_[0], name);
    }
    operand(builder_.arrayType(element));
    if (op == Op::ArrayLen)
        return builder_.arrayLen(element, operands_[0], name);
    if (op == Op::ArrayPop)
        return builder_.arrayPop(element, operands_[0]);
    expectPunctuation(",");
    if (op == Op::ArraySetLen) {
        operand(i64);
        return builder_.arraySetLen(element, operands_[0], operands_[1]);
    }
    if (op == Op::ArrayFill) {
        operand(i64);
        expectPunctuation(",");
        operand(element);
        return builder_.arrayFill(element, operands_[0], operands_[1], operands_[2]);
    }
    if (op == Op::ArrayReserve) {
        operand(i64);
        return builder_.arrayReserve(element, operands_[0], operands_[1]);
    }
    if (op == Op::ArrayPush || op == Op::ArrayPushReserved) {
        operand(element);
        return op == Op::ArrayPush
                   ? builder_.arrayPush(element, operands_[0], operands_[1])
                   : builder_.arrayPushReserved(element, operands_[0], operands_[1]);
    }
    operand(i64);
    if (op == Op::ArrayGet)
        return builder_.arrayGet(element, operands_[0], operands_[1], name);
    if (op == Op::ArrayGetUnchecked)
        return builder_.arrayGetUnchecked(element, operands_[0], operands_[1], name);
    expectPunctuation(",");
    operand(element);
    if (op == Op::ArraySetUnchecked)
        return builder_.arraySetUnchecked(element, operands_[0], operands_[1], operands_[2]);
    return builder_.arraySet(element, operands_[0], operands_[1], operands_[2]);
}

Instruction *HeavyIrParser::buildOptional(Op op, const std::string &name) {
    Type *inner = parseType();
    if (op == Op::OptNone)
        return builder_.optNone(inner, name);
    if (op == Op::OptSome) {
        operand(inner);
        return builder_.optSome(inner, operands_[0], name);
    }
    operand(builder_.optType(inner));
    return op == Op::OptIs ? builder_.optIs(inner, operands_[0], name)
                           : builder_.optUnwrap(inner, operands_[0], name);
}

} // namespace saqut::hir::detail
