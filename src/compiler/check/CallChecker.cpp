// CallChecker: a name with several functions is resolved by exact parameter types (#309 round 7).
#include "compiler/check/BodyChecker.h"
#include "compiler/check/NumericRules.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

CallChecker::CallChecker(BodyChecker &check)
    : CheckerPart(check.context()), check_(check), types_(check.types), uses_(check.uses),
      standard_(check.standard) {}

Ty CallChecker::checkCall(const SyntaxNode &node) {
    const SyntaxNode &callee = *node.children[0];
    if (callee.kind == NodeKind::Super)
        return check_.members.checkSuperCall(node);
    if (callee.kind != NodeKind::Name) {
        report(DiagnosticCode::NotSupportedYet, callee,
               "only direct calls of named functions are supported yet");
        return Ty::Error;
    }
    if (!body_.spawning && check_.threads.rejectTransferKeywords(node))
        return Ty::Error;
    body_.spawning = false; // only for this call, not for calls inside its arguments
    std::string name(callee.text);
    if (!callee.children.empty())
        return checkWrittenTypeArguments(node);
    // a function-typed parameter shadows a function of the same name (DECISIONS.md L-5.3)
    const Symbol *local = check_.scopes.resolveName(callee, name, false);
    if (local != nullptr && local->type.is(TyKind::Function))
        return checkLocalCall(node, *local);
    if (name == "print")
        return checkPrint(node);
    if (name == "Error" && module_->functions.count(name) == 0) // the built-in Error
        return checkErrorCall(node);
    if (name == "weak" && module_->functions.count(name) == 0) // the built-in weak(x)
        return checkWeakCall(node);
    auto it = module_->functions.find(name);
    if (it == module_->functions.end() && local != nullptr) {
        report(DiagnosticCode::UndefinedFunction, callee,
               "`" + name + "` is not a function, it has type " + tyName(local->type));
        for (size_t i = 1; i < node.children.size(); ++i)
            argumentType(*node.children[i]);
        return Ty::Error;
    }
    if (it == module_->functions.end()) {
        if (FunctionInfo *primitive =
                standard_.findPrimitive(name)) // hidden primitive (DECISIONS.md K-78)
            return checkPrimitiveCall(node, *primitive);
        report(DiagnosticCode::UndefinedFunction, callee, "unknown function `" + name + "`");
        for (size_t i = 1; i < node.children.size(); ++i)
            argumentType(*node.children[i]);
        return Ty::Error;
    }
    if (it->second.size() > 1)
        return checkOverloadedCall(node, it->second);
    FunctionInfo &target = *it->second.front();
    if (!target.typeParameters.empty()) { // DECISIONS.md L-7.7
        Ty result = checkGenericCall(node, target);
        if (result != Ty::Error)
            uses_.recordCallTarget(node, target);
        return result;
    }
    if (!checkArguments(node, target))
        return Ty::Error;
    uses_.recordCallTarget(node, target);
    return target.returnType;
}

// Arguments against one known function. A variadic function (DECISIONS.md L-4.7) takes its fixed
// parameters, then any number of arguments of the element type. False: a wrong argument count
// (the call has no type then); a type mismatch is reported and the call keeps its type.
bool CallChecker::checkArguments(const SyntaxNode &node, const FunctionInfo &target) {
    size_t count = node.children.size() - 1;
    size_t fixed = target.parameters.size() - (target.variadic ? 1 : 0);
    if (target.variadic ? count < fixed : count != fixed) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "function `" + target.name + "` takes " + (target.variadic ? "at least " : "") +
                   std::to_string(fixed) + " argument(s), found " + std::to_string(count));
        for (size_t i = 1; i < node.children.size(); ++i)
            argumentType(*node.children[i]);
        return false;
    }
    for (size_t i = 0; i < count; ++i) {
        const SyntaxNode &argument = *node.children[i + 1];
        if (argument.kind == NodeKind::SpreadArgument) {
            checkSpread(argument, target, count);
            continue;
        }
        Ty expected = i < fixed ? target.parameters[i] : target.parameters.back().element();
        if (compilerMutation() == 75 && i >= fixed) // mutation 75: extra arguments are not checked
            expected = Ty::Error;
        if (expected == Ty::Error)
            context_.expectUnknown(argument);
        Ty actual = checkArgumentValue(argument, expected);
        if (actual == Ty::Error || expected == Ty::Error || types_.accepts(expected, actual))
            continue;
        bool wholeArray = i >= fixed && actual == target.parameters.back();
        report(DiagnosticCode::TypeMismatch, argument,
               "argument " + std::to_string(i + 1) + " of `" + target.name + "`: expected " +
                   tyName(expected) + ", found " + tyName(actual),
               wholeArray ? "pass `...` before the array to spread it" : "");
    }
    return true;
}

