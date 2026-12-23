// Type checker: using classes (DECISIONS.md L-7.5-7.9): `this`, `new C(...)`, `super(...)`,
// method calls, access levels and the constructor rule. The object exists only after its
// constructor: inside a constructor `this` may only assign and read fields (each own field must
// be assigned on every path before it is read and before the constructor ends; base fields count
// after `super(...)`); a method call on `this` or `this` as a value is an error there.
#include "compiler/TypeChecker.h"
#include "support/CompilerMutation.h"

#include <algorithm>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

static std::string slotName(const std::string &field) { return "this." + field; }

bool TypeChecker::inConstructor() const {
    return body_.function.current != nullptr && body_.function.current->isConstructor &&
           body_.lambdas.empty();
}

Symbol *TypeChecker::constructorSlot(const std::string &name) {
    if (!inConstructor() || body_.scopes.empty())
        return nullptr;
    auto found = body_.scopes.front().find(name);
    return found == body_.scopes.front().end() ? nullptr : &found->second;
}

// Own fields without a default (an opt field starts as null) and, with a base whose constructor
// takes arguments, the base part ("super") start unassigned.
void TypeChecker::beginConstructor(FunctionInfo &info) {
    const StructInfo &type = *info.methodOf;
    const ClassInfo &details = *type.classInfo;
    auto addSlot = [&](const std::string &name) {
        Symbol symbol{Ty::Void, false, false};
        symbol.late = true;
        symbol.assigned = false;
        symbol.id = ++symbolCounter_;
        body_.scopes.back()[name] = symbol;
        body_.lateLocals.push_back(&body_.scopes.back()[name]);
    };
    for (size_t i = 0; i < type.fields.size(); ++i)
        if (details.fieldOwner[i] == &type && details.fieldDefaults[i] == nullptr &&
            !type.fields[i].type.is(TyKind::Optional))
            addSlot(slotName(type.fields[i].name));
    const StructInfo *base = details.base;
    if (base != nullptr && base->classInfo->constructor != nullptr &&
        !base->classInfo->constructor->parameters.empty())
        addSlot("super");
}

// At the end of a constructor and at each `return` in it.
void TypeChecker::checkConstructorComplete(const SyntaxNode &at) {
    std::string missing;
    for (const auto &[name, symbol] : body_.scopes.front())
        if (symbol.late && !symbol.assigned && (name == "super" || name.rfind("this.", 0) == 0))
            missing += (missing.empty() ? "" : ", ") + name;
    if (!missing.empty() && compilerMutation() != 85) // mutation 85: an unassigned field passes
        report(DiagnosticCode::UninitializedVariable, at,
               "the constructor of `" + body_.function.current->methodOf->name +
                   "` can end without assigning: " + missing,
               "assign every field (and call `super(...)`) on every path");
}

Ty TypeChecker::checkThis(const SyntaxNode &node, bool asObject) {
    StructInfo *type = body_.currentClass;
    // `this` reaches into `onMessage` callbacks (K-125/5), not into other lambdas or out of a
    // constructor, where the object is not built yet.
    bool callbacks = !body_.lambdas.empty() && !body_.lambdas.front().outer->isConstructor &&
                     std::all_of(body_.lambdas.begin(), body_.lambdas.end(),
                                 [](const LambdaContext &lambda) { return lambda.callback; });
    if (type == nullptr || (!body_.lambdas.empty() && !callbacks)) {
        report(DiagnosticCode::UndefinedName, node,
               body_.lambdas.empty() || type == nullptr
                   ? "`this` is only available in a method or a constructor"
                   : "`this` cannot be used in a lambda yet",
               body_.lambdas.empty() ? "" : "copy the value you need into a local first");
        return Ty::Error;
    }
    if (inConstructor() && !asObject) {
        report(DiagnosticCode::UninitializedVariable, node,
               "the object is not built yet: in a constructor `this` only reaches fields",
               "call methods after `new`");
        return Ty::Error;
    }
    for (LambdaContext &lambda : body_.lambdas)
        lambda.info->thisType = TypeResolver::selfType(type);
    return TypeResolver::selfType(type);
}

