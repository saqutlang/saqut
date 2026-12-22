#include "heavyir/LowerIsolate.h"
#include "runtime/config.h"
#include <vector>

namespace saqut::hir::lowering {

namespace {

bool usesGlobals(const Function &f) {
    for (auto &bb : f.blocks)
        for (auto &I : bb->insts)
            if (I->op == Op::GlobalLoad || I->op == Op::GlobalStore)
                return true;
    for (auto &v : f.vars)
        if (v->initInst &&
            (v->initInst->op == Op::GlobalLoad || v->initInst->op == Op::GlobalStore))
            return true;
    return false;
}

} // namespace

// (B4) the globals of an isolate live in a block of its own: one struct, a field per
// global, so the offsets are compile-time constants; the runtime allocates the block when
// @main starts
void IsolateAccess::layoutGlobals(const Module &module) {
    std::vector<L::Type *> globalTypes;
    for (auto &g : module.globals()) {
        globalIndex_[g.get()] =
            compilerMutation() == 178
                ? 0
                : (unsigned)globalTypes.size(); // mutation 178: one offset for all globals
        globalTypes.push_back(layout_.ty(g->type));
    }
    if (!globalTypes.empty())
        globalsTy_ = lt_.structTy(globalTypes, "isolate.globals");
}

void IsolateAccess::enterFunction(const Function &f) {
    if (globalsTy_ && f.name == "main")
        b_.call(runtime_.rtGlobalsInit_,
                {out_.sizeOf(globalsTy_)}); // the isolate's globals block, zeroed, once
    if (globalsTy_ && usesGlobals(f))
        globalsBlock_ = flow_.carry(loadGlobalsBlock());
    threadMemory_ = flow_.carry(loadThreadMemory());
}

L::Value *IsolateAccess::threadRecord() {
    auto *sp = b_.intrinsic(L::Intrin::StackPointer, {});
    return b_.intToPtr(
        b_.and_(b_.ptrToInt(sp), b_.i64(~(int64_t)(rt::config::kStackAlignBytes - 1))));
}
// The running thread's memory record: fixed for a thread's life, so one load per function is
// enough (an unused one is removed by the optimizer).
L::Value *IsolateAccess::loadThreadMemory() {
    return b_.load(lt_.ptr(), b_.gep(lt_.i8(), threadRecord(), {b_.i64(40)}), "memory",
                   L::Ordering::NotAtomic, L::MemoryClass::IsolateRecord);
}
// The collector's epoch of that memory (K-109, ADR-9/1): its first word.
L::Value *IsolateAccess::epoch() { return b_.load(lt_.i64(), threadMemory_, "epoch"); }
L::Value *IsolateAccess::loadGlobalsBlock() {
    auto *isolate = b_.load(lt_.ptr(), b_.gep(lt_.i8(), threadRecord(), {b_.i64(8)}), "isolate",
                            L::Ordering::NotAtomic, L::MemoryClass::IsolateRecord);
    return b_.load(lt_.ptr(), isolate, "globals", L::Ordering::NotAtomic,
                   L::MemoryClass::IsolateRecord);
}
L::Value *IsolateAccess::globalAddress(const GlobalVariable *g) {
    return b_.gep(globalsTy_, globalsBlock_, {b_.i64(0), b_.i32((int32_t)globalIndex_.at(g))});
}

} // namespace saqut::hir::lowering
