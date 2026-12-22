// Constants of the module: HeavyIR constants, immortal string literals, source file names.
#pragma once

#include "heavyir/LowerRuntime.h"
#include <cstdint>

namespace saqut::hir::lowering {

class LiteralPool {
  public:
    LiteralPool(const LowerContext &context, TypeLayout &layout, const RuntimeDeclarations &runtime)
        : hm_(context.source), out_(context.out), b_(context.builder), lt_(context.types),
          layout_(layout), runtime_(runtime) {}

    // null if the value is not a constant
    L::Value *constant(const Value *v);
    // Immortal string literal: { rc = -1, desc = rt_desc_string, len, letters, bytes } a read-only
    // global
    L::Value *stringConst(const std::string &s);
    L::Value *fileName(unsigned file);
    // module-level integer constants (for global initializers)
    L::Value *i32k(uint32_t v);
    L::Value *i64k(int64_t v);

  private:
    const Module &hm_;
    L::Module &out_;
    L::Builder &b_;
    L::TypeContext &lt_;
    TypeLayout &layout_;
    const RuntimeDeclarations &runtime_;
    std::unordered_map<unsigned, L::Global *> fileStr_;
    unsigned strN_ = 0;
};

} // namespace saqut::hir::lowering
