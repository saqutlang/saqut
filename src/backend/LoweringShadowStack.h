// ------------------------------------------------------------ shadow stack
//   frame = alloca { ptr prev, i64 count, [N x ptr] roots }
//   frame.prev = ctx->top ; frame.count = N ; roots = null ; ctx->top = frame
// Before every ret: ctx->top = frame.prev
// Since the frame address is written to ctx, the frame counts as "escaped"; LLVM cannot keep the
// roots in registers across calls: the GC sees the right value at every safepoint. ctx is per
// thread/task, so the chain is thread-safe (not global).
#pragma once

#include "backend/LoweringContext.h"
#include "backend/LoweringDebug.h"

namespace saqut::backend::lowering {

class ShadowStack {
  public:
    explicit ShadowStack(const LoweringContext &context)
        : ctx_(context.llvm), b_(context.builder), types_(context.types) {}

    void reset() { gcFrame_ = nullptr; }
    bool active() const { return gcFrame_; }
    void emitGcPrologue(const lir::Function &f, llvm::Function *F, DebugInfo *debug);
    void emitGcEpilogue();
    llvm::Value *gcSlotPtr(unsigned slot);

  private:
    llvm::LLVMContext &ctx_;
    llvm::IRBuilder<> &b_;
    TypeMapper &types_;
    llvm::Value *gcFrame_ = nullptr;
    llvm::StructType *gcFrameTy_ = nullptr;
    llvm::Value *context_ = nullptr; // the context argument of the function with the frame
};

} // namespace saqut::backend::lowering
