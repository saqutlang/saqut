// HeavyIR instruction rules: arrays.
#include "heavyir/VerifierInstruction.h"
#include "heavyir/VerifierTypeRules.h"

namespace saqut::hir::verification {

void checkArrayNew(InstructionCheck &check) {
    Type *T = check.instruction.aux;
    std::string why;
    check.require(isWellFormed(check.types.arrayTy(T), why), why);
    check.operandType(0, check.types.i64(), "capacity");
}

void checkArrayNewUninit(InstructionCheck &check) {
    Type *T = check.instruction.aux;
    std::string why;
    check.require(isWellFormed(check.types.arrayTy(T), why), why);
    check.require(!T->hasRefs(), "an uninitialized array may only hold elements without references "
                                 "(its elements are garbage until filled and are never released)");
    check.operandType(0, check.types.i64(), "length");
}

void checkArrayNewZero(InstructionCheck &check) {
    Type *T = check.instruction.aux;
    std::string why;
    check.require(isWellFormed(check.types.arrayTy(T), why), why);
    check.require(T->zeroable(), T->str() + " elements are not valid as zero (it contains a "
                                            "non-null reference): use array_new + array_push; "
                                            "a zeroed array is only possible for numbers/bool, "
                                            "structs with primitive fields and opt<T> elements");
    check.operandType(0, check.types.i64(), "length");
}

void checkArrayLength(InstructionCheck &check) {
    Type *T = check.instruction.aux;
    check.operandType(0, check.types.arrayTy(T), "array");
}

void checkArrayGet(InstructionCheck &check) {
    Type *T = check.instruction.aux;
    check.operandType(0, check.types.arrayTy(T), "array");
    check.operandType(1, check.types.i64(), "index");
}

void checkArraySet(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    Type *T = check.instruction.aux;
    if (I.op == Op::ArraySetUnchecked)
        check.require(!T->hasRefs(), "the old element is not released, so only elements without "
                                     "references are allowed");
    check.operandType(0, check.types.arrayTy(T), "array");
    check.operandType(1, check.types.i64(), "index");
    check.operandType(2, T, "value");
}

void checkArrayPush(InstructionCheck &check) {
    Type *T = check.instruction.aux;
    check.operandType(0, check.types.arrayTy(T), "array");
    check.operandType(1, T, "value");
}

void checkArrayPop(InstructionCheck &check) {
    Type *T = check.instruction.aux;
    check.operandType(0, check.types.arrayTy(T), "array");
}

void checkArrayFill(InstructionCheck &check) {
    Type *T = check.instruction.aux;
    check.operandType(0, check.types.arrayTy(T), "array");
    check.operandType(1, check.types.i64(), "index");
    check.operandType(2, T, "value");
}

void checkArraySetLength(InstructionCheck &check) {
    Type *T = check.instruction.aux;
    check.operandType(0, check.types.arrayTy(T), "array");
    check.operandType(1, check.types.i64(), "length");
}

void checkArrayReserve(InstructionCheck &check) {
    Type *T = check.instruction.aux;
    check.operandType(0, check.types.arrayTy(T), "array");
    check.operandType(1, check.types.i64(), "capacity");
}

} // namespace saqut::hir::verification
