// The counters and time stamps of a measured program (lab/Instrument.h).
#include "lab/Instrument.h"

#include "lab/Layout.h"
#include "lab/Plan.h"
#include "support/CompilerMutation.h"

#include <llvm/ADT/SCCIterator.h>
#include <llvm/Analysis/CallGraph.h>
#include <llvm/Analysis/LoopInfo.h>
#include <llvm/IR/DebugInfoMetadata.h>
#include <llvm/IR/Dominators.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/InlineAsm.h>
#include <llvm/IR/InstIterator.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/Module.h>

#include <map>
#include <optional>
#include <vector>

namespace saqut::lab {

namespace {

constexpr const char *kNumber = "saqut-lab-id";
// A loopless user function up to this many instructions (before optimization) may still be inlined.
constexpr size_t kLargestInlined = 80;

int numberOf(const llvm::Function *function) {
    if (!function || !function->hasFnAttribute(kNumber))
        return -1;
    int number = -1;
    function->getFnAttribute(kNumber).getValueAsString().getAsInteger(10, number);
    return number;
}

// A function that now writes memory must not stay marked as one that does not: its calls could be
// merged or removed with the counter or the time stamps in them.
void forgetMemoryPromises(llvm::Function &function) {
    function.removeFnAttr(llvm::Attribute::Memory);
    function.removeFnAttr(llvm::Attribute::Speculatable);
    for (llvm::User *user : function.users())
        if (auto *call = llvm::dyn_cast<llvm::CallBase>(user))
            call->removeFnAttr(llvm::Attribute::Memory);
}

llvm::Instruction *bodyStart(llvm::Function &function) {
    return &*function.getEntryBlock().getFirstNonPHIOrDbgOrAlloca();
}

void addCounter(llvm::Function &function, unsigned number) {
    llvm::IRBuilder<> builder(bodyStart(function));
    llvm::Type *word = builder.getInt64Ty();
    // without side effects: one green thread keeps one record for its whole life
    auto *read =
        llvm::InlineAsm::get(llvm::FunctionType::get(word, false), "movq %rsp, $0", "=r", false);
    llvm::Value *stack = builder.CreateCall(read);
    llvm::Value *record = builder.CreateAnd(stack, ~uint64_t(rt::config::kStackAlignBytes - 1));
    llvm::Value *slot = builder.CreateIntToPtr(
        builder.CreateAdd(record, builder.getInt64(kCountsSlot)), builder.getPtrTy());
    llvm::Value *counts = builder.CreateLoad(builder.getPtrTy(), slot);
    llvm::Value *count = builder.CreateConstInBoundsGEP1_64(word, counts, number);
    llvm::Value *old = builder.CreateLoad(word, count);
    builder.CreateStore(builder.CreateAdd(old, builder.getInt64(1)), count);
}

// Called by code the compiler made (the body of a spawned thread, a callback, the start of the
// program): kept a call, or a thread's own function would have no entry in its tree.
bool startsFromGeneratedCode(const llvm::Function &function) {
    for (const llvm::User *user : function.users())
        if (const auto *call = llvm::dyn_cast<llvm::CallBase>(user))
            if (call->getCalledFunction() == &function && numberOf(call->getFunction()) < 0)
                return true;
    return false;
}

// A user function worth an entry of its own even with one caller: it has a loop or is not tiny.
// What takes a function stays as it is: its callback is inlined only with it (K-83).
bool keptAsFunction(llvm::Function &function, const Function &info) {
    if (!info.user || info.name == "lambda")
        return false;
    for (const llvm::Argument &argument : function.args()) {
        auto *pair = llvm::dyn_cast<llvm::StructType>(argument.getType());
        if (pair && pair->getNumElements() == 2 && pair->getElementType(0)->isPointerTy() &&
            pair->getElementType(1)->isPointerTy())
            return false;
    }
    llvm::DominatorTree dominators(function);
    llvm::LoopInfo loops(dominators);
    if (!loops.empty())
        return true;
    size_t size = 0;
    for (const llvm::Instruction &instruction : llvm::instructions(function))
        size += !llvm::isa<llvm::AllocaInst>(instruction);
    return size > kLargestInlined;
}

void keepCall(llvm::Function &function) {
    function.removeFnAttr(llvm::Attribute::AlwaysInline);
    function.removeFnAttr(llvm::Attribute::InlineHint);
    function.addFnAttr(llvm::Attribute::NoInline);
}

// The functions of one recursion cycle share a group.
std::map<const llvm::Function *, unsigned> recursionGroups(llvm::Module &module) {
    std::map<const llvm::Function *, unsigned> groups;
    llvm::CallGraph graph(module);
    unsigned next = 0;
    for (auto it = llvm::scc_begin(&graph); !it.isAtEnd(); ++it) {
        if (!it.hasCycle())
            continue;
        ++next;
        for (llvm::CallGraphNode *node : *it)
            if (node->getFunction())
                groups[node->getFunction()] = next;
    }
    return groups;
}

class Timers {
  public:
    explicit Timers(llvm::Module &module) : module_(module), builder_(module.getContext()) {
        auto *type = llvm::FunctionType::get(builder_.getVoidTy(), {builder_.getInt32Ty()}, false);
        enter_ = module.getOrInsertFunction("saqut_lab_enter", type);
        leave_ = module.getOrInsertFunction("saqut_lab_leave", type);
    }

