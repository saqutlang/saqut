// ReachabilityAnalysis: see ReachabilityAnalysis.h.
#include "compiler/emit/ReachabilityAnalysis.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

// The functions the program can run: every function and method of the user's files, every
// initializer of a global or field, and what they call, transitively. The standard library is large
// and every program loads it; only what is reachable is compiled (a std function nobody calls would
// only cost compile time).
std::unordered_set<const void *> ReachabilityAnalysis::reachableFunctions() const {
    std::unordered_set<const void *> reached;
    std::vector<const void *> work;
    for (auto &info : program_.functions)
        if (!info->module->isStandard) {
            reached.insert(info.get());
            work.push_back(info.get());
        }
    for (const ModuleValueInfo *global : program_.globals)
        work.push_back(global);
    // The methods of a class are all compiled, a std class's too (`Random`): what they call has to
    // be declared even when the program never calls the method.
    for (auto &method : program_.methods)
        if (!method->module->isStandard ||
            compilerMutation() != 962) // mutation 962: a std class's methods call nothing
            work.push_back(method.get());
    for (auto &info : program_.structs) // the field defaults of a class
        if (info->classInfo != nullptr)
            work.push_back(info.get());
    while (!work.empty()) {
        const void *owner = work.back();
        work.pop_back();
        auto node = program_.useGraph.find(owner);
        if (node == program_.useGraph.end())
            continue;
        for (const auto &call : node->second.calls) {
            if (reached.insert(call.target).second)
                work.push_back(call.target);
            // `__element_text` picks a text function by the concrete type: all of them are
            // reachable
            if (isFunction(call.target) &&
                static_cast<const FunctionInfo *>(call.target)->intrinsic == Intrinsic::ElementText)
                for (auto &info : program_.functions)
                    if (info->module->isStandard &&
                        (info->name == "toString" || info->name == "quoteText" ||
                         info->name == "arrayToString") &&
                        reached.insert(info.get()).second)
                        work.push_back(info.get());
        }
    }
    return reached;
}

// True when a use-graph target is a FunctionInfo (it can also be a method of a class).
bool ReachabilityAnalysis::isFunction(const void *target) const {
    if (functionSet_.empty()) {
        for (auto &info : program_.functions)
            functionSet_.insert(info.get());
        for (auto &primitive : program_.primitives) // the hidden primitives and intrinsics
            functionSet_.insert(primitive.get());
    }
    return functionSet_.count(target) != 0;
}

} // namespace saqut::compiler::emit
