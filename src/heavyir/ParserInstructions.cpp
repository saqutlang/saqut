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
    case Op::WeakGet:
        return buildWeak(op, keyword, opToken, name);
    case Op::RefBits:
    case Op::BitsRef:
        return buildRawReference(op, name);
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

// weak_new T %x | weak_get T %box
Instruction *HeavyIrParser::buildWeak(Op op, const std::string &keyword, const Token &opToken,
                                      const std::string &name) {
    Type *target = parseType();
    if (!target->isObj())
        fail(opToken, "'" + keyword + "' needs an obj type");
    operand(op == Op::WeakNew ? target : builder_.weakBoxType(target));
    return op == Op::WeakNew ? builder_.weakNew(target, operands_[0], name)
                             : builder_.weakGet(target, operands_[0], name);
}

// ref_bits T %x | bits_ref T %n
Instruction *HeavyIrParser::buildRawReference(Op op, const std::string &name) {
    Type *type = parseType();
    operand(op == Op::RefBits ? type : builder_.intType(64, true));
    return op == Op::RefBits ? builder_.refBits(type, operands_[0], name)
                             : builder_.bitsRef(type, operands_[0], name);
}

} // namespace saqut::hir::detail
