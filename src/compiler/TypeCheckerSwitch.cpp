// Type checker: switch (DECISIONS.md L-6.4, 6.6). The subject is an integer, an enum or a string;
// a case value is a constant of the same type (a literal or an enum member) and appears once.
// Over an enum every member must be handled (or `default` given). As a value, a complete switch
// (default, or every member) has type T, otherwise opt<T>.
#include "compiler/TypeChecker.h"
#include "support/CompilerMutation.h"

#include <set>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

// The constant a case value stands for, as text (for duplicates); empty if it is not a constant.
std::string TypeChecker::caseConstant(const SyntaxNode &value, Ty subject) {
    Ty type = checkValue(value, subject);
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
TypeChecker::SwitchShape TypeChecker::checkSwitchCases(const SyntaxNode &node, bool isValue) {
    SwitchShape shape;
    Ty subject = checkValue(*node.children[0], Ty::Error);
    bool usable = subject == Ty::Error || isIntegerTy(subject) || subject == Ty::String ||
                  subject.is(TyKind::Enum);
    if (!usable)
        report(DiagnosticCode::TypeMismatch, *node.children[0],
               "a switch needs an integer, an enum or a string, found " + tyName(subject));
    std::set<std::string> seen;
    bool hasDefault = false;
    std::vector<bool> before = assignmentState();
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
        for (size_t v = 0; v + 1 < item.children.size(); ++v) {
            if (!usable || subject == Ty::Error) {
                checkValue(*item.children[v], Ty::Error);
                continue;
            }
            std::string constant = caseConstant(*item.children[v], subject);
            if (!constant.empty() && !seen.insert(constant).second)
                report(DiagnosticCode::DuplicateDeclaration, *item.children[v],
                       "this case value is handled twice");
        }
        restoreAssignments(before);
        bool terminates = false;
        if (isValue)
            checkValueBranch(*item.children.back());
        else
            terminates = checkBlock(*item.children.back(), true);
        std::vector<bool> state = assignmentState();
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
    shape.complete = hasDefault;
    if (!hasDefault && subject.is(TyKind::Enum)) {
        std::string missing;
        for (const EnumMember &member : subject.enumInfo()->members)
            if (seen.count("e" + std::to_string(member.value)) == 0)
                missing +=
                    (missing.empty() ? "" : ", ") + subject.enumInfo()->name + "." + member.name;
        if (missing.empty())
            shape.complete = true;
        else if (compilerMutation() != 64) // mutation 64: a missing enum member is accepted
            report(DiagnosticCode::TypeMismatch, node, "the switch does not handle " + missing,
                   "add the missing case(s) or a `default`");
    }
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
        restoreAssignments(merged);
    return shape;
}

bool TypeChecker::checkSwitchStatement(const SyntaxNode &node) {
    return checkSwitchCases(node, false).terminates;
}

Ty TypeChecker::checkSwitchExpression(const SyntaxNode &node, Ty hint) {
    body_.function.yields.push_back({hint});
    SwitchShape shape = checkSwitchCases(node, true);
    YieldContext context = body_.function.yields.back();
    body_.function.yields.pop_back();
    return finishYield(context, node, shape.complete);
}

} // namespace saqut::compiler
