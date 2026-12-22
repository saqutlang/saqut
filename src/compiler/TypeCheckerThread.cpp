// Type checker: channels, `spawn` and what may cross a thread boundary (DECISIONS.md K-120, K-121).
// Sendable is deep: primitives, strings, enums, channel handles and structs/arrays/opts made of
// them. A class or a lambda is not. Spawned code may only use globals nobody can write: a `const`
// number, bool, enum or string.
#include "compiler/CompilerMutation.h"
#include "compiler/TypeChecker.h"

#include <algorithm>
#include <set>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

// Empty: sendable. Otherwise why not, to be written after "`T` cannot be sent: ".
std::string TypeChecker::notSendableReason(Ty type,
                                           std::unordered_set<const void *> &visiting) const {
    switch (type.kind()) {
    case TyKind::Array: {
        Ty element = type.element();
        std::string inner = notSendableReason(element, visiting);
        if (inner.empty())
            return "";
        if (element.is(TyKind::Struct) && element.structInfo()->classInfo != nullptr)
            return "its element is class `" + tyName(element) + "`";
        return "its element is not sendable (" + inner + ")";
    }
    case TyKind::Optional:
        if (type.element().is(TyKind::Optional) && isMovableTy(type.element()))
            return "a nested opt of a struct or array cannot be sent yet";
        return notSendableReason(type.element(), visiting);
    case TyKind::Result:
        if (isReferenceTy(type.element()) && !isHandleTy(type.element()))
            return "a `Result` holding a struct, array or string cannot be sent yet";
        return notSendableReason(type.element(), visiting);
    case TyKind::Struct: {
        if (isHandleTy(type))
            return "";
        StructInfo *info = type.structInfo();
        if (info->classInfo != nullptr)
            return compilerMutation() == 192 ? "" : "class `" + tyName(type) + "`"; // mutation 192
        if (!visiting.insert(type.data()).second)
            return "";
        TypeBindings bindings = bindingsOf(type);
        for (const FieldInfo &field : info->fields) {
            if (compilerMutation() ==
                193) // mutation 193: the fields of a struct are not looked into
                break;
            Ty fieldType = substitute(field.type, bindings);
            std::string inner = notSendableReason(fieldType, visiting);
            if (inner.empty())
                continue;
            if (fieldType.is(TyKind::Struct) && fieldType.structInfo()->classInfo != nullptr)
                return "field `" + field.name + "` is class `" + tyName(fieldType) + "`";
            return "field `" + field.name + "` is not sendable (" + inner + ")";
        }
        return "";
    }
    case TyKind::Function:
        return "a lambda";
    case TyKind::Weak:
        return "a weak reference";
    case TyKind::TypeParameter:
        return "a type parameter";
    default:
        return "";
    }
}

// `use`: "channel type", "send", "copy", "spawn".
bool TypeChecker::requireSendable(const SyntaxNode &at, Ty type, const std::string &use) {
    if (type == Ty::Error)
        return false;
    std::unordered_set<const void *> visiting;
    std::string reason = notSendableReason(type, visiting);
    if (reason.empty())
        return true;
    bool isClass = type.is(TyKind::Struct) && type.structInfo()->classInfo != nullptr;
    std::string subject = isClass ? "class `" + tyName(type) + "`" : "`" + tyName(type) + "`";
    std::string detail = isClass ? "" : ": " + reason;
    std::string message = subject + " cannot be sent" + detail;
    if (type.is(TyKind::Function))
        message = "a lambda cannot be sent";
    else if (use == "channel type")
        message = subject + " cannot be a channel type" + detail;
    else if (use == "mutex type")
        message = subject + " cannot be held by a mutex" + detail;
    else if (use == "copy" && isClass)
        message = "`copy` cannot be applied to " + subject;
    else if (use == "spawn")
        message = subject + " cannot be a spawn argument" + detail;
    report(DiagnosticCode::NotSendable, at, message, "only plain data crosses a thread boundary");
    return false;
}

Ty TypeChecker::resolveChannelType(const SyntaxNode &typeNode) {
    if (typeNode.children.size() != 1 || program_.channelStruct == nullptr) {
        report(DiagnosticCode::TypeMismatch, typeNode,
               "`channel` takes one type argument: `channel<T>`");
        return Ty::Error;
    }
    Ty element = resolveType(*typeNode.children[0]);
    if (element == Ty::Void) {
        report(DiagnosticCode::TypeMismatch, typeNode, "`channel<void>` does not exist");
        return Ty::Error;
    }
    if (element == Ty::Error || !requireSendable(typeNode, element, "channel type"))
        return Ty::Error;
    return Ty::structOf(program_.channelStruct, {element});
}

