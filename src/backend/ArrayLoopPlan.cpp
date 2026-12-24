// The analysis half of ArrayLoopVersioning: see ArrayLoopPlan.h.
#include "backend/ArrayLoopPlan.h"
#include "runtime/rt.h"
#include "support/CompilerMutation.h"

#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/Analysis/ScalarEvolutionExpressions.h>
#include <llvm/IR/CFG.h>
#include <llvm/IR/Constants.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/IntrinsicInst.h>

namespace saqut::backend {
namespace {

constexpr unsigned kMaximumLoopInstructions = 200; // a second copy of a bigger loop is not worth it
constexpr int64_t kMaximumIndexStep = int64_t(1) << 20; // keeps `step * iterations` inside i64

// The name of the access's alias class (MemoryLowering::tagMemoryClass), empty without one.
llvm::StringRef aliasClass(const llvm::Instruction &access) {
    const llvm::MDNode *tag = access.getMetadata(llvm::LLVMContext::MD_tbaa);
    if (tag == nullptr || tag->getNumOperands() < 2)
        return {};
    auto *type = llvm::dyn_cast<llvm::MDNode>(tag->getOperand(1));
    if (type == nullptr || type->getNumOperands() == 0)
        return {};
    auto *name = llvm::dyn_cast<llvm::MDString>(type->getOperand(0));
    return name == nullptr ? llvm::StringRef() : name->getString();
}

// No array header can change while the loop runs: its only writes are plain stores of a known
// class other than the header's. A call (push, a release, a poll that lets another green thread
// run), a volatile or atomic access, or an untagged store leaves the loop as it is.
bool keepsHeaders(const llvm::Loop &loop) {
    unsigned instructions = 0;
    for (llvm::BasicBlock *block : loop.blocks())
        for (llvm::Instruction &instruction : *block) {
            if (++instructions > kMaximumLoopInstructions)
                return false;
            if (compilerMutation() == 723) // mutation 723: writes and calls in the loop are ignored
                continue;
            if (auto *load = llvm::dyn_cast<llvm::LoadInst>(&instruction)) {
                if (!load->isSimple())
                    return false;
            } else if (auto *store = llvm::dyn_cast<llvm::StoreInst>(&instruction)) {
                llvm::StringRef name = aliasClass(*store);
                if (!store->isSimple() || name.empty() || name == "array.header")
                    return false;
            } else if (instruction.mayWriteToMemory() || instruction.mayThrow()) {
                auto *intrinsic = llvm::dyn_cast<llvm::IntrinsicInst>(&instruction);
                if (intrinsic == nullptr || !intrinsic->isAssumeLikeIntrinsic())
                    return false;
            }
        }
    return true;
}

// The pointer is an array or null wherever it is computed: a parameter, what a call or a load
// gave, or a choice between those. Never `undef` (a variable with no value on that way here).
bool isArrayOrNull(const llvm::Value *pointer, llvm::SmallPtrSetImpl<const llvm::Value *> &seen) {
    if (!seen.insert(pointer).second ||
        llvm::isa<llvm::Argument, llvm::CallBase, llvm::LoadInst, llvm::GlobalVariable,
                  llvm::ConstantPointerNull>(pointer))
        return true;
    if (auto *frozen = llvm::dyn_cast<llvm::FreezeInst>(pointer))
        return isArrayOrNull(frozen->getOperand(0), seen);
    if (auto *phi = llvm::dyn_cast<llvm::PHINode>(pointer))
        return llvm::all_of(phi->incoming_values(), [&](const llvm::Use &incoming) {
            return isArrayOrNull(incoming.get(), seen);
        });
    if (auto *select = llvm::dyn_cast<llvm::SelectInst>(pointer))
        return isArrayOrNull(select->getTrueValue(), seen) &&
               isArrayOrNull(select->getFalseValue(), seen);
    return false;
}

// A read of `len`/`data` through an array pointer the loop does not change: done in every
// iteration that reaches the latch, or (inside an `if`) through a pointer that may be read in
// front of the loop once it is known not to be null.
bool isHeaderLoad(llvm::LoadInst &load, const llvm::Loop &loop, llvm::DominatorTree &tree) {
    if (aliasClass(load) != "array.header" || !load.isSimple())
        return false;
    auto *field = llvm::dyn_cast<llvm::GetElementPtrInst>(load.getPointerOperand());
    if (field == nullptr || !field->hasAllConstantIndices() ||
        !loop.isLoopInvariant(field->getPointerOperand()))
        return false;
    llvm::SmallPtrSet<const llvm::Value *, 8> seen;
    return tree.dominates(load.getParent(), loop.getLoopLatch()) ||
           isArrayOrNull(field->getPointerOperand(), seen);
}

// The way only reports an out-of-range index and ends the thread (through the block of its own an
// exit of a simplified loop may get).
bool isBoundsPanic(const llvm::BasicBlock &first) {
    const llvm::BasicBlock *block = &first;
    if (auto *jump = llvm::dyn_cast<llvm::UncondBrInst>(block->getTerminator()))
        if (block->getFirstNonPHIIt()->isTerminator())
            block = jump->getSuccessor();
    if (!llvm::isa<llvm::UnreachableInst>(block->getTerminator()))
        return false;
    for (const llvm::Instruction &instruction : *block)
        if (auto *call = llvm::dyn_cast<llvm::CallInst>(&instruction))
            if (const llvm::Function *callee = call->getCalledFunction())
                if (callee->getName() == "rt_panic") {
                    auto *code = llvm::dyn_cast<llvm::ConstantInt>(call->getArgOperand(0));
                    return code != nullptr && code->getZExtValue() == rt::PANIC_BOUNDS;
                }
    return false;
}

// `index` as an affine function of the iteration number: start + step * k, computed in `narrow`
// bits.
bool describeIndex(llvm::Value *index, llvm::Loop &loop, llvm::ScalarEvolution &evolution,
                   BoundsCheck &check) {
    const llvm::SCEV *expression = evolution.getSCEV(index);
    if (auto *extension = llvm::dyn_cast<llvm::SCEVSignExtendExpr>(expression))
        expression = extension->getOperand();
    else if (auto *extension = llvm::dyn_cast<llvm::SCEVZeroExtendExpr>(expression))
        expression = extension->getOperand();
    unsigned width = expression->getType()->getIntegerBitWidth();
    if (width != 32 && width != 64)
        return false;
    check.narrow = width;
    if (evolution.isLoopInvariant(expression, &loop)) {
        check.start = expression;
        check.step = 0;
        return true;
    }
    auto *recurrence = llvm::dyn_cast<llvm::SCEVAddRecExpr>(expression);
    if (recurrence == nullptr || recurrence->getLoop() != &loop || !recurrence->isAffine())
        return false;
    auto *step = llvm::dyn_cast<llvm::SCEVConstant>(recurrence->getStepRecurrence(evolution));
    if (step == nullptr || step->getAPInt().abs().ugt(kMaximumIndexStep))
        return false;
    check.start = recurrence->getStart();
    check.step = step->getAPInt().getSExtValue();
    return evolution.isLoopInvariant(check.start, &loop);
}

// `value` as the loop's counter (sign extended or not): step and value after the first iteration.
bool describeCounter(llvm::Value *value, llvm::Loop &loop, llvm::ScalarEvolution &evolution,
                     LatchBound &latch) {
    if (auto *extension = llvm::dyn_cast<llvm::SExtInst>(value))
        value = extension->getOperand(0);
    auto *type = llvm::dyn_cast<llvm::IntegerType>(value->getType());
    if (type == nullptr || (type->getBitWidth() != 32 && type->getBitWidth() != 64))
        return false;
    auto *recurrence = llvm::dyn_cast<llvm::SCEVAddRecExpr>(evolution.getSCEV(value));
    if (recurrence == nullptr || recurrence->getLoop() != &loop || !recurrence->isAffine())
        return false;
    auto *step = llvm::dyn_cast<llvm::SCEVConstant>(recurrence->getStepRecurrence(evolution));
    if (step == nullptr || step->getAPInt().isZero() ||
        step->getAPInt().abs().ugt(kMaximumIndexStep))
        return false;
    latch.width = type->getBitWidth();
    latch.step = step->getAPInt().getSExtValue();
    latch.first = recurrence->getStart();
    return evolution.isLoopInvariant(latch.first, &loop);
}

// The latch branch as `next < bound` or `next > bound`: what a counted `for` compiles to.
bool describeLatch(llvm::Loop &loop, llvm::ScalarEvolution &evolution, LatchBound &latch) {
    auto *branch = llvm::dyn_cast<llvm::CondBrInst>(loop.getLoopLatch()->getTerminator());
    if (branch == nullptr)
        return false;
    auto *compare = llvm::dyn_cast<llvm::ICmpInst>(branch->getCondition());
    if (compare == nullptr)
        return false;
    llvm::CmpInst::Predicate goesOn = branch->getSuccessor(0) == loop.getHeader()
                                          ? compare->getPredicate()
                                          : compare->getInversePredicate();
    llvm::Value *next = compare->getOperand(0);
    latch.bound = compare->getOperand(1);
    if (loop.isLoopInvariant(next)) { // `bound > next` is `next < bound`
        std::swap(next, latch.bound);
        goesOn = llvm::CmpInst::getSwappedPredicate(goesOn);
    }
    if (!loop.isLoopInvariant(latch.bound) || !describeCounter(next, loop, evolution, latch))
        return false;
    return goesOn == (latch.step > 0 ? llvm::CmpInst::ICMP_SLT : llvm::CmpInst::ICMP_SGT);
}

bool describeIterations(ArrayLoopPlan &plan, llvm::ScalarEvolution &evolution) {
    llvm::Loop &loop = *plan.loop;
    const llvm::SCEV *count = evolution.getExitCount(&loop, loop.getLoopLatch());
    if (!llvm::isa<llvm::SCEVCouldNotCompute>(count)) {
        plan.backedgeCount = count;
        return count->getType()->getIntegerBitWidth() <= 64;
    }
    return describeLatch(loop, evolution, plan.latch);
}

// Fills `check` when `block` ends in a bounds check of an array access that can be proved.
bool describeCheck(llvm::BasicBlock &block, ArrayLoopPlan &plan, llvm::ScalarEvolution &evolution,
                   BoundsCheck &check) {
    auto *branch = llvm::dyn_cast<llvm::CondBrInst>(block.getTerminator());
    if (branch == nullptr)
        return false;
    auto *compare = llvm::dyn_cast<llvm::ICmpInst>(branch->getCondition());
    if (compare == nullptr)
        return false;
    bool firstLeaves = !plan.loop->contains(branch->getSuccessor(0));
    check.branch = branch;
    check.inLoopSuccessor = firstLeaves ? 1 : 0;
    llvm::BasicBlock *out = branch->getSuccessor(firstLeaves ? 0 : 1);
    if (plan.loop->contains(out) || !isBoundsPanic(*out))
        return false;
    // the condition under which the loop goes on, as `index u< length`
    llvm::CmpInst::Predicate goesOn =
        firstLeaves ? compare->getInversePredicate() : compare->getPredicate();
    llvm::Value *index = compare->getOperand(0);
    check.length = compare->getOperand(1);
    if (goesOn == llvm::CmpInst::ICMP_UGT)
        std::swap(index, check.length);
    else if (goesOn != llvm::CmpInst::ICMP_ULT)
        return false;
    if (!index->getType()->isIntegerTy(64))
        return false;
    auto *load = llvm::dyn_cast<llvm::LoadInst>(check.length);
    bool hoisted = load != nullptr && llvm::is_contained(plan.headerLoads, load);
    if (!hoisted && !plan.loop->isLoopInvariant(check.length))
        return false;
    return describeIndex(index, *plan.loop, evolution, check);
}

// The bounds checks of the loop, proved or not.
unsigned countBoundsChecks(const llvm::Loop &loop) {
    unsigned count = 0;
    for (llvm::BasicBlock *block : loop.blocks())
        for (llvm::BasicBlock *next : llvm::successors(block))
            count += !loop.contains(next) && isBoundsPanic(*next);
    return count;
}

} // namespace

bool planArrayLoop(llvm::Loop &loop, llvm::ScalarEvolution &evolution, llvm::DominatorTree &tree,
                   ArrayLoopPlan &plan) {
    if (compilerMutation() == 724) // mutation 724: no loop is versioned
        return false;
    llvm::BasicBlock *latch = loop.getLoopLatch();
    if (!loop.isLoopSimplifyForm() || !loop.isLCSSAForm(tree) || latch == nullptr ||
        !loop.isLoopExiting(latch) || !loop.isSafeToClone() || !keepsHeaders(loop))
        return false;
    plan.loop = &loop;
    if (!describeIterations(plan, evolution))
        return false;
    for (llvm::BasicBlock *block : loop.blocks())
        for (llvm::Instruction &instruction : *block)
            if (auto *load = llvm::dyn_cast<llvm::LoadInst>(&instruction))
                if (isHeaderLoad(*load, loop, tree))
                    plan.headerLoads.push_back(load);
    for (llvm::BasicBlock *block : loop.blocks()) {
        BoundsCheck check;
        if (describeCheck(*block, plan, evolution, check))
            plan.checks.push_back(check);
    }
    // a check that stays keeps the loop from being vectorized: a second copy of such a loop (a
    // merge) costs compile time and gains nothing that could be measured
    return !plan.checks.empty() && plan.checks.size() == countBoundsChecks(loop);
}

} // namespace saqut::backend
