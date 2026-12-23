// CallChecker: generic calls and the built-in functions (DECISIONS.md L-7.7, L-8.5).
#include "compiler/check/BodyChecker.h"
#include "compiler/check/NumericRules.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

// A call of a generic function: arguments that show their type first, bare literals after with
// the worked-out type as their context; every type parameter must be worked out.
Ty CallChecker::checkGenericCall(const SyntaxNode &node, const FunctionInfo &target,
                                 const Ty *receiver) {
    // a member call `a.map(f)` passes the receiver as the first parameter: it is already checked
    size_t first = receiver != nullptr ? 1 : 0;
    size_t given = node.children.size() - 1;
    size_t count = given + first;
    if (count != target.parameters.size()) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "function `" + target.name + "` takes " +
                   std::to_string(target.parameters.size() - first) + " argument(s), found " +
                   std::to_string(given));
        for (size_t i = 1; i < node.children.size(); ++i)
            argumentType(*node.children[i]);
        return Ty::Error;
    }
    TypeBindings bindings;
    std::vector<Ty> actual = bindGenericArguments(node, target, receiver, bindings);
    for (Ty type : actual)
        if (type == Ty::Error)
            return Ty::Error;
    std::optional<std::vector<Ty>> arguments = typeArgumentsOf(node, target, bindings);
    if (!arguments)
        return Ty::Error;
    bool ok = true;
    for (size_t i = first; i < count; ++i) {
        Ty expected = substitute(target.parameters[i], bindings);
        if (!types_.accepts(expected, actual[i])) {
            report(DiagnosticCode::TypeMismatch, *node.children[i - first + 1],
                   "argument " + std::to_string(i - first + 1) + " of `" + target.name +
                       "`: expected " + tyName(expected) + ", found " + tyName(actual[i]));
            ok = false;
        }
    }
    program_.typeArguments[&node] = *arguments;
    return ok ? substitute(target.returnType, bindings) : Ty::Error;
}

// The argument types of a generic call, binding the type parameters on the way.
std::vector<Ty> CallChecker::bindGenericArguments(const SyntaxNode &node,
                                                  const FunctionInfo &target, const Ty *receiver,
                                                  TypeBindings &bindings) {
    size_t first = receiver != nullptr ? 1 : 0;
    size_t count = node.children.size() - 1 + first;
    std::vector<Ty> actual(count, Ty::Error);
    if (receiver != nullptr) {
        actual[0] = *receiver;
        types_.unify(target.parameters[0], *receiver, target, bindings);
    }
    for (int round = 0; round < 2; ++round)
        for (size_t i = first; i < count; ++i) {
            const SyntaxNode &argument = *node.children[i - first + 1];
            bool late = isLiteralLike(argument) || argument.kind == NodeKind::Null;
            if (late != (round == 1))
                continue;
            Ty hint = substitute(target.parameters[i], bindings);
            actual[i] =
                checkArgumentValue(argument, containsTypeParameter(hint) ? Ty::Error : hint);
            types_.unify(target.parameters[i], actual[i], target, bindings);
        }
    return actual;
}

// Every type parameter must be worked out and meet its constraint. Nothing: reported.
std::optional<std::vector<Ty>> CallChecker::typeArgumentsOf(const SyntaxNode &node,
                                                            const FunctionInfo &target,
                                                            const TypeBindings &bindings) {
    std::vector<Ty> arguments;
    for (const TypeParameterInfo *parameter : target.typeParameters) {
        Ty bound = Ty::Error;
        for (const auto &[own, type] : bindings)
            if (own == parameter)
                bound = type;
        if (bound == Ty::Error) {
            report(DiagnosticCode::TypeMismatch, node,
                   "the type `" + parameter->name + "` of `" + target.name +
                       "` cannot be worked out from the arguments");
            return std::nullopt;
        }
        if (!TypeResolver::satisfies(bound, parameter->constraint) &&
            compilerMutation() != 93) { // mutation 93
            report(DiagnosticCode::TypeMismatch, node,
                   tyName(bound) + " is not " +
                       TypeResolver::constraintName(parameter->constraint) + " (needed by `" +
                       parameter->name + "` of `" + target.name + "`)");
            return std::nullopt;
        }
        arguments.push_back(bound);
    }
    return arguments;
}

Ty CallChecker::checkPrint(const SyntaxNode &node) {
    size_t argumentCount = node.children.size() - 1;
    if (argumentCount != 1) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "print takes exactly one argument, found " + std::to_string(argumentCount),
               "available: print(string), print(int)");
        for (size_t i = 1; i < node.children.size(); ++i)
            check_.expressions.checkValue(*node.children[i], Ty::Error);
        return Ty::Error;
    }
    Ty type = check_.expressions.checkValue(*node.children[1], Ty::Error);
    if (type == Ty::Error)
        return Ty::Error;
    for (auto &builtin : program_.builtins) {
        if (builtin->parameters[0] == type) {
            program_.callTargets[&node] = builtin.get();
            return Ty::Void;
        }
    }
    report(DiagnosticCode::NoMatchingOverload, node,
           "no matching overload for print(" + std::string(tyName(type)) +
               "); available: print(string), print(int)",
           "convert explicitly, for example `print(value as int)`");
    return Ty::Error;
}

// `Error("message")`: a value of the built-in Error struct.
Ty CallChecker::checkErrorCall(const SyntaxNode &node) {
    size_t count = node.children.size() - 1;
    if (count != 1) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "`Error` takes 1 argument (the message), found " + std::to_string(count));
        for (size_t i = 1; i < node.children.size(); ++i)
            check_.expressions.checkValue(*node.children[i], Ty::Error);
        return Ty::Error;
    }
    Ty message = check_.expressions.checkValue(*node.children[1], Ty::String);
    if (message != Ty::Error && message != Ty::String) {
        report(DiagnosticCode::TypeMismatch, *node.children[1],
               "the message of `Error` must be a string, found " + tyName(message));
        return Ty::Error;
    }
    program_.errorCalls.insert(&node);
    return message == Ty::Error ? Ty::Error : types_.errorType();
}

// `weak(x)`: a weak reference to the class object x (docs/ADR.md ADR-5). x must be a class value,
// not an opt: unwrap it first, so the program decides what a missing object means.
Ty CallChecker::checkWeakCall(const SyntaxNode &node) {
    size_t count = node.children.size() - 1;
    if (count != 1) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "`weak` takes 1 argument (the object), found " + std::to_string(count));
        for (size_t i = 1; i < node.children.size(); ++i)
            check_.expressions.checkValue(*node.children[i], Ty::Error);
        return Ty::Error;
    }
    Ty target = check_.expressions.checkValue(*node.children[1], Ty::Error);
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

} // namespace saqut::compiler
