// stack slots, loads and stores (with their alias classes), addresses and atomics
#include "backend/LoweringFamilies.h"
#include "support/CompilerMutation.h"
#include <llvm/IR/MDBuilder.h>
#include <vector>

namespace saqut::backend::lowering {

using namespace saqut::lir;

namespace {

static llvm::AtomicOrdering ordering(Ordering o) {
    switch (o) {
    case Ordering::NotAtomic:
        return llvm::AtomicOrdering::NotAtomic;
    case Ordering::Relaxed:
        return llvm::AtomicOrdering::Monotonic;
    case Ordering::Acquire:
        return llvm::AtomicOrdering::Acquire;
    case Ordering::Release:
        return llvm::AtomicOrdering::Release;
    case Ordering::AcqRel:
        return llvm::AtomicOrdering::AcquireRelease;
    case Ordering::SeqCst:
        return llvm::AtomicOrdering::SequentiallyConsistent;
    }
    return llvm::AtomicOrdering::SequentiallyConsistent;
}

// the cmpxchg failure ordering cannot contain release
static llvm::AtomicOrdering failureOrdering(Ordering o) {
    switch (o) {
    case Ordering::Release:
        return llvm::AtomicOrdering::Monotonic;
    case Ordering::AcqRel:
        return llvm::AtomicOrdering::Acquire;
    default:
        return ordering(o);
    }
}

static llvm::AtomicRMWInst::BinOp rmwOp(RMWOp o) {
    using B = llvm::AtomicRMWInst::BinOp;
    switch (o) {
    case RMWOp::Xchg:
        return B::Xchg;
    case RMWOp::Add:
        return B::Add;
    case RMWOp::Sub:
        return B::Sub;
    case RMWOp::And:
        return B::And;
    case RMWOp::Or:
        return B::Or;
    case RMWOp::Xor:
        return B::Xor;
    case RMWOp::Max:
        return B::Max;
    case RMWOp::Min:
        return B::Min;
    case RMWOp::UMax:
        return B::UMax;
    case RMWOp::UMin:
        return B::UMin;
    }
    return B::Add;
}

} // namespace

// TBAA: one root, one scalar type node per memory class (siblings never alias each other).
// Accesses of the same class may alias; `Any` carries no tag and may alias everything.
// docs/heavyir-lowering.md "Alias classes".
void MemoryLowering::tagMemoryClass(llvm::Instruction *access, MemoryClass memoryClass) {
    if (memoryClass == MemoryClass::Any)
        return;
    llvm::MDBuilder md(ctx_);
    llvm::MDNode *root = md.createTBAARoot("saqut tbaa");
    // mutation 128: both classes share one type node, so they may alias again
    const char *name = memoryClass == MemoryClass::ArrayHeader || compilerMutation() == 128
                           ? "array.header"
                       : memoryClass == MemoryClass::IsolateRecord ? "isolate.record"
                       : memoryClass == MemoryClass::IsolateGlobal ? "isolate.global"
                                                                   : "array.element";
    llvm::MDNode *type = md.createTBAAScalarTypeNode(name, root);
    access->setMetadata(llvm::LLVMContext::MD_tbaa, md.createTBAAStructTagNode(type, type, 0));
}

llvm::Value *MemoryLowering::stackSlot(const Instruction &I) {
    const std::string &n = I.name;
    // allocas must always be in the entry block (required for mem2reg/SROA)
    auto *F = b_.GetInsertBlock()->getParent();
    llvm::IRBuilder<> eb(&F->getEntryBlock(), F->getEntryBlock().getFirstInsertionPt());
    return eb.CreateAlloca(types_.ty(I.auxType), nullptr, n);
}

llvm::Value *MemoryLowering::load(const Instruction &I) {
    const std::string &n = I.name;
    auto *L = b_.CreateLoad(types_.ty(I.type), op(I, 0), I.isVolatile, n);
    if (I.ordering != Ordering::NotAtomic)
        L->setAtomic(ordering(I.ordering));
    tagMemoryClass(L, I.memoryClass);
    return L;
}

llvm::Value *MemoryLowering::store(const Instruction &I) {
    auto *S = b_.CreateStore(op(I, 0), op(I, 1), I.isVolatile);
    if (I.ordering != Ordering::NotAtomic)
        S->setAtomic(ordering(I.ordering));
    tagMemoryClass(S, I.memoryClass);
    keepNote(S, I);
    return nullptr;
}

llvm::Value *MemoryLowering::elementAddress(const Instruction &I) {
    const std::string &n = I.name;
    std::vector<llvm::Value *> idx;
    for (size_t i = 1; i < I.ops.size(); ++i)
        idx.push_back(op(I, i));
    return I.inBounds ? b_.CreateInBoundsGEP(types_.ty(I.auxType), op(I, 0), idx, n)
                      : b_.CreateGEP(types_.ty(I.auxType), op(I, 0), idx, n);
}

llvm::Value *MemoryLowering::atomicReadModifyWrite(const Instruction &I) {
    auto *changed = b_.CreateAtomicRMW(rmwOp(I.rmw), op(I, 0), op(I, 1), llvm::MaybeAlign(),
                                       ordering(I.ordering));
    keepNote(changed, I);
    return changed;
}

llvm::Value *MemoryLowering::compareExchange(const Instruction &I) {
    return b_.CreateAtomicCmpXchg(op(I, 0), op(I, 1), op(I, 2), llvm::MaybeAlign(),
                                  ordering(I.ordering), failureOrdering(I.ordering));
}

llvm::Value *MemoryLowering::fence(const Instruction &I) {
    b_.CreateFence(ordering(I.ordering));
    return nullptr;
}

} // namespace saqut::backend::lowering
