// LightIR -> LLVM IR: what every part of the translation shares.
#pragma once

#include "backend/LoweringTypes.h"
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Module.h>

namespace saqut::backend::lowering {

// The LLVM object made for each LightIR function, global, value, block and $variable
struct ValueMaps {
    std::unordered_map<const lir::Function *, llvm::Function *> functions;
    std::unordered_map<const lir::Global *, llvm::GlobalVariable *> globals;
    std::unordered_map<const lir::Value *, llvm::Value *> values;
    std::unordered_map<const lir::BasicBlock *, llvm::BasicBlock *> blocks;
    std::unordered_map<const lir::Variable *, llvm::AllocaInst *> variables;
};

struct LoweringContext {
    llvm::LLVMContext &llvm;
    llvm::Module &out;
    llvm::IRBuilder<> &builder;
    TypeMapper &types;
    ValueMaps &maps;
};

} // namespace saqut::backend::lowering
