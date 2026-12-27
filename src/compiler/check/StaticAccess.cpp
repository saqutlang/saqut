// MemberChecker and CallChecker: using `static` members (DECISIONS.md K-188). They are reached as
// `Class.name` only, also inside the class; a local or a module value of the class's name wins.
#include "compiler/check/BodyChecker.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

// The class or interface `node` names, null when it names something else.
StructInfo *MemberChecker::classNamed(const SyntaxNode &node) const {
    if (node.kind != NodeKind::Name)
        return nullptr;
    std::string name(node.text);
    if (typeKeyword(name) != Ty::Error || check_.scopes.findModuleValue(name) != nullptr)
        return nullptr;
    if (check_.scopes.lookup(name) != nullptr && compilerMutation() != 1292) // mutation 1292
        return nullptr;
    for (const TypeParameterInfo *parameter : body_.typeParameters)
        if (parameter->name == name)
            return nullptr;
    auto found = module_->structs.find(name);
    if (found == module_->structs.end() || found->second->classInfo == nullptr)
        return nullptr;
    return found->second;
}

// "write `Owner.name`" for a `static` member of `type` or of a base class of it, else empty.
std::string MemberChecker::staticMemberHint(const StructInfo *type, const std::string &name) {
    for (; type != nullptr && type->classInfo != nullptr; type = type->classInfo->base) {
        const ClassInfo &details = *type->classInfo;
        if (details.staticFunctions.count(name) != 0)
            return "`" + name + "` is `static`: write `" + type->name + "." + name + "(...)`";
        if (details.staticValues.count(name) != 0)
            return "`" + name + "` is `static`: write `" + type->name + "." + name + "`";
    }
    return "";
}

void MemberChecker::reportNoStaticMember(const SyntaxNode &node, StructInfo &type) {
    std::string name(node.text);
    std::string hint = staticMemberHint(type.classInfo->base, name);
    if (hint.empty() &&
        (type.fieldIndex(name) >= 0 || TypeResolver::findMethod(&type, name) != nullptr))
        hint = "`" + name + "` belongs to an object: write `object." + name + "`";
    report(DiagnosticCode::UndefinedName, node,
           "`" + type.name + "` has no static member `" + name + "`", hint);
}

// `Class.name` that is not called: a `static const`.
std::optional<MemberSignature> MemberChecker::staticValue(const SyntaxNode &node, StructInfo &type,
                                                          bool asCall, bool writes) {
    std::string name(node.text);
    auto found = type.classInfo->staticValues.find(name);
    if (found == type.classInfo->staticValues.end()) {
        if (type.classInfo->staticFunctions.count(name) != 0)
            report(DiagnosticCode::InvalidFunctionValue, node,
                   "a named function is not a value: `" + type.name + "." + name + "`",
                   "call it with `(...)`, or wrap it in a lambda");
        else
            reportNoStaticMember(node, type);
        return std::nullopt;
    }
    const ModuleValueInfo &value = *found->second;
    if (!visible(value.access, &type) && compilerMutation() != 1293) { // mutation 1293
        report(DiagnosticCode::InvalidOperandType, node,
               "`" + name + "` is " + value.access + " to `" + type.name + "`");
        return std::nullopt;
    }
    if (asCall) {
        report(DiagnosticCode::InvalidOperandType, node,
               "`" + name + "` is not a method: remove the `(...)`");
        return std::nullopt;
    }
    program_.staticMembers.insert(&node);
    program_.valueReads[&node] = &value;
    if (!writes)
        uses_.noteRead(value, node, false);
    return MemberSignature{BuiltinMember::StaticValue, false, value.type, {}, 0};
}

// `Class.name(...)`: a call of a function named through its class.
Ty CallChecker::checkStaticCall(const SyntaxNode &node, StructInfo &type) {
    const SyntaxNode &callee = *node.children[0];
    const SyntaxNode &object = *callee.children[0];
    std::string name(callee.text);
    if (!body_.spawning && check_.threads.rejectTransferKeywords(node))
        return Ty::Error;
    body_.spawning = false;
    auto found = type.classInfo->staticFunctions.find(name);
    if (found == type.classInfo->staticFunctions.end()) {
        if (type.classInfo->staticValues.count(name) != 0)
            check_.members.staticValue(callee, type, true, false);
        else
            check_.members.reportNoStaticMember(callee, type);
        return rejectArguments(node);
    }
    const std::vector<FunctionInfo *> &overloads = found->second;
    Ty result = Ty::Error;
    if (!type.typeParameters.empty()) {
        result = checkStaticOfGeneric(node, type, *overloads.front());
    } else if (!object.children.empty()) {
        report(DiagnosticCode::TypeMismatch, object,
               "`" + type.name + "` is not generic: it takes no type arguments");
        return rejectArguments(node);
    } else if (overloads.size() > 1) {
        result = checkOverloadedCall(node, overloads);
    } else if (checkArguments(node, *overloads.front())) {
        uses_.recordCallTarget(node, *overloads.front());
        result = overloads.front()->returnType;
    }
    auto target = program_.callTargets.find(&node);
    if (target == program_.callTargets.end())
        return result;
    program_.staticMembers.insert(&callee);
    if (!check_.members.visible(target->second->access, &type) &&
        compilerMutation() != 1293) { // mutation 1293: a private static is reachable
        report(DiagnosticCode::InvalidOperandType, callee,
               "`" + name + "` is " + target->second->access + " to `" + type.name + "`");
        return Ty::Error;
    }
    return result;
}

// A generic class has no objects to take the types from: `Box<int>.empty()`.
Ty CallChecker::checkStaticOfGeneric(const SyntaxNode &node, StructInfo &type,
                                     FunctionInfo &target) {
    const SyntaxNode &object = *node.children[0]->children[0];
    size_t wanted = type.typeParameters.size();
    if (object.children.size() != wanted) {
        report(DiagnosticCode::WrongArgumentCount, object,
               "`" + type.name + "` takes " + std::to_string(wanted) + " type argument(s), found " +
                   std::to_string(object.children.size()),
               "write the types: `" + type.name + "<int>." + std::string(node.children[0]->text) +
                   "(...)`");
        return rejectArguments(node);
    }
    std::vector<Ty> written;
    for (const SyntaxNode *typeNode : object.children)
        written.push_back(types_.resolveType(*typeNode));
    for (Ty argument : written)
        if (argument == Ty::Error)
            return rejectArguments(node);
    Ty result = checkGenericCall(node, target, nullptr, &written);
    if (result != Ty::Error)
        uses_.recordCallTarget(node, target);
    return result;
}

} // namespace saqut::compiler