// DECISIONS.md L-7.9: private = the declaring class, protected = it and its subclasses.
bool TypeChecker::visible(const std::string &access, const StructInfo *owner) const {
    if (access == "public")
        return true;
    if (body_.currentClass == nullptr)
        return false;
    if (access == "private" || compilerMutation() == 86) // mutation 86: protected acts private
        return body_.currentClass == owner;
    return TypeResolver::isSubclassOf(body_.currentClass, owner);
}

// `x.f` on a class: visibility, and the constructor rule when x is `this`.
Ty TypeChecker::checkClassField(const SyntaxNode &node, Ty base, bool writes) {
    Ty type = checkFieldAccess(node, base);
    if (type == Ty::Error)
        return type;
    const StructInfo &info = *base.structInfo();
    int index = info.fieldIndex(std::string(node.text));
    const std::string &access = info.classInfo->fieldAccess[index];
    StructInfo *owner = info.classInfo->fieldOwner[index];
    if (!visible(access, owner) && compilerMutation() != 87) { // mutation 87: no access check
        report(DiagnosticCode::InvalidOperandType, node,
               "`" + std::string(node.text) + "` is " + access + " to `" + owner->name + "`",
               access == "protected" ? "only `" + owner->name + "` and its subclasses reach it"
                                     : "");
        return Ty::Error;
    }
    if (node.children[0]->kind != NodeKind::This || !inConstructor())
        return type;
    bool inherited = owner != body_.function.current->methodOf;
    Symbol *slot = constructorSlot(inherited ? "super" : slotName(std::string(node.text)));
    if (slot != nullptr && !slot->assigned && (!writes || inherited) &&
        compilerMutation() != 88) { // mutation 88: an unassigned field may be read
        report(DiagnosticCode::UninitializedVariable, node,
               inherited ? "`" + std::string(node.text) +
                               "` belongs to the base class: call `super(...)` first"
                         : "`this." + std::string(node.text) +
                               "` is read before it is assigned on every path");
        return Ty::Error;
    }
    return type;
}

// `x.m(...)` on a class or an interface: the method (searched up the base classes).
std::optional<MemberSignature> TypeChecker::classMethod(const SyntaxNode &node, Ty base) {
    StructInfo &info = *base.structInfo();
    std::string name(node.text);
    MethodInfo *method = TypeResolver::findMethod(&info, name);
    if (method == nullptr) {
        report(DiagnosticCode::UndefinedName, node,
               "`" + info.name + "` has no method `" + name + "`");
        return std::nullopt;
    }
    if (!visible(method->access, method->owner)) {
        report(DiagnosticCode::InvalidOperandType, node,
               "`" + name + "` is " + method->access + " to `" + method->owner->name + "`");
        return std::nullopt;
    }
    if (node.children[0]->kind == NodeKind::This && inConstructor()) {
        report(DiagnosticCode::UninitializedVariable, node,
               "the object is not built yet: a constructor cannot call its methods",
               "call it after `new`");
        return std::nullopt;
    }
    program_.methodCalls[&node] = method;
    uses_.noteMethodCall(*method);
    FunctionInfo function =
        TypeResolver::boundSignature(*method->function, base); // `Stack<int>.push(int)`
    return MemberSignature{BuiltinMember::ClassMethod, true, function.returnType,
                           function.parameters, function.parameters.size()};
}

