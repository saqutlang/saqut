// The pass instrumentation behind `build --trace` (backend/PassTimes.h).
#include "backend/PassTimes.h"

#include "support/CompilerMutation.h"

#include <llvm/Analysis/LazyCallGraph.h>
#include <llvm/Analysis/LoopInfo.h>
#include <llvm/IR/Function.h>
#include <llvm/IR/PassInstrumentation.h>

namespace saqut::backend {

namespace {

// The functions a pass is about to work on. The names are taken now: the pass may delete them.
std::vector<std::string> functionsOf(llvm::Any unit) {
    std::vector<std::string> names;
    if (const auto *function = llvm::any_cast<const llvm::Function *>(&unit)) {
        names.push_back((*function)->getName().str());
    } else if (const auto *loop = llvm::any_cast<const llvm::Loop *>(&unit)) {
        names.push_back((*loop)->getHeader()->getParent()->getName().str());
    } else if (const auto *group = llvm::any_cast<const llvm::LazyCallGraph::SCC *>(&unit)) {
        for (const llvm::LazyCallGraph::Node &node : **group)
            names.push_back(node.getFunction().getName().str());
    }
    return names;
}

// Pass managers and adaptors only run other passes.
bool isPlumbing(const std::string &pass) {
    return pass.find("PassManager") != std::string::npos ||
           pass.find("Adaptor") != std::string::npos || pass.find("Wrapper") != std::string::npos;
}

} // namespace

void PassTimes::watch(llvm::PassInstrumentationCallbacks &callbacks) {
    auto name = [&callbacks](llvm::StringRef type) {
        llvm::StringRef known = callbacks.getPassNameForClassName(type);
        return (known.empty() ? type : known).str();
    };
    callbacks.registerBeforeNonSkippedPassCallback([this](llvm::StringRef, llvm::Any unit) {
        running_.push_back({std::chrono::steady_clock::now(), functionsOf(unit)});
    });
    callbacks.registerAfterPassCallback(
        [this, name](llvm::StringRef type, llvm::Any, const llvm::PreservedAnalyses &) {
            finish(name(type));
        });
    callbacks.registerAfterPassInvalidatedCallback(
        [this, name](llvm::StringRef type, const llvm::PreservedAnalyses &) {
            finish(name(type));
        });
}

void PassTimes::finish(const std::string &pass) {
    if (running_.empty())
        return;
    Running done = std::move(running_.back());
    running_.pop_back();
    double whole =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - done.begin)
            .count();
    if (!running_.empty())
        running_.back().inside += whole;
    // mutation 930: a pass also counts the passes it runs
    double own = compilerMutation() == 930 ? whole : whole - done.inside;
    if (!isPlumbing(pass))
        passes_[pass] += own;
    for (const std::string &function : done.functions)
        functions_[function] += own / static_cast<double>(done.functions.size());
}

} // namespace saqut::backend
