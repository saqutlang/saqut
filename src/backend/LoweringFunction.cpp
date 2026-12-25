#include "backend/LoweringFunction.h"
#include "support/CompilerMutation.h"

#include <unordered_set>

namespace saqut::backend::lowering {

using namespace saqut::lir;

namespace {

// The blocks that a later block (or the block itself) branches back to.
std::unordered_set<const BasicBlock *> loopHeaders(const Function &f) {
    std::unordered_set<const BasicBlock *> before, headers;
    for (auto &bb : f.blocks) {
        before.insert(bb.get());
        for (auto &I : bb->insts)
            for (const BasicBlock *target : I->blocks)
                if (before.count(target))
                    headers.insert(target);
    }
    return headers;
}

bool sameLocation(const SrcLoc &a, const SrcLoc &b) {
    return a.file == b.file && a.line == b.line && a.col == b.col;
}

// Decimal arithmetic is expanded inline: no runtime function shows that the time was spent in it.
bool isDecimalArithmetic(const Instruction &I) {
    switch (I.op) {
    case Opcode::DAdd:
    case Opcode::DSub:
    case Opcode::DMul:
    case Opcode::DDiv:
    case Opcode::DNeg:
    case Opcode::IntToDec:
    case Opcode::DecToInt:
        return true;
    case Opcode::Intrinsic:
        // mutation 514: checked decimal arithmetic is not marked
        if (compilerMutation() == 514)
            return false;
        return I.intrin == Intrin::DMulOv || I.intrin == Intrin::DDivOv ||
               ((I.intrin == Intrin::SAddOv || I.intrin == Intrin::SSubOv) && !I.ops.empty() &&
                I.ops[0]->type->isDec());
    default:
        return false;
    }
}

} // namespace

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
    std::unordered_set<const BasicBlock *> headers = loopHeaders(f);
    SrcLoc previous; // of the last instruction of the block before this one
    for (auto &bb : f.blocks) {
        b_.SetInsertPoint(maps_.blocks[bb.get()]);
        // The code that joins branches or steps a loop (`if.end`, `each.step`) carries the location
        // of the statement before it, which may never have run: no line for it, or a debugger stops
        // on a body that is not executed. A loop header keeps it: it is where each turn stops.
        // mutation 295: joins keep the line of the statement before them
        bool joins = !headers.count(bb.get()) && previous.valid() && compilerMutation() != 295;
        for (auto &I : bb->insts) {
            joins = joins && sameLocation(I->loc, previous);
            if (joins && debug_ && debug_->unlinesJoins())
                debug_->setNoStatement();
            else if (debug_ && debug_->marksDecimal() && isDecimalArithmetic(*I))
                debug_->setDecimalLoc(I->loc);
            else
                setLoc(I->loc);
            auto *v = instructions_.inst(*I);
            if (I->dest)
                b_.CreateStore(v, maps_.variables.at(I->dest));
            else if (v)
                maps_.values[I.get()] = v;
        }
        if (!bb->insts.empty())
            previous = bb->insts.back()->loc;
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
