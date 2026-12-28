// TypeResolver: the rules on types: sendability, assignability, class hierarchy, generics.
#include "compiler/check/TypeResolver.h"

#include "support/CompilerMutation.h"
#include <string>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;
using Constraint = TypeParameterInfo::Constraint;

bool isWeakTarget(Ty type) {
    return type.is(TyKind::Struct) && type.structInfo()->classInfo != nullptr &&
           !isHandleTy(type) && // shared by threads
           !type.structInfo()->classInfo->isInterface;
}

const char *TypeResolver::constraintName(Constraint constraint) {
    if (constraint == Constraint::Serializable)
        return "Serializable";
    if (constraint == Constraint::Hashable)
        return "Hashable";
    return constraint == Constraint::Comparable ? "Comparable" : "Equatable";
}

// What to write after "... is not Hashable (needed by ...)": why the type cannot be a key.
std::string TypeResolver::constraintReason(Ty type, Constraint constraint) {
    if (constraint != Constraint::Hashable)
        return "";
    if (type.is(TyKind::TypeParameter))
        return ": declare `" + std::string(tyName(type)) + " : Hashable`";
    if (type == Ty::Double)
        return ": NaN is not equal to itself";
    return ": only integers, `byte`, `bool`, `string` and enum values can be keys";
}

// The one implicit step: a T may be written where an opt<T> is expected (DECISIONS.md L-6.8).
// A Result<T> also takes a T (success) and an Error (failure), DECISIONS.md L-8.5.
// A subclass where its base class is expected, a class where an interface it implements is
// expected (DECISIONS.md L-7.6); no other implicit conversion.
bool TypeResolver::isClassSubtype(Ty target, Ty actual) {
    if (!target.is(TyKind::Struct) || !actual.is(TyKind::Struct))
        return false;
    const StructInfo *wanted = target.structInfo();
    const StructInfo *given = actual.structInfo();
    if (wanted->classInfo == nullptr || given->classInfo == nullptr)
        return false;
    if (wanted == given) // the same generic class with other type arguments (`Stack<string>`)
        return compilerMutation() == 95; // mutation 95: type arguments are ignored
    if (wanted->classInfo->isInterface)
        return !given->classInfo->isInterface && compilerMutation() != 89 && // mutation 89
               implementsInterface(given, wanted);
    return isSubclassOf(given, wanted);
}

// Empty: sendable. Otherwise why not, to be written after "`T` cannot be sent: ".
std::string TypeResolver::notSendableReason(Ty type,
                                            std::unordered_set<const void *> &visiting) const {
    switch (type.kind()) {
    case TyKind::Array: {
        Ty element = type.element();
        std::string inner = notSendableReason(element, visiting);
        if (inner.empty())
            return "";
        if (element.is(TyKind::Struct) && element.structInfo()->classInfo != nullptr)
            return "its element is class `" + tyName(element) + "`";
        return "its element is not sendable (" + inner + ")";
    }
    case TyKind::Optional:
        if (type.element().is(TyKind::Optional) && isMovableTy(type.element()))
            return "a nested opt of a struct or array cannot be sent yet";
        return notSendableReason(type.element(), visiting);
    case TyKind::Result:
        if (isReferenceTy(type.element()) && !isHandleTy(type.element()))
            return "a `Result` holding a struct, array or string cannot be sent yet";
        return notSendableReason(type.element(), visiting);
    case TyKind::Struct: {
        if (isHandleTy(type))
            return "";
        StructInfo *info = type.structInfo();
        if (info->classInfo != nullptr)
            return compilerMutation() == 192 ? "" : "class `" + tyName(type) + "`"; // mutation 192
        if (!visiting.insert(type.data()).second)
            return "";
        TypeBindings bindings = bindingsOf(type);
        for (const FieldInfo &field : info->fields) {
            if (compilerMutation() ==
                193) // mutation 193: the fields of a struct are not looked into
                break;
            Ty fieldType = substitute(field.type, bindings);
            std::string inner = notSendableReason(fieldType, visiting);
            if (inner.empty())
                continue;
            if (fieldType.is(TyKind::Struct) && fieldType.structInfo()->classInfo != nullptr)
                return "field `" + field.name + "` is class `" + tyName(fieldType) + "`";
            return "field `" + field.name + "` is not sendable (" + inner + ")";
        }
        return "";
    }
    case TyKind::Function:
        return "a lambda";
    case TyKind::Weak:
        return "a weak reference";
    case TyKind::TypeParameter:
        return "a type parameter";
    default:
        return "";
    }
}