// The type of an argument without context (a bare literal is int / double); for `...array` the
// array's type. Used where the target is not known yet.
Ty CallChecker::argumentType(const SyntaxNode &argument) {
    if (argument.kind != NodeKind::SpreadArgument)
        return checkArgumentValue(argument, Ty::Error);
    return record(argument, check_.expressions.checkValue(*argument.children[0], Ty::Error));
}

// The candidate whose parameter count fits `count` arguments, null when several or none do.
const FunctionInfo *CallChecker::onlyCandidateFor(size_t count,
                                                  const std::vector<FunctionInfo *> &overloads) {
    const FunctionInfo *only = nullptr;
    for (const FunctionInfo *candidate : overloads) {
        size_t parameters = candidate->parameters.size();
        bool fits = candidate->variadic ? count + 1 >= parameters : count == parameters;
        if (fits && only != nullptr)
            return nullptr;
        if (fits)
            only = candidate;
    }
    return compilerMutation() == 385 ? nullptr : only; // mutation 385: literals get no context
}

Ty CallChecker::parameterAt(const FunctionInfo &function, size_t index) {
    bool extra = function.variadic && index + 1 >= function.parameters.size();
    return extra ? function.parameters.back().element() : function.parameters[index];
}

// The type of parameter `index` when every overload that has one gives the same; else error.
Ty CallChecker::sharedParameter(const std::vector<FunctionInfo *> &overloads, size_t index) {
    Ty shared = Ty::Error;
    for (const FunctionInfo *candidate : overloads) {
        if (candidate->variadic)
            return Ty::Error;
        if (index >= candidate->parameters.size())
            continue;
        // mutation 410: the first candidate decides
        if (shared != Ty::Error && shared != candidate->parameters[index] &&
            compilerMutation() != 410)
            return Ty::Error;
        if (shared == Ty::Error)
            shared = candidate->parameters[index];
    }
    return shared;
}

