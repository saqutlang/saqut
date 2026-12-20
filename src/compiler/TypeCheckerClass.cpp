// Type checker: class and interface declarations (DECISIONS.md L-7.5-7.9, DECISIONS.md K-42). A class
// is a StructInfo with a ClassInfo: a reference type whose fields start with its base class's
// fields. Methods are non-virtual by default; `virtual` opens a slot in the class's function
// table, `override` replaces a base slot; hiding a base method without them is an error. An
// interface lists bodiless methods; a class that implements it must have each one, public, with
// the same signature (its own or inherited).
#include "compiler/CompilerMutation.h"
#include "compiler/TypeChecker.h"

namespace saqut::compiler {

bool isWeakTarget(Ty type) {
    return type.is(TyKind::Struct) && type.structInfo()->classInfo != nullptr &&
           !type.structInfo()->classInfo->isInterface;
}


using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

void TypeChecker::declareClass(const SyntaxNode &node) {
    std::string name(node.text);
    if (name.empty())
        return; // the parser reported the missing name
    if (module_->structs.count(name) != 0 || module_->enums.count(name) != 0 ||
        typeKeyword(name) != Ty::Error) {
        report(DiagnosticCode::DuplicateDeclaration, node,
               "type `" + name + "` is already defined");
        return;
    }
    auto info = std::make_unique<StructInfo>();
    auto details = std::make_unique<ClassInfo>();
    details->isInterface = node.kind == NodeKind::Interface;
    info->name = name;
    info->node = &node;
    info->acyclic = node.acyclic;
    info->module = module_;
    info->classInfo = details.get();
    info->typeParameters = declareTypeParameters(typeParameterList(node));
    module_->structs[name] = info.get();
    program_.structs.push_back(std::move(info));
    program_.classes.push_back(std::move(details));
}

// The members of a class in source order, a group's members with the group's access level.
static void collectMembers(const SyntaxNode &node, std::string_view access,
                           std::vector<std::pair<const SyntaxNode *, std::string>> &out) {
    for (const SyntaxNode *child : node.children) {
        if (child->kind == NodeKind::MemberGroup) {
            collectMembers(*child, child->access, out);
            continue;
        }
        if (child->kind != NodeKind::Field && child->kind != NodeKind::Method)
            continue;
        std::string level(access.empty() ? child->access : access);
        out.push_back({child, level.empty() ? "private" : level});
    }
}

bool TypeChecker::isSubclassOf(const StructInfo *type, const StructInfo *base) {
    for (const StructInfo *x = type; x != nullptr;
         x = x->classInfo != nullptr ? x->classInfo->base : nullptr)
        if (x == base)
            return true;
    return false;
}

bool TypeChecker::implementsInterface(const StructInfo *type, const StructInfo *interface) {
    for (const StructInfo *x = type; x != nullptr && x->classInfo != nullptr;
         x = x->classInfo->base)
        for (const StructInfo *declared : x->classInfo->interfaces)
            if (declared == interface)
                return true;
    return false;
}

MethodInfo *TypeChecker::findMethod(const StructInfo *type, const std::string &name) {
    for (const StructInfo *x = type; x != nullptr && x->classInfo != nullptr;
         x = x->classInfo->base)
        for (const auto &method : x->classInfo->methods)
            if (method->name == name)
                return method.get();
    return nullptr;
}

// Base first (fields and methods depend on it); a class that reaches itself is an error.
void TypeChecker::resolveClass(StructInfo &info) {
    ClassInfo &details = *info.classInfo;
    if (details.state == 2)
        return;
    if (details.state == 1) {
        report(DiagnosticCode::TypeMismatch, *info.node,
               "`" + info.name + "` extends itself through its base classes");
        return;
    }
    details.state = 1;
    ModuleScope *outer = module_;
    std::vector<TypeParameterInfo *> outerParameters = typeParameters_;
    module_ = info.module;
    typeParameters_ = info.typeParameters;
    resolveClassHeader(info);
    typeParameters_ = info.typeParameters; // resolving the base may have changed them
    if (details.base != nullptr && details.base->classInfo->state == 2) {
        const StructInfo &base = *details.base;
        info.acyclic = info.acyclic || (base.acyclic && compilerMutation() != 162); // mutation 162: no inheritance // a subclass inherits the qualifier
        info.fields = base.fields;
        details.fieldAccess = base.classInfo->fieldAccess;
        details.fieldOwner = base.classInfo->fieldOwner;
        details.fieldDefaults.assign(base.fields.size(), nullptr); // the base constructor sets them
    }
    std::vector<std::pair<const SyntaxNode *, std::string>> members;
    collectMembers(*info.node, "", members);
    for (const auto &[member, access] : members)
        if (member->kind == NodeKind::Field)
            declareClassField(info, *member, access);
    for (const auto &[member, access] : members)
        if (member->kind == NodeKind::Method)
            declareMethod(info, *member, access);
    if (!details.isInterface)
        checkClassContracts(info);
    details.state = 2;
    module_ = outer;
    typeParameters_ = outerParameters;
}

void TypeChecker::resolveClassHeader(StructInfo &info) {
    ClassInfo &details = *info.classInfo;
    for (const SyntaxNode *child : info.node->children) {
        bool header =
            child->kind == NodeKind::ClassBase || child->kind == NodeKind::ClassInterfaces;
        if (header && !info.typeParameters.empty()) {
            report(DiagnosticCode::NotSupportedYet, *child,
                   "a generic class cannot extend or implement yet");
            continue;
        }
        if (child->kind == NodeKind::ClassBase) {
            Ty base = resolveType(*child->children[0]);
            if (base == Ty::Error)
                continue;
            StructInfo *baseInfo = base.is(TyKind::Struct) ? base.structInfo() : nullptr;
            if (baseInfo == nullptr || baseInfo->classInfo == nullptr ||
                baseInfo->classInfo->isInterface) {
                report(DiagnosticCode::TypeMismatch, *child,
                       "a class can only extend a class, found " + tyName(base),
                       baseInfo != nullptr && baseInfo->classInfo != nullptr
                           ? "an interface is written after `implements`"
                           : "");
                continue;
            }
            if (!baseInfo->typeParameters.empty()) {
                report(DiagnosticCode::NotSupportedYet, *child,
                       "a generic class cannot be extended yet");
                continue;
            }
            resolveClass(*baseInfo);
            if (baseInfo->classInfo->state == 2)
                details.base = baseInfo;
        } else if (child->kind == NodeKind::ClassInterfaces) {
            for (const SyntaxNode *typeNode : child->children) {
                Ty type = resolveType(*typeNode);
                StructInfo *target = type.is(TyKind::Struct) ? type.structInfo() : nullptr;
                if (type == Ty::Error)
                    continue;
                if (target == nullptr || target->classInfo == nullptr ||
                    !target->classInfo->isInterface) {
                    report(DiagnosticCode::TypeMismatch, *typeNode,
                           "only an interface can be implemented, found " + tyName(type));
                    continue;
                }
                bool twice = false;
                for (StructInfo *existing : details.interfaces)
                    twice = twice || existing == target;
                if (twice) {
                    report(DiagnosticCode::DuplicateDeclaration, *typeNode,
                           "`" + target->name + "` is implemented twice");
                    continue;
                }
                resolveClass(*target);
                details.interfaces.push_back(target);
            }
        }
    }
}

void TypeChecker::declareClassField(StructInfo &info, const SyntaxNode &field,
                                    const std::string &access) {
    if (field.children.empty())
        return; // broken (the parser reported it)
    std::string name(field.text);
    Ty type = resolveType(*field.children[0]);
    if (type == Ty::Void) {
        report(DiagnosticCode::TypeMismatch, field, "a field cannot have type void");
        type = Ty::Error;
    }
    int existing = info.fieldIndex(name);
    if (existing >= 0) {
        StructInfo *owner = info.classInfo->fieldOwner[existing];
        report(DiagnosticCode::DuplicateDeclaration, field,
               "field `" + name + "` is already defined" +
                   (owner != &info ? " in the base class `" + owner->name + "`" : ""));
        return;
    }
    info.fields.push_back({name, type, &field});
    info.classInfo->fieldAccess.push_back(access);
    info.classInfo->fieldOwner.push_back(&info);
    info.classInfo->fieldDefaults.push_back(field.children.size() > 1 ? field.children[1]
                                                                      : nullptr);
}

FunctionInfo *TypeChecker::methodFunction(StructInfo &info, const SyntaxNode &member) {
    auto function = std::make_unique<FunctionInfo>();
    function->name = std::string(member.text);
    function->node = &member;
    function->module = module_;
    function->methodOf = &info;
    function->isConstructor = member.children[0]->kind == NodeKind::Missing;
    function->returnType = function->isConstructor ? Ty::Void : resolveType(*member.children[0]);
    for (const SyntaxNode *parameter : member.children[1]->children) {
        function->parameterNames.push_back(std::string(parameter->text));
        function->parameters.push_back(resolveParameterType(*parameter->children[0]));
        if (parameter->variadic)
            report(DiagnosticCode::InvalidVariadic, *parameter,
                   "a method cannot have a variadic parameter yet");
    }
    function->assignedParameters.assign(function->parameters.size(), false);
    function->capturedParameters.assign(function->parameters.size(), false);
    FunctionInfo *result = function.get();
    program_.methods.push_back(std::move(function));
    return result;
}

void TypeChecker::declareMethod(StructInfo &info, const SyntaxNode &member,
                                const std::string &access) {
    ClassInfo &details = *info.classInfo;
    std::string name(member.text);
    bool hasBody = member.children[2]->kind != NodeKind::Missing;
    if (member.children[0]->kind == NodeKind::Missing) { // a constructor
        if (name != info.name || details.isInterface) {
            report(DiagnosticCode::TypeMismatch, member,
                   details.isInterface ? "an interface has no constructor"
                                       : "a constructor is named like its class: `" + info.name +
                                             "(...)`, found `" + name + "`",
                   "a method needs a return type: `void " + name + "()`");
            return;
        }
        if (!member.modifier.empty())
            report(DiagnosticCode::TypeMismatch, member,
                   "a constructor cannot be `" + std::string(member.modifier) + "`");
        if (details.constructor != nullptr) {
            report(DiagnosticCode::DuplicateDeclaration, member,
                   "`" + info.name + "` already has a constructor", "a class has one constructor");
            return;
        }
        details.constructor = methodFunction(info, member);
        return;
    }
    if (!details.isInterface && !hasBody) {
        report(DiagnosticCode::TypeMismatch, member, "the method `" + name + "` needs a body");
        return;
    }
    for (const auto &own : details.methods)
        if (own->name == name) {
            report(DiagnosticCode::DuplicateDeclaration, member,
                   "method `" + name + "` is already defined in `" + info.name + "`",
                   "methods of a class are not overloaded");
            return;
        }
    if (info.fieldIndex(name) >= 0)
        report(DiagnosticCode::DuplicateDeclaration, member,
               "`" + name + "` is already a field of `" + info.name + "`");
    auto method = std::make_unique<MethodInfo>();
    method->name = name;
    method->access = details.isInterface ? "public" : access;
    method->owner = &info;
    method->node = &member;
    method->function = methodFunction(info, member);
    if (details.isInterface) {
        method->isVirtual = true;
        method->slotOwner = &info;
        method->slot = static_cast<int>(details.newSlots.size());
        details.newSlots.push_back(method.get());
    } else {
        placeMethodSlot(info, *method);
    }
    details.methods.push_back(std::move(method));
}

// DECISIONS.md L-7.6: non-virtual by default; `virtual` opens a slot, `override` reuses the
// base's slot with the same signature; a same-named base method without them is an error.
void TypeChecker::placeMethodSlot(StructInfo &info, MethodInfo &method) {
    const SyntaxNode &member = *method.node;
    MethodInfo *inherited =
        info.classInfo->base != nullptr ? findMethod(info.classInfo->base, method.name) : nullptr;
    std::string modifier(member.modifier);
    if (modifier == "override") {
        if (inherited == nullptr || !inherited->isVirtual) {
            report(DiagnosticCode::TypeMismatch, member,
                   inherited == nullptr
                       ? "`" + method.name +
                             "` overrides nothing: no base "
                             "class has a method of that name"
                       : "`" + method.name + "` of `" + inherited->owner->name + "` is not virtual",
                   inherited == nullptr ? "remove `override`" : "mark the base method `virtual`");
            return;
        }
        bool same = inherited->function->parameters == method.function->parameters &&
                    inherited->function->returnType == method.function->returnType;
        if (!same && compilerMutation() != 84) { // mutation 84: a different signature overrides
            report(DiagnosticCode::TypeMismatch, member,
                   "`" + method.name + "` must keep the signature of `" + inherited->owner->name +
                       "." + method.name + "`");
            return;
        }
        if (inherited->access != method.access)
            report(DiagnosticCode::TypeMismatch, member,
                   "`" + method.name + "` must keep the access level `" + inherited->access +
                       "` of the base method");
        method.isVirtual = true;
        method.isOverride = true;
        method.slotOwner = inherited->slotOwner;
        method.slot = inherited->slot;
        return;
    }
    if (inherited != nullptr) {
        report(DiagnosticCode::DuplicateDeclaration, member,
               "`" + method.name + "` hides the method of `" + inherited->owner->name + "`",
               inherited->isVirtual ? "write `override` to replace it"
                                    : "a non-virtual method cannot be replaced; rename it");
        return;
    }
    if (modifier == "virtual" && !info.typeParameters.empty()) {
        report(DiagnosticCode::NotSupportedYet, member,
               "a generic class cannot have virtual methods yet (it cannot be extended)");
        return;
    }
    if (modifier == "virtual") {
        if (method.access == "private")
            report(DiagnosticCode::TypeMismatch, member,
                   "a private method cannot be virtual: no subclass can override it");
        method.isVirtual = true;
        method.slotOwner = &info;
        method.slot = static_cast<int>(info.classInfo->newSlots.size());
        info.classInfo->newSlots.push_back(&method);
    }
}

// Every interface method (also of the base's interfaces) has a public implementation with the
// same signature; without a constructor every own field needs a default and the base
// constructor must take no arguments.
void TypeChecker::checkClassContracts(StructInfo &info) {
    ClassInfo &details = *info.classInfo;
    for (StructInfo *interface : details.interfaces)
        for (const auto &required : interface->classInfo->methods) {
            MethodInfo *found = findMethod(&info, required->name);
            bool same = found != nullptr &&
                        found->function->parameters == required->function->parameters &&
                        found->function->returnType == required->function->returnType;
            if (found == nullptr || !same || found->access != "public")
                report(DiagnosticCode::TypeMismatch, *info.node,
                       "`" + info.name + "` does not implement `" + interface->name + "." +
                           required->name + "`",
                       found == nullptr ? "add a public method with the same signature"
                       : !same          ? "the signature must be the same"
                                        : "the method must be public");
        }
    if (details.constructor != nullptr)
        return;
    for (size_t i = 0; i < info.fields.size(); ++i)
        if (details.fieldOwner[i] == &info && details.fieldDefaults[i] == nullptr &&
            !info.fields[i].type.is(TyKind::Optional))
            report(DiagnosticCode::TypeMismatch, *info.node,
                   "`" + info.name + "` has no constructor, so the field `" + info.fields[i].name +
                       "` needs a default value",
                   "write a constructor or `" + info.fields[i].name + " : " +
                       tyName(info.fields[i].type) + " = ...;`");
    const StructInfo *base = details.base;
    if (base != nullptr && base->classInfo->constructor != nullptr &&
        !base->classInfo->constructor->parameters.empty())
        report(DiagnosticCode::TypeMismatch, *info.node,
               "`" + info.name +
                   "` needs a constructor that calls `super(...)`: the constructor "
                   "of `" +
                   base->name + "` takes arguments");
}

} // namespace saqut::compiler
