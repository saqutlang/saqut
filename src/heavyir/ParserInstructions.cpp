// The .hir parser: instructions. Each instruction is read in text order and produced by a Builder
// function; operands are collected in operands_ (Builder operand order = text order). Ownership
// rules: docs/heavyir-ownership.md.
#include "heavyir/HeavyIrParser.h"

namespace saqut::hir::detail {

// Instruction name in the text -> Op. `br` covers both br and condbr, `call` covers both call and
// call_indirect
bool HeavyIrParser::lookupOpcode(const std::string &text, Op &op) {
    for (unsigned i = 0; i < OP_COUNT; ++i) {
        auto candidate = (Op)i;
        if (candidate == Op::CondBr || candidate == Op::CallIndirect)
            continue;
        if (text == opName(candidate)) {
            op = candidate;
            return true;
        }
    }
    return false;
}

int HeavyIrParser::fieldReference(TypeDef *definition) {
    Token token = current();
    std::string name = expectIdentifierName();
    int field = definition->fieldIndex(name);
    if (field < 0)
        fail(token, "type " + definition->name + " has no field '" + name + "'");
    return field;
}

TypeDef *HeavyIrParser::definitionOf(Type *type, const Token &where) {
    if (!type->def)
        fail(where, type->str() + " is not a struct/obj with fields");
    return type->def;
}

void HeavyIrParser::parseInstruction() {
    const Token statement = current();
    Token result;
    bool toVariable = false;
    if ((at(TokenKind::Local) || at(TokenKind::Variable)) && peekPunctuation("=")) {
        result = next();
        toVariable = result.kind == TokenKind::Variable;
        ++position_;
    }
    Token opToken = current();
    std::string keyword = expectIdentifierName();
    Op op;
    if (!lookupOpcode(keyword, op))
        fail(opToken, "unknown instruction '" + keyword + "'");
    Var *destination = toVariable
                           ? variableReference(result)
                           : nullptr; // before the body: an undefined $variable error comes first
    Instruction *instruction = parseBody(op, keyword, opToken, toVariable ? "" : result.text);
    instruction->textLine = statement.line;
    instruction->textCol = statement.column;
    if (destination)
        builder_.assignTo(instruction, destination);
    if (atLocation())
        builder_.setLocation(instruction, parseLocation());

    bool callLike = instruction->op == Op::Call || instruction->op == Op::CallIndirect ||
                    instruction->op == Op::CallBound || instruction->op == Op::CallTable;
    if (result.text.empty() && !instruction->type->isVoid() && !callLike)
        fail(statement,
             keyword + " produces a value; take its result with '%name = ...' or '$name = ...'");
    if (!result.text.empty() && !toVariable) {
        if (instruction->type->isVoid())
            fail(result,
                 keyword + " produces no value, so %" + result.text + " cannot be assigned");
        if (locals_.count(result.text))
            fail(result, "%" + result.text + " defined twice");
        locals_[result.text] = instruction;
    }
}

// Reads the "<op> ..." part of an instruction and produces it with the Builder (result assignment
// and location excluded). References to undefined %temporaries go to the fixup list (fixups_) after
// production.
Instruction *HeavyIrParser::parseBody(Op op, const std::string &keyword, const Token &opToken,
                                      const std::string &name) {
    operands_.clear();
    pendingOperands_.clear();
    Instruction *instruction = buildInstruction(op, keyword, opToken, name);
    for (auto &[index, token] : pendingOperands_)
        fixups_.push_back({instruction, index, token});
    return instruction;
}

// Arithmetic, logic, comparison and unary instructions (Neg/Not sit in the middle of the binary
// instructions in the enum order)
static bool isArithmeticOpcode(Op op) {
    switch (op) {
    case Op::Add:
    case Op::Sub:
    case Op::Mul:
    case Op::Div:
    case Op::Rem:
    case Op::AddWrap:
    case Op::SubWrap:
    case Op::MulWrap:
    case Op::And:
    case Op::Or:
    case Op::Xor:
    case Op::Shl:
    case Op::Shr:
    case Op::Eq:
    case Op::Ne:
    case Op::Lt:
    case Op::Le:
    case Op::Gt:
    case Op::Ge:
    case Op::Neg:
    case Op::Not:
        return true;
    default:
        return false;
    }
}

Instruction *HeavyIrParser::buildInstruction(Op op, const std::string &keyword,
                                             const Token &opToken, const std::string &name) {
    if (isArithmeticOpcode(op))
        return buildArithmetic(op, name);
    switch (op) {
    case Op::Conv:
    case Op::ConvWrap:
    case Op::Copy:
    case Op::Select:
        return buildValueOperation(op, name);
    case Op::StructNew:
    case Op::ObjNew:
        return buildNew(op, name);
    case Op::FieldGet:
    case Op::FieldSet:
        return buildFieldAccess(op, name);
    case Op::GlobalLoad:
    case Op::GlobalStore:
        return buildGlobalAccess(op, name);
    case Op::StringConst:
    case Op::StringLen:
    case Op::StringLetters:
    case Op::StringSetLetters:
    case Op::BytesFind:
    case Op::StringConcat:
    case Op::StringEq:
    case Op::StringGet:
    case Op::StringGetUnchecked:
    case Op::StringNew:
    case Op::StringNewUninit:
    case Op::StringSetUnchecked:
    case Op::BytesCopy:
        return buildString(op, name);
    case Op::ArrayNew:
    case Op::ArrayNewZero:
    case Op::ArrayNewUninit:
    case Op::ArrayLen:
    case Op::ArrayGet:
    case Op::ArrayGetUnchecked:
    case Op::ArraySet:
    case Op::ArraySetUnchecked:
    case Op::ArrayPush:
    case Op::ArrayPushReserved:
    case Op::ArrayFill:
    case Op::ArraySetLen:
    case Op::ArrayPop:
    case Op::ArrayReserve:
        return buildArray(op, name);
    case Op::OptNone:
    case Op::OptSome:
    case Op::OptIs:
    case Op::OptUnwrap:
        return buildOptional(op, name);
    case Op::Retain:
    case Op::Release:
    case Op::Init:
        return buildReferenceCounting(op);
    case Op::FnRef:
    case Op::Call:
    case Op::CallRuntime:
        return buildCallLike(op, name);
    case Op::VarRef:
    case Op::RefLoad:
    case Op::RefStore:
    case Op::Bind:
    case Op::CallBound:
        return buildStackReference(op, name);
    case Op::ObjView:
    case Op::AnyObjFrom:
    case Op::CallTable:
        return buildTableOperation(op, name);
    case Op::WeakNew:
    case Op::WeakGet: {
        Type *target = parseType();
        if (!target->isObj())
            fail(opToken, "'" + keyword + "' needs an obj type");
        operand(op == Op::WeakNew ? target : builder_.weakBoxType(target));
        return op == Op::WeakNew ? builder_.weakNew(target, operands_[0], name)
                                 : builder_.weakGet(target, operands_[0], name);
    }
    case Op::RefBits:
    case Op::BitsRef: {
        Type *type = parseType();
        operand(op == Op::RefBits ? type : builder_.intType(64, true));
        return op == Op::RefBits ? builder_.refBits(type, operands_[0], name)
                                 : builder_.bitsRef(type, operands_[0], name);
    }
    case Op::Br:
        return buildBranch();
    case Op::Ret:
        return buildReturn();
    case Op::Unreachable:
        return builder_.unreachable();
    case Op::Safepoint:
        return builder_.safepoint();
    default:
        fail(opToken, "'" + keyword + "' cannot be used here");
    }
}

Instruction *HeavyIrParser::buildReturn() {
    Type *type = parseType();
    if (type->isVoid())
        return builder_.retVoid();
    operand(type);
    return builder_.ret(operands_[0]);
}

// Arithmetic, comparison and unary instructions: `<op> T a, b` / `<op> T a`
Instruction *HeavyIrParser::buildArithmetic(Op op, const std::string &name) {
    Type *type = parseType();
    operand(type);
    if (op == Op::Neg || op == Op::Not)
        return builder_.unary(op, type, operands_[0], name);
    expectPunctuation(",");
    operand(type);
    if (op >= Op::Eq && op <= Op::Ge)
        return builder_.compare(op, type, operands_[0], operands_[1], name);
    return builder_.binary(op, type, operands_[0], operands_[1], name);
}

Instruction *HeavyIrParser::buildValueOperation(Op op, const std::string &name) {
    Type *type = parseType();
    if (op == Op::Copy) {
        operand(type);
        return builder_.copy(type, operands_[0], name);
    }
    if (op == Op::Conv || op == Op::ConvWrap) {
        operand(type);
        expectIdentifier("to");
        Type *target = parseType();
        return op == Op::Conv ? builder_.conv(type, operands_[0], target, name)
                              : builder_.convWrap(type, operands_[0], target, name);
    }
    operand(builder_.boolType()); // select T cond, a, b
    expectPunctuation(",");
    operand(type);
    expectPunctuation(",");
    operand(type);
    return builder_.select(type, operands_[0], operands_[1], operands_[2], name);
}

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
        return op == Op::StringGet
                   ? builder_.stringGet(operands_[0], operands_[1], name)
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
        return builder_.bytesCopy(operands_[0], operands_[1], operands_[2], operands_[3], operands_[4]);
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
        return op == Op::ArrayPush ? builder_.arrayPush(element, operands_[0], operands_[1])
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

// retain/release T v  ve  init T $x, v
Instruction *HeavyIrParser::buildReferenceCounting(Op op) {
    Type *type = parseType();
    operand(type);
    if (op == Op::Retain || op == Op::Release) {
        Value *stamp = nullptr;
        if (acceptPunctuation(",")) { // retain T %x, $stamp: the epoch stamp variable (K-109)
            operand(builder_.intType(64, true));
            stamp = operands_[1];
        }
        return op == Op::Retain ? builder_.retain(type, operands_[0], stamp)
                                : builder_.release(type, operands_[0], stamp);
    }
    expectPunctuation(",");
    operand(type);
    return builder_.init(type, operands_[0],
                         operands_[1]); // verify() catches it if operands_[0] is not a $variable
}

Instruction *HeavyIrParser::buildCallLike(Op op, const std::string &name) {
    Type *type = parseType();
    if (op == Op::FnRef) {
        if (!at(TokenKind::Global))
            fail("expected a function name (@name)");
        Token functionToken = next();
        Function *callee = builder_.findFunction(functionToken.text);
        if (!callee)
            fail(functionToken, "undefined function @" + functionToken.text);
        return builder_.functionReference(type, callee, name);
    }
    Function *callee = nullptr;
    bool indirect = false;
    std::string runtimeSymbol;
    if (op == Op::CallRuntime) {
        if (!at(TokenKind::Global))
            fail("expected a runtime symbol (@name)");
        runtimeSymbol = next().text;
    } else if (at(TokenKind::Global)) {
        Token functionToken = next();
        callee = builder_.findFunction(functionToken.text);
        if (!callee)
            fail(functionToken, "undefined function @" + functionToken.text);
    } else if (at(TokenKind::Local) || at(TokenKind::Variable)) {
        indirect = true;
        operand(nullptr); // only a %temporary/$variable: no constant is read, no type is needed
    } else {
        fail("expected a @function or a function pointer to call");
    }
    expectPunctuation("(");
    if (!atPunctuation(")"))
        do
            typedOperand();
        while (acceptPunctuation(","));
    expectPunctuation(")");
    if (op == Op::CallRuntime)
        return builder_.callRuntime(type, runtimeSymbol, operands_, name);
    if (!indirect)
        return builder_.call(type, callee, operands_, name);
    std::vector<Value *> arguments(operands_.begin() + 1, operands_.end());
    return builder_.callIndirect(type, operands_[0], arguments, name);
}

// var_ref T $x | ref_load T %r | ref_store T %r, v | bind fn(stackref<E>, ...) -> R %f, %env |
// call_bound R %b(T a, ...)
Instruction *HeavyIrParser::buildStackReference(Op op, const std::string &name) {
    Token typeToken = current();
    Type *type = parseType();
    if (op == Op::VarRef) {
        operand(type);
        return builder_.varRef(type, operands_[0], name);
    }
    if (op == Op::RefLoad || op == Op::RefStore) {
        operand(builder_.stackRefType(type));
        if (op == Op::RefLoad)
            return builder_.refLoad(type, operands_[0], name);
        expectPunctuation(",");
        operand(type);
        return builder_.refStore(type, operands_[0], operands_[1]);
    }
    if (op == Op::Bind) {
        if (!type->isFn() || type->params.empty() || !type->params[0]->isStackRef())
            fail(typeToken, "bind needs a function type whose first parameter is the environment: "
                            "fn(stackref<E>, ...) -> R");
        operand(type);
        expectPunctuation(",");
        operand(type->params[0]->elem);
        return builder_.bind(type, operands_[0], operands_[1], name);
    }
    if (!at(TokenKind::Local) && !at(TokenKind::Variable))
        fail("expected the bound function to call (%name)");
    operand(nullptr);
    expectPunctuation("(");
    if (!atPunctuation(")"))
        do
            typedOperand();
        while (acceptPunctuation(","));
    expectPunctuation(")");
    std::vector<Value *> arguments(operands_.begin() + 1, operands_.end());
    return builder_.callBound(type, operands_[0], arguments, name);
}

// obj_view T %x | anyobj_from Table %x | call_table R Table.slot %x(T a, ...)
Instruction *HeavyIrParser::buildTableOperation(Op op, const std::string &name) {
    if (op == Op::ObjView) {
        Type *target = parseType();
        operand(nullptr);
        return builder_.objView(target, operands_[0], name);
    }
    if (op == Op::AnyObjFrom) {
        FnTable *table = tableReference();
        operand(nullptr);
        return builder_.anyObjectFrom(table, operands_[0], name);
    }
    Type *returnType = parseType();
    Token slotToken = current();
    std::string qualified = expectIdentifierName();
    size_t dot = qualified.rfind('.');
    FnTable *table =
        dot == std::string::npos ? nullptr : builder_.findFunctionTable(qualified.substr(0, dot));
    if (!table)
        fail(slotToken, "expected Table.slot, found '" + qualified + "'");
    int slot = table->slotIndex(qualified.substr(dot + 1));
    if (slot < 0)
        fail(slotToken,
             "function table " + table->name + " has no slot '" + qualified.substr(dot + 1) + "'");
    if (!at(TokenKind::Local) && !at(TokenKind::Variable))
        fail("expected the receiver (%name)");
    operand(nullptr);
    expectPunctuation("(");
    if (!atPunctuation(")"))
        do
            typedOperand();
        while (acceptPunctuation(","));
    expectPunctuation(")");
    std::vector<Value *> arguments(operands_.begin() + 1, operands_.end());
    return builder_.callTable(returnType, table, slot, operands_[0], arguments, name);
}

Instruction *HeavyIrParser::buildBranch() {
    if (at(TokenKind::Identifier) && !peekPunctuation("?") && !atValue())
        return builder_.br(blockReference());
    operand(builder_.boolType());
    expectPunctuation("?");
    Block *whenTrue = blockReference();
    expectPunctuation(":");
    Block *whenFalse = blockReference();
    return builder_.condBr(operands_[0], whenTrue, whenFalse);
}

} // namespace saqut::hir::detail
