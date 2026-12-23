// Type checker: generics (DECISIONS.md L-7.7, 7.10; monomorphization DECISIONS.md K-41). A generic
// body is checked once with `T` as an opaque type: only what its constraint allows works on it
// (`==`/`!=` with Equatable, also `<`... with Comparable). At a call the type arguments are worked
// out from the arguments; the emitter makes one copy per set of type arguments.
#include "compiler/TypeChecker.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;
using Constraint = TypeParameterInfo::Constraint;

// A call of a generic function: arguments that show their type first, bare literals after with
// the worked-out type as their context; every type parameter must be worked out.
Ty TypeChecker::checkGenericCall(const SyntaxNode &node, const FunctionInfo &target,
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
    std::vector<Ty> actual(count, Ty::Error);
    if (receiver != nullptr) {
        actual[0] = *receiver;
        types_.unify(target.parameters[0], *receiver, target, bindings);
    }
    for (int round = 0; round < 2; ++round)
        for (size_t i = first; i < count; ++i) {
            const SyntaxNode &argument = *node.children[i - first + 1];
            bool late = TypeResolver::isLiteralLike(argument) || argument.kind == NodeKind::Null;
            if (late != (round == 1))
                continue;
            Ty hint = substitute(target.parameters[i], bindings);
            actual[i] =
                checkArgumentValue(argument, containsTypeParameter(hint) ? Ty::Error : hint);
            types_.unify(target.parameters[i], actual[i], target, bindings);
        }
    for (Ty type : actual)
        if (type == Ty::Error)
            return Ty::Error;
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
            return Ty::Error;
        }
        if (!TypeResolver::satisfies(bound, parameter->constraint) &&
            compilerMutation() != 93) { // mutation 93
            report(DiagnosticCode::TypeMismatch, node,
                   tyName(bound) + " is not " +
                       TypeResolver::constraintName(parameter->constraint) + " (needed by `" +
                       parameter->name + "` of `" + target.name + "`)");
            return Ty::Error;
        }
        arguments.push_back(bound);
    }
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
    program_.typeArguments[&node] = arguments;
    return ok ? substitute(target.returnType, bindings) : Ty::Error;
}

} // namespace saqut::compiler
