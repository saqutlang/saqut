// CallChecker: a call of a C function of an `extern` block. Its parameters are exact, and the
// argument of an `out` parameter is written `out x`: whoever reads the call sees that `x` changes.
#include "compiler/check/BodyChecker.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

// `Ad` or `opt<Ad>` of an `extern` handle: C only writes it, it is not read first.
bool isHandleType(Ty type) {
    Ty value = type.is(TyKind::Optional) ? type.element() : type;
    return value.is(TyKind::Struct) && value.structInfo()->externHandle;
}

std::string argumentHint(Ty expected, Ty actual, bool canPropagate) {
    if (actual.is(TyKind::Result))
        return TypeResolver::resultHint(expected, actual, canPropagate);
    if (isNumericTy(expected) && isNumericTy(actual))
        return "write `value as " + tyName(expected) + "`";
    if (actual.is(TyKind::Optional))
        return TypeResolver::conversionHint(expected, actual, canPropagate);
    return "";
}

} // namespace

Ty CallChecker::checkExternCall(const SyntaxNode &node, FunctionInfo &target) {
    size_t count = node.children.size() - 1;
    if (count != target.parameters.size()) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "function `" + target.name + "` takes " + std::to_string(target.parameters.size()) +
                   " argument(s), found " + std::to_string(count));
        for (size_t i = 1; i < node.children.size(); ++i)
            if (node.children[i]->kind != NodeKind::OutArgument)
                argumentType(*node.children[i]);
        return Ty::Error;
    }
    for (size_t i = 0; i < count; ++i) {
        const SyntaxNode &argument = *node.children[i + 1];
        Ty expected = target.parameters[i];
        if (target.external->parameters[i].out) {
            checkOutArgument(argument, target, i);
            continue;
        }
        if (argument.kind == NodeKind::SpreadArgument) {
            report(DiagnosticCode::InvalidVariadic, argument,
                   "`...` cannot spread into a C function");
            continue;
        }
        if (expected == Ty::Error)
            context_.expectUnknown(argument);
        Ty actual = checkArgumentValue(argument, expected);
        // C may write what it is given, and others read a shared array (K-171). Mutation 1080:
        // the refusal does not say how to go on.
        Ty passed = actual.is(TyKind::Optional) ? actual.element() : actual;
        if (passed.is(TyKind::Array) && passed.isShared() && compilerMutation() != 1080)
            report(DiagnosticCode::WriteAfterShare, argument,
                   "a shared array cannot be passed to the C function `" + target.name +
                       "`: C may write into it",
                   "pass a copy: `let own : " + tyName(passed.unshared()) + " = copy value;`");
        else if (actual != Ty::Error && expected != Ty::Error && !types_.accepts(expected, actual))
            report(DiagnosticCode::TypeMismatch, argument,
                   "argument " + std::to_string(i + 1) + " of `" + target.name + "`: expected " +
                       tyName(expected) + ", found " + tyName(actual),
                   argumentHint(expected, actual, check_.canPropagate()));
    }
    // an `out` handle gives its variable a value: only now, the later arguments are read before C
    // runs
    for (size_t i = 0; i < count; ++i)
        if (target.external->parameters[i].out)
            assignOutVariable(*node.children[i + 1]);
    uses_.recordCallTarget(node, target);
    return target.returnType;
}

void CallChecker::assignOutVariable(const SyntaxNode &argument) {
    if (argument.kind != NodeKind::OutArgument || argument.children[0]->kind != NodeKind::Name)
        return;
    std::string name(argument.children[0]->text);
    if (Symbol *symbol = check_.scopes.lookupLocal(name))
        symbol->narrowed = false;
    if (const Symbol *symbol = check_.scopes.lookup(name); symbol != nullptr && symbol->late)
        const_cast<Symbol *>(symbol)->assigned = true;
}

// `out x`: `x` is a local variable of exactly the parameter's type. Its value goes to C first
// (C may read it, as `compress2` does with the length) and is written when C returns.
void CallChecker::checkOutArgument(const SyntaxNode &argument, const FunctionInfo &target,
                                   size_t index) {
    const std::string where = "argument " + std::to_string(index + 1) + " of `" + target.name + "`";
    const std::string &parameter = target.parameterNames[index];
    if (argument.kind != NodeKind::OutArgument) {
        report(DiagnosticCode::TypeMismatch, argument,
               where + ": `" + parameter + "` is an `out` parameter, the call writes `out` too",
               "`out name`, where `name` is a local variable");
        argumentType(argument);
        return;
    }
    const SyntaxNode &written = *argument.children[0];
    const Symbol *symbol = written.kind == NodeKind::Name
                               ? check_.scopes.resolveName(written, std::string(written.text), true)
                               : nullptr;
    if (symbol == nullptr) {
        report(DiagnosticCode::InvalidOperandType, written,
               where + ": `out` needs a local variable that can be assigned",
               "`let value : " + tyName(target.parameters[index]) + " = 0;` and pass `out value`");
        if (written.kind != NodeKind::Name)
            check_.expressions.checkExpression(written, Ty::Error);
        return;
    }
    Ty expected = target.parameters[index];
    record(written, symbol->type);
    record(argument, symbol->type);
    if (symbol->isConst)
        report(DiagnosticCode::AssignToConst, written,
               "cannot pass `" + std::string(written.text) + "` as `out`: it is declared const",
               "declare it with `let` if the function has to write it");
    else if (expected != Ty::Error && symbol->type != expected)
        report(DiagnosticCode::TypeMismatch, written,
               where + ": `out " + parameter + "` needs a variable of type " + tyName(expected) +
                   ", `" + std::string(written.text) + "` is " + tyName(symbol->type));
    else if (symbol->late && !symbol->assigned && !isHandleType(expected))
        report(DiagnosticCode::UninitializedVariable, written,
               "`" + std::string(written.text) + "` is passed as `out` before it has a value",
               "give it a value first: the C function may read it");
    else if (symbol->isParameter) // the emitter gives the parameter a local copy (#332)
        symbol->owner->assignedParameters[symbol->parameterIndex] = true;
}

} // namespace saqut::compiler
