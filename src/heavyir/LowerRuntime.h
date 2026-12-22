// The runtime functions and globals that the lowered code calls, declared in one step.
#pragma once

#include "heavyir/LowerTypes.h"
#include <cstdint>
#include <vector>

namespace saqut::hir::lowering {

struct RuntimeDeclarations {
    RuntimeDeclarations(const LowerContext &context, TypeLayout &layout)
        : hm_(context.source), out_(context.out), lt_(context.types), layout_(layout) {}

    L::Function *ext(const char *n, L::Type *ret, std::vector<L::Type *> ps, uint32_t attrs = 0);
    void declareRuntime();

    L::Function *rtNew_, *rtPanic_, *rtConcat_, *rtStrEq_, *rtArrNew_, *rtArrNewZero_,
        *rtArrNewUninit_, *rtArrReserve_, *memchr_, *rtArrGrow_, *rtDead_, *rtHandleDestroy_,
        *rtFrozenRetain_{}, *rtFrozenRelease_{}, *rtCandidate_, *rtWeakNew_, *rtWeakGet_,
        *rtExpRetain_ = nullptr, *rtExpRelease_ = nullptr;
    L::Function *rtGlobalsInit_ = nullptr;
    L::Function *rtYieldPreempted_ = nullptr;
    L::Function *rtTableFunctions_ = nullptr;
    L::Global *rtDescString_ = nullptr;

  private:
    L::Type *descTy() { return layout_.descTy(); }

    const Module &hm_;
    L::Module &out_;
    L::TypeContext &lt_;
    TypeLayout &layout_;
};

} // namespace saqut::hir::lowering
