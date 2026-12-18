// Type checker: what only the standard library (std/*.sqt) may do (DECISIONS.md K-73, K-78).
//  - A function whose first parameter is named `self` is a member of that parameter's type:
//    `s.byteCount()` calls `byteCount(s)`. Such a member is looked up before the built-in table.
//    In any other file the form is an error (methods outside a class are parked).
//  - A hidden primitive `__name` is a C++ runtime function; calling it outside std/ is an error.
#include "compiler/CompilerMutation.h"
#include "compiler/TypeChecker.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::SyntaxNode;

// The table of hidden primitives (K-73: only decimal text conversion and the probe below).
// `__probe` is for the tests of the mechanism: it returns n + 1 (rt_primitive_probe).
static const FunctionInfo *primitiveTable(std::vector<std::unique_ptr<FunctionInfo>> &storage) {
    if (storage.empty()) {
        auto add = [&](const char *name, const char *symbol, Ty result,
                       std::vector<Ty> parameters) {
            auto info = std::make_unique<FunctionInfo>();
            info->name = name;
            info->externName = symbol;
            info->primitive = true;
            info->returnType = result;
            info->parameters = parameters;
            info->parameterNames.assign(parameters.size(), "value");
            info->assignedParameters.assign(parameters.size(), false);
            info->capturedParameters.assign(parameters.size(), false);
            storage.push_back(std::move(info));
        };
        add("__probe", "rt_primitive_probe", Ty::Long, {Ty::Long});
    }
    return storage.front().get();
}

FunctionInfo *TypeChecker::findPrimitive(const std::string &name) {
    primitiveTable(program_.primitives);
    for (auto &primitive : program_.primitives)
        if (primitive->name == name)
            return primitive.get();
    return nullptr;
}

Ty TypeChecker::checkPrimitiveCall(const SyntaxNode &node, FunctionInfo &primitive) {
    if (!module_->isStandard && compilerMutation() != 124) { // mutation 124: any file may call it
        report(DiagnosticCode::UndefinedFunction, *node.children[0],
               "`" + primitive.name + "` is a hidden primitive of the standard library",
               "only files under std/ can call it");
        for (size_t i = 1; i < node.children.size(); ++i)
            argumentType(*node.children[i]);
        return Ty::Error;
    }
    if (!checkArguments(node, primitive))
        return Ty::Error;
    recordCallTarget(node, primitive);
    return primitive.returnType;
}

// Called by declareFunction for a function whose first parameter is `self`. False: it was an error
// and the function must not be registered. A member is registered under its name only in
// standardMembers_ (not in the module's function table): it is neither imported nor called by name.
bool TypeChecker::declareStandardMember(FunctionInfo &info, const SyntaxNode &node) {
    const SyntaxNode &parameter = *node.children[1]->children[0];
    if (!module_->isStandard && compilerMutation() != 125) { // mutation 125: any file may do it
        report(DiagnosticCode::NotSupportedYet, parameter,
               "a first parameter named `self` defines a member of its type, which only the "
               "standard library (std/) may do",
               "methods outside a class are not supported yet");
        return false;
    }
    if (!info.exported) {
        report(DiagnosticCode::InvalidExport, node, "a member `" + info.name + "` must be exported",
               "write `export` before the function");
        return false;
    }
    if (info.variadic || !info.typeParameters.empty()) {
        report(DiagnosticCode::NotSupportedYet, node, "a member cannot be generic or variadic yet");
        return false;
    }
    std::vector<FunctionInfo *> &members = standardMembers_[info.name];
    for (const FunctionInfo *existing : members)
        if (existing->parameters == info.parameters) {
            report(DiagnosticCode::DuplicateDeclaration, node,
                   "member `" + info.name + "` is already defined for " +
                       tyName(info.parameters[0]));
            return false;
        }
    info.overloadIndex = members.size();
    members.push_back(&info);
    return true;
}

// The std member `name` of a value of type `receiver`, null if there is none.
FunctionInfo *TypeChecker::standardMemberFor(Ty receiver, const std::string &name) {
    auto found = standardMembers_.find(name);
    if (found == standardMembers_.end())
        return nullptr;
    for (FunctionInfo *member : found->second)
        if (member->parameters[0] == receiver)
            return member;
    return nullptr;
}

} // namespace saqut::compiler
