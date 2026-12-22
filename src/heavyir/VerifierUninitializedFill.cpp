#include "heavyir/VerifierFlow.h"
#include "support/CompilerMutation.h"

#include <algorithm>

namespace saqut::hir::verification {

namespace {

bool isZeroConstant(const Value *value) {
    return value->vkind == ValueKind::ConstInt && static_cast<const ConstInt *>(value)->value == 0;
}

// `use` is the first one of the allocation `made`: it must be the full copy into it
void checkFirstUse(Report &report, const Instruction &made, const Instruction &use,
                   const Block &bb) {
    bool fullCopy = use.op == Op::BytesCopy && use.ops.size() == 5 && use.ops[0] == &made &&
                    (isZeroConstant(use.ops[1]) || compilerMutation() == 138) &&
                    use.ops[2] != &made && use.ops[4] == made.ops[0];
    if (!fullCopy)
        report.at(&use, &bb,
                  std::string(opName(made.op)) +
                      " result is used before it is filled: its first use must "
                      "be bytes_copy into it at destination offset 0 with the "
                      "very same length value as the allocation");
}

// the allocation `made`, instruction `i` of the block `bb`
void checkAllocation(Report &report, const Function &f, const Block &bb, size_t i) {
    const Instruction &made = *bb.insts[i];
    bool filled = false;
    for (auto &other : f.blocks)
        for (size_t j = 0; j < other->insts.size(); ++j) {
            const Instruction &use = *other->insts[j];
            if (std::find(use.ops.begin(), use.ops.end(), &made) == use.ops.end())
                continue;
            if (other.get() != &bb)
                continue; // a %temporary never leaves its block (checked elsewhere)
            if (j > i && !filled && compilerMutation() != 127) { // mutation 127
                filled = true;
                checkFirstUse(report, made, use, bb);
            }
        }
}

} // namespace

// ---- UNINITIALIZED ALLOCATION (docs/heavyir-ownership.md "array_new_uninit"): the result of
// array_new_uninit / string_new_uninit lives in its block only (the general %temporary rule), and
// its FIRST use is the full copy `bytes_copy %result, <source>, <offset>, <the allocation's own
// length value>`. So no instruction can read, release, store or return the garbage bytes before
// they are written.
void verifyUninitializedFill(Report &report, const Function &f) {
    for (auto &bb : f.blocks)
        for (size_t i = 0; i < bb->insts.size(); ++i) {
            const Op op = bb->insts[i]->op;
            if (op == Op::ArrayNewUninit || op == Op::StringNewUninit)
                checkAllocation(report, f, *bb, i);
        }
}

} // namespace saqut::hir::verification
