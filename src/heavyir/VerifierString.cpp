// HeavyIR instruction rules: strings and raw bytes.
#include "heavyir/VerifierInstruction.h"

namespace saqut::hir::verification {

void checkStringLength(InstructionCheck &check) {
    check.operandType(0, check.types.stringTy(), "operand");
}

void checkBytesFind(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    Type *bytes = check.types.arrayTy(check.types.intTy(8, false));
    check.require(I.ops.size() > 0 &&
                      (I.ops[0]->type == check.types.stringTy() || I.ops[0]->type == bytes),
                  "source must be a string or an array<u8>");
    check.operandType(1, check.types.intTy(8, false), "byte");
    check.operandType(2, check.types.i64(), "start offset");
}

void checkStringSetLetters(InstructionCheck &check) {
    check.operandType(0, check.types.stringTy(), "string");
    check.operandType(1, check.types.i64(), "letter count");
}

void checkStringPair(InstructionCheck &check) {
    check.operandType(0, check.types.stringTy(), "operand");
    check.operandType(1, check.types.stringTy(), "operand");
}

void checkStringIndex(InstructionCheck &check) {
    check.operandType(0, check.types.stringTy(), "string");
    check.operandType(1, check.types.i64(), "index");
}

void checkStringNew(InstructionCheck &check) { check.operandType(0, check.types.i64(), "length"); }

void checkStringSetByte(InstructionCheck &check) {
    check.operandType(0, check.types.stringTy(), "string");
    check.operandType(1, check.types.i64(), "index");
    check.operandType(2, check.types.intTy(8, false), "byte");
}

void checkBytesCopy(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    Type *bytes = check.types.arrayTy(check.types.intTy(8, false));
    for (size_t k = 0; k < 3 && k < I.ops.size(); k += 2)
        check.require(I.ops[k]->type == check.types.stringTy() || I.ops[k]->type == bytes,
                      std::string(k == 0 ? "destination" : "source") +
                          " must be a string or an array<u8>, found " + I.ops[k]->type->str());
    check.operandType(1, check.types.i64(), "destination offset");
    check.operandType(3, check.types.i64(), "source offset");
    check.operandType(4, check.types.i64(), "count");
}

} // namespace saqut::hir::verification