// `channel<T>(capacity)`: the capacity is mandatory (K-120/23).
Ty TypeChecker::checkChannelCreation(const SyntaxNode &node) {
    Ty type = resolveType(*node.children[0]);
    if (node.children.size() != 2) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "`channel<T>(capacity)` takes exactly the capacity, found " +
                   std::to_string(node.children.size() - 1) + " argument(s)",
               "capacity 0 is a rendezvous");
        for (size_t i = 1; i < node.children.size(); ++i)
            argumentType(*node.children[i]);
        return Ty::Error;
    }
    Ty capacity = checkValue(*node.children[1], Ty::Int);
    if (capacity != Ty::Error && capacity != Ty::Int)
        report(DiagnosticCode::TypeMismatch, *node.children[1],
               "the capacity of a channel is an int, found " + tyName(capacity));
    if (type == Ty::Error)
        return Ty::Error;
    program_.constructorCalls[&node] = program_.channelStruct;
    noteConstructorCall(*program_.channelStruct);
    return type;
}

bool TypeChecker::checkSendArgument(const SyntaxNode &call, Ty channel) {
    const SyntaxNode &argument = *call.children[1];
    Ty expected = channel.parameters()[0];
    Ty actual = checkArgumentValue(argument, expected);
    std::unordered_set<const void *> visiting;
    if (argument.kind == NodeKind::CopyArgument && !notSendableReason(actual, visiting).empty())
        return false; // already reported as a `copy` error
    if (actual == Ty::Error || !requireSendable(argument, actual, "send"))
        return false;
    if (!accepts(expected, actual)) {
        report(DiagnosticCode::TypeMismatch, argument,
               "argument 1 of `send`: expected " + tyName(expected) + ", found " + tyName(actual));
        return false;
    }
    program_.sendCalls.insert(&call);
    return true;
}

void TypeChecker::boxCapture(const SyntaxNode &at, const std::string &name, const Symbol &symbol,
                             bool callback) {
    const SyntaxNode *declaration = symbol.declaredAt;
    bool boxed = program_.boxedDeclarations.count(declaration) != 0;
    if (!callback) {
        lambdaCaptured_.insert(declaration);
        if (!boxed)
            return;
    } else if (lambdaCaptured_.count(declaration) == 0) {
        bool plain = declaration != nullptr && !symbol.late && !symbol.type.is(TyKind::Function) &&
                     (symbol.isParameter || declaration->kind == NodeKind::Declarator);
        if (!plain) {
            report(DiagnosticCode::NotSupportedYet, at,
                   "an `onMessage` callback cannot capture `" + name + "` yet",
                   "copy it into a `let` with a value and capture that");
            return;
        }
        program_.boxedDeclarations.insert(declaration);
        return;
    }
    report(DiagnosticCode::NotSupportedYet, at,
           "`" + name +
               "` cannot be captured by both an `onMessage` callback and another lambda yet",
           "copy it into a `let` for one of them");
}

void TypeChecker::checkCallback(const SyntaxNode &call) {
    const SyntaxNode &callee = *call.children[0];
    Ty channel = program_.types.at(callee.children[0]);
    if (call.children[1]->kind != NodeKind::Lambda) {
        report(DiagnosticCode::InvalidOperandType, *call.children[1],
               "`onMessage` takes a lambda written in place",
               "write `ch.onMessage(void(v : T) { ... })`");
        return;
    }
    MethodInfo *receive = findMethod(channel.structInfo(), "receive");
    program_.callbacks[&call] = {receive->function, program_.lambdaInfos.at(call.children[1])};
    noteMethodCall(*receive);
}

// `move` / `copy` written where nothing crosses a thread boundary.
bool TypeChecker::rejectTransferKeywords(const SyntaxNode &call) {
    bool found = false;
    for (size_t i = 1; i < call.children.size(); ++i) {
        NodeKind kind = call.children[i]->kind;
        if (kind != NodeKind::MoveArgument && kind != NodeKind::CopyArgument &&
            kind != NodeKind::ShareArgument)
            continue;
        if (kind == NodeKind::CopyArgument && lockDepth_ > 0)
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
void TypeChecker::checkSpawn(const SyntaxNode &node) {
    const SyntaxNode &call = *node.children[0];
    if (call.kind != NodeKind::Call || call.children[0]->kind != NodeKind::Name) {
        report(DiagnosticCode::InvalidSpawn, node,
               "`spawn` needs a call of a function: `spawn f(a, b)`");
        checkExpression(call, Ty::Error);
        return;
    }
    spawning_ = true;
    Ty result = checkExpression(call, Ty::Error);
    spawning_ = false;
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
            ok = requireSendable(*call.children[i], type->second, "spawn") && ok;
    }
    if (ok)
        program_.spawns[&call] = target->second;
}

// K-121/11: everything reachable from a spawned function (over the call graph of the initialization
// analysis).
void TypeChecker::checkThreadGlobals() {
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
