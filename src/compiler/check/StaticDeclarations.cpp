// ModuleDeclarer: the `static` members of a class (DECISIONS.md K-188). A `static` function is an
// ordinary function named `Class.name`, a `static const` an ordinary module const of that name;
// neither has a receiver, is inherited or is overridden. They are declared where the class stands,
// so consts are initialized in source order (L-11.3).
#include "compiler/check/InferredType.h"
#include "compiler/check/ModuleDeclarer.h"
#include "compiler/check/TypeDeclarer.h"
#include "compiler/check/TypeResolver.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

// The object member `name` of the class or of one of its base classes would be confused with.
bool hasObjectMember(StructInfo &info, const std::string &name) {
    return info.fieldIndex(name) >= 0 || TypeResolver::findMethod(&info, name) != nullptr;
}

} // namespace

void ModuleDeclarer::declareStaticMembers(const SyntaxNode &node) {
    auto found = module_->structs.find(std::string(node.text));
    if (found == module_->structs.end() || found->second->node != &node)
        return; // a second class of this name (reported)
    StructInfo &info = *found->second;
    TypeDeclarer::ClassMembers members;
    TypeDeclarer::collectMembers(node, "", members);
    for (const auto &[member, access] : members) {
        if (member->modifier != "static")
            continue;
        std::string level = access.empty() ? "private" : access;
        if (member->kind == NodeKind::Method &&
            member->children[0]->kind != NodeKind::Missing) // a constructor is reported
            declareStaticFunction(info, *member, level);
        else if (member->kind == NodeKind::Const)
            for (const SyntaxNode *declarator : member->children)
                declareStaticConst(info, *declarator, level);
    }
}

void ModuleDeclarer::declareStaticFunction(StructInfo &info, const SyntaxNode &member,
                                           const std::string &access) {
    std::string name(member.text);
    if (name.empty())
        return;
    if (member.children[2]->kind == NodeKind::Missing) {
        report(DiagnosticCode::TypeMismatch, member, "the function `" + name + "` needs a body");
        return;
    }
    ClassInfo &details = *info.classInfo;
    if ((hasObjectMember(info, name) && compilerMutation() != 1291) || // mutation 1291
        details.staticValues.count(name) != 0) {
        report(DiagnosticCode::DuplicateDeclaration, member,
               "`" + name + "` is already a member of `" + info.name + "`",
               "a `static` member needs a name of its own");
        return;
    }
    std::unique_ptr<FunctionInfo> function = resolveSignature(member, info.typeParameters);
    function->name = info.name + "." + name;
    function->staticOf = &info;
    function->access = access;
    std::vector<FunctionInfo *> &overloads = details.staticFunctions[name];
    if (!fitsOverloads(*function, overloads, member))
        return;
    function->overloadIndex = overloads.size();
    overloads.push_back(function.get());
    program_.functions.push_back(std::move(function));
}

void ModuleDeclarer::declareStaticConst(StructInfo &info, const SyntaxNode &declarator,
                                        const std::string &access) {
    std::string name(declarator.text);
    if (name.empty() || declarator.children.empty())
        return; // the parser reported it
    ClassInfo &details = *info.classInfo;
    if (!info.typeParameters.empty()) {
        report(DiagnosticCode::NotSupportedYet, declarator,
               "a generic class cannot have a `static const`",
               "declare the `const` at file level");
        return;
    }
    if (hasObjectMember(info, name) || details.staticValues.count(name) != 0 ||
        details.staticFunctions.count(name) != 0) {
        report(DiagnosticCode::DuplicateDeclaration, declarator,
               "`" + name + "` is already a member of `" + info.name + "`",
               "a `static` member needs a name of its own");
        return;
    }
    ModuleValueInfo &value = createModuleValue(declarator, info.name + "." + name, true);
    value.staticOf = &info;
    value.access = access;
    details.staticValues[name] = &value;
}

} // namespace saqut::compiler
