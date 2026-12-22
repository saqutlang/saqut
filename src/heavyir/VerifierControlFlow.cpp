// HeavyIR instruction rules: safepoints and terminators.
#include "heavyir/VerifierInstruction.h"

namespace saqut::hir::verification {

void checkSafepoint(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    const size_t i = check.position;
    const Function *function = check.block->parent;
    bool atEntry = function->blocks[0].get() == check.block && i == 0;
    bool beforeBackEdge = false;
    if (const Instruction *terminator = check.block->terminator();
        terminator && i + 2 == check.block->insts.size()) {
        size_t own = 0;
        for (size_t k = 0; k < function->blocks.size(); ++k)
            if (function->blocks[k].get() == check.block)
                own = k;
        for (const Block *target : terminator->blocks)
            for (size_t k = 0; k <= own; ++k)
                if (function->blocks[k].get() == target)
                    beforeBackEdge = true;
    }
    if (!atEntry && !beforeBackEdge)
        check.error("safepoint: only at the start of the entry block or right before the branch of "
                    "a back edge");
    if (!I.ops.empty())
        check.error("safepoint takes no operands");
}

void checkReturn(InstructionCheck &check) {
    const Instruction &I = check.instruction;
    if (check.function->retType->isVoid() ? !I.ops.empty() : I.ops.size() != 1)
        check.error("ret: the function returns " + check.function->retType->str());
    else if (!I.ops.empty())
        check.operandType(0, check.function->retType, "return value");
}

void checkConditionalBranch(InstructionCheck &check) {
    check.operandType(0, check.types.boolTy(), "condition");
}

} // namespace saqut::hir::verification
