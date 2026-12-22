// The inliner of the default pipeline visits a caller once. A callback that is called through a
// parameter turns into a direct call only when the function taking it has been inlined and the
// caller simplified, which is after that visit; whether LLVM then visits again is a heuristic
// (devirtualization counting). So the two steps are done here, before the pipeline, and the calls
// are marked `alwaysinline` (DECISIONS.md K-83: a std member taking a lambda costs no call).
// A recursive function is never forced. See backend/CallbackInlining.h.
#include "backend/CallbackInlining.h"
#include "support/CompilerMutation.h"

#include <llvm/ADT/SmallPtrSet.h>
#include <llvm/Analysis/ValueTracking.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Module.h>
#include <llvm/Transforms/IPO/AlwaysInliner.h>
#include <llvm/Transforms/Scalar/EarlyCSE.h>
#include <llvm/Transforms/Scalar/SROA.h>

#include <vector>

namespace saqut::backend {
namespace {

constexpr const char *kCallbackTag = "saqut.callback";
constexpr const char *kCallerAttribute = "saqut-callback-caller";
// Each round opens one more level of callbacks wrapped in callbacks; deeper ones are left to LLVM.
constexpr int kMaximumRounds = 8;

// The function of a {function, environment} pair built in the caller, null when it is not known.
llvm::Function *knownCallback(llvm::Value *value) {
    auto *pair = llvm::dyn_cast<llvm::StructType>(value->getType());
    if (pair == nullptr || pair->getNumElements() != 2 || !pair->getElementType(0)->isPointerTy() ||
        !pair->getElementType(1)->isPointerTy())
        return nullptr;
    llvm::Value *first = llvm::FindInsertedValue(value, {0});
    return llvm::dyn_cast_or_null<llvm::Function>(first);
}

bool passesKnownCallback(const llvm::CallBase &call) {
    for (const llvm::Use &argument : call.args())
        if (knownCallback(argument.get()) != nullptr)
            return true;
    return false;
}

// True when `start` can reach itself through calls or through functions it takes the address of.
bool isRecursive(const llvm::Function &start) {
    llvm::SmallPtrSet<const llvm::Function *, 32> seen;
    std::vector<const llvm::Function *> work{&start};
    while (!work.empty()) {
        const llvm::Function *function = work.back();
        work.pop_back();
        for (const llvm::Instruction &instruction : llvm::instructions(*function))
            for (const llvm::Value *operand : instruction.operands()) {
                auto *target = llvm::dyn_cast<llvm::Function>(operand);
                if (target == nullptr)
                    continue;
                if (target == &start)
                    return true;
                if (seen.insert(target).second)
                    work.push_back(target);
            }
    }
    return false;
}

// `extractvalue pair, 0` called with `extractvalue pair, 1` as the first argument.
bool isCallThroughPair(const llvm::CallBase &call) {
    if (!call.isIndirectCall() || call.arg_empty())
        return false;
    auto *function = llvm::dyn_cast<llvm::ExtractValueInst>(call.getCalledOperand());
    auto *environment = llvm::dyn_cast<llvm::ExtractValueInst>(call.getArgOperand(0));
    return function != nullptr && environment != nullptr &&
           function->getAggregateOperand() == environment->getAggregateOperand();
}

// Tags the calls through a pair; the tag survives inlining and tells them apart once direct.
void tagCallbackCalls(llvm::Module &module) {
    llvm::MDNode *empty = llvm::MDNode::get(module.getContext(), {});
    for (llvm::Function &function : module)
        for (llvm::Instruction &instruction : llvm::instructions(function))
            if (auto *call = llvm::dyn_cast<llvm::CallBase>(&instruction))
                if (isCallThroughPair(*call))
                    call->setMetadata(kCallbackTag, empty);
}

bool forceInline(llvm::CallBase &call) {
    llvm::Function *callee = call.getCalledFunction();
    if (callee == nullptr || callee->isDeclaration() ||
        call.hasFnAttr(llvm::Attribute::AlwaysInline))
        return false;
    bool viaCallback = call.getMetadata(kCallbackTag) != nullptr &&
                       compilerMutation() != 246; // mutation 246: the callback itself is not forced
    bool givesCallback =
        passesKnownCallback(call) &&
        compilerMutation() != 247; // mutation 247: the taking function is not forced
    if (!viaCallback && !givesCallback)
        return false;
    if (compilerMutation() != 248 && isRecursive(*callee)) // mutation 248: recursion is forced too
        return false;
    call.addFnAttr(llvm::Attribute::AlwaysInline);
    return true;
}

bool markCalls(llvm::Module &module) {
    bool marked = false;
    for (llvm::Function &function : module)
        for (llvm::Instruction &instruction : llvm::instructions(function))
            if (auto *call = llvm::dyn_cast<llvm::CallBase>(&instruction))
                if (forceInline(*call)) {
                    function.addFnAttr(kCallerAttribute);
                    marked = true;
                }
    return marked;
}

// Makes a tagged call direct when the pair it reads is built in the same function. Only the callee
// is rewritten: a general clean-up this early changes what the loop passes of the pipeline see.
bool devirtualize(llvm::CallBase &call) {
    auto *read = llvm::dyn_cast<llvm::ExtractValueInst>(call.getCalledOperand());
    if (read == nullptr)
        return false;
    llvm::Value *stored = llvm::FindInsertedValue(read->getAggregateOperand(), read->getIndices());
    auto *callee = llvm::dyn_cast_or_null<llvm::Function>(stored);
    if (callee == nullptr || callee->getFunctionType() != call.getFunctionType())
        return false;
    call.setCalledFunction(callee);
    return true;
}

// Turns the calls through a pair into direct calls. A pair that went through memory (a lambda that
// captured it, now inlined) needs its environment split into values first.
void makeCallbackCallsDirect(llvm::Module &module, llvm::FunctionAnalysisManager &analyses) {
    for (llvm::Function &function : module) {
        std::vector<llvm::CallBase *> hidden;
        for (llvm::Instruction &instruction : llvm::instructions(function))
            if (auto *call = llvm::dyn_cast<llvm::CallBase>(&instruction))
                if (call->getMetadata(kCallbackTag) != nullptr && call->isIndirectCall() &&
                    !devirtualize(*call))
                    hidden.push_back(call);
        if (hidden.empty())
            continue;
        llvm::FunctionPassManager passes;
        passes.addPass(llvm::SROAPass(llvm::SROAOptions::ModifyCFG));
        passes.addPass(llvm::EarlyCSEPass(true));
        analyses.invalidate(function, passes.run(function, analyses));
        for (llvm::Instruction &instruction : llvm::instructions(function))
            if (auto *call = llvm::dyn_cast<llvm::CallBase>(&instruction))
                if (call->getMetadata(kCallbackTag) != nullptr && call->isIndirectCall())
                    devirtualize(*call);
    }
}

bool hasKnownCallback(llvm::Module &module) {
    for (llvm::Function &function : module)
        for (llvm::Instruction &instruction : llvm::instructions(function))
            if (auto *call = llvm::dyn_cast<llvm::CallBase>(&instruction))
                if (passesKnownCallback(*call))
                    return true;
    return false;
}

} // namespace

llvm::PreservedAnalyses CallbackInliningPass::run(llvm::Module &module,
                                                  llvm::ModuleAnalysisManager &analyses) {
    if (compilerMutation() == 245 || !hasKnownCallback(module)) // mutation 245: no early inlining
        return llvm::PreservedAnalyses::all();
    auto &functionAnalyses =
        analyses.getResult<llvm::FunctionAnalysisManagerModuleProxy>(module).getManager();
    tagCallbackCalls(module);
    markCalls(module);
    for (int round = 0; round < kMaximumRounds; ++round) {
        llvm::ModulePassManager inliner;
        inliner.addPass(llvm::AlwaysInlinerPass());
        inliner.run(module, analyses);
        makeCallbackCallsDirect(module, functionAnalyses);
        if (!markCalls(module) || compilerMutation() == 249) // mutation 249: one round
            break;
    }
    return llvm::PreservedAnalyses::none();
}

llvm::PreservedAnalyses
CallbackCallerSimplificationPass::run(llvm::Module &module, llvm::ModuleAnalysisManager &analyses) {
    auto &functionAnalyses =
        analyses.getResult<llvm::FunctionAnalysisManagerModuleProxy>(module).getManager();
    bool changed = false;
    for (llvm::Function &function : module) {
        if (function.isDeclaration() || !function.hasFnAttribute(kCallerAttribute) ||
            compilerMutation() == 250) // mutation 250: no second round
            continue;
        functionAnalyses.invalidate(function, simplification_.run(function, functionAnalyses));
        changed = true;
    }
    return changed ? llvm::PreservedAnalyses::none() : llvm::PreservedAnalyses::all();
}

} // namespace saqut::backend
