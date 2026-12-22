// The LightIR types of HeavyIR types and the layouts of the runtime headers.
#pragma once

#include "heavyir/LowerContext.h"

namespace saqut::hir::lowering {

class TypeLayout {
  public:
    explicit TypeLayout(L::TypeContext &types) : lt_(types) {}

    L::Type *ty(const Type *t);
    // obj memory layout: { i64 rc, ptr drop, fields... }  (rt.h)
    L::Type *objLayout(const TypeDef *d);
    // string: { i64 rc, ptr desc, i64 len, i64 letters, [0 x i8] bytes }: NUL after the bytes (not
    // counted in len); `letters` is the code point count, -1 while not known (rt.h)
    L::Type *strHdr();
    // array: { i64 rc, ptr desc, i64 len, i64 cap, ptr data }
    L::Type *arrHdr();
    // rt.typedesc (rt.h)
    L::Type *descTy();

  private:
    L::TypeContext &lt_;
    std::unordered_map<const Type *, L::Type *> types_;
    std::unordered_map<const TypeDef *, L::Type *> objLayout_;
    L::Type *strHdr_ = nullptr, *arrHdr_ = nullptr, *descTy_ = nullptr;
};

} // namespace saqut::hir::lowering
