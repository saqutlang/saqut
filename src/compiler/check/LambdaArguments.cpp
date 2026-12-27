// CallChecker: lambdas and function-typed parameters (DECISIONS.md L-5). A lambda exists only as
// a call argument (5.3); a function-typed parameter can only be called or passed on.
#include "compiler/check/BodyChecker.h"
#include "support/CompilerMutation.h"
#include <memory>
#include <utility>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

// A direct call argument: the only place where a lambda or a function-typed name is a value.
Ty CallChecker::checkArgumentValue(const SyntaxNode &argument, Ty expected) {
    if (argument.kind == frontend::NodeKind::MoveArgument ||
        argument.kind == frontend::NodeKind::CopyArgument) {
        // the callers already decided that the keyword is allowed here
        Ty type = checkArgumentValue(*argument.children[0], expected);
        if (argument.kind == frontend::NodeKind::CopyArgument && type != Ty::Error)
            types_.requireSendable(argument, type, "copy");
        if (argument.kind == frontend::NodeKind::CopyArgument)
            type = type.unshared();
        return record(argument, type);
    }
    if (argument.kind == frontend::NodeKind::ShareArgument)
        return check_.threads.checkShare(argument, expected);
    body_.functionValueAllowed =
        argument.kind == NodeKind::Lambda || argument.kind == NodeKind::Name;
    return check_.expressions.checkValue(argument, expected);
}

Ty CallChecker::checkLambda(const SyntaxNode &node) {
    auto owned = std::make_unique<FunctionInfo>();
    FunctionInfo &info = *owned;
    info.isLambda = true;
    info.node = &node;
    info.module = module_;
    info.name = body_.function.current != nullptr ? body_.function.current->name : "lambda";
    info.returnType = types_.resolveType(*node.children[0]);
    bool broken = info.returnType == Ty::Error;
    for (const SyntaxNode *parameter : node.children[1]->children) {
        info.parameterNames.push_back(std::string(parameter->text));
        info.parameters.push_back(types_.resolveParameterType(*parameter->children[0]));
        broken = broken || info.parameters.back() == Ty::Error;
    }
    info.assignedParameters.assign(info.parameters.size(), false);
    info.capturedParameters.assign(info.parameters.size(), false);
    program_.lambdaInfos[&node] = &info;
    program_.lambdas.push_back(std::move(owned));

    // the body is a function of its own: no outer loop, yield target or return type reaches in
    FunctionFrame outer = std::exchange(body_.function, FunctionFrame{&info});
    body_.lambdas.push_back(
        {&info, body_.scopes.size(), &node == body_.callbackLambda, outer.current});
    FlowState outerState = check_.scopes.assignmentState();
    std::vector<Symbol *> blocked;
    check_.scopes.enterDeferredBody(&node == body_.callbackLambda, blocked);
    check_.scopes.pushScope();
    const SyntaxNode &parameters = *node.children[1];
    for (size_t i = 0; i < parameters.children.size(); ++i) {
        const SyntaxNode &parameter = *parameters.children[i];
        if (info.parameters[i] == Ty::Void)
            report(DiagnosticCode::TypeMismatch, parameter, "a parameter cannot have type void");
        Symbol symbol{info.parameters[i], false, true, i};
        symbol.owner = &info;
        check_.scopes.declare(parameter, info.parameterNames[i], symbol);
    }
    bool terminates = check_.flow.checkBlock(*node.children[2], false);
    if (!terminates && info.returnType != Ty::Void && info.returnType != Ty::Error)
        report(DiagnosticCode::MissingReturn, node,
               "the lambda must return a value of type " + tyName(info.returnType) +
                   " on every path",
               "add a `return` at the end of the lambda");
    check_.scopes.popScope();
    check_.scopes.leaveDeferredBody(blocked);
    check_.scopes.restoreFacts(outerState);
    body_.lambdas.pop_back();
    body_.function = std::move(outer);
    if (broken)
        return record(node, Ty::Error);
    return record(node, Ty::functionOf(info.returnType, info.parameters));
}

// `defer` (DECISIONS.md K-192): the body is a `void` function without parameters that reaches the
// outer names like a lambda does. It runs later, so what it assigns does not count here.
void CallChecker::checkDefer(const SyntaxNode &node) {
    if (body_.function.current != nullptr && body_.function.current->isDefer)
        report(DiagnosticCode::NotSupportedYet, node,
               "a `defer` cannot be written inside a `defer`",
               "write the two one after the other; they run in reverse order");
    if (body_.lockDepth > 0)
        report(DiagnosticCode::NotSupportedYet, node, "`defer` cannot be written inside `lock`",
               "the lock is released at the end of the block anyway");
    auto owned = std::make_unique<FunctionInfo>();
    FunctionInfo &info = *owned;
    info.isLambda = true;
    info.isDefer = true;
    info.node = &node;
    info.module = module_;
    info.name = body_.function.current != nullptr ? body_.function.current->name : "defer";
    info.returnType = Ty::Void;
    program_.lambdaInfos[&node] = &info;
    program_.lambdas.push_back(std::move(owned));

    FunctionFrame outer = std::exchange(body_.function, FunctionFrame{&info});
    body_.lambdas.push_back({&info, body_.scopes.size(), false, outer.current});
    FlowState before = check_.scopes.assignmentState();
    std::vector<Symbol *> blocked;
    check_.scopes.enterDeferredBody(false, blocked);
    check_.flow.checkBlock(*node.children[2], true);
    check_.scopes.restoreAssignments(before);
    body_.lambdas.pop_back();
    body_.function = std::move(outer);
}

// `check(v)` where `check` is a function-typed parameter (or a capture of one).
Ty CallChecker::checkLocalCall(const SyntaxNode &node, const Symbol &symbol) {
    record(*node.children[0], symbol.type);
    FunctionInfo target;
    target.name = std::string(node.children[0]->text);
    target.returnType = symbol.type.element();
    target.parameters = symbol.type.parameters();
    target.parameterNames.assign(target.parameters.size(), "");
    if (!checkArguments(node, target))
        return Ty::Error;
    return target.returnType;
}

} // namespace saqut::compiler
