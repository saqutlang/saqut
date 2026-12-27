// MemberChecker: using classes (DECISIONS.md L-7.5-7.9). The object exists only after its
// constructor: inside a constructor `this` may only assign and read fields (each own field must
// be assigned on every path before it is read and before the constructor ends; base fields count
// after `super(...)`); a method call on `this` or `this` as a value is an error there.
#include "compiler/check/BodyChecker.h"
#include "support/CompilerMutation.h"
#include <algorithm>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

Ty MemberChecker::checkThis(const SyntaxNode &node, bool asObject) {
    StructInfo *type = body_.currentClass;
    if (body_.staticContext && compilerMutation() != 1290) { // mutation 1290: `this` in a static
        report(DiagnosticCode::UndefinedName, node,
               "`this` cannot be used in a `static` member: there is no object",
               "take the object as a parameter, or make the method non-static");
        return Ty::Error;
    }
    // `this` reaches into `onMessage` callbacks (K-125/5), not into other lambdas or out of a
    // constructor, where the object is not built yet.
    // ... and into `defer` blocks, which run while the method does
    bool callbacks =
        !body_.lambdas.empty() && !body_.lambdas.front().outer->isConstructor &&
        std::all_of(body_.lambdas.begin(), body_.lambdas.end(), [](const LambdaContext &lambda) {
            return lambda.callback || lambda.info->isDefer;
        });
    if (type == nullptr || (!body_.lambdas.empty() && !callbacks)) {
        report(DiagnosticCode::UndefinedName, node,
               body_.lambdas.empty() || type == nullptr
                   ? "`this` is only available in a method or a constructor"
               : body_.lambdas.back().info->isDefer
                   ? "`this` cannot be used in a `defer` in a constructor"
                   : "`this` cannot be used in a lambda yet",
               body_.lambdas.empty() ? "" : "copy the value you need into a local first");
        return Ty::Error;
    }
    if (check_.scopes.inConstructor() && !asObject) {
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
bool MemberChecker::visible(const std::string &access, const StructInfo *owner) const {
    return TypeResolver::memberVisible(access, owner, body_.currentClass);
}

// `new C(...)` and `super(...)` against the access of C's constructor. Reports and goes on: the
// arguments are still checked.
void MemberChecker::checkConstructorAccess(const SyntaxNode &node, const StructInfo &type,
                                           bool isSuper) {
    const std::string &access = type.classInfo->constructorAccess;
    // a protected constructor is always open to the `super(...)` of a subclass
    if (visible(access, &type) || compilerMutation() == (isSuper ? 611 : 610)) // mutations 610, 611
        return;
    report(DiagnosticCode::InvalidOperandType, node,
           "the constructor of `" + type.name + "` is " + access,
           access == "protected" ? "only `" + type.name + "` and its subclasses reach it" : "");
}

// `x.f` on a class: visibility, and the constructor rule when x is `this`.
Ty MemberChecker::checkClassField(const SyntaxNode &node, Ty base, bool writes) {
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
    if (node.children[0]->kind != NodeKind::This || !check_.scopes.inConstructor())
        return type;
    bool inherited = owner != body_.function.current->methodOf;
    Symbol *slot = check_.scopes.constructorSlot(
        inherited ? "super" : LocalScopes::slotName(std::string(node.text)));
    if (slot != nullptr && !slot->assigned && (!writes || inherited) &&
        compilerMutation() != 88) { // mutation 88: an unassigned field may be read
        report(DiagnosticCode::UninitializedVariable, node,
               inherited ? "`" + std::string(node.text) +
                               "` belongs to the base class: call `super(...)` first"
                         : "`this." + std::string(node.text) +
                               "` is read before it is assigned on every path");
        // as for a local, the type stays known for the editor (mutation 1434)
        return compilerMutation() == 1434 ? Ty(Ty::Error) : type;
    }
    return type;
}

// `x.m(...)` on a class or an interface: the method (searched up the base classes).
std::optional<MemberSignature> MemberChecker::classMethod(const SyntaxNode &node, Ty base) {
    StructInfo &info = *base.structInfo();
    std::string name(node.text);
    MethodInfo *method = TypeResolver::findMethod(&info, name);
    if (method == nullptr) {
        report(DiagnosticCode::UndefinedName, node,
               "`" + info.name + "` has no method `" + name + "`", staticMemberHint(&info, name));
        return std::nullopt;
    }
    if (!visible(method->access, method->owner)) {
        report(DiagnosticCode::InvalidOperandType, node,
               "`" + name + "` is " + method->access + " to `" + method->owner->name + "`");
        return std::nullopt;
    }
    if (node.children[0]->kind == NodeKind::This && check_.scopes.inConstructor()) {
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

// The generic class written without type arguments, null for any other type node.
StructInfo *MemberChecker::genericClassNamed(const SyntaxNode &type) {
    if (type.kind != NodeKind::NamedType || !type.children.empty())
        return nullptr;
    auto found = module_->structs.find(std::string(type.text));
    if (found == module_->structs.end() || found->second->typeParameters.empty())
        return nullptr;
    StructInfo *info = found->second;
    return info->classInfo != nullptr && !info->classInfo->isInterface ? info : nullptr;
}

// `new C(...)`: classes only; the constructor's parameters (the implicit one takes none).
Ty MemberChecker::checkNew(const SyntaxNode &node) {
    if (node.text == "channel")
        return check_.threads.checkChannelCreation(node);
    if (node.text == "mutex" || node.text == "atomic")
        return check_.threads.checkSyncCreation(node);
    if (node.children[0]->kind == NodeKind::NamedType && node.children[0]->text == "channel") {
        report(DiagnosticCode::TypeMismatch, node,
               "a channel is created without `new`: `channel<T>(capacity)`");
        return Ty::Error;
    }
    StructInfo *generic = genericClassNamed(*node.children[0]);
    std::optional<Ty> inferred;
    if (generic != nullptr)
        inferred = check_.calls.checkInferredNew(node, *generic);
    if (inferred) {
        if (*inferred != Ty::Error) {
            if (compilerMutation() != 612) // mutation 612: a worked-out `new Box(x)` is open
                checkConstructorAccess(node, *inferred->structInfo(), false);
            program_.constructorCalls[&node] = inferred->structInfo();
            uses_.noteConstructorCall(*inferred->structInfo());
        }
        return *inferred;
    }
    Ty type = types_.resolveType(*node.children[0]);
    if (type == Ty::Error) {
        for (size_t i = 1; i < node.children.size(); ++i)
            check_.calls.argumentType(*node.children[i]);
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
            check_.calls.argumentType(*node.children[i]);
        return Ty::Error;
    }
    checkConstructorAccess(node, *info, false);
    FunctionInfo implicit;
    implicit.name = info->name;
    const FunctionInfo &constructor =
        info->classInfo->constructor != nullptr ? *info->classInfo->constructor : implicit;
    if (!check_.calls.checkArguments(node, TypeResolver::boundSignature(constructor, type)))
        return Ty::Error;
    program_.constructorCalls[&node] = info;
    uses_.noteConstructorCall(*info);
    return type;
}

// `super(...)`: the first statement of a constructor of a class with a base.
Ty MemberChecker::checkSuperCall(const SyntaxNode &node) {
    const StructInfo *type =
        check_.scopes.inConstructor() ? body_.function.current->methodOf : nullptr;
    StructInfo *base = type != nullptr ? type->classInfo->base : nullptr;
    const SyntaxNode &body = type != nullptr ? *body_.function.current->node->children[2] : node;
    bool first = type != nullptr && !body.children.empty() &&
                 body.children[0]->kind == NodeKind::ExpressionStatement &&
                 body.children[0]->children[0] == &node;
    if (body_.staticContext) {
        report(DiagnosticCode::InvalidOperandType, node,
               "`super` cannot be used in a `static` member: there is no object");
        for (size_t i = 1; i < node.children.size(); ++i)
            check_.calls.argumentType(*node.children[i]);
        return Ty::Error;
    }
    if (base == nullptr || !first) {
        report(DiagnosticCode::InvalidOperandType, node,
               base == nullptr ? "`super(...)` calls the base class constructor: only in a "
                                 "constructor of a class that extends another"
                               : "`super(...)` must be the first statement of the constructor");
        for (size_t i = 1; i < node.children.size(); ++i)
            check_.calls.argumentType(*node.children[i]);
        return Ty::Error;
    }
    checkConstructorAccess(node, *base, true);
    FunctionInfo implicit;
    implicit.name = base->name;
    const FunctionInfo &constructor =
        base->classInfo->constructor != nullptr ? *base->classInfo->constructor : implicit;
    bool ok = check_.calls.checkArguments(node, constructor);
    if (Symbol *slot = check_.scopes.constructorSlot("super"))
        slot->assigned = true;
    if (!ok)
        return Ty::Error;
    program_.constructorCalls[&node] = base;
    uses_.noteConstructorCall(*base);
    return Ty::Void;
}

} // namespace saqut::compiler
