// HeavyIR instruction rules: reference counting instructions.
#include "heavyir/VerifierInstruction.h"

namespace saqut::hir::verification {

void checkRetainRelease(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    Type *T = check.instruction.aux;
    check.operandType(0, T, "operand");
    check.require(T->hasRefs(),
                  T->str() + " contains no references; " + check.name + " has no effect");
    if (I.ops.size() == 2) {
        check.require(I.ops[1]->vkind == ValueKind::Var && I.ops[1]->type == check.types.i64(),
                      check.name + ": the stamp must be an i64 $variable");
    } else {
        check.require(I.ops.size() == 1, check.name + " takes a value and an optional stamp");
    }
}

} // namespace saqut::hir::verification
