// Initialization order of the globals and the use-before-initialization analysis (DECISIONS.md
// L-11.3-11.5). Modules run in import dependency order (a circular import is cut where the walk
// meets a file it is already inside), each file in source order; every global runs before `main`.
// A global's initializer must not read, or write, a global that is not initialized yet. That also
// counts when it happens inside a function the initializer calls, however deep. The check is
// conservative: a call that may reach several bodies (a virtual method) counts them all.
#include "compiler/InitializationOrder.h"

#include "compiler/CompilerMutation.h"

#include <deque>
#include <unordered_set>

namespace saqut::compiler {

namespace {

using frontend::DiagnosticCode;
using frontend::NodeKind;

void visitModule(ModuleScope &module, std::unordered_set<const ModuleScope *> &seen,
                 std::vector<ModuleScope *> &order) {
    if (!seen.insert(&module).second)
        return;
    for (const frontend::SyntaxNode *item : module.unit->children) {
        if (item->kind != NodeKind::Import)
            continue;
        auto target = module.importTargets.find(item);
        if (target != module.importTargets.end())
            visitModule(*target->second, seen, order);
    }
    order.push_back(&module);
}

void assignInitializationOrder(TypedProgram &program) {
    std::unordered_set<const ModuleScope *> seen;
    std::vector<ModuleScope *> modules;
    visitModule(*program.modules[0], seen, modules);
    for (auto &module : program.modules) // a file nobody imports (the loader only loads imports)
        visitModule(*module, seen, modules);
    if (compilerMutation() == 107) // mutation 107: modules run in reverse dependency order
        modules.assign(modules.rbegin(), modules.rend());
    program.globals.clear();
    for (ModuleScope *module : modules) {
        std::vector<ModuleValueInfo *> own;
        for (auto &value : program.values)
            if (value->module == module && !value->inlined && value->value != nullptr &&
                value->type != Ty::Error)
                own.push_back(value.get());
        if (compilerMutation() == 106) // mutation 106: a file's globals run in reverse order
            own.assign(own.rbegin(), own.rend());
        for (ModuleValueInfo *value : own)
            program.globals.push_back(value);
    }
    for (size_t i = 0; i < program.globals.size(); ++i)
        program.globals[i]->initIndex = i;
}

struct Step {
    const void *key = nullptr;
    std::vector<std::string> path; // names from the global down to this body
};

std::string chainText(const std::vector<std::string> &path) {
    std::string text;
    for (size_t i = 0; i < path.size(); ++i)
        text += (i == 0 ? "" : " -> ") + path[i];
    return text;
}

// Walks everything `start` runs and reports each global it reaches that is not initialized yet.
// `limit`: the first index that is not initialized when `start` runs.
void checkBody(const TypedProgram &program, frontend::DiagnosticSink &sink, const void *start,
               const std::string &startName, const frontend::SyntaxNode &startNode, size_t limit,
               const ModuleScope *startModule) {
    std::unordered_set<const void *> visited{start};
    std::unordered_set<const ModuleValueInfo *> reported;
    std::deque<Step> queue;
    queue.push_back({start, {startName}});
    while (!queue.empty()) {
        Step step = queue.front();
        queue.pop_front();
        auto node = program.useGraph.find(step.key);
        if (node == program.useGraph.end())
            continue;
        bool recursive = false;
        for (const UseNode::Call &call : node->second.calls)
            recursive = recursive || call.target == step.key;
        // mutation 102: what a recursive function reads is not looked at
        if (recursive && compilerMutation() == 102)
            continue;
        for (const UseNode::Read &read : node->second.reads) {
            const ModuleValueInfo &value = *read.value;
            if (value.inlined || value.value == nullptr || value.type == Ty::Error)
                continue;
            bool late =
                compilerMutation() == 97 ? value.initIndex > limit : value.initIndex >= limit;
            if (compilerMutation() == 99 && value.module != startModule)
                late = false; // mutation 99: only globals of the same file are checked
            if (!late || !reported.insert(&value).second)
                continue;
            std::vector<std::string> path = step.path;
            path.push_back(value.name);
            bool direct = step.path.size() == 1;
            sink.error(DiagnosticCode::GlobalUsedBeforeInit, (direct ? *read.node : startNode).span,
                       "`" + startName + "` " + (read.isWrite ? "writes" : "reads") + " `" +
                           value.name + "` before it is initialized (" + chainText(path) + ")",
                       "a global is initialized in import order, then in source order; "
                       "move `" +
                           value.name + "` before `" + startName +
                           "` or read it inside a function that `main` calls");
        }
        if (compilerMutation() == 96) // mutation 96: only the initializer's own reads count
            continue;
        for (const UseNode::Call &call : node->second.calls) {
            if (!visited.insert(call.target).second)
                continue;
            Step next{call.target, step.path};
            next.path.push_back(call.name);
            queue.push_back(std::move(next));
        }
    }
}

} // namespace

void analyzeInitialization(TypedProgram &program, frontend::DiagnosticSink &sink) {
    assignInitializationOrder(program);
    for (ModuleValueInfo *global : program.globals)
        checkBody(program, sink, global, global->name, *global->node, global->initIndex,
                  global->module);
    // mutation 103: `main` is analysed as if it ran first (everything it reads is "too early")
    if (compilerMutation() == 103 && program.main != nullptr && program.main->node != nullptr)
        checkBody(program, sink, program.main, program.main->name, *program.main->node, 0,
                  program.main->module);
}

} // namespace saqut::compiler
