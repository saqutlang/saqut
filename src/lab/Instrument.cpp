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

#include <algorithm>
#include <filesystem>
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

// Adds one to element `number` of the thread's array in `slotOffset`, before `before`.
void count(llvm::Instruction *before, size_t slotOffset, unsigned number) {
    llvm::IRBuilder<> builder(before);
    if (llvm::DISubprogram *program = before->getFunction()->getSubprogram())
        builder.SetCurrentDebugLocation(llvm::DILocation::get(before->getContext(), 0, 0, program));
    llvm::Type *word = builder.getInt64Ty();
    // without side effects: one green thread keeps one record for its whole life
    auto *read =
        llvm::InlineAsm::get(llvm::FunctionType::get(word, false), "movq %rsp, $0", "=r", false);
    llvm::Value *stack = builder.CreateCall(read);
    llvm::Value *record = builder.CreateAnd(stack, ~uint64_t(rt::config::kStackAlignBytes - 1));
    llvm::Value *slot = builder.CreateIntToPtr(
        builder.CreateAdd(record, builder.getInt64(slotOffset)), builder.getPtrTy());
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
        llvm::Type *nothing = builder_.getVoidTy(), *word = builder_.getInt32Ty();
        enter_ = module.getOrInsertFunction(
            "saqut_lab_enter",
            llvm::FunctionType::get(nothing, {word, builder_.getPtrTy()}, false));
        leave_ = module.getOrInsertFunction("saqut_lab_leave",
                                            llvm::FunctionType::get(nothing, {word}, false));
        called_ = module.getOrInsertFunction(
            "saqut_lab_called", llvm::FunctionType::get(nothing, {builder_.getPtrTy()}, false));
    }

    // `site`: "file:line\tfunction" of a runtime operation; empty: none.
    void enter(llvm::Instruction *before, unsigned number, const std::string &site = {}) {
        call(enter_, before, {builder_.getInt32(number), text(before, site)});
    }
    // Before a call of the program's code into a function of the library.
    void called(llvm::Instruction *before, const std::string &site) {
        call(called_, before, {text(before, site)});
    }
    void leave(llvm::Instruction *before, unsigned number) {
        builder_.SetInsertPoint(before);
        call(leave_, before, {builder_.getInt32(number)});
    }

  private:
    llvm::Value *text(llvm::Instruction *before, const std::string &site) {
        builder_.SetInsertPoint(before);
        if (site.empty())
            return llvm::ConstantPointerNull::get(builder_.getPtrTy());
        llvm::Value *&known = sites_[site];
        if (!known)
            known = builder_.CreateGlobalString(site, "saqut.lab.site", 0, &module_);
        return known;
    }

    void call(llvm::FunctionCallee hook, llvm::Instruction *before,
              llvm::ArrayRef<llvm::Value *> arguments) {
        builder_.SetInsertPoint(before);
        llvm::DILocation *place = nullptr;
        if (llvm::DISubprogram *program = before->getFunction()->getSubprogram())
            place = llvm::DILocation::get(module_.getContext(), 0, 0, program);
        builder_.SetCurrentDebugLocation(place);
        builder_.CreateCall(hook, arguments);
    }

    llvm::Module &module_;
    llvm::IRBuilder<> builder_;
    llvm::FunctionCallee enter_, leave_, called_;
    std::map<std::string, llvm::Value *> sites_;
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

// "openssl:101": how the report names a line of the standard library.
std::string libraryLine(const llvm::DILocation &at) {
    return std::filesystem::path(at.getFilename().str()).stem().string() + ":" +
           std::to_string(at.getLine());
}

// "file:line\tfunction" of the innermost line of the program's own code that leads to `call`: what
// the user wrote, also when the call is inside an inlined function of the standard library. Both
// are empty when the program has no such line. With `through`, "\tlibrary:line" is added when the
// call itself is in the standard library.
std::string siteOf(const llvm::CallInst &call, const Plan &plan, bool through) {
    std::string site, via;
    for (const llvm::DILocation *at = call.getDebugLoc().get(); at; at = at->getInlinedAt()) {
        std::filesystem::path file = at->getFilename().str();
        if (file.is_relative() && !at->getDirectory().empty())
            file = std::filesystem::path(at->getDirectory().str()) / file;
        std::string full = std::filesystem::absolute(file).lexically_normal().string();
        bool own =
            std::find(plan.ownFiles.begin(), plan.ownFiles.end(), full) != plan.ownFiles.end();
        // mutation 1167: a C call inside the library does not say which way it went
        if (!own && through && via.empty() && at->getLine() && compilerMutation() != 1167)
            via = "\t" + libraryLine(*at);
        if (!own || !at->getLine())
            continue;
        llvm::DISubprogram *function = at->getScope()->getSubprogram();
        std::string name = function ? function->getName().str() : std::string();
        if (name.find(".lambda.") != std::string::npos)
            name = "lambda";
        if (name.find(".defer.") != std::string::npos)
            name = "defer";
        site = file.filename().string() + ":" + std::to_string(at->getLine()) + "\t" + name;
        // mutation 1150: the outermost line of the program instead of the innermost
        if (compilerMutation() != 1150)
            break;
    }
    if (via.empty())
        return site;
    return (site.empty() ? std::string("\t") : site) + via;
}