// `use`: "channel type", "send", "copy", "spawn".
bool TypeResolver::requireSendable(const SyntaxNode &at, Ty type, const std::string &use) {
    if (type == Ty::Error)
        return false;
    std::unordered_set<const void *> visiting;
    std::string reason = notSendableReason(type, visiting);
    if (reason.empty())
        return true;
    bool isClass = type.is(TyKind::Struct) && type.structInfo()->classInfo != nullptr;
    std::string subject = isClass ? "class `" + tyName(type) + "`" : "`" + tyName(type) + "`";
    std::string detail = isClass ? "" : ": " + reason;
    std::string message = subject + " cannot be sent" + detail;
    if (type.is(TyKind::Function))
        message = "a lambda cannot be sent";
    else if (use == "channel type")
        message = subject + " cannot be a channel type" + detail;
    else if (use == "mutex type")
        message = subject + " cannot be held by a mutex" + detail;
    else if (use == "copy" && isClass)
        message = "`copy` cannot be applied to " + subject;
    else if (use == "spawn")
        message = subject + " cannot be a spawn argument" + detail;
    std::string hint = "only plain data crosses a thread boundary";
    // DECISIONS.md K-160: a `Map` or a `Set` stays; its contents travel as an array
    if (isClass && type.structInfo()->module->isStandard) {
        if (type.structInfo()->name == "Map")
            hint = "send its contents: `entries()`";
        else if (type.structInfo()->name == "Set")
            hint = "send its contents: `items()`";
    }
    report(DiagnosticCode::NotSendable, at, message, hint);
    return false;
}

bool TypeResolver::accepts(Ty target, Ty actual) const {
    if (target == actual || isClassSubtype(target, actual))
        return true;
    if (target.is(
            TyKind::Result)) // `Result<void>` is made by `return;` or an Error, never by a value
        return actual == errorType() ||
               (target.element() != Ty::Void && accepts(target.element(), actual));
    return target.is(TyKind::Optional) &&
           (target.element() == actual || isClassSubtype(target.element(), actual)) &&
           compilerMutation() != 46; // mutation 46: no T -> opt<T>
}

std::string TypeResolver::resultHint(Ty target, Ty actual, bool canPropagate) {
    if (!actual.is(TyKind::Result) || target.is(TyKind::Result))
        return "";
    Ty value = actual.element();
    if (value == Ty::Void)
        return "a `Result<void>` has no value: it only says whether the call failed";
    bool fits = value == target || isClassSubtype(value, target) ||
                (target.is(TyKind::Optional) &&
                 (target.element() == value || isClassSubtype(value, target.element())));
    std::string start = fits ? "this can fail: " : "this can fail, take the value out first: ";
    std::string fallback = "give a fallback with `x ?? value`";
    std::string handle = "handle it with `x catch e { yield value; }`";
    if (canPropagate)
        return start + "write `x?` to pass the failure up, " + fallback + " or " + handle;
    return start + fallback + " or " + handle + " (`?` needs a function that returns a Result)";
}

std::string TypeResolver::conversionHint(Ty target, Ty actual, bool canPropagate) {
    if (actual.is(TyKind::Result) && !target.is(TyKind::Result))
        return resultHint(target, actual, canPropagate);
    if (actual.is(TyKind::Optional) && !target.is(TyKind::Optional) &&
        (actual.element() == target || isClassSubtype(actual.element(), target)))
        return "it may be `null`: take the value out with `x else { ... }`, or give another one "
               "with `x ?? other`";
    bool isClass = actual.is(TyKind::Struct) && actual.structInfo()->classInfo != nullptr;
    if (isClass && actual.structInfo()->module->isStandard) { // no `as` leaves a collection
        bool map = actual.structInfo()->name == "Map";
        if (map || actual.structInfo()->name == "Set") {
            if (!target.is(TyKind::Array))
                return "";
            return map ? "take its contents: `keys()`, `values()` or `entries()`"
                       : "take its contents: `items()`";
        }
    }
    return "convert explicitly with `as`";
}

