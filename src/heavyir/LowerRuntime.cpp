#include "heavyir/LowerRuntime.h"
#include "runtime/Experiment.h"

namespace saqut::hir::lowering {

L::Function *RuntimeDeclarations::ext(RuntimeId id) { return declareRuntimeFunction(out_, id); }

void RuntimeDeclarations::declareRuntime() {
    rtNew_ = ext(RuntimeId::rt_new);
    rtPanic_ = ext(RuntimeId::rt_panic);
    rtConcat_ = ext(RuntimeId::rt_string_concat);
    rtStrEq_ = ext(RuntimeId::rt_string_eq);
    rtArrNew_ = ext(RuntimeId::rt_array_new);
    rtArrNewZero_ = ext(RuntimeId::rt_array_new_zero);
    rtArrNewUninit_ = ext(RuntimeId::rt_array_new_uninit);
    rtArrReserve_ = ext(RuntimeId::rt_array_reserve);
    memchr_ = ext(RuntimeId::memchr);
    rtArrGrow_ = ext(RuntimeId::rt_array_grow);
    rtTableFunctions_ = ext(RuntimeId::rt_table_functions);
    rtDead_ = ext(RuntimeId::rt_release_dead);
    rtHandleDestroy_ = ext(RuntimeId::rt_handle_destroy);
    if (!hm_.shareable.empty()) { // no `share`: the module lowers as if frozen values did not exist
        rtFrozenRetain_ = ext(RuntimeId::rt_frozen_retain);
        rtFrozenRelease_ = ext(RuntimeId::rt_frozen_release);
    }
    rtCandidate_ = ext(RuntimeId::rt_cc_candidate);
    rtGlobalsInit_ = ext(RuntimeId::rt_isolate_globals);
    // no attributes: the optimizer assumes it touches anything
    rtYieldPreempted_ = ext(RuntimeId::rt_yield_preempted);
    rtWeakNew_ = ext(RuntimeId::rt_weak_new);
    rtWeakGet_ = ext(RuntimeId::rt_weak_get);
    if (experiment::countRc()) { // T-0 experiment: counters called from every real counter
                                 // write
        rtExpRetain_ = ext(RuntimeId::rt_exp_retain);
        rtExpRelease_ = ext(RuntimeId::rt_exp_release);
    }
    rtDescString_ = out_.addGlobal("rt_desc_string", descTy(), true);
    rtDescString_->linkage = L::Linkage::Extern;
}

} // namespace saqut::hir::lowering