// `new C(...)`: classes only; the constructor's parameters (the implicit one takes none).
Ty TypeChecker::checkNew(const SyntaxNode &node) {
    if (node.text == "channel")
        return checkChannelCreation(node);
    if (node.text == "mutex" || node.text == "atomic")
        return checkSyncCreation(node);
    if (node.children[0]->kind == NodeKind::NamedType && node.children[0]->text == "channel") {
        report(DiagnosticCode::TypeMismatch, node,
               "a channel is created without `new`: `channel<T>(capacity)`");
        return Ty::Error;
    }
    Ty type = types_.resolveType(*node.children[0]);
    if (type == Ty::Error) {
        for (size_t i = 1; i < node.children.size(); ++i)
            argumentType(*node.children[i]);
        return Ty::Error;
    }
    StructInfo *info = type.is(TyKind::Struct) ? type.structInfo() : nullptr;
    if (info == nullptr || info->classInfo == nullptr || info->classInfo->isInterface) {
        report(DiagnosticCode::TypeMismatch, node,
               "`new` creates a class object; " + tyName(type) + " is not a class",
               info != nullptr && info->classInfo == nullptr
                   ? "a struct is written as a literal: `{field = value}`"
                   : "");
        for (size_t i = 1; i < node.children.size(); ++i)
            argumentType(*node.children[i]);
        return Ty::Error;
    }
    FunctionInfo implicit;
    implicit.name = info->name;
    const FunctionInfo &constructor =
        info->classInfo->constructor != nullptr ? *info->classInfo->constructor : implicit;
    if (!checkArguments(node, TypeResolver::boundSignature(constructor, type)))
        return Ty::Error;
    program_.constructorCalls[&node] = info;
    uses_.noteConstructorCall(*info);
    return type;
}

// `super(...)`: the first statement of a constructor of a class with a base.
Ty TypeChecker::checkSuperCall(const SyntaxNode &node) {
    const StructInfo *type = inConstructor() ? body_.function.current->methodOf : nullptr;
    StructInfo *base = type != nullptr ? type->classInfo->base : nullptr;
    const SyntaxNode &body = type != nullptr ? *body_.function.current->node->children[2] : node;
    bool first = type != nullptr && !body.children.empty() &&
                 body.children[0]->kind == NodeKind::ExpressionStatement &&
                 body.children[0]->children[0] == &node;
    if (base == nullptr || !first) {
        report(DiagnosticCode::InvalidOperandType, node,
               base == nullptr ? "`super(...)` calls the base class constructor: only in a "
                                 "constructor of a class that extends another"
                               : "`super(...)` must be the first statement of the constructor");
        for (size_t i = 1; i < node.children.size(); ++i)
            argumentType(*node.children[i]);
        return Ty::Error;
    }
    FunctionInfo implicit;
    implicit.name = base->name;
    const FunctionInfo &constructor =
        base->classInfo->constructor != nullptr ? *base->classInfo->constructor : implicit;
    bool ok = checkArguments(node, constructor);
    if (Symbol *slot = constructorSlot("super"))
        slot->assigned = true;
    if (!ok)
        return Ty::Error;
    program_.constructorCalls[&node] = base;
    uses_.noteConstructorCall(*base);
    return Ty::Void;
}

// The field defaults of a class, typed once (they run at the start of its constructor).
void TypeChecker::checkFieldDefaults(StructInfo &info) {
    const ClassInfo &details = *info.classInfo;
    body_ = BodyState{};
    body_.typeParameters = info.typeParameters;
    for (size_t i = 0; i < info.fields.size(); ++i) {
        const SyntaxNode *value = details.fieldDefaults[i];
        if (value == nullptr || details.fieldOwner[i] != &info)
            continue;
        Ty expected = info.fields[i].type;
        Ty actual = checkValue(*value, expected);
        if (actual != Ty::Error && expected != Ty::Error && !types_.accepts(expected, actual))
            report(DiagnosticCode::TypeMismatch, *value,
                   "field `" + info.fields[i].name + "`: expected " + tyName(expected) +
                       ", found " + tyName(actual));
    }
    body_ = BodyState{};
}

} // namespace saqut::compiler