    void enter(llvm::Instruction *before, unsigned number) { call(enter_, before, number); }
    void leave(llvm::Instruction *before, unsigned number) { call(leave_, before, number); }

  private:
    void call(llvm::FunctionCallee hook, llvm::Instruction *before, unsigned number) {
        builder_.SetInsertPoint(before);
        llvm::DILocation *place = nullptr;
        if (llvm::DISubprogram *program = before->getFunction()->getSubprogram())
            place = llvm::DILocation::get(module_.getContext(), 0, 0, program);
        builder_.SetCurrentDebugLocation(place);
        builder_.CreateCall(hook, {builder_.getInt32(number)});
    }

    llvm::Module &module_;
    llvm::IRBuilder<> builder_;
    llvm::FunctionCallee enter_, leave_;
};

// Where the function is left: before the return, or before a tail call that must stay one. Within
// a recursion a lost tail call would make the stack grow where it does not under `run`.
llvm::Instruction *leavingPoint(llvm::ReturnInst &ret,
                                const std::map<const llvm::Function *, unsigned> &groups) {
    llvm::Instruction *previous = ret.getPrevNode();
    while (previous && llvm::isa<llvm::BitCastInst>(previous))
        previous = previous->getPrevNode();
    auto *call = llvm::dyn_cast_or_null<llvm::CallInst>(previous);
    if (!call)
        return &ret;
    if (call->isMustTailCall())
        return call;
    llvm::Function *callee = call->getCalledFunction();
    if (!call->isTailCall() || numberOf(callee) < 0)
        return &ret;
    auto own = groups.find(ret.getFunction()), other = groups.find(callee);
    bool recursion = own != groups.end() && other != groups.end() && own->second == other->second;
    return recursion ? static_cast<llvm::Instruction *>(call) : &ret;
}

void timeFunctions(llvm::Module &module, Timers &timers) {
    auto groups = recursionGroups(module);
    for (llvm::Function &function : module) {
        int number = numberOf(&function);
        if (number < 0 || function.isDeclaration())
            continue;
        forgetMemoryPromises(function);
        std::vector<llvm::Instruction *> exits;
        for (llvm::BasicBlock &block : function)
            if (auto *ret = llvm::dyn_cast<llvm::ReturnInst>(block.getTerminator()))
                exits.push_back(leavingPoint(*ret, groups));
        timers.enter(bodyStart(function), number);
        for (llvm::Instruction *exit : exits)
            timers.leave(exit, number);
    }
}

// The bytes of a string constant of the program.
std::string constantText(const llvm::Value *value) {
    auto *global = llvm::dyn_cast<llvm::GlobalVariable>(value->stripPointerCasts());
    if (!global || !global->hasInitializer())
        return {};
    auto *fields = llvm::dyn_cast<llvm::ConstantStruct>(global->getInitializer());
    if (!fields)
        return {};
    for (const llvm::Use &field : fields->operands())
        if (auto *bytes = llvm::dyn_cast<llvm::ConstantDataArray>(field))
            if (bytes->isString())
                return bytes->getAsString().split('\0').first.str();
    return {};
}

// The number of the C function `call` calls: what `rt_foreign_site` named last before it.
std::optional<unsigned> externNumber(llvm::CallInst &call, const Plan &plan) {
    llvm::BasicBlock *block = call.getParent();
    llvm::Instruction *at = call.getPrevNode();
    for (int blocks = 0; block && blocks < 16; ++blocks) {
        for (; at; at = at->getPrevNode()) {
            auto *site = llvm::dyn_cast<llvm::CallInst>(at);
            llvm::Function *callee = site ? site->getCalledFunction() : nullptr;
            if (!callee || callee->getName() != "rt_foreign_site")
                continue;
            std::string name = constantText(site->getArgOperand(3));
            for (size_t i = 0; i < plan.externs.size(); ++i)
                if (plan.externs[i] == name)
                    return plan.functions.size() + plan.operations.size() + i;
            return std::nullopt;
        }
        block = block->getSinglePredecessor();
        at = block ? block->getTerminator() : nullptr;
    }
    return std::nullopt;
}

void timeOperations(llvm::Module &module, Timers &timers, const Plan &plan) {
    std::map<const llvm::Function *, unsigned> operations;
    for (size_t i = 0; i < plan.operations.size(); ++i)
        if (llvm::Function *function = module.getFunction(plan.operations[i]))
            operations[function] = plan.functions.size() + i;
    for (llvm::Function &function : module) {
        // the C `main` runs before there is a green thread
        if (function.isDeclaration() || function.getName() == "main")
            continue;
        std::vector<std::pair<llvm::CallInst *, unsigned>> calls;
        for (llvm::Instruction &instruction : llvm::instructions(function))
            if (auto *call = llvm::dyn_cast<llvm::CallInst>(&instruction))
                if (auto at = operations.find(call->getCalledFunction()); at != operations.end())
                    if (!call->isMustTailCall() && !call->doesNotReturn())
                        calls.push_back({call, at->second});
        for (auto [call, number] : calls) {
            if (call->getCalledFunction()->getName().starts_with("rt_foreign_call"))
                number = externNumber(*call, plan).value_or(number);
            timers.enter(call, number);
            call->setTailCallKind(llvm::CallInst::TCK_None);
            timers.leave(call->getNextNode(), number);
        }
    }
}

} // namespace

void addCounters(llvm::Module &module, const Plan &plan) {
    for (const auto &[symbol, number] : plan.symbols) {
        llvm::Function *function = module.getFunction(symbol);
        if (!function || function->isDeclaration())
            continue;
        function->addFnAttr(kNumber, std::to_string(number));
        forgetMemoryPromises(*function);
        // mutation 1141: a function with a loop may vanish into its caller
        if (keptAsFunction(*function, plan.functions[number]) && compilerMutation() != 1141)
            keepCall(*function);
        addCounter(*function, number);
    }
    for (llvm::Function &function : module)
        // mutation 1131: a thread's own function may be inlined into generated code
        if (numberOf(&function) >= 0 && startsFromGeneratedCode(function) &&
            compilerMutation() != 1131) {
            keepCall(function);
        }
}

void addTimers(llvm::Module &module, const Plan &plan) {
    Timers timers(module);
    timeFunctions(module, timers);
    // mutation 1138: the runtime operations are not timed
    if (compilerMutation() != 1138)
        timeOperations(module, timers, plan);
}

} // namespace saqut::lab
