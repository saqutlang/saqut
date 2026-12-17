// Type checker: calls (issue #312, overloads #309 round 7). `print` is a builtin; a name with
// several functions is resolved by exact parameter types.
#include "compiler/CompilerMutation.h"
#include "compiler/TypeChecker.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

Ty TypeChecker::checkPrint(const SyntaxNode &node) {
    size_t argumentCount = node.children.size() - 1;
    if (argumentCount != 1) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "print takes exactly one argument, found " + std::to_string(argumentCount),
               "available: print(string), print(int)");
        for (size_t i = 1; i < node.children.size(); ++i)
            checkValue(*node.children[i], Ty::Error);
        return Ty::Error;
    }
    Ty type = checkValue(*node.children[1], Ty::Error);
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

// A call of an overloaded name (#309 round 7): the arguments are typed without context (a bare
// literal is int / double), then exactly one candidate must have exactly these parameter types.
Ty TypeChecker::checkOverloadedCall(const SyntaxNode &node,
                                    const std::vector<FunctionInfo *> &overloads) {
    std::string name(node.children[0]->text);
    std::vector<Ty> arguments;
    for (size_t i = 1; i < node.children.size(); ++i)
        arguments.push_back(checkValue(*node.children[i], Ty::Error));
    for (Ty argument : arguments)
        if (argument == Ty::Error)
            return Ty::Error;
    std::vector<FunctionInfo *> matches;
    for (FunctionInfo *candidate : overloads) {
        bool same = candidate->parameters == arguments;
        if (compilerMutation() == 63 && candidate->parameters.size() == arguments.size())
            same = true; // mutation 63: any candidate with the right count is taken
        if (same)
            matches.push_back(candidate);
    }
    auto signature = [&](const std::vector<Ty> &types) {
        std::string text = name + "(";
        for (size_t i = 0; i < types.size(); ++i)
            text += (i == 0 ? "" : ", ") + tyName(types[i]);
        return text + ")";
    };
    std::string available;
    for (const FunctionInfo *candidate : overloads)
        available += (available.empty() ? "" : ", ") + signature(candidate->parameters);
    if (matches.empty()) {
        report(DiagnosticCode::NoMatchingOverload, node,
               "no matching overload for " + signature(arguments) + "; available: " + available,
               "convert explicitly, for example `5 as long`");
        return Ty::Error;
    }
    if (matches.size() > 1) {
        report(DiagnosticCode::NoMatchingOverload, node,
               "ambiguous call " + signature(arguments) + "; candidates: " + available);
        return Ty::Error;
    }
    program_.callTargets[&node] = matches.front();
    return matches.front()->returnType;
}

Ty TypeChecker::checkCall(const SyntaxNode &node) {
    const SyntaxNode &callee = *node.children[0];
    if (callee.kind != NodeKind::Name) {
        report(DiagnosticCode::NotSupportedYet, callee,
               "only direct calls of named functions are supported yet");
        return Ty::Error;
    }
    for (size_t i = 1; i < node.children.size(); ++i) {
        NodeKind kind = node.children[i]->kind;
        if (kind == NodeKind::MoveArgument || kind == NodeKind::CopyArgument) {
            report(DiagnosticCode::NotSupportedYet, *node.children[i],
                   "`move`/`copy` arguments are not supported yet");
            return Ty::Error;
        }
    }
    std::string name(callee.text);
    if (name == "print")
        return checkPrint(node);
    if (name == "Error" && module_->functions.count(name) == 0) // the built-in Error
        return checkErrorCall(node);
    auto it = module_->functions.find(name);
    if (it == module_->functions.end()) {
        report(DiagnosticCode::UndefinedFunction, callee, "unknown function `" + name + "`");
        for (size_t i = 1; i < node.children.size(); ++i)
            checkValue(*node.children[i], Ty::Error);
        return Ty::Error;
    }
    if (it->second.size() > 1)
        return checkOverloadedCall(node, it->second);
    FunctionInfo &target = *it->second.front();
    size_t argumentCount = node.children.size() - 1;
    if (argumentCount != target.parameters.size()) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "function `" + name + "` takes " + std::to_string(target.parameters.size()) +
                   " argument(s), found " + std::to_string(argumentCount));
        for (size_t i = 1; i < node.children.size(); ++i)
            checkValue(*node.children[i], Ty::Error);
        return Ty::Error;
    }
    for (size_t i = 0; i < argumentCount; ++i) {
        Ty expected = target.parameters[i];
        Ty actual = checkValue(*node.children[i + 1], expected);
        if (actual != Ty::Error && expected != Ty::Error && !accepts(expected, actual))
            report(DiagnosticCode::TypeMismatch, *node.children[i + 1],
                   "argument " + std::to_string(i + 1) + " of `" + name + "`: expected " +
                       tyName(expected) + ", found " + tyName(actual));
    }
    program_.callTargets[&node] = &target;
    return target.returnType;
}

} // namespace saqut::compiler
