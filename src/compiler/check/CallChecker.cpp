// CallChecker: a name with several functions is resolved by exact parameter types (#309 round 7).
#include "compiler/check/BodyChecker.h"
#include "compiler/check/NumericRules.h"
#include "frontend/ForeignWordHints.h"
#include "support/CompilerMutation.h"
#include "support/EditDistance.h"

#include <algorithm>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

CallChecker::CallChecker(BodyChecker &check)
    : CheckerPart(check.context()), check_(check), types_(check.types), uses_(check.uses),
      standard_(check.standard) {}

// A C function of this file's `extern` blocks that is a few edits away from `name`.
std::string CallChecker::similarExternFunction(const std::string &name) const {
    std::string similar;
    size_t closest = 3;
    for (const auto &[candidate, functions] : module_->functions) {
        if (functions.front()->external == nullptr)
            continue;
        size_t distance = editDistance(candidate, name);
        // the smallest name among equals: the same hint on every run
        if (distance < name.size() &&
            (distance < closest || (distance == closest && candidate < similar))) {
            closest = distance;
            similar = candidate;
        }
    }
    return similar.empty() ? "" : "did you mean `" + similar + "`?";
}

// What to write for `println` or `len`; nothing when the program has that name somewhere.
std::string CallChecker::foreignFunctionCallHint(const SyntaxNode &node,
                                                 const std::string &name) const {
    for (const auto &module : program_.modules)
        if (!module->isStandard &&
            (module->functions.count(name) != 0 || module->values.count(name) != 0))
            return {};
    if (TypeResolver::findMethod(body_.currentClass, name) != nullptr)
        return {};
    bool named = node.children.size() == 2 && node.children[1]->kind == NodeKind::Name;
    return frontend::foreignCallHint(name, node.children.size() - 1,
                                     named ? node.children[1]->text : std::string_view());
}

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
        std::string hint = check_.members.staticMemberHint(body_.currentClass, name);
        if (hint.empty() && body_.staticContext &&
            TypeResolver::findMethod(body_.currentClass, name) != nullptr)
            hint = "`" + name + "` belongs to an object: write `object." + name + "(...)`";
        if (hint.empty())
            hint = foreignFunctionCallHint(node, name);
        report(DiagnosticCode::UndefinedFunction, callee, "unknown function `" + name + "`",
               hint.empty() ? similarExternFunction(name) : hint);
        for (size_t i = 1; i < node.children.size(); ++i)
            argumentType(*node.children[i]);
        return Ty::Error;
    }
    if (it->second.size() > 1)
        return checkOverloadedCall(node, it->second);
    FunctionInfo &target = *it->second.front();
    if (target.external)
        return checkExternCall(node, target);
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
               wholeArray ? "pass `...` before the array to spread it"
                          : TypeResolver::resultHint(expected, actual, check_.canPropagate()));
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

const SyntaxNode *CallChecker::compositeLiteral(const SyntaxNode &argument) {
    switch (argument.kind) {
    case NodeKind::StructLiteral:
    case NodeKind::ArrayLiteral:
        return &argument;
    case NodeKind::Paren:
    case NodeKind::MoveArgument:
    case NodeKind::CopyArgument:
    case NodeKind::ShareArgument:
        return compositeLiteral(*argument.children[0]);
    default:
        return nullptr;
    }
}

// Whether a literal of this kind can be a value of the type at all. Field names and elements are
// not looked at: choosing by them would be a guess.
bool CallChecker::canBe(const SyntaxNode &literal, Ty type) {
    if (type.is(TyKind::Optional))
        type = type.element();
    if (literal.kind == NodeKind::ArrayLiteral)
        return type.is(TyKind::Array);
    return type.is(TyKind::Struct) && type.structInfo()->classInfo == nullptr;
}

std::vector<Ty> CallChecker::narrowedArguments(const SyntaxNode &node, const FunctionInfo &function,
                                               const std::vector<Ty> &arguments) const {
    std::vector<Ty> values = arguments;
    bool fits = function.variadic ? arguments.size() + 1 >= function.parameters.size()
                                  : arguments.size() == function.parameters.size();
    for (size_t i = 0; fits && i < values.size() && i + 1 < node.children.size(); ++i)
        if (values[i].is(TyKind::Optional) && values[i] != parameterAt(function, i) &&
            check_.expressions.isNarrowedName(*node.children[i + 1]))
            values[i] = values[i].element();
    return values;
}

