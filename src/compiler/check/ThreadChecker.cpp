// ThreadChecker: channels, `spawn` and what may cross a thread boundary. Sendable is deep:
// primitives, strings, enums, channel handles and structs/arrays/opts made of them. A class or a
// lambda is not. Spawned code may only use globals nobody can write.
#include "compiler/check/BodyChecker.h"
#include "support/CompilerMutation.h"
#include <algorithm>
#include <set>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

ThreadChecker::ThreadChecker(BodyChecker &check)
    : CheckerPart(check.context()), check_(check), types_(check.types), uses_(check.uses),
      standard_(check.standard) {}

// `channel<T>(capacity)`: the capacity is mandatory (K-120/23).
Ty ThreadChecker::checkChannelCreation(const SyntaxNode &node) {
    Ty type = types_.resolveType(*node.children[0]);
    if (node.children.size() != 2) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "`channel<T>(capacity)` takes exactly the capacity, found " +
                   std::to_string(node.children.size() - 1) + " argument(s)",
               "capacity 0 is a rendezvous");
        for (size_t i = 1; i < node.children.size(); ++i)
            check_.calls.argumentType(*node.children[i]);
        return Ty::Error;
    }
    Ty capacity = check_.expressions.checkValue(*node.children[1], Ty::Int);
    if (capacity != Ty::Error && capacity != Ty::Int)
        report(DiagnosticCode::TypeMismatch, *node.children[1],
               "the capacity of a channel is an int, found " + tyName(capacity));
    if (type == Ty::Error)
        return Ty::Error;
    program_.constructorCalls[&node] = program_.channelStruct;
    uses_.noteConstructorCall(*program_.channelStruct);
    return type;
}

bool ThreadChecker::checkSendArgument(const SyntaxNode &call, Ty channel) {
    const SyntaxNode &argument = *call.children[1];
    Ty expected = channel.parameters()[0];
    Ty actual = check_.calls.checkArgumentValue(argument, expected);
    std::unordered_set<const void *> visiting;
    if (argument.kind == NodeKind::CopyArgument &&
        !types_.notSendableReason(actual, visiting).empty())
        return false; // already reported as a `copy` error
    if (actual == Ty::Error || !types_.requireSendable(argument, actual, "send"))
        return false;
    if (!types_.accepts(expected, actual)) {
        report(DiagnosticCode::TypeMismatch, argument,
               "argument 1 of `send`: expected " + tyName(expected) + ", found " + tyName(actual),
               TypeResolver::resultHint(expected, actual, check_.canPropagate()));
        return false;
    }
    program_.sendCalls.insert(&call);
    return true;
}

void ThreadChecker::checkCallback(const SyntaxNode &call) {
    const SyntaxNode &callee = *call.children[0];
    Ty channel = program_.types.at(callee.children[0]);
    if (call.children[1]->kind != NodeKind::Lambda) {
        report(DiagnosticCode::InvalidOperandType, *call.children[1],
               "`onMessage` takes a lambda written in place",
               "write `ch.onMessage(void(v : T) { ... })`");
        return;
    }
    MethodInfo *receive = TypeResolver::findMethod(channel.structInfo(), "receive");
    FunctionInfo *lambda = program_.lambdaInfos.at(call.children[1]);
    lambda->isCallback = true;
    program_.callbacks[&call] = {receive->function, lambda};
    uses_.noteMethodCall(*receive);
}

// `move` / `copy` written where nothing crosses a thread boundary.
bool ThreadChecker::rejectTransferKeywords(const SyntaxNode &call) {
    bool found = false;
    for (size_t i = 1; i < call.children.size(); ++i) {
        NodeKind kind = call.children[i]->kind;
        if (kind != NodeKind::MoveArgument && kind != NodeKind::CopyArgument &&
            kind != NodeKind::ShareArgument)
            continue;
        if (kind == NodeKind::CopyArgument && body_.lockDepth > 0)
            continue;
        found = true;
        report(DiagnosticCode::MoveOutsideThreadBoundary, *call.children[i],
               std::string("`") +
                   (kind == NodeKind::MoveArgument    ? "move"
                    : kind == NodeKind::ShareArgument ? "share"
                                                      : "copy") +
                   "` is only valid in `send` and `spawn`");
    }
    return found;
}