// A call of an overloaded name (#309 round 7): exactly one candidate must accept exactly the types
// of the arguments. Where the argument count alone picks the candidate, a number or array literal
// takes its type from that parameter; an array literal also takes the type all candidates agree
// on. Everything else is typed without context (a bare literal is int / double).
Ty CallChecker::checkOverloadedCall(const SyntaxNode &node,
                                    const std::vector<FunctionInfo *> &overloads) {
    std::string name(node.children[0]->text);
    std::vector<Ty> arguments;
    bool spread = false;
    const FunctionInfo *only = onlyCandidateFor(node.children.size() - 1, overloads);
    for (size_t i = 1; i < node.children.size(); ++i) {
        const SyntaxNode &argument = *node.children[i];
        bool array = argument.kind == NodeKind::ArrayLiteral;
        if (array || (only != nullptr && isLiteralLike(argument)))
            arguments.push_back(
                checkArgumentValue(argument, only != nullptr ? parameterAt(*only, i - 1)
                                                             : sharedParameter(overloads, i - 1)));
        else
            arguments.push_back(argumentType(argument));
        spread = spread || node.children[i]->kind == NodeKind::SpreadArgument;
    }
    for (Ty argument : arguments)
        if (argument == Ty::Error)
            return Ty::Error;
    if (spread && arguments.size() != 1 && compilerMutation() != 74) { // mutation 74
        report(DiagnosticCode::InvalidVariadic, node,
               "a spread argument `...array` must be the only argument of the call");
        return Ty::Error;
    }
    std::vector<FunctionInfo *> matches;
    for (FunctionInfo *candidate : overloads) {
        bool same = acceptsArguments(*candidate, arguments, spread);
        if (compilerMutation() == 63 && candidate->parameters.size() == arguments.size())
            same = true; // mutation 63: any candidate with the right count is taken
        if (same)
            matches.push_back(candidate);
    }
    std::string called = name + "(";
    for (size_t i = 0; i < arguments.size(); ++i)
        called += (i == 0 ? "" : ", ") + std::string(spread ? "..." : "") + tyName(arguments[i]);
    called += ")";
    std::string available;
    for (const FunctionInfo *candidate : overloads)
        available += (available.empty() ? "" : ", ") + signatureOf(*candidate);
    if (matches.empty()) {
        report(DiagnosticCode::NoMatchingOverload, node,
               "no matching overload for " + called + "; available: " + available,
               "convert explicitly, for example `5 as long`");
        return Ty::Error;
    }
    if (matches.size() > 1) {
        report(DiagnosticCode::NoMatchingOverload, node,
               "ambiguous call " + called + "; candidates: " + available);
        return Ty::Error;
    }
    uses_.recordCallTarget(node, *matches.front());
    return matches.front()->returnType;
}

// `...array` against a known target: only into a variadic parameter, only as the whole call
// (#309 round 6: it is not mixed with other arguments), the array type exactly.
void CallChecker::checkSpread(const SyntaxNode &spread, const FunctionInfo &target, size_t count) {
    Ty expected = target.variadic ? target.parameters.back() : Ty::Error;
    Ty actual = record(spread, check_.expressions.checkValue(*spread.children[0], expected));
    if (!target.variadic) {
        report(DiagnosticCode::InvalidVariadic, spread,
               "`...` spreads an array only into a variadic parameter; `" + target.name +
                   "` has none");
        return;
    }
    if (count != 1 && compilerMutation() != 74) { // mutation 74: spreading is mixed
        report(DiagnosticCode::InvalidVariadic, spread,
               "a spread argument `...array` must be the only argument of the call");
        return;
    }
    if (actual != Ty::Error && !types_.accepts(expected, actual)) {
        report(DiagnosticCode::TypeMismatch, spread,
               "cannot spread " + tyName(actual) + " into `..." + target.parameterNames.back() +
                   " : " + tyName(expected) + "`");
    }
}

// Overload matching by exact types (#309 round 7). A variadic candidate (DECISIONS.md L-4.7) takes
// its fixed parameters, then any number of element-typed arguments, or a single `...array`.
bool CallChecker::acceptsArguments(const FunctionInfo &candidate, const std::vector<Ty> &arguments,
                                   bool spread) {
    if (!candidate.variadic)
        return !spread && candidate.parameters == arguments;
    size_t fixed = candidate.parameters.size() - 1;
    if (arguments.size() < fixed || (spread && arguments.size() != fixed + 1))
        return false;
    for (size_t i = 0; i < arguments.size(); ++i) {
        Ty expected = i < fixed ? candidate.parameters[i]
                      : spread  ? candidate.parameters.back()
                                : candidate.parameters.back().element();
        if (compilerMutation() == 77 && i >= fixed) // mutation 77: extras match any type
            continue;
        if (arguments[i] != expected)
            return false;
    }
    return true;
}

std::string CallChecker::signatureOf(const FunctionInfo &function) {
    std::string text = function.name + "(";
    for (size_t i = 0; i < function.parameters.size(); ++i) {
        bool spread = function.variadic && i + 1 == function.parameters.size();
        text += (i == 0 ? "" : ", ") + std::string(spread ? "..." : "") +
                tyName(function.parameters[i]);
    }
    return text + ")";
}

} // namespace saqut::compiler
