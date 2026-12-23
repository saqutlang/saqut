// ExpressionChecker: channels, `spawn`, `mutex`, `lock` and `shared<T>`.
#include "compiler/check/BodyChecker.h"
#include "support/CompilerMutation.h"
#include <algorithm>
#include <set>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

// `channel<T>(capacity)`: the capacity is mandatory (K-120/23).
Ty ExpressionChecker::checkChannelCreation(const SyntaxNode &node) {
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
    Ty capacity = checkValue(*node.children[1], Ty::Int);
    if (capacity != Ty::Error && capacity != Ty::Int)
        report(DiagnosticCode::TypeMismatch, *node.children[1],
               "the capacity of a channel is an int, found " + tyName(capacity));
    if (type == Ty::Error)
        return Ty::Error;
    program_.constructorCalls[&node] = program_.channelStruct;
    uses_.noteConstructorCall(*program_.channelStruct);
    return type;
}

// `mutex<T>(value)` / `atomic<T>(value)`. The value of a mutex crosses a thread boundary, so it
// follows the rule of `send`; an atomic takes a primitive.
Ty ExpressionChecker::checkSyncCreation(const SyntaxNode &node) {
    Ty type = types_.resolveType(*node.children[0]);
    std::string name(node.text);
    if (node.children.size() != 2) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "`" + name + "<T>(value)` takes exactly the initial value, found " +
                   std::to_string(node.children.size() - 1) + " argument(s)");
        for (size_t i = 1; i < node.children.size(); ++i)
            check_.calls.argumentType(*node.children[i]);
        return Ty::Error;
    }
    if (type == Ty::Error) {
        check_.calls.argumentType(*node.children[1]);
        return Ty::Error;
    }
    if (name == "mutex") {
        if (!checkSendArgument(node, type))
            return Ty::Error;
        program_.mutexMethods[&node] = mutexMethodsOf(type);
    } else {
        Ty element = type.structInfo()->fields[0].type;
        Ty actual = checkValue(*node.children[1], element);
        if (actual != Ty::Error && actual != element)
            report(DiagnosticCode::TypeMismatch, *node.children[1],
                   "`" + tyName(type) + "` starts with a " + tyName(element) + ", found " +
                       tyName(actual));
    }
    program_.constructorCalls[&node] = type.structInfo();
    uses_.noteConstructorCall(*type.structInfo());
    return type;
}

// `lock (m as x) { ... }`: `x` is the value of the mutex for the block.
bool ExpressionChecker::checkLock(const SyntaxNode &node) {
    Ty mutex = checkExpression(*node.children[0], Ty::Error);
    if (mutex != Ty::Error && !isMutexTy(mutex)) {
        report(DiagnosticCode::TypeMismatch, *node.children[0],
               "`lock` needs a `mutex<T>`, found " + tyName(mutex));
        mutex = Ty::Error;
    }
    body_.scopes.emplace_back();
    Ty value = mutex == Ty::Error ? Ty::Error : mutex.parameters()[0];
    check_.scopes.declare(node, std::string(node.text), {value, false, false});
    if (mutex != Ty::Error) {
        program_.mutexMethods[&node] = mutexMethodsOf(mutex);
        program_.locks.insert(&node);
    }
    ++body_.lockDepth;
    bool ends = check_.flow.checkBlock(*node.children[1], false);
    --body_.lockDepth;
    check_.scopes.popScope(); // also forgets the late locals of the block
    return ends;
}

void ExpressionChecker::checkCallback(const SyntaxNode &call) {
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

// `share x` at a `send` / `spawn` argument (a local), or `share <value>` for a module `const`.
Ty ExpressionChecker::checkShare(const SyntaxNode &node, Ty expected) {
    const SyntaxNode &operand = *node.children[0];
    Ty hint = expected == Ty::Error ? expected : expected.unshared();
    Ty type = body_.sharingGlobal ? checkExpression(operand, hint)
                                  : check_.calls.checkArgumentValue(operand, hint);
    if (type == Ty::Error)
        return Ty::Error;
    if (!body_.sharingGlobal && operand.kind != NodeKind::Name) {
        report(DiagnosticCode::ShareNotLocal, node,
               std::string("cannot `share` ") +
                   (operand.kind == NodeKind::Member ? "a field" : "this value") +
                   "; `copy` it into a local and `share` that");
        return Ty::Error;
    }
    if (!types_.requireSendable(node, type, "share"))
        return Ty::Error;
    Ty shared = Ty::sharedOf(type);
    if (shared == type && !type.isShared()) {
        report(DiagnosticCode::TypeMismatch, node,
               "`share` needs a struct or array, found " + tyName(type));
        return Ty::Error;
    }
    return record(node, shared);
}

Ty ExpressionChecker::throughShared(const SyntaxNode &object, Ty result) const {
    auto base = program_.types.find(&object);
    return base != program_.types.end() && base->second.isShared() ? Ty::sharedOf(result) : result;
}

bool ExpressionChecker::rejectSharedWrite(const SyntaxNode &target) {
    auto base = program_.types.find(target.children[0]);
    if (base == program_.types.end() || !base->second.isShared())
        return false;
    report(DiagnosticCode::WriteAfterShare, target, "a shared value is read only",
           "`copy` it to get a value you can write");
    return true;
}

TypedProgram::MutexMethods ExpressionChecker::mutexMethodsOf(Ty mutex) {
    MethodInfo *lock = TypeResolver::findMethod(mutex.structInfo(), "lock");
    MethodInfo *get = TypeResolver::findMethod(mutex.structInfo(), "get");
    MethodInfo *unlock = TypeResolver::findMethod(mutex.structInfo(), "unlock");
    uses_.noteMethodCall(*lock);
    uses_.noteMethodCall(*get);
    uses_.noteMethodCall(*unlock);
    return {lock->function, get->function, unlock->function};
}

bool ExpressionChecker::checkSendArgument(const SyntaxNode &call, Ty channel) {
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
               "argument 1 of `send`: expected " + tyName(expected) + ", found " + tyName(actual));
        return false;
    }
    program_.sendCalls.insert(&call);
    return true;
}

// `spawn f(args)`: a `void` function of the program (K-120/9); the arguments follow the rule of
// `send`.
void ExpressionChecker::checkSpawn(const SyntaxNode &node) {
    const SyntaxNode &call = *node.children[0];
    if (call.kind != NodeKind::Call || call.children[0]->kind != NodeKind::Name) {
        report(DiagnosticCode::InvalidSpawn, node,
               "`spawn` needs a call of a function: `spawn f(a, b)`");
        checkExpression(call, Ty::Error);
        return;
    }
    body_.spawning = true;
    Ty result = checkExpression(call, Ty::Error);
    body_.spawning = false;
    if (result == Ty::Error)
        return;
    auto target = program_.callTargets.find(&call);
    if (target == program_.callTargets.end() || target->second->builtin ||
        target->second->primitive || target->second->module->isStandard ||
        target->second->variadic) {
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
void ExpressionChecker::checkThreadGlobals() {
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

// `move` / `copy` written where nothing crosses a thread boundary.
bool ExpressionChecker::rejectTransferKeywords(const SyntaxNode &call) {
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

} // namespace saqut::compiler
