// FlowChecker: `switch` (DECISIONS.md L-6.4, 6.6) and errors as values (L-8.5-8.7, K-14).
#include "compiler/check/BodyChecker.h"
#include "support/CompilerMutation.h"
#include <set>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

Ty FlowChecker::checkSwitchExpression(const SyntaxNode &node, Ty hint) {
    body_.function.yields.push_back({hint});
    SwitchShape shape = checkSwitchCases(node, true);
    YieldContext context = body_.function.yields.back();
    body_.function.yields.pop_back();
    return finishYield(context, node, shape.complete);
}

namespace {

// The called name as the hint shows it: `work`, `file.write`, or `.write` after a longer receiver.
std::string calledName(const SyntaxNode &callee) {
    if (callee.kind != NodeKind::Member)
        return std::string(callee.text);
    const SyntaxNode &receiver = *callee.children[0];
    std::string name = "." + std::string(callee.text);
    if (receiver.kind == NodeKind::Name || receiver.kind == NodeKind::This)
        return std::string(receiver.text) + name;
    return name;
}

} // namespace

// The entry file; `check` also looks at the user's imported files. `run`, `build` and an editor
// leave an imported file to show its own warnings when it is checked itself.
void FlowChecker::warnIgnoredResult(const SyntaxNode &statement, Ty type) {
    const SyntaxNode *call = &statement;
    // mutation 577: a call in parentheses is not seen
    while (call->kind == NodeKind::Paren && compilerMutation() != 577)
        call = call->children[0];
    if (!program_.wantsWarnings || call->kind != NodeKind::Call || !type.is(TyKind::Result))
        return;
    // mutation 1178: `check` is silent about imports
    bool imports = (program_.wholeFileSet && compilerMutation() != 1178) ||
                   compilerMutation() == 574; // mutation 574: imports warn too
    if (module_->index != 0 && (!imports || module_->isStandard))
        return;
    if (compilerMutation() == 573 && type.element() == Ty::Void) // mutation 573
        return;
    std::string written = calledName(*call->children[0]) + "(...)";
    // the statement has no value to give back: the block needs no `yield`
    // mutation 1190: the hint asks for one again
    bool yields = compilerMutation() == 1190 && type.element() != Ty::Void;
    std::string handle = written + " catch e { " + (yields ? "yield fallback;" : "...") + " };";
    bool canPass = body_.function.current->returnType.is(TyKind::Result) ||
                   compilerMutation() == 578; // mutation 578: `?` is offered everywhere
    std::string hint =
        canPass ? "pass the failure up with `" + written + "?;` or handle it with `" + handle + "`"
                : "handle the failure with `" + handle +
                      "` (`?` needs a function that returns a Result)";
    program_.warnings.push_back(
        {frontend::Severity::Warning, DiagnosticCode::IgnoredResult, call->span,
         "the `" + tyName(type) + "` of this call is ignored: a failure would go unnoticed",
         std::move(hint)});
}