// A library function that is not inlined has no line of the program inside it: the line that
// called it is told just before the call.
void markLibraryCalls(llvm::Module &module, Timers &timers, const Plan &plan) {
    std::vector<std::pair<llvm::CallInst *, std::string>> calls;
    for (llvm::Function &function : module)
        for (llvm::Instruction &instruction : llvm::instructions(function)) {
            auto *call = llvm::dyn_cast<llvm::CallInst>(&instruction);
            llvm::Function *callee = call ? call->getCalledFunction() : nullptr;
            int number = numberOf(callee);
            if (number < 0 || callee->isDeclaration() || plan.functions[number].user ||
                call->isMustTailCall())
                continue;
            // mutation 1186: the line of the call into the library is not kept
            if (std::string site = siteOf(*call, plan, false);
                !site.empty() && compilerMutation() != 1186)
                calls.push_back({call, site});
        }
    for (auto &[call, site] : calls)
        timers.called(call, site);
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
            bool foreign = call->getCalledFunction()->getName().starts_with("rt_foreign_call");
            if (foreign)
                number = externNumber(*call, plan).value_or(number);
            timers.enter(call, number, siteOf(*call, plan, foreign));
            call->setTailCallKind(llvm::CallInst::TCK_None);
            timers.leave(call->getNextNode(), number);
        }
    }
}

// "function  file:line": the innermost function of the program or the library that `at` is in.
// As in the rest of the report: the file of the program, the module of the standard library.
std::string fileName(const std::string &path, const Plan &plan) {
    std::filesystem::path file = path;
    for (const std::string &own : plan.ownFiles)
        if (std::filesystem::path(own).filename() == file.filename())
            return file.filename().string();
    return file.stem().string();
}

std::string rcOwner(const llvm::Instruction &at, const Plan &plan) {
    if (const llvm::DILocation *place = at.getDebugLoc().get())
        if (const llvm::DISubprogram *function = place->getScope()->getSubprogram()) {
            std::string name = function->getName().str();
            if (!function->getLine()) // the code that takes a dead object apart
                return "(freeing dead values)";
            if (name.find(".lambda.") != std::string::npos)
                name = "lambda";
            if (name.find(".defer.") != std::string::npos)
                name = "defer";
            return name + "  " + fileName(function->getFilename().str(), plan) + ":" +
                   std::to_string(function->getLine());
        }
    int number = numberOf(at.getFunction());
    if (number < 0)
        return "(code the compiler made)";
    const Function &known = plan.functions[number];
    return known.name + "  " + known.file + ":" + std::to_string(known.line);
}

// Every counting of a reference the optimizer has left says so in its note; each gets a counter.
// The names of the counters become the constant `saqut_lab_rc_keys`, one line for each.
void countReferences(llvm::Module &module, const Plan &plan) {
    std::map<std::string, unsigned> keys;
    std::string table;
    std::vector<std::pair<llvm::Instruction *, unsigned>> found;
    unsigned kind = module.getContext().getMDKindID("saqut.note");
    for (llvm::Function &function : module) {
        if (function.isDeclaration() || function.getName() == "main")
            continue;
        for (llvm::Instruction &instruction : llvm::instructions(function)) {
            llvm::MDNode *note = instruction.getMetadata(kind);
            if (!note)
                continue;
            llvm::StringRef text = llvm::cast<llvm::MDString>(note->getOperand(0))->getString();
            char sign = text.front();
            // mutation 1158: a retain is told as a release
            if (compilerMutation() == 1158)
                sign = '-';
            std::string type = text.drop_front().str();
            std::string key = rcOwner(instruction, plan) + "\t" + type + "\t" + sign;
            auto [entry, added] = keys.try_emplace(key, keys.size());
            if (added)
                table += key + "\n";
            found.push_back({&instruction, entry->second});
        }
        forgetMemoryPromises(function);
    }
    for (auto [instruction, number] : found)
        count(instruction, kEventsSlot, number);
    auto *bytes = llvm::ConstantDataArray::getString(module.getContext(), table);
    new llvm::GlobalVariable(module, bytes->getType(), true, llvm::GlobalValue::ExternalLinkage,
                             bytes, "saqut_lab_rc_keys");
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
        count(bodyStart(*function), kCountsSlot, number);
    }
    for (llvm::Function &function : module)
        // mutation 1131: a thread's own function may be inlined into generated code
        if (numberOf(&function) >= 0 && startsFromGeneratedCode(function) &&
            compilerMutation() != 1131) {
            keepCall(function);
        }
}

void addTimers(llvm::Module &module, const Plan &plan) {
    countReferences(module, plan);
    Timers timers(module);
    markLibraryCalls(module, timers, plan); // before the hooks of the callees are in the way
    timeFunctions(module, timers);
    // mutation 1138: the runtime operations are not timed
    if (compilerMutation() != 1138)
        timeOperations(module, timers, plan);
}

} // namespace saqut::lab
