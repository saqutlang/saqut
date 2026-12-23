// HeavyIR instruction rules: arithmetic, comparisons, conversions, copy and select.
#include "heavyir/VerifierInstruction.h"
#include "support/CompilerMutation.h"

namespace saqut::hir::verification {

void checkArithmetic(InstructionCheck &check) {
    Type *T = check.instruction.aux;
    check.require(T->isNumeric(), "arithmetic is not allowed on " + T->str());
    check.operandType(0, T, "operand");
    check.operandType(1, T, "operand");
}

void checkNegation(InstructionCheck &check) {
    Type *T = check.instruction.aux;
    check.require((T->isInt() && T->isSigned) || T->isFloat() || T->isDec(),
                  "neg requires a signed integer, float or dec");
    check.operandType(0, T, "operand");
}

void checkWrappingArithmetic(InstructionCheck &check) {
    Type *T = check.instruction.aux;
    check.require(T->isInt(), "wrapping arithmetic is only for integers");
    check.operandType(0, T, "operand");
    check.operandType(1, T, "operand");
}

void checkBitOperation(InstructionCheck &check) {
    Type *T = check.instruction.aux;
    check.require(T->isInt() || T->isBool(), "bit operations require an integer or bool");
    check.operandType(0, T, "operand");
    check.operandType(1, T, "operand");
}

void checkNot(InstructionCheck &check) {
    Type *T = check.instruction.aux;
    check.require(T->isInt() || T->isBool(), "not requires an integer or bool");
    check.operandType(0, T, "operand");
}

void checkShift(InstructionCheck &check) {
    Type *T = check.instruction.aux;
    check.require(T->isInt(), "a shift requires an integer");
    check.operandType(0, T, "operand");
    check.operandType(1, T, "shift amount");
}

void checkEquality(InstructionCheck &check) {
    Type *T = check.instruction.aux;
    check.require(T->isNumeric() || T->isBool() || T->isObj() || T->isArray() || T->isOpt() ||
                      T->isFn(),
                  T->isString() ? "compare string contents with string_eq"
                                : T->str() + " cannot be compared for equality");
    check.operandType(0, T, "operand");
    check.operandType(1, T, "operand");
}

void checkOrdering(InstructionCheck &check) {
    Type *T = check.instruction.aux;
    check.require(T->isNumeric(), T->str() + " cannot be compared by ordering");
    check.operandType(0, T, "operand");
    check.operandType(1, T, "operand");
}

void checkConversion(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    Type *T = check.instruction.aux;
    check.operandType(0, T, "source");
    check.require((T->isNumeric() || T->isBool()) && I.type->isNumeric(),
                  T->str() + " -> " + I.type->str() +
                      " conversion does not exist (for a conversion to bool use ne 0)");
    // dec converts to and from integers and f64 only
    auto withDec = [](const Type *other) {
        return other->isDec() || other->isInt() || (other->isFloat() && other->bits == 64);
    };
    if ((T->isDec() && !withDec(I.type)) || (I.type->isDec() && !withDec(T)))
        check.require(compilerMutation() == 324, // mutation 324: any source converts to dec
                      T->str() + " -> " + I.type->str() + " conversion does not exist");
}

void checkWrappingConversion(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    Type *T = check.instruction.aux;
    check.operandType(0, T, "source");
    check.require(T->isInt() && I.type->isInt(),
                  T->str() + " -> " + I.type->str() +
                      " conv_wrap needs integer types on both sides");
}

void checkCopy(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    Type *T = check.instruction.aux;
    check.operandType(0, T, "value");
    check.require(I.dest != nullptr, "the result of copy must be written to a $variable");
}

void checkSelect(InstructionCheck &check) {
    Type *T = check.instruction.aux;
    check.operandType(0, check.types.boolTy(), "condition");
    check.operandType(1, T, "value");
    check.operandType(2, T, "value");
}

} // namespace saqut::hir::verification