// `x?`: the success value; a failure returns from the function, which must return a Result.
Ty FlowChecker::checkPropagate(const SyntaxNode &node) {
    Ty operand = check_.expressions.checkValue(*node.children[0], Ty::Error);
    if (operand == Ty::Error)
        return Ty::Error;
    if (!operand.is(TyKind::Result)) {
        report(DiagnosticCode::TypeMismatch, node, "`?` needs a Result, found " + tyName(operand),
               "only a Result can fail");
        return Ty::Error;
    }
    if (body_.function.current->isDefer && compilerMutation() != 1332) { // mutation 1332
        report(DiagnosticCode::ReturnTypeMismatch, node, "`?` cannot leave a `defer` block",
               "handle the failure here with `catch e { ... }` or `??`");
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
Ty FlowChecker::checkCatch(const SyntaxNode &node, Ty hint) {
    bool discarded = body_.discarded == &node;
    body_.discarded = nullptr;
    Ty operand = check_.expressions.checkValue(*node.children[0],
                                               hint == Ty::Error ? Ty::Error : Ty::resultOf(hint));
    Ty inner = Ty::Error;
    if (operand != Ty::Error && !operand.is(TyKind::Result))
        report(DiagnosticCode::TypeMismatch, *node.children[0],
               "`catch` needs a Result, found " + tyName(operand),
               "an opt is handled with `else { ... }`");
    else if (operand != Ty::Error)
        inner = operand.element();
    YieldContext context{hint.is(TyKind::Optional) ? hint : inner};
    context.isVoid = inner == Ty::Void;
    if (inner != Ty::Error) {
        context.result = inner;
        context.seen = true;
    }
    body_.function.yields.push_back(context);
    check_.scopes.pushScope();
    if (!node.text.empty())
        check_.scopes.declare(node, std::string(node.text), {types_.errorType(), true, false});
    std::vector<bool> before = check_.scopes.assignmentState(); // the block may not run
    bool dropped = false; // a statement whose block may end: there is no value to give
    if (inner == Ty::Void)
        checkBlock(*node.children[1], true); // the block may simply end
    else if (discarded)
        dropped = !checkBlock(*node.children[1], true);
    else
        checkValueBranch(*node.children[1]);
    check_.scopes.restoreAssignments(before);
    check_.scopes.popScope();
    context = body_.function.yields.back();
    body_.function.yields.pop_back();
    if (inner == Ty::Error || inner == Ty::Void)
        return inner;
    if (dropped)
        return context.failed ? Ty::Error : Ty::Void;
    return finishYield(context, node, true);
}

bool FlowChecker::checkSwitchStatement(const SyntaxNode &node) {
    return checkSwitchCases(node, false).terminates;
}

// The constant a case value stands for, as text (for duplicates); empty if it is not a constant.
std::string FlowChecker::caseConstant(const SyntaxNode &value, Ty subject) {
    Ty type = check_.expressions.checkValue(value, subject);
    if (type == Ty::Error)
        return "";
    if (type != subject) {
        report(DiagnosticCode::TypeMismatch, value,
               "a case value must be " + tyName(subject) + ", found " + tyName(type));
        return "";
    }
    const SyntaxNode *inner = &value;
    bool negative = false;
    if (inner->kind == NodeKind::Unary && inner->text == "-") {
        negative = true;
        inner = inner->children[0];
    }
    if (inner->kind == NodeKind::Integer)
        return (negative ? "-" : "") + std::string(inner->text);
    if (!negative && inner->kind == NodeKind::String)
        return "s" + std::string(inner->text);
    if (!negative && program_.enumValues.count(inner) != 0)
        return "e" + std::to_string(program_.enumValues.at(inner));
    report(DiagnosticCode::TypeMismatch, value, "a case value must be a constant",
           "write a literal or an enum member");
    return "";
}

// Checks the cases; returns {complete, every branch terminates}. Each body runs in its own scope;
// the late-local state after the switch is the AND over the bodies that reach the end.
FlowChecker::SwitchShape FlowChecker::checkSwitchCases(const SyntaxNode &node, bool isValue) {
    SwitchShape shape;
    Ty subject = check_.expressions.checkValue(*node.children[0], Ty::Error);
    bool usable = subject == Ty::Error || isIntegerTy(subject) || subject == Ty::String ||
                  subject.is(TyKind::Enum);
    if (!usable)
        report(DiagnosticCode::TypeMismatch, *node.children[0],
               "a switch needs an integer, an enum or a string, found " + tyName(subject));
    std::set<std::string> seen;
    bool hasDefault = false;
    std::vector<bool> before = check_.scopes.assignmentState();
    std::vector<bool> merged;
    bool anyReaches = false;
    shape.terminates = true;
    for (size_t i = 1; i < node.children.size(); ++i) {
        const SyntaxNode &item = *node.children[i];
        if (item.text == "default") {
            if (hasDefault)
                report(DiagnosticCode::DuplicateDeclaration, item, "`default` is given twice");
            hasDefault = true;
        }
        checkCaseValues(item, subject, usable, seen);
        check_.scopes.restoreAssignments(before);
        bool terminates = false;
        if (isValue)
            checkValueBranch(*item.children.back());
        else
            terminates = checkBlock(*item.children.back(), true);
        std::vector<bool> state = check_.scopes.assignmentState();
        if (isValue || !terminates) {
            if (!anyReaches)
                merged = state;
            else
                for (size_t k = 0; k < merged.size() && k < state.size(); ++k)
                    merged[k] = merged[k] && state[k];
            anyReaches = true;
        }
        shape.terminates = shape.terminates && terminates;
    }
    shape.complete = hasDefault || coversEnum(node, subject, seen);
    if (!shape.complete) { // no case matched: the switch is skipped
        shape.terminates = false;
        if (!anyReaches)
            merged = before;
        else
            for (size_t k = 0; k < merged.size() && k < before.size(); ++k)
                merged[k] = merged[k] && before[k];
        anyReaches = true;
    }
    if (anyReaches)
        check_.scopes.restoreAssignments(merged);
    return shape;
}

void FlowChecker::checkCaseValues(const SyntaxNode &item, Ty subject, bool usable,
                                  std::set<std::string> &seen) {
    for (size_t v = 0; v + 1 < item.children.size(); ++v) {
        if (!usable || subject == Ty::Error) {
            check_.expressions.checkValue(*item.children[v], Ty::Error);
            continue;
        }
        std::string constant = caseConstant(*item.children[v], subject);
        if (!constant.empty() && !seen.insert(constant).second)
            report(DiagnosticCode::DuplicateDeclaration, *item.children[v],
                   "this case value is handled twice");
    }
}

// Without `default`: whether the cases name every member of an enum (a missing one is reported).
bool FlowChecker::coversEnum(const SyntaxNode &node, Ty subject,
                             const std::set<std::string> &seen) {
    if (!subject.is(TyKind::Enum))
        return false;
    std::string missing;
    for (const EnumMember &member : subject.enumInfo()->members)
        if (seen.count("e" + std::to_string(member.value)) == 0)
            missing += (missing.empty() ? "" : ", ") + subject.enumInfo()->name + "." + member.name;
    if (missing.empty())
        return true;
    if (compilerMutation() != 64) // mutation 64: a missing enum member is accepted
        report(DiagnosticCode::TypeMismatch, node, "the switch does not handle " + missing,
               "add the missing case(s) or a `default`");
    return false;
}

} // namespace saqut::compiler
