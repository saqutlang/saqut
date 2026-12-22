#include "backend/LoweringFunction.h"

namespace saqut::backend::lowering {

using namespace saqut::lir;

void FunctionBodyLowering::define(const Function &f) {
    auto *F = maps_.functions[&f];
    shadowStack_.reset();
    b_.SetCurrentDebugLocation(llvm::DebugLoc());

    for (auto &bb : f.blocks)
        maps_.blocks[bb.get()] = llvm::BasicBlock::Create(ctx_, bb->name, F);
    auto *entry = maps_.blocks[f.blocks[0].get()];
    if (debug_)
        debug_->beginFunction(f, F, entry);

    declareVariables(f, entry);
    initializeVariables(f);
    if (f.gcSlots)
        shadowStack_.emitGcPrologue(f, F, debug_);
    lowerBlocks(f);
    closeEmptyBlocks(f);
    if (debug_)
        debug_->endFunction();
}

void FunctionBodyLowering::declareVariables(const Function &f, llvm::BasicBlock *entry) {
    b_.SetInsertPoint(entry);
    maps_.variables.clear();
    for (auto &v : f.vars) {
        setLoc(v->loc);
        auto *A = b_.CreateAlloca(types_.ty(v->type), nullptr, v->name);
        maps_.variables[v.get()] = A;
        if (debug_)
            debug_->declareLocal(*v, A, entry);
    }
}

void FunctionBodyLowering::initializeVariables(const Function &f) {
    if (debug_)
        debug_->setNoStatement();
    for (auto &v : f.vars)
        if (v->init) {
            b_.CreateStore(values_.val(v->init), maps_.variables[v.get()]);
        }
}

// %temporaries are block-local, so the blocks can be processed in text order
void FunctionBodyLowering::lowerBlocks(const Function &f) {
    for (auto &bb : f.blocks) {
        b_.SetInsertPoint(maps_.blocks[bb.get()]);
        for (auto &I : bb->insts) {
            setLoc(I->loc);
            auto *v = instructions_.inst(*I);
            if (I->dest)
                b_.CreateStore(v, maps_.variables.at(I->dest));
            else if (v)
                maps_.values[I.get()] = v;
        }
    }
}

void FunctionBodyLowering::closeEmptyBlocks(const Function &f) {
    for (auto &bb : f.blocks) {
        auto *B = maps_.blocks[bb.get()];
        if (B->empty()) {
            b_.SetInsertPoint(B);
            b_.CreateUnreachable();
        }
    }
}

} // namespace saqut::backend::lowering
