// The instruction families: each class translates the LightIR instructions of one kind. The result
// is the value of the instruction, or nullptr.
#pragma once

#include "backend/LoweringShadowStack.h"
#include "backend/LoweringValues.h"
#include <llvm/IR/Intrinsics.h>
#include <string>

namespace saqut::backend::lowering {

// `saqut lab` reads the note after optimization; the optimizer does not look at it.
inline void keepNote(llvm::Instruction *at, const lir::Instruction &I) {
    if (!I.note.empty())
        at->setMetadata(
            "saqut.note",
            llvm::MDNode::get(at->getContext(), llvm::MDString::get(at->getContext(), I.note)));
}

class InstructionFamily {
  protected:
    explicit InstructionFamily(ValueLowering &values) : values_(values) {}
    // the LLVM value of operand i
    llvm::Value *op(const lir::Instruction &I, size_t i) { return values_.val(I.ops[i]); }
    ValueLowering &values_;
};

class ArithmeticLowering : private InstructionFamily {
  public:
    ArithmeticLowering(const LoweringContext &context, ValueLowering &values)
        : InstructionFamily(values), b_(context.builder) {}

    llvm::Value *add(const lir::Instruction &I);
    llvm::Value *sub(const lir::Instruction &I);
    llvm::Value *mul(const lir::Instruction &I);
    llvm::Value *sDiv(const lir::Instruction &I);
    llvm::Value *uDiv(const lir::Instruction &I);
    llvm::Value *sRem(const lir::Instruction &I);
    llvm::Value *uRem(const lir::Instruction &I);
    llvm::Value *bitAnd(const lir::Instruction &I);
    llvm::Value *bitOr(const lir::Instruction &I);
    llvm::Value *bitXor(const lir::Instruction &I);
    llvm::Value *shl(const lir::Instruction &I);
    llvm::Value *lShr(const lir::Instruction &I);
    llvm::Value *aShr(const lir::Instruction &I);
    llvm::Value *fAdd(const lir::Instruction &I);
    llvm::Value *fSub(const lir::Instruction &I);
    llvm::Value *fMul(const lir::Instruction &I);
    llvm::Value *fDiv(const lir::Instruction &I);
    llvm::Value *fRem(const lir::Instruction &I);
    llvm::Value *fNeg(const lir::Instruction &I);
    llvm::Value *iCmp(const lir::Instruction &I);
    llvm::Value *fCmp(const lir::Instruction &I);
    llvm::Value *select(const lir::Instruction &I);
    llvm::Value *copy(const lir::Instruction &I);
    llvm::Value *extractValue(const lir::Instruction &I);
    llvm::Value *insertValue(const lir::Instruction &I);

  private:
    llvm::IRBuilder<> &b_;
};

class ConversionLowering : private InstructionFamily {
  public:
    ConversionLowering(const LoweringContext &context, ValueLowering &values)
        : InstructionFamily(values), b_(context.builder), types_(context.types) {}

    llvm::Value *trunc(const lir::Instruction &I);
    llvm::Value *zExt(const lir::Instruction &I);
    llvm::Value *sExt(const lir::Instruction &I);
    llvm::Value *fPTrunc(const lir::Instruction &I);
    llvm::Value *fPExt(const lir::Instruction &I);
    llvm::Value *fPToSI(const lir::Instruction &I);
    llvm::Value *fPToUI(const lir::Instruction &I);
    llvm::Value *sIToFP(const lir::Instruction &I);
    llvm::Value *uIToFP(const lir::Instruction &I);
    llvm::Value *ptrToInt(const lir::Instruction &I);
    llvm::Value *intToPtr(const lir::Instruction &I);
    llvm::Value *bitcast(const lir::Instruction &I);

  private:
    llvm::IRBuilder<> &b_;
    TypeMapper &types_;
};

class DecimalLowering : private InstructionFamily {
  public:
    DecimalLowering(const LoweringContext &context, ValueLowering &values)
        : InstructionFamily(values), ctx_(context.llvm), b_(context.builder),
          types_(context.types) {}

    llvm::Value *add(const lir::Instruction &I);
    llvm::Value *subtract(const lir::Instruction &I);
    llvm::Value *negate(const lir::Instruction &I);
    llvm::Value *multiply(const lir::Instruction &I);
    llvm::Value *divide(const lir::Instruction &I);
    // `intrinsic dmul.ov / ddiv.ov`: { quotient or product truncated to i128, does not fit }
    llvm::Value *multiplyChecked(const lir::Instruction &I);
    llvm::Value *divideChecked(const lir::Instruction &I);
    llvm::Value *fromInteger(const lir::Instruction &I);
    llvm::Value *toInteger(const lir::Instruction &I);

