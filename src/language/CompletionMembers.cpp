// The members after a `.`: fields and methods of a struct or class, built-in members, the members
// the standard library writes for a type, enum members.
#include "compiler/BuiltinMembers.h"
#include "compiler/check/TypeResolver.h"
#include "language/CompletionItems.h"
#include "support/CompilerMutation.h"

namespace saqut::language {

using compiler::Ty;
using compiler::TyKind;

namespace {

bool visible(const std::string &access, const compiler::StructInfo *owner,
             const compiler::StructInfo *from) {
    if (access == "public" || compilerMutation() == 285) // mutation 285: privates are listed
        return true;
    return compiler::TypeResolver::memberVisible(access, owner, from);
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

// A field of a built-in struct has no declaration to show: its type is the detail.
void field(CompletionItems &items, const compiler::FieldInfo &info) {
    if (info.node != nullptr) {
        items.declared(info.name, info.node, SymbolKind::Field);
        return;
    }
    bool written = info.name == "stack"; // kept as a list, read as its text (K-169)
    items.plain(info.name, compiler::tyName(written ? Ty::String : info.type), SymbolKind::Field);
}

void structMembers(CompletionItems &items, const compiler::StructInfo &type,
                   const compiler::StructInfo *from) {
    const compiler::ClassInfo *details = type.classInfo;
    for (size_t i = 0; i < type.fields.size(); ++i)
        if (details == nullptr || i >= details->fieldAccess.size() ||
            visible(details->fieldAccess[i], details->fieldOwner[i], from))
            field(items, type.fields[i]);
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
    std::string detail = member->isMethod
                             ? compiler::writtenMember(*member, name, member->parameters.size())
                             : compiler::tyName(member->result);
    items.plain(name, detail, member->isMethod ? SymbolKind::Method : SymbolKind::Field,
                member->summary);
}

// The members of one type, not looking into an opt.
void ownMembers(CompletionItems &items, const compiler::CheckedProgram &checked, Ty base,
                const compiler::StructInfo *from);

} // namespace

// Whether `new name(...)` is allowed in the body of class `from`: the list after `new` hides what
// it would reject, like the members after a `.`.
bool canConstruct(const compiler::ModuleScope &module, const std::string &name,
                  const compiler::StructInfo *from) {
    auto found = module.structs.find(name);
    if (found == module.structs.end() || found->second->classInfo == nullptr ||
        compilerMutation() == 617) // mutation 617: every class is offered after `new`
        return true;
    return visible(found->second->classInfo->constructorAccess, found->second, from);
}

// Whether an opt of this type has a `toString` (the common cases; the checker has the last word).
bool hasText(Ty type) {
    if (type.is(TyKind::Optional))
        return hasText(type.element());
    if (type.is(TyKind::Struct))
        return type.structInfo()->classInfo != nullptr &&
               compiler::TypeResolver::findMethod(type.structInfo(), "toString") != nullptr;
    return compiler::isNumericTy(type) || type == Ty::Bool || type == Ty::String ||
           type.is(TyKind::Enum) || type.is(TyKind::Array);
}

void valueMembers(CompletionItems &items, const compiler::CheckedProgram &checked,
                  const compiler::Probe &probe) {
    Ty base = probe.subject;
    ownMembers(items, checked, base, probe.currentClass);
    // The editor also offers what an opt or a Result holds, though the checker refuses it there:
    // the user picks the member first and takes the value out after. mutation 1431: its own only
    while (compiler::holdsValue(base) && compilerMutation() != 1431) {
        base = base.element();
        ownMembers(items, checked, base, probe.currentClass); // a name listed once stays
    }
}

namespace {

void ownMembers(CompletionItems &items, const compiler::CheckedProgram &checked, Ty base,
                const compiler::StructInfo *from) {
    // a mutex has no members (MemberChecker); mutation 1118: they are offered
    if (base == Ty::Error || (compiler::isMutexTy(base) && compilerMutation() != 1118))
        return;
    if (base.is(TyKind::Struct) && base.structInfo()->externHandle) { // its field has no name
        if (base.structInfo()->closer != nullptr)
            builtin(items, "close", compiler::foreignCloseMember());
        return;
    }
    for (const char *name : {"length", "push", "capacity", "byteLength", "get"})
        builtin(items, name, compiler::valueMember(base, name));
    bool optionalText = base.is(TyKind::Optional) && hasText(base.element());
    if (base.is(TyKind::Enum) || optionalText)
        builtin(items, "toString", compiler::textMember());
    if (base.is(TyKind::Struct))
        structMembers(items, *base.structInfo(), from);
    // std gives its own structs members (`connection.read(max)`); mutation 824
    if (!base.is(TyKind::Struct) || compilerMutation() != 824)
        standardMembers(items, checked, base.unshared(), false);
}

} // namespace

void typeMembers(CompletionItems &items, const compiler::CheckedProgram &checked, Ty type) {
    if (type.is(TyKind::Enum)) {
        const compiler::EnumInfo &info = *type.enumInfo();
        if (info.node != nullptr)
            for (const frontend::SyntaxNode *member : info.node->children)
                items.declared(std::string(member->text), member, SymbolKind::EnumMember);
        else // the built-in `ErrorType`
            for (const auto &member : info.members)
                items.plain(member.name, info.name, SymbolKind::EnumMember);
        builtin(items, "from", compiler::enumFromMember(type));
        return;
    }
    for (const char *name : {"max", "min", "create"})
        builtin(items, name, compiler::typeMember(type, name));
    standardMembers(items, checked, type, true);
}

void staticMembers(CompletionItems &items, const compiler::Probe &probe) {
    const compiler::StructInfo &type = *probe.subject.structInfo();
    for (const auto &[name, functions] : type.classInfo->staticFunctions)
        for (const compiler::FunctionInfo *function : functions)
            if (visible(function->access, &type, probe.currentClass)) {
                items.declared(name, function->node, SymbolKind::Method);
                break; // overloads are one entry
            }
    for (const auto &[name, value] : type.classInfo->staticValues)
        if (visible(value->access, &type, probe.currentClass))
            items.declared(name, value->node, SymbolKind::Constant);
}

void fieldNames(CompletionItems &items, Ty type) {
    if (!type.is(TyKind::Struct))
        return;
    for (const compiler::FieldInfo &info : type.structInfo()->fields)
        // the program records the `stack` of an Error: a literal cannot give it
        if (info.node != nullptr || info.name != "stack")
            field(items, info);
}

} // namespace saqut::language
