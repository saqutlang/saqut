#include "heavyir/LowerRuntime.h"
#include "runtime/Experiment.h"
#include <vector>

namespace saqut::hir::lowering {

L::Function *RuntimeDeclarations::ext(const char *n, L::Type *ret, std::vector<L::Type *> ps,
                                      uint32_t attrs) {
    auto *f = out_.addFunction(n, ret, ps, L::Linkage::Extern);
    f->attrs = attrs;
    return f;
}
void RuntimeDeclarations::declareRuntime() {
    auto *p = lt_.ptr(), *i64 = lt_.i64(), *i32 = lt_.i32(), *v = lt_.voidTy();
    rtNew_ = ext("rt_new", p, {p, i64});
    rtPanic_ = ext("rt_panic", v, {i32, p, i32, i32}, L::FnAttr::Cold | L::FnAttr::NoReturn);
    rtConcat_ = ext("rt_string_concat", p, {p, p});
    rtStrEq_ = ext("rt_string_eq", i64, {p, p});
    rtArrNew_ = ext("rt_array_new", p, {p, i64});
    rtArrNewZero_ = ext("rt_array_new_zero", p, {p, i64});
    rtArrNewUninit_ = ext("rt_array_new_uninit", p, {p, i64});
    rtArrReserve_ = ext("rt_array_reserve", v, {p, i64});
    memchr_ = ext("memchr", p, {p, i32, i64});
    rtArrGrow_ = ext("rt_array_grow", v, {p});
    rtTableFunctions_ = ext("rt_table_functions", p, {p, p});
    rtDead_ = ext("rt_release_dead", v, {p});
    rtHandleDestroy_ = ext("rt_handle_destroy", v, {p});
    if (!hm_.shareable.empty()) { // no `share`: the module lowers as if frozen values did not exist
        rtFrozenRetain_ = ext("rt_frozen_retain", v, {p});
        rtFrozenRelease_ = ext("rt_frozen_release", v, {p});
    }
    rtCandidate_ = ext("rt_cc_candidate", v, {p});
    rtGlobalsInit_ = ext("rt_isolate_globals", v, {i64});
    rtYieldPreempted_ = ext("rt_yield_preempted", v,
                            {}); // no attributes: the optimizer assumes it touches anything
    rtWeakNew_ = ext("rt_weak_new", p, {p});
    rtWeakGet_ = ext("rt_weak_get", p, {p});
    if (experiment::countRc()) { // T-0 experiment: counters called from every real counter
                                 // write
        rtExpRetain_ = ext("rt_exp_retain", v, {});
        rtExpRelease_ = ext("rt_exp_release", v, {});
    }
    rtDescString_ = out_.addGlobal("rt_desc_string", descTy(), true);
    rtDescString_->linkage = L::Linkage::Extern;
}

} // namespace saqut::hir::lowering