  private:
    // x / d (unsigned, d constant), Granlund-Montgomery: q = (x * M) >> (N + l)
    //   N: the maximum number of bits of x, l = ceil(log2 d), M = ceil(2^(N+l) / d)
    // Without a division instruction or a library call, only a multiplication + shift.
    llvm::Value *udivConst(llvm::Value *x, const llvm::APInt &dIn, unsigned N);
    // Signed constant division rounding toward zero (sdiv semantics); branch-free.
    llvm::Value *sdivConst(llvm::Value *x, const llvm::APInt &d, unsigned N,
                           const std::string &n = "");
    llvm::Constant *decOne(llvm::Type *t);
    llvm::Value *wideProduct(const lir::Instruction &I);  // i256, rounded toward zero
    llvm::Value *wideQuotient(const lir::Instruction &I); // i256, rounded toward zero
    llvm::Value *withFits(llvm::Value *wide, const lir::Instruction &I);

    llvm::LLVMContext &ctx_;
    llvm::IRBuilder<> &b_;
    TypeMapper &types_;
};

class MemoryLowering : private InstructionFamily {
  public:
    MemoryLowering(const LoweringContext &context, ValueLowering &values)
        : InstructionFamily(values), ctx_(context.llvm), b_(context.builder),
          types_(context.types) {}

    llvm::Value *stackSlot(const lir::Instruction &I);
    llvm::Value *load(const lir::Instruction &I);
    llvm::Value *store(const lir::Instruction &I);
    llvm::Value *elementAddress(const lir::Instruction &I);
    llvm::Value *atomicReadModifyWrite(const lir::Instruction &I);
    llvm::Value *compareExchange(const lir::Instruction &I);
    llvm::Value *fence(const lir::Instruction &I);

  private:
    // TBAA: one root, one scalar type node per memory class (siblings never alias each other).
    // Accesses of the same class may alias; `Any` carries no tag and may alias everything.
    // docs/heavyir-lowering.md "Alias classes".
    void tagMemoryClass(llvm::Instruction *access, lir::MemoryClass memoryClass);

    llvm::LLVMContext &ctx_;
    llvm::IRBuilder<> &b_;
    TypeMapper &types_;
};

class CallLowering : private InstructionFamily {
  public:
    CallLowering(const LoweringContext &context, ValueLowering &values,
                 const ShadowStack &shadowStack)
        : InstructionFamily(values), ctx_(context.llvm), b_(context.builder), out_(context.out),
          types_(context.types), maps_(context.maps), shadowStack_(shadowStack) {}

    llvm::Value *call(const lir::Instruction &I);
    llvm::Value *indirectCall(const lir::Instruction &I);
    llvm::Value *inlineAssembly(const lir::Instruction &I);
    llvm::Value *syscall(const lir::Instruction &I);

  private:
    llvm::LLVMContext &ctx_;
    llvm::IRBuilder<> &b_;
    llvm::Module &out_;
    TypeMapper &types_;
    ValueMaps &maps_;
    const ShadowStack &shadowStack_;
};

class ControlLowering : private InstructionFamily {
  public:
    ControlLowering(const LoweringContext &context, ValueLowering &values, ShadowStack &shadowStack,
                    DebugInfo *debug)
        : InstructionFamily(values), ctx_(context.llvm), b_(context.builder), types_(context.types),
          maps_(context.maps), shadowStack_(shadowStack), debug_(debug) {}

    llvm::Value *ret(const lir::Instruction &I);
    llvm::Value *branch(const lir::Instruction &I);
    llvm::Value *conditionalBranch(const lir::Instruction &I);
    llvm::Value *switchBranch(const lir::Instruction &I);
    llvm::Value *unreachable(const lir::Instruction &I);
    llvm::Value *rootStore(const lir::Instruction &I);
    llvm::Value *rootLoad(const lir::Instruction &I);
    llvm::Value *debugDeclare(const lir::Instruction &I);

  private:
    llvm::LLVMContext &ctx_;
    llvm::IRBuilder<> &b_;
    TypeMapper &types_;
    ValueMaps &maps_;
    ShadowStack &shadowStack_;
    DebugInfo *const debug_;
};

class IntrinsicLowering : private InstructionFamily {
  public:
    IntrinsicLowering(const LoweringContext &context, ValueLowering &values)
        : InstructionFamily(values), b_(context.builder), types_(context.types) {}

    llvm::Value *intrinsic(const lir::Instruction &I);

  private:
    llvm::Value *unary(llvm::Intrinsic::ID id, const lir::Instruction &I);
    llvm::Value *binary(llvm::Intrinsic::ID id, const lir::Instruction &I);
    llvm::Value *withFalse(llvm::Intrinsic::ID id, const lir::Instruction &I);
    llvm::Value *prefetch(const lir::Instruction &I);
    llvm::Value *stackPointer(const lir::Instruction &I);

    llvm::IRBuilder<> &b_;
    TypeMapper &types_;
};

} // namespace saqut::backend::lowering
