// ThreadChecker: `mutex<T>`, `atomic<T>`, `lock` and `shared<T>` (DECISIONS.md K-120/6, 22,
// K-121/13).
#include "compiler/check/BodyChecker.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

TypedProgram::MutexMethods ThreadChecker::mutexMethodsOf(Ty mutex) {
    MethodInfo *lock = TypeResolver::findMethod(mutex.structInfo(), "lock");
    MethodInfo *get = TypeResolver::findMethod(mutex.structInfo(), "get");
    MethodInfo *unlock = TypeResolver::findMethod(mutex.structInfo(), "unlock");
    uses_.noteMethodCall(*lock);
    uses_.noteMethodCall(*get);
    uses_.noteMethodCall(*unlock);
    return {lock->function, get->function, unlock->function};
}

// `mutex<T>(value)` / `atomic<T>(value)`. The value of a mutex crosses a thread boundary, so it
// follows the rule of `send`; an atomic takes a primitive.
Ty ThreadChecker::checkSyncCreation(const SyntaxNode &node) {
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
        Ty actual = check_.expressions.checkValue(*node.children[1], element);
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
bool ThreadChecker::checkLock(const SyntaxNode &node) {
    Ty mutex = check_.expressions.checkExpression(*node.children[0], Ty::Error);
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

// `share x` at a `send` / `spawn` argument (a local), or `share <value>` for a module `const`.
Ty ThreadChecker::checkShare(const SyntaxNode &node, Ty expected) {
    const SyntaxNode &operand = *node.children[0];
    Ty hint = expected == Ty::Error ? expected : expected.unshared();
    Ty type = body_.sharingGlobal ? check_.expressions.checkExpression(operand, hint)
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

Ty ThreadChecker::throughShared(const SyntaxNode &object, Ty result) const {
    auto base = program_.types.find(&object);
    return base != program_.types.end() && base->second.isShared() ? Ty::sharedOf(result) : result;
}

bool ThreadChecker::rejectSharedWrite(const SyntaxNode &target) {
    auto base = program_.types.find(target.children[0]);
    if (base == program_.types.end() || !base->second.isShared())
        return false;
    report(DiagnosticCode::WriteAfterShare, target, "a shared value is read only",
           "`copy` it to get a value you can write");
    return true;
}

} // namespace saqut::compiler
