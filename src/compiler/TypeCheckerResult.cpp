// Type checker: errors as values (DECISIONS.md L-8.5-8.7, DECISIONS.md K-14). A failing function
// returns Result<T>; `return value` is the success, `return Error("...")` the failure. `x?` passes
// a failure up, `x catch e { ... }` handles it, `x ?? y` replaces it. Panics are not Results.
#include "compiler/TypeChecker.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

// The built-in `Error { message : string }` (DECISIONS.md L-8.6), declared before the user's
// structs.
void TypeChecker::declareErrorType() {
    auto info = std::make_unique<StructInfo>();
    info->name = "Error";
    info->fields.push_back({"message", Ty::String, nullptr});
    program_.errorStruct = info.get();
    module_->structs["Error"] = info.get();
    program_.structs.push_back(std::move(info));
}

Ty TypeChecker::errorType() const { return Ty::structOf(program_.errorStruct); }

// `Error("message")`: a value of the built-in Error struct.
Ty TypeChecker::checkErrorCall(const SyntaxNode &node) {
    size_t count = node.children.size() - 1;
    if (count != 1) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "`Error` takes 1 argument (the message), found " + std::to_string(count));
        for (size_t i = 1; i < node.children.size(); ++i)
            checkValue(*node.children[i], Ty::Error);
        return Ty::Error;
    }
    Ty message = checkValue(*node.children[1], Ty::String);
    if (message != Ty::Error && message != Ty::String) {
        report(DiagnosticCode::TypeMismatch, *node.children[1],
               "the message of `Error` must be a string, found " + tyName(message));
        return Ty::Error;
    }
    program_.errorCalls.insert(&node);
    return message == Ty::Error ? Ty::Error : errorType();
}

// `weak(x)`: a weak reference to the class object x (docs/ADR.md ADR-5). x must be a class value,
// not an opt: unwrap it first, so the program decides what a missing object means.
Ty TypeChecker::checkWeakCall(const SyntaxNode &node) {
    size_t count = node.children.size() - 1;
    if (count != 1) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "`weak` takes 1 argument (the object), found " + std::to_string(count));
        for (size_t i = 1; i < node.children.size(); ++i)
            checkValue(*node.children[i], Ty::Error);
        return Ty::Error;
    }
    Ty target = checkValue(*node.children[1], Ty::Error);
    if (target == Ty::Error)
        return Ty::Error;
    if (!isWeakTarget(target)) {
        report(DiagnosticCode::TypeMismatch, *node.children[1],
               "`weak(x)` needs a class object, found " + tyName(target),
               target.is(TyKind::Optional) ? "unwrap the opt first"
                                           : "only class objects can be weak targets");
        return Ty::Error;
    }
    program_.weakCalls.insert(&node);
    return Ty::weakOf(target);
}

// `x?`: the success value; a failure returns from the function, which must return a Result.
Ty TypeChecker::checkPropagate(const SyntaxNode &node) {
    Ty operand = checkValue(*node.children[0], Ty::Error);
    if (operand == Ty::Error)
        return Ty::Error;
    if (!operand.is(TyKind::Result)) {
        report(DiagnosticCode::TypeMismatch, node, "`?` needs a Result, found " + tyName(operand),
               "only a Result can fail");
        return Ty::Error;
    }
    if (!body_.function.current->returnType.is(TyKind::Result) &&
        compilerMutation() != 60) { // mutation 60
        report(DiagnosticCode::ReturnTypeMismatch, node,
               "`?` passes the failure up, so " +
                   (body_.function.current->isLambda ? "the lambda"
                                                     : "`" + body_.function.current->name + "`") +
                   " must return a Result",
               "handle it here with `catch e { ... }` or `??`");
        return Ty::Error;
    }
    return operand.element();
}

// `x catch e { ... }`: the success value of x, or what the block yields; `e` is the Error.
Ty TypeChecker::checkCatch(const SyntaxNode &node, Ty hint) {
    Ty operand = checkValue(*node.children[0], hint == Ty::Error ? Ty::Error : Ty::resultOf(hint));
    Ty inner = Ty::Error;
    if (operand != Ty::Error && !operand.is(TyKind::Result))
        report(DiagnosticCode::TypeMismatch, *node.children[0],
               "`catch` needs a Result, found " + tyName(operand),
               "an opt is handled with `else { ... }`");
    else if (operand != Ty::Error)
        inner = operand.element();
    YieldContext context{hint.is(TyKind::Optional) ? hint : inner};
    if (inner != Ty::Error) {
        context.result = inner;
        context.seen = true;
    }
    body_.function.yields.push_back(context);
    pushScope();
    if (!node.text.empty())
        declare(node, std::string(node.text), {errorType(), true, false});
    std::vector<bool> before = assignmentState(); // the block may not run
    checkValueBranch(*node.children[1]);
    restoreAssignments(before);
    popScope();
    context = body_.function.yields.back();
    body_.function.yields.pop_back();
    if (inner == Ty::Error)
        return Ty::Error;
    return finishYield(context, node, true);
}

} // namespace saqut::compiler
