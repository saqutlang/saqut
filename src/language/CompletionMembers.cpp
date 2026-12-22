// The members after a `.`: fields and methods of a struct or class, built-in members, the members
// the standard library writes for a type, enum members.
#include "compiler/BuiltinMembers.h"
#include "language/CompletionItems.h"
#include "support/CompilerMutation.h"

namespace saqut::language {

using compiler::Ty;
using compiler::TyKind;

namespace {

bool isSubclass(const compiler::StructInfo *type, const compiler::StructInfo *base) {
    while (type != nullptr && type != base)
        type = type->classInfo == nullptr ? nullptr : type->classInfo->base;
    return type != nullptr;
}

bool visible(const std::string &access, const compiler::StructInfo *owner,
             const compiler::StructInfo *from) {
    if (access == "public" || compilerMutation() == 285) // mutation 285: privates are listed
        return true;
    if (access == "private")
        return from != nullptr && from == owner;
    return from != nullptr && isSubclass(from, owner);
}

void methods(CompletionItems &items, const compiler::StructInfo *type,
             const compiler::StructInfo *from) {
    for (; type != nullptr && type->classInfo != nullptr; type = type->classInfo->base) {
        for (const auto &method : type->classInfo->methods)
            if (visible(method->access, method->owner, from) || type->classInfo->isInterface)
                items.declared(method->name, method->node, SymbolKind::Method);
        for (const compiler::StructInfo *interface : type->classInfo->interfaces)
            methods(items, interface, from);
    }
}

void structMembers(CompletionItems &items, const compiler::StructInfo &type,
                   const compiler::StructInfo *from) {
    const compiler::ClassInfo *details = type.classInfo;
    for (size_t i = 0; i < type.fields.size(); ++i)
        if (details == nullptr || i >= details->fieldAccess.size() ||
            visible(details->fieldAccess[i], details->fieldOwner[i], from))
            items.declared(type.fields[i].name, type.fields[i].node, SymbolKind::Field);
    methods(items, &type, from);
}

// A std function whose first parameter is `self` (or `type`) and fits `receiver`.
void standardMembers(CompletionItems &items, const compiler::CheckedProgram &checked, Ty receiver,
                     bool typeForm) {
    for (const auto &function : checked.program().functions) {
        if (function->parameterNames.empty() || function->typeMember != typeForm ||
            function->parameterNames[0] != (typeForm ? "type" : "self") ||
            !function->module->isStandard)
            continue;
        Ty self = function->parameters[0];
        bool generic = compiler::containsTypeParameter(self);
        if (self == receiver || (generic && self.kind() == receiver.kind()))
            items.declared(function->name, function->node, SymbolKind::Method);
    }
}

void builtin(CompletionItems &items, const std::string &name,
             const std::optional<compiler::MemberSignature> &member) {
    if (!member)
        return;
    std::string detail = compiler::tyName(member->result) + (member->isMethod ? "(...)" : "");
    items.plain(name, detail, member->isMethod ? SymbolKind::Method : SymbolKind::Field);
}

} // namespace

void valueMembers(CompletionItems &items, const compiler::CheckedProgram &checked,
                  const compiler::Probe &probe) {
    Ty base = probe.subject;
    if (base == Ty::Error)
        return;
    for (const char *name : {"length", "push", "capacity", "byteLength", "get"})
        builtin(items, name, compiler::valueMember(base, name));
    if (base.is(TyKind::Struct))
        structMembers(items, *base.structInfo(), probe.currentClass);
    else
        standardMembers(items, checked, base.unshared(), false);
}

void typeMembers(CompletionItems &items, const compiler::CheckedProgram &checked, Ty type) {
    if (type.is(TyKind::Enum)) {
        for (const frontend::SyntaxNode *member : type.enumInfo()->node->children)
            items.declared(std::string(member->text), member, SymbolKind::EnumMember);
        items.plain("from", "Result<" + compiler::tyName(type) + "> from(int)", SymbolKind::Method);
        return;
    }
    for (const char *name : {"max", "min", "create"})
        builtin(items, name, compiler::typeMember(type, name));
    standardMembers(items, checked, type, true);
}

void fieldNames(CompletionItems &items, Ty type) {
    if (!type.is(TyKind::Struct))
        return;
    for (const compiler::FieldInfo &field : type.structInfo()->fields)
        items.declared(field.name, field.node, SymbolKind::Field);
}

} // namespace saqut::language
