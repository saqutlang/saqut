#include "heavyir/LowerSpills.h"
#include "support/CompilerMutation.h"
#include <unordered_map>
#include <vector>

namespace saqut::hir::lowering {

namespace {

// Can the expansion of this instruction split the block? (conservative; a wrong "yes" is
// harmless)
bool splits(const Instruction &I, bool overflowChecked) {
    switch (I.op) {
    case Op::Add:
    case Op::Sub:
    case Op::Mul:
    case Op::Neg: // the overflow check exists only under `--debug` (K-80)
        // `dec` is checked in every mode (K-138)
        return (overflowChecked && I.aux->isInt()) ||
               (I.aux->isDec() && compilerMutation() != 335); // mutation 335: values are lost
    case Op::Div:
    case Op::Rem:
        return I.aux->isInt() || (I.aux->isDec() && compilerMutation() != 335);
    case Op::Shl:
    case Op::Shr:
        return I.aux->isInt();
    case Op::Conv:
    case Op::StringGet:
    case Op::ArrayNewZero:
    case Op::ArrayNewUninit:
    case Op::ArrayPop:
    case Op::StringNew: // the length checks split the block
    case Op::StringNewUninit:
    case Op::ArrayGet:
    case Op::ArraySet:
    case Op::ArrayPush: // the grow branch splits the block; array_push_reserved does not
    case Op::OptUnwrap:
    case Op::Retain:
    case Op::Release:
        return true;
    default:
        return false;
    }
}

} // namespace

void collectSpills(const Block &bb, bool overflowChecked,
                   std::unordered_set<const Instruction *> &spilled) {
    std::vector<int> splitBefore(bb.insts.size() + 1, 0); // number of splitters in [0, i)
    for (size_t i = 0; i < bb.insts.size(); ++i)
        splitBefore[i + 1] = splitBefore[i] + (splits(*bb.insts[i], overflowChecked) ? 1 : 0);
    std::unordered_map<const Instruction *, size_t> idx;
    for (size_t i = 0; i < bb.insts.size(); ++i)
        idx[bb.insts[i].get()] = i;
    for (size_t j = 0; j < bb.insts.size(); ++j)
        for (auto *op : bb.insts[j]->ops)
            if (op && op->vkind == ValueKind::Inst) {
                auto *d = static_cast<const Instruction *>(op);
                auto it = idx.find(d);
                if (it == idx.end())
                    continue;
                // a splitting instruction in the range (i, j]: splitBefore[j+1] -
                // splitBefore[i+1]
                if (splitBefore[j + 1] - splitBefore[it->second + 1] > 0)
                    spilled.insert(d);
            }
}

} // namespace saqut::hir::lowering
