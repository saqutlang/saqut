// Type checker: `mutex<T>`, `atomic<T>` and `lock` (DECISIONS.md K-120/6, 22, K-121/13).
#include "compiler/TypeChecker.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

Ty TypeChecker::resolveSyncType(const SyntaxNode &typeNode) {
    std::string name(typeNode.text);
    if (typeNode.children.size() != 1) {
        report(DiagnosticCode::TypeMismatch, typeNode,
               "`" + name + "` takes one type argument: `" + name + "<T>`");
        return Ty::Error;
    }
    Ty element = resolveType(*typeNode.children[0]);
    if (element == Ty::Error)
        return Ty::Error;
    if (name == "atomic") {
        if (element != Ty::Int && element != Ty::Long && element != Ty::Uint &&
            element != Ty::Bool) {
            report(DiagnosticCode::TypeMismatch, typeNode,
                   "`atomic<T>` holds an int, long, uint or bool, not " + tyName(element),
                   "use a `mutex` for other data");
            return Ty::Error;
        }
        auto found = program_.syncStructs.find("__Atomic_" + tyName(element));
        if (found == program_.syncStructs.end())
            return Ty::Error;
        program_.usedAtomics.insert(found->second);
        return Ty::structOf(found->second);
    }
    if (element == Ty::Void || element.is(TyKind::Optional) || isHandleTy(element)) {
        report(DiagnosticCode::TypeMismatch, typeNode,
               "`mutex<" + tyName(element) + ">` does not exist");
        return Ty::Error;
    }
    if (!requireSendable(typeNode, element, "mutex type"))
        return Ty::Error;
    auto found = program_.syncStructs.find("__Mutex");
    return found == program_.syncStructs.end() ? Ty::Error : Ty::structOf(found->second, {element});
}

TypedProgram::MutexMethods TypeChecker::mutexMethodsOf(Ty mutex) {
    MethodInfo *lock = findMethod(mutex.structInfo(), "lock");
    MethodInfo *get = findMethod(mutex.structInfo(), "get");
    MethodInfo *unlock = findMethod(mutex.structInfo(), "unlock");
    noteMethodCall(*lock);
    noteMethodCall(*get);
    noteMethodCall(*unlock);
    return {lock->function, get->function, unlock->function};
}

// `mutex<T>(value)` / `atomic<T>(value)`. The value of a mutex crosses a thread boundary, so it
// follows the rule of `send`; an atomic takes a primitive.
Ty TypeChecker::checkSyncCreation(const SyntaxNode &node) {
    Ty type = resolveType(*node.children[0]);
    std::string name(node.text);
    if (node.children.size() != 2) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "`" + name + "<T>(value)` takes exactly the initial value, found " +
                   std::to_string(node.children.size() - 1) + " argument(s)");
        for (size_t i = 1; i < node.children.size(); ++i)
            argumentType(*node.children[i]);
        return Ty::Error;
    }
    if (type == Ty::Error) {
        argumentType(*node.children[1]);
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
    noteConstructorCall(*type.structInfo());
    return type;
}

// `lock (m as x) { ... }`: `x` is the value of the mutex for the block.
bool TypeChecker::checkLock(const SyntaxNode &node) {
    Ty mutex = checkExpression(*node.children[0], Ty::Error);
    if (mutex != Ty::Error && !isMutexTy(mutex)) {
        report(DiagnosticCode::TypeMismatch, *node.children[0],
               "`lock` needs a `mutex<T>`, found " + tyName(mutex));
        mutex = Ty::Error;
    }
    body_.scopes.emplace_back();
    Ty value = mutex == Ty::Error ? Ty::Error : mutex.parameters()[0];
    declare(node, std::string(node.text), {value, false, false});
    if (mutex != Ty::Error) {
        program_.mutexMethods[&node] = mutexMethodsOf(mutex);
        program_.locks.insert(&node);
    }
    ++body_.lockDepth;
    bool ends = checkBlock(*node.children[1], false);
    --body_.lockDepth;
    popScope(); // also forgets the late locals of the block
    return ends;
}

Ty TypeChecker::resolveSharedType(const SyntaxNode &typeNode) {
    Ty element = resolveType(*typeNode.children[0]);
    if (element == Ty::Error)
        return Ty::Error;
    Ty shared = Ty::sharedOf(element);
    if (shared == element) {
        report(DiagnosticCode::TypeMismatch, typeNode,
               "`shared<T>` needs a struct or array, found " + tyName(element));
        return Ty::Error;
    }
    return requireSendable(typeNode, element, "share") ? shared : Ty::Error;
}

// `share x` at a `send` / `spawn` argument (a local), or `share <value>` for a module `const`.
Ty TypeChecker::checkShare(const SyntaxNode &node, Ty expected) {
    const SyntaxNode &operand = *node.children[0];
    Ty hint = expected == Ty::Error ? expected : expected.unshared();
    Ty type =
        body_.sharingGlobal ? checkExpression(operand, hint) : checkArgumentValue(operand, hint);
    if (type == Ty::Error)
        return Ty::Error;
    if (!body_.sharingGlobal && operand.kind != NodeKind::Name) {
        report(DiagnosticCode::ShareNotLocal, node,
               std::string("cannot `share` ") +
                   (operand.kind == NodeKind::Member ? "a field" : "this value") +
                   "; `copy` it into a local and `share` that");
        return Ty::Error;
    }
    if (!requireSendable(node, type, "share"))
        return Ty::Error;
    Ty shared = Ty::sharedOf(type);
    if (shared == type && !type.isShared()) {
        report(DiagnosticCode::TypeMismatch, node,
               "`share` needs a struct or array, found " + tyName(type));
        return Ty::Error;
    }
    return record(node, shared);
}

Ty TypeChecker::throughShared(const SyntaxNode &object, Ty result) const {
    auto base = program_.types.find(&object);
    return base != program_.types.end() && base->second.isShared() ? Ty::sharedOf(result) : result;
}

bool TypeChecker::rejectSharedWrite(const SyntaxNode &target) {
    auto base = program_.types.find(target.children[0]);
    if (base == program_.types.end() || !base->second.isShared())
        return false;
    report(DiagnosticCode::WriteAfterShare, target, "a shared value is read only",
           "`copy` it to get a value you can write");
    return true;
}

} // namespace saqut::compiler
