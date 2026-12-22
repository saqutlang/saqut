// The LLVM types of LightIR types.
#pragma once

#include "lightir/IR.h"
#include <llvm/IR/DerivedTypes.h>
#include <llvm/IR/LLVMContext.h>
#include <unordered_map>

namespace saqut::backend::lowering {

class TypeMapper {
  public:
    explicit TypeMapper(llvm::LLVMContext &context) : ctx_(context) {}

    llvm::Type *ty(const lir::Type *t);
    llvm::FunctionType *fnTy(const lir::Type *t);
    llvm::PointerType *ptrTy();
    llvm::Type *i256();
    llvm::Type *i64();

  private:
    llvm::LLVMContext &ctx_;
    std::unordered_map<const lir::Type *, llvm::Type *> types_;
};

} // namespace saqut::backend::lowering