Ty TypeResolver::errorType() const { return Ty::structOf(program_.errorStruct); }

// Binds the callee's type parameters by matching a parameter type against an argument type.
void TypeResolver::unify(Ty parameter, Ty actual, const FunctionInfo &target,
                         TypeBindings &bindings) {
    if (actual == Ty::Error)
        return;
    if (parameter.is(TyKind::TypeParameter)) {
        const TypeParameterInfo *own = parameter.typeParameter();
        bool mine = false;
        for (const TypeParameterInfo *declared : target.typeParameters)
            mine = mine || declared == own;
        if (!mine)
            return;
        for (const auto &[bound, type] : bindings)
            if (bound == own)
                return; // the first argument decides; a conflict is a mismatch later
        bindings.push_back({own, actual});
        return;
    }
    if (parameter.is(TyKind::Optional) && !actual.is(TyKind::Optional)) {
        unify(parameter.element(), actual, target, bindings); // T -> opt<T>
        return;
    }
    if (parameter.kind() != actual.kind())
        return;
    if (parameter.is(TyKind::Result) && actual.element() == Ty::Void)
        return; // `T` is never void
    if (parameter.is(TyKind::Array) || parameter.is(TyKind::Optional) ||
        parameter.is(TyKind::Result) || parameter.is(TyKind::Function))
        unify(parameter.element(), actual.element(), target, bindings);
    std::vector<Ty> inner = parameter.parameters(), given = actual.parameters();
    bool sameShape =
        parameter.is(TyKind::Function) ||
        (parameter.is(TyKind::Struct) && parameter.structInfo() == actual.structInfo());
    if (sameShape && inner.size() == given.size())
        for (size_t i = 0; i < inner.size(); ++i)
            unify(inner[i], given[i], target, bindings);
}

// A copy of a signature with the bindings of a generic receiver (methods, constructors).
FunctionInfo TypeResolver::boundSignature(const FunctionInfo &function, Ty owner) {
    FunctionInfo copy;
    copy.name = function.name;
    copy.parameterNames = function.parameterNames;
    TypeBindings bindings = bindingsOf(owner);
    copy.returnType = substitute(function.returnType, bindings);
    for (Ty parameter : function.parameters)
        copy.parameters.push_back(substitute(parameter, bindings));
    return copy;
}

bool TypeResolver::isSubclassOf(const StructInfo *type, const StructInfo *base) {
    for (const StructInfo *x = type; x != nullptr;
         x = x->classInfo != nullptr ? x->classInfo->base : nullptr)
        if (x == base)
            return true;
    return false;
}

bool TypeResolver::memberVisible(const std::string &access, const StructInfo *owner,
                                 const StructInfo *from) {
    if (access == "public")
        return true;
    if (from == nullptr)
        return false;
    if (access == "private" || compilerMutation() == 86) // mutation 86: protected acts private
        return from == owner;
    return isSubclassOf(from, owner);
}

bool TypeResolver::implementsInterface(const StructInfo *type, const StructInfo *interface) {
    for (const StructInfo *x = type; x != nullptr && x->classInfo != nullptr;
         x = x->classInfo->base)
        for (const StructInfo *declared : x->classInfo->interfaces)
            if (declared == interface)
                return true;
    return false;
}

MethodInfo *TypeResolver::findMethod(const StructInfo *type, const std::string &name) {
    for (const StructInfo *x = type; x != nullptr && x->classInfo != nullptr;
         x = x->classInfo->base)
        for (const auto &method : x->classInfo->methods)
            if (method->name == name)
                return method.get();
    return nullptr;
}

} // namespace saqut::compiler
