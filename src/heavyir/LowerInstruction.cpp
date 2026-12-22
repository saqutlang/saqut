#include "heavyir/LowerInstruction.h"

namespace saqut::hir::lowering {

void InstructionLowering::lower(const Instruction &I) {
    switch (I.op) {
    case Op::Add:
    case Op::Sub:
    case Op::Mul:
        arithmetic_.addSubMul(I);
        break;
    case Op::Div:
    case Op::Rem:
        arithmetic_.divRem(I);
        break;
    case Op::Neg:
        arithmetic_.negate(I);
        break;
    case Op::AddWrap:
        arithmetic_.addWrap(I);
        break;
    case Op::SubWrap:
        arithmetic_.subWrap(I);
        break;
    case Op::MulWrap:
        arithmetic_.mulWrap(I);
        break;
    case Op::And:
        arithmetic_.bitAnd(I);
        break;
    case Op::Or:
        arithmetic_.bitOr(I);
        break;
    case Op::Xor:
        arithmetic_.bitXor(I);
        break;
    case Op::Not:
        arithmetic_.bitNot(I);
        break;
    case Op::Shl:
    case Op::Shr:
        arithmetic_.shift(I);
        break;
    case Op::Eq:
    case Op::Ne:
    case Op::Lt:
    case Op::Le:
    case Op::Gt:
    case Op::Ge:
        arithmetic_.compare(I);
        break;
    case Op::Conv:
        arithmetic_.convert(I);
        break;
    case Op::ConvWrap:
        arithmetic_.convertWrapping(I);
        break;
    case Op::Copy:
        arithmetic_.copy(I);
        break;
    case Op::Select:
        arithmetic_.select(I);
        break;
    case Op::StructNew:
        object_.structNew(I);
        break;
    case Op::ObjNew:
        object_.objNew(I);
        break;
    case Op::FieldGet:
        object_.fieldGet(I);
        break;
    case Op::FieldSet:
        object_.fieldSet(I);
        break;
    case Op::GlobalLoad:
        object_.globalLoad(I);
        break;
    case Op::GlobalStore:
        object_.globalStore(I);
        break;
    case Op::OptNone:
        object_.optNone(I);
        break;
    case Op::OptSome:
        object_.optSome(I);
        break;
    case Op::OptIs:
        object_.optIs(I);
        break;
    case Op::OptUnwrap:
        object_.optUnwrap(I);
        break;
    case Op::StringConst:
        string_.stringLiteral(I);
        break;
    case Op::StringLen:
        string_.stringLength(I);
        break;
    case Op::BytesFind:
        string_.bytesFind(I);
        break;
    case Op::StringLetters:
        string_.stringLetters(I);
        break;
    case Op::StringSetLetters:
        string_.setStringLetters(I);
        break;
    case Op::StringGet:
        string_.stringGet(I);
        break;
    case Op::StringGetUnchecked:
        string_.stringGetUnchecked(I);
        break;
    case Op::StringNewUninit:
    case Op::StringNew:
        string_.stringNew(I);
        break;
    case Op::StringSetUnchecked:
        string_.stringSetByte(I);
        break;
    case Op::BytesCopy:
        string_.bytesCopy(I);
        break;
    case Op::StringConcat:
        string_.stringConcat(I);
        break;
    case Op::StringEq:
        string_.stringEquals(I);
        break;
    case Op::ArrayNew:
        array_.arrayNew(I);
        break;
    case Op::ArrayNewZero:
        array_.arrayNewZero(I);
        break;
    case Op::ArrayNewUninit:
        array_.arrayNewUninit(I);
        break;
    case Op::ArrayLen:
        array_.arrayLength(I);
        break;
    case Op::ArrayGet:
        array_.arrayGet(I);
        break;
    case Op::ArrayGetUnchecked:
        array_.arrayGetUnchecked(I);
        break;
    case Op::ArraySet:
        array_.arraySet(I);
        break;
    case Op::ArraySetUnchecked:
        array_.arraySetUnchecked(I);
        break;
    case Op::ArrayFill:
        array_.arrayFill(I);
        break;
    case Op::ArraySetLen:
        array_.arraySetLength(I);
        break;
    case Op::ArrayReserve:
        array_.arrayReserve(I);
        break;
    case Op::ArrayPop:
        array_.arrayPop(I);
        break;
    case Op::ArrayPush:
    case Op::ArrayPushReserved:
        array_.arrayPush(I);
        break;
    case Op::Retain:
        counter_.retain(I);
        break;
    case Op::Release:
        counter_.release(I);
        break;
    case Op::Init:
        counter_.init(I);
        break;
    case Op::FnRef:
        call_.functionReference(I);
        break;
    case Op::CallRuntime:
        call_.runtimeCall(I);
        break;
    case Op::Call:
    case Op::CallIndirect:
        call_.call(I);
        break;
    case Op::CallBound:
        call_.boundCall(I);
        break;
    case Op::CallTable:
        call_.tableCall(I);
        break;
    case Op::VarRef:
        reference_.variableReference(I);
        break;
    case Op::RefLoad:
        reference_.referenceLoad(I);
        break;
    case Op::RefStore:
        reference_.referenceStore(I);
        break;
    case Op::Bind:
        reference_.bind(I);
        break;
    case Op::ObjView:
    case Op::AnyObjFrom:
        reference_.view(I);
        break;
    case Op::RefBits:
        reference_.referenceToBits(I);
        break;
    case Op::BitsRef:
        reference_.bitsToReference(I);
        break;
    case Op::WeakNew:
        reference_.weakNew(I);
        break;
    case Op::WeakGet:
        reference_.weakGet(I);
        break;
    case Op::Safepoint:
        control_.safepoint(I);
        break;
    case Op::Ret:
        control_.ret(I);
        break;
    case Op::Br:
        control_.branch(I);
        break;
    case Op::CondBr:
        control_.conditionalBranch(I);
        break;
    case Op::Unreachable:
        control_.unreachable(I);
        break;
    }
}

} // namespace saqut::hir::lowering