// `spawn f(args)`: a `void` function of the program (K-120/9); the arguments follow the rule of
// `send`.
void ThreadChecker::checkSpawn(const SyntaxNode &node) {
    const SyntaxNode &call = *node.children[0];
    bool named = call.kind == NodeKind::Call && call.children[0]->kind == NodeKind::Name;
    bool qualified = call.kind == NodeKind::Call && call.children[0]->kind == NodeKind::Member &&
                     check_.members.classNamed(*call.children[0]->children[0]) != nullptr;
    if (!named && !qualified) {
        report(DiagnosticCode::InvalidSpawn, node,
               "`spawn` needs a call of a function: `spawn f(a, b)`");
        check_.expressions.checkExpression(call, Ty::Error);
        return;
    }
    body_.spawning = true;
    Ty result = check_.expressions.checkExpression(call, Ty::Error);
    body_.spawning = false;
    if (result == Ty::Error)
        return;
    auto target = program_.callTargets.find(&call);
    if (target != program_.callTargets.end() && target->second->external) {
        report(DiagnosticCode::InvalidSpawn, node,
               "`spawn` cannot call the C function `" + target->second->name + "` directly",
               "call it from a saQut function and spawn that function");
        return;
    }
    if (target == program_.callTargets.end() || target->second->builtin ||
        target->second->primitive || target->second->variadic ||
        // a std module may start threads of its own functions (`http`), user code only of the
        // program's; mutation 866: not even a std module may
        (target->second->module->isStandard &&
         (!module_->isStandard || compilerMutation() == 866))) {
        report(DiagnosticCode::InvalidSpawn, node,
               "`spawn` needs a function of the program, without `...` parameters");
        return;
    }
    if (result != Ty::Void) {
        report(DiagnosticCode::SpawnNotVoid, node,
               "`spawn` needs a `void` function, `" + target->second->name + "` returns `" +
                   tyName(result) + "`",
               "results come back through a channel");
        return;
    }
    bool ok = true;
    for (size_t i = 1; i < call.children.size(); ++i) {
        auto type = program_.types.find(call.children[i]);
        if (type != program_.types.end())
            ok = types_.requireSendable(*call.children[i], type->second, "spawn") && ok;
    }
    if (ok)
        program_.spawns[&call] = target->second;
}

// K-121/11: everything reachable from a spawned function (over the call graph of the initialization
// analysis).
void ThreadChecker::checkThreadGlobals() {
    if (compilerMutation() == 194) // mutation 194: spawned code may use any global
        return;
    std::vector<const void *> work;
    std::unordered_set<const void *> seen;
    for (const auto &spawn : program_.spawns)
        if (seen.insert(spawn.second).second)
            work.push_back(spawn.second);
    std::set<std::pair<uint32_t, size_t>> reported;
    std::vector<std::pair<const SyntaxNode *, const ModuleValueInfo *>> found;
    while (!work.empty()) {
        const void *owner = work.back();
        work.pop_back();
        auto node = program_.useGraph.find(owner);
        if (node == program_.useGraph.end())
            continue;
        for (const auto &read : node->second.reads) {
            const ModuleValueInfo &value = *read.value;
            bool immutable =
                value.isConst &&
                (isNumericTy(value.type) || value.type == Ty::Bool || value.type == Ty::String ||
                 value.type.is(TyKind::Enum) || value.type.isShared() ||
                 (isHandleTy(value.type) && !isChannelTy(value.type)));
            if (!immutable && reported.insert({read.node->span.file, read.node->span.begin}).second)
                found.push_back({read.node, &value});
        }
        for (const auto &call : node->second.calls)
            if (seen.insert(call.target).second)
                work.push_back(call.target);
    }
    std::sort(found.begin(), found.end(), [](const auto &a, const auto &b) { // source order
        return std::make_pair(a.first->span.file, a.first->span.begin) <
               std::make_pair(b.first->span.file, b.first->span.begin);
    });
    for (const auto &use : found)
        report(DiagnosticCode::GlobalFromThread, *use.first,
               "global `" + use.second->name + "` cannot be used by spawned code; " +
                   (isMovableTy(use.second->type) ? "`share` it or use `mutex`"
                                                  : "use `atomic` or `mutex`"),
               "only a `const` number, bool, string, `atomic`, `mutex` or `shared<T>` is shared "
               "between "
               "threads; pass a value or a channel");
}

} // namespace saqut::compiler