// The candidates left by the argument count, the types of the other arguments and the kinds of the
// literals must agree on a literal's type; otherwise it is checked without one and reported.
void CallChecker::checkDeferredLiterals(const SyntaxNode &node,
                                        const std::vector<FunctionInfo *> &overloads,
                                        std::vector<Ty> &arguments,
                                        const std::vector<size_t> &deferred, size_t receivers) {
    auto literalAt = [&](size_t i) { return compositeLiteral(*node.children[i + 1 - receivers]); };
    auto isDeferred = [&](size_t i) {
        return std::find(deferred.begin(), deferred.end(), i) != deferred.end();
    };
    std::vector<const FunctionInfo *> left;
    for (const FunctionInfo *candidate : overloads) {
        size_t parameters = candidate->parameters.size();
        bool fits = candidate->variadic ? arguments.size() + 1 >= parameters
                                        : arguments.size() == parameters;
        for (size_t i = 0; fits && i < arguments.size(); ++i) {
            if (isDeferred(i))
                fits = canBe(*literalAt(i), parameterAt(*candidate, i));
            else if (arguments[i] != Ty::Error &&
                     compilerMutation() != 965) // mutation 965: the other arguments do not count
                fits = arguments[i] == parameterAt(*candidate, i);
        }
        if (fits)
            left.push_back(candidate);
    }
    if (left.empty()) // again with the values of the narrowed names (K-194)
        for (const FunctionInfo *candidate : overloads) {
            std::vector<Ty> values = narrowedArguments(node, *candidate, arguments);
            bool fits = values != arguments;
            for (size_t i = 0; fits && i < values.size(); ++i)
                fits = isDeferred(i) ? canBe(*literalAt(i), parameterAt(*candidate, i))
                                     : values[i] == parameterAt(*candidate, i);
            if (fits)
                left.push_back(candidate);
        }
    std::vector<Ty> expected;
    for (size_t i : deferred) {
        Ty only = left.empty() ? Ty::Error : parameterAt(*left.front(), i);
        for (const FunctionInfo *candidate : left)
            // mutation 966: the first candidate decides
            if (parameterAt(*candidate, i) != only && compilerMutation() != 966)
                only = Ty::Error;
        expected.push_back(only);
    }
    for (size_t k = 0; k < deferred.size(); ++k) {
        size_t i = deferred[k];
        Ty actual = checkArgumentValue(*node.children[i + 1 - receivers], expected[k]);
        bool accepted =
            actual != Ty::Error && expected[k] != Ty::Error && types_.accepts(expected[k], actual);
        arguments[i] = accepted ? expected[k] : actual;
    }
}

// A call of an overloaded name (#309 round 7): exactly one candidate must accept exactly the types
// of the arguments. Where the argument count alone picks the candidate, a number or array literal
// takes its type from that parameter; an array literal also takes the type all candidates agree
// on. A struct or array literal that has no type yet waits for the other arguments
// (checkDeferredLiterals). Everything else is typed without context (a bare literal is int /
// double).
Ty CallChecker::checkOverloadedCall(const SyntaxNode &node,
                                    const std::vector<FunctionInfo *> &overloads) {
    // `Class.name` of a static function, else the name as written (an import may rename it)
    std::string name(node.children[0]->kind == NodeKind::Member ? overloads.front()->name
                                                                : node.children[0]->text);
    std::vector<Ty> arguments;
    std::vector<size_t> deferred, wide;
    bool spread = false;
    for (size_t i = 1; i < node.children.size(); ++i)
        spread = spread || node.children[i]->kind == NodeKind::SpreadArgument;
    const FunctionInfo *only = onlyCandidateFor(node.children.size() - 1, overloads);
    for (size_t i = 1; i < node.children.size(); ++i) {
        const SyntaxNode &argument = *node.children[i];
        const SyntaxNode *literal = compositeLiteral(argument);
        bool array = argument.kind == NodeKind::ArrayLiteral;
        Ty given = only != nullptr ? parameterAt(*only, i - 1)
                   : array         ? sharedParameter(overloads, i - 1)
                                   : Ty::Error;
        if (literal != nullptr && given == Ty::Error && !spread) {
            deferred.push_back(i - 1);
            arguments.push_back(Ty::Error);
        } else if (only == nullptr && !spread && isWideLiteral(argument)) {
            wide.push_back(i - 1);
            arguments.push_back(Ty::Error);
        } else if (array || (only != nullptr && (literal != nullptr || isLiteralLike(argument)))) {
            arguments.push_back(checkArgumentValue(argument, given));
        } else {
            arguments.push_back(argumentType(argument));
        }
    }
    if (!wide.empty() && !checkWideLiterals(node, overloads, arguments, wide, 0))
        return Ty::Error;
    if (!deferred.empty())
        checkDeferredLiterals(node, overloads, arguments, deferred, 0);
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
    // No candidate takes the declared types: try the values of the narrowed names (K-194)
    if (matches.empty() && !spread && compilerMutation() != 1451) {
        std::vector<Ty> chosen;
        for (FunctionInfo *candidate : overloads) {
            std::vector<Ty> values = narrowedArguments(node, *candidate, arguments);
            if (values != arguments && acceptsArguments(*candidate, values, spread)) {
                matches.push_back(candidate);
                chosen = std::move(values);
            }
        }
        if (matches.size() == 1)
            for (size_t i = 0; i < chosen.size(); ++i)
                if (chosen[i] != arguments[i])
                    check_.expressions.demand(*node.children[i + 1], arguments[i]);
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

std::string CallChecker::signatureOf(const FunctionInfo &function, size_t skipped) {
    std::string text = function.name + "(";
    for (size_t i = skipped; i < function.parameters.size(); ++i) {
        bool spread = function.variadic && i + 1 == function.parameters.size();
        text += (i == skipped ? "" : ", ") + std::string(spread ? "..." : "") +
                tyName(function.parameters[i]);
    }
    return text + ")";
}

} // namespace saqut::compiler
