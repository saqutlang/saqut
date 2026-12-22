// The common part of every instruction check and the routing to the rule of its opcode.
#include "heavyir/VerifierInstruction.h"
#include "heavyir/VerifierTypeRules.h"

namespace saqut::hir::verification {

namespace {

// a %temporary lives in its own block only, and after its definition
void checkTemporaryUse(InstructionCheck &check, const Value *operand,
                       const InstructionPositions &positions) {
    if (!check.block) {
        check.error("a %temporary cannot be used in a $variable initializer");
        return;
    }
    const Block &bb = *check.block;
    auto *d = static_cast<const Instruction *>(operand);
    if (d->parent != &bb)
        check.error("%" + d->name + " is defined in block '" + d->parent->name +
                    "'; it cannot be used in block '" + bb.name +
                    "' (values between blocks are carried through $variables)");
    else if (positions.at(d) >= check.position)
        check.error("%" + d->name + " is used before it is defined");
}

// false: an operand is missing, nothing else can be checked
bool checkOperands(InstructionCheck &check, const InstructionPositions &positions) {
    for (auto *v : check.instruction.ops) {
        if (!v) {
            check.error(check.name + ": missing operand");
            return false;
        }
        std::string why;
        if (v->isConstant() && !isConstantWellTyped(v, why))
            check.error(check.name + ": " + why);
        if (v->vkind == ValueKind::Inst) {
            checkTemporaryUse(check, v, positions);
            if (!check.block)
                continue;
        }
        if (v->vkind == ValueKind::ConstStr)
            check.error(check.name +
                        ": a string literal is allowed only as a $variable initializer; use "
                        "string_const");
    }
    return true;
}

void checkDestination(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    if (!I.dest)
        return;
    if (I.type->isVoid())
        check.error(check.name + " produces no value, so it cannot be assigned to $" +
                    I.dest->name);
    else if (I.dest->type != I.type)
        check.error("$" + I.dest->name + " has type " + I.dest->type->str() +
                    ", assigned value has type " + I.type->str());
}

void checkOpcode(InstructionCheck &check) {
    switch (check.instruction.op) {
    case Op::Add:
    case Op::Sub:
    case Op::Mul:
    case Op::Div:
    case Op::Rem:
        checkArithmetic(check);
        break;
    case Op::Neg:
        checkNegation(check);
        break;
    case Op::AddWrap:
    case Op::SubWrap:
    case Op::MulWrap:
        checkWrappingArithmetic(check);
        break;
    case Op::And:
    case Op::Or:
    case Op::Xor:
        checkBitOperation(check);
        break;
    case Op::Not:
        checkNot(check);
        break;
    case Op::Shl:
    case Op::Shr:
        checkShift(check);
        break;
    case Op::Eq:
    case Op::Ne:
        checkEquality(check);
        break;
    case Op::Lt:
    case Op::Le:
    case Op::Gt:
    case Op::Ge:
        checkOrdering(check);
        break;
    case Op::Conv:
        checkConversion(check);
        break;
    case Op::ConvWrap:
        checkWrappingConversion(check);
        break;
    case Op::Copy:
        checkCopy(check);
        break;
    case Op::Select:
        checkSelect(check);
        break;
    case Op::StructNew:
    case Op::ObjNew:
        checkConstruction(check);
        break;
    case Op::FieldGet:
    case Op::FieldSet:
        checkFieldAccess(check);
        break;
    case Op::GlobalLoad:
    case Op::GlobalStore:
        checkGlobalAccess(check);
        break;
    case Op::OptNone:
    case Op::OptSome:
    case Op::OptIs:
    case Op::OptUnwrap:
        checkOptional(check);
        break;
    case Op::Init:
        checkInit(check);
        break;
    case Op::Retain:
    case Op::Release:
        checkRetainRelease(check);
        break;
    case Op::StringLen:
    case Op::StringLetters:
        checkStringLength(check);
        break;
    case Op::BytesFind:
        checkBytesFind(check);
        break;
    case Op::StringSetLetters:
        checkStringSetLetters(check);
        break;
    case Op::StringConcat:
    case Op::StringEq:
        checkStringPair(check);
        break;
    case Op::StringGet:
    case Op::StringGetUnchecked:
        checkStringIndex(check);
        break;
    case Op::StringNew:
    case Op::StringNewUninit:
        checkStringNew(check);
        break;
    case Op::StringSetUnchecked:
        checkStringSetByte(check);
        break;
    case Op::BytesCopy:
        checkBytesCopy(check);
        break;
    case Op::ArrayNew:
        checkArrayNew(check);
        break;
    case Op::ArrayNewUninit:
        checkArrayNewUninit(check);
        break;
    case Op::ArrayNewZero:
        checkArrayNewZero(check);
        break;
    case Op::ArrayLen:
        checkArrayLength(check);
        break;
    case Op::ArrayGet:
    case Op::ArrayGetUnchecked:
        checkArrayGet(check);
        break;
    case Op::ArraySet:
    case Op::ArraySetUnchecked:
        checkArraySet(check);
        break;
    case Op::ArrayPush:
    case Op::ArrayPushReserved:
        checkArrayPush(check);
        break;
    case Op::ArrayPop:
        checkArrayPop(check);
        break;
    case Op::ArrayFill:
        checkArrayFill(check);
        break;
    case Op::ArraySetLen:
        checkArraySetLength(check);
        break;
    case Op::ArrayReserve:
        checkArrayReserve(check);
        break;
    case Op::FnRef:
        checkFunctionReference(check);
        break;
    case Op::Call:
        checkDirectCall(check);
        break;
    case Op::CallRuntime:
        checkRuntimeCall(check);
        break;
    case Op::CallIndirect:
        checkIndirectCall(check);
        break;
    case Op::CallBound:
        checkBoundCall(check);
        break;
    case Op::CallTable:
        checkTableCall(check);
        break;
    case Op::Safepoint:
        checkSafepoint(check);
        break;
    case Op::Ret:
        checkReturn(check);
        break;
    case Op::CondBr:
        checkConditionalBranch(check);
        break;
    case Op::VarRef:
        checkVariableReference(check);
        break;
    case Op::RefLoad:
        checkReferenceLoad(check);
        break;
    case Op::RefStore:
        checkReferenceStore(check);
        break;
    case Op::Bind:
        checkBind(check);
        break;
    case Op::ObjView:
        checkObjectView(check);
        break;
    case Op::AnyObjFrom:
        checkAnyObject(check);
        break;
    case Op::RefBits:
    case Op::BitsRef:
        checkReferenceBits(check);
        break;
    case Op::WeakNew:
    case Op::WeakGet:
        checkWeak(check);
        break;
    default:
        break;
    }
}

} // namespace

void verifyInstruction(InstructionCheck &check, const InstructionPositions &positions) {
    if (!checkOperands(check, positions))
        return;
    checkDestination(check);
    checkOpcode(check);
}

} // namespace saqut::hir::verification
