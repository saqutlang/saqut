// CallChecker: `name<int, string>(...)`, a generic function call with its type arguments written
// (DECISIONS.md K-157). All of them or none.
#include "compiler/check/BodyChecker.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::SyntaxNode;

// Reports, and still checks the arguments for their own errors.
Ty CallChecker::rejectTypeArguments(const SyntaxNode &node, DiagnosticCode code,
                                    const std::string &message, const std::string &hint) {
    report(code, *node.children[0], message, hint);
    for (size_t i = 1; i < node.children.size(); ++i)
        argumentType(*node.children[i]);
    return Ty::Error;
}

Ty CallChecker::checkWrittenTypeArguments(const SyntaxNode &node) {
    const SyntaxNode &callee = *node.children[0];
    std::string name(callee.text);
    size_t given = callee.children.size();
    const Symbol *local = check_.scopes.resolveName(callee, name, false);
    auto found = module_->functions.find(name);
    std::vector<FunctionInfo *> generic;
    if (local == nullptr && found != module_->functions.end())
        for (FunctionInfo *function : found->second)
            if (!function->typeParameters.empty())
                generic.push_back(function);
    if (generic.empty()) {
        if (local == nullptr && found == module_->functions.end() && name != "print" &&
            name != "Error" && name != "weak")
            return rejectTypeArguments(node, DiagnosticCode::UndefinedFunction,
                                       "unknown function `" + name + "`");
        return rejectTypeArguments(node, DiagnosticCode::TypeMismatch,
                                   "`" + name +
                                       "` is not a generic function: it takes no type arguments",
                                   "comparisons do not chain: `(a < b) == c` needs parentheses");
    }
    std::vector<Ty> written;
    for (const SyntaxNode *typeNode : callee.children)
        written.push_back(types_.resolveType(*typeNode));
    for (Ty type : written)
        if (type == Ty::Error)
            return rejectArguments(node);
    FunctionInfo *target = nullptr;
    size_t fitting = 0;
    for (FunctionInfo *function : generic)
        // mutation 972: a wrong number of type arguments is accepted
        if (function->typeParameters.size() == given || compilerMutation() == 972) {
            target = function;
            ++fitting;
        }
    if (fitting == 0)
        return rejectTypeArguments(node, DiagnosticCode::WrongArgumentCount,
                                   "`" + name + "` takes " +
                                       std::to_string(generic.front()->typeParameters.size()) +
                                       " type argument(s), found " + std::to_string(given));
    if (fitting > 1)
        return rejectTypeArguments(node, DiagnosticCode::NoMatchingOverload,
                                   "several generic functions `" + name + "` fit " +
                                       std::to_string(given) + " type argument(s)");
    Ty result = checkGenericCall(node, *target, nullptr, &written);
    if (result != Ty::Error)
        uses_.recordCallTarget(node, *target);
    return result;
}

Ty CallChecker::rejectArguments(const SyntaxNode &node) {
    for (size_t i = 1; i < node.children.size(); ++i)
        argumentType(*node.children[i]);
    return Ty::Error;
}

} // namespace saqut::compiler
