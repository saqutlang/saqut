// TypeChecker::checkReachedStandard: the standard library is checked as far as a program reaches it
// (every program loads `string`, `array`, `channel` and `sync` and uses little of them). The use
// graph says what a checked body calls; to that come the functions the emitter binds by name.
#include "compiler/TypeChecker.h"
#include "support/CompilerMutation.h"

#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace saqut::compiler {

void TypeChecker::checkReachedStandard() {
    if (!program_.lazyStandard)
        return;
    std::unordered_map<const void *, FunctionInfo *> waiting;
    for (auto &info : program_.functions)
        if (info->skipped)
            waiting[info.get()] = info.get();
    for (auto &method : program_.methods)
        if (method->skipped)
            waiting[method.get()] = method.get();

    std::vector<const void *> work;
    // conversions of `as`, `s.length` and `<` on strings (emit/*Emitter.cpp)
    for (const char *name : {"stringToCodePoints", "formatInteger", "quoteText", "arrayToString", "boolText",
                             "parseInteger", "letterCount", "compareStrings"})
        work.push_back(program_.standardFunctions.at(name));
    auto follow = [&](const void *owner) {
        auto node = program_.useGraph.find(owner);
        if (node != program_.useGraph.end())
            for (const auto &call : node->second.calls)
                work.push_back(call.target);
    };
    for (const auto &[owner, uses] : program_.useGraph)
        follow(owner);

    std::unordered_set<const void *> elementText;
    bool textsFollowed = compilerMutation() == 975; // mutation 975: `__element_text` finds nothing
    while (!work.empty()) {
        const void *target = work.back();
        work.pop_back();
        for (const auto &primitive : program_.primitives)
            if (primitive.get() == target && primitive->intrinsic == Intrinsic::ElementText)
                elementText.insert(target);
        // the emitter picks a text function by the concrete type: all of them may be it
        if (!textsFollowed && !elementText.empty()) {
            textsFollowed = true;
            for (auto &info : program_.functions)
                if (info->module->isStandard && info->name == "toString")
                    work.push_back(info.get());
        }
        auto found = waiting.find(target);
        if (found == waiting.end())
            continue;
        FunctionInfo &info = *found->second;
        waiting.erase(found);
        checkBody(info);
        follow(target);
    }
}

} // namespace saqut::compiler
