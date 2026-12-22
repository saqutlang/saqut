// safepoint and terminators
#include "heavyir/LowerFamilies.h"
#include "runtime/cycles.h"
#include "runtime/rt.h"

namespace saqut::hir::lowering {

void ControlLowering::safepoint(const Instruction &) {
    if (rt::preemptDisabled()) // --preempt=off: nothing is emitted
        return;
    flow_.current().lf->attrs |= L::FnAttr::InlineHint; // a poll makes a small function bigger: let
                                                        // the inliner see through it
    // K-103, ADR-8: a volatile load of the flag in the thread record, a cold call that the
    // optimizer must treat as reading and writing everything, so fields read before it are
    // loaded again after it. Atomic (relaxed): the sysmon thread stores it meanwhile.
    auto *flagAddress = b_.gep(lt_.i8(), isolate_.threadRecord(), {b_.i64(16)});
    auto *flag = b_.load(lt_.i8(), flagAddress, "preempt");
    flag->isVolatile = true;
    flag->ordering = L::Ordering::Relaxed;
    flow_.when(
        b_.icmp(L::Pred::NE, flag, b_.intConst(lt_.i8(), 0)), "preempt",
        [&] { b_.call(runtime_.rtYieldPreempted_, {}); }, L::BranchHint::Unlikely);
}

void ControlLowering::ret(const Instruction &I) {
    if (I.ops.empty())
        b_.ret();
    else
        b_.ret(op(I, 0));
}

void ControlLowering::branch(const Instruction &I) { b_.br(blocks_.at(I.blocks[0])); }

void ControlLowering::conditionalBranch(const Instruction &I) {
    b_.condBr(op(I, 0), blocks_.at(I.blocks[0]), blocks_.at(I.blocks[1]));
}

void ControlLowering::unreachable(const Instruction &) { b_.unreachable(); }

} // namespace saqut::hir::lowering
