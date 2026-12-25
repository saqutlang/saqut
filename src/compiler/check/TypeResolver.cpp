// TypeResolver: written types (see TypeRules.cpp for the rules on types).
#include "compiler/check/TypeResolver.h"
#include "compiler/check/NumericRules.h"
#include "compiler/check/Serializable.h"
#include "frontend/ForeignWordHints.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;
using Constraint = TypeParameterInfo::Constraint;

namespace {

const std::unordered_map<std::string, Ty> &primitiveTypes() {
    static const std::unordered_map<std::string, Ty> names = {
        {"void", Ty::Void},      {"bool", Ty::Bool},     {"byte", Ty::Byte},
        {"int", Ty::Int},        {"uint", Ty::Uint},     {"long", Ty::Long},
        {"ulong", Ty::Ulong},    {"double", Ty::Double}, {"string", Ty::String},
        {"decimal", Ty::Decimal}};
    return names;
}

} // namespace

Ty TypeResolver::resolveType(const SyntaxNode &typeNode) {
    if (typeNode.kind == NodeKind::Missing)
        return Ty::Error; // the parser already reported the missing type
    if (context_.isProbe(typeNode.text))
        context_.probe(Probe::Kind::Type);
    if (typeNode.kind == NodeKind::ArrayType)
        return resolveArrayType(typeNode);
    if (typeNode.kind == NodeKind::NamedType && typeNode.text == "channel")
        return resolveChannelType(typeNode);
    if (typeNode.kind == NodeKind::NamedType &&
        (typeNode.text == "mutex" || typeNode.text == "atomic") && !typeNode.children.empty())
        return resolveSyncType(typeNode);
    if (typeNode.kind == NodeKind::NamedType && typeNode.text == "shared" &&
        typeNode.children.size() == 1)
        return resolveSharedType(typeNode);
    if (typeNode.kind == NodeKind::NamedType && typeNode.text == "Result" &&
        typeNode.children.size() == 1)
        return resolveResultType(typeNode);
    if (typeNode.kind == NodeKind::NamedType && typeNode.text == "weak" &&
        typeNode.children.size() == 1)
        return resolveWeakType(typeNode);
    if (typeNode.kind == NodeKind::NamedType && typeNode.text == "opt" &&
        typeNode.children.size() == 1)
        return resolveOptionalType(typeNode);
    if (typeNode.kind == NodeKind::NamedType && typeNode.children.empty())
        for (TypeParameterInfo *parameter : body_.typeParameters)
            if (parameter->name == typeNode.text)
                return Ty::typeParameterOf(parameter);
    if (typeNode.kind == NodeKind::NamedType && !typeNode.children.empty())
        return resolveGenericType(typeNode);       // DECISIONS.md L-7.7
    if (typeNode.kind == NodeKind::FunctionType) { // DECISIONS.md L-5.2, 5.4
        report(DiagnosticCode::InvalidFunctionValue, typeNode,
               "a function type can only be the type of a parameter",
               "a function cannot be stored, returned or kept in a field; pass a lambda as an "
               "argument instead");
        return Ty::Error;
    }
    if (typeNode.kind != NodeKind::NamedType || !typeNode.children.empty()) {
        report(DiagnosticCode::NotSupportedYet, typeNode, "this type form is not supported yet");
        return Ty::Error;
    }
    return resolveNamedType(typeNode);
}

Ty TypeResolver::resolveArrayType(const SyntaxNode &typeNode) {
    Ty element = resolveType(*typeNode.children[0]);
    if (element == Ty::Void) {
        report(DiagnosticCode::TypeMismatch, typeNode, "an array of void does not exist");
        return Ty::Error;
    }
    return element == Ty::Error ? Ty::Error : Ty::arrayOf(element);
}

Ty TypeResolver::resolveResultType(const SyntaxNode &typeNode) {
    Ty success = resolveType(*typeNode.children[0]);
    return success == Ty::Error ? Ty::Error : Ty::resultOf(success);
}

Ty TypeResolver::resolveWeakType(const SyntaxNode &typeNode) {
    Ty target = resolveType(*typeNode.children[0]);
    if (target == Ty::Error)
        return Ty::Error;
    if (!isWeakTarget(target)) {
        report(DiagnosticCode::TypeMismatch, typeNode,
               "`weak<T>` needs a class type, found " + tyName(target),
               "numbers, strings, arrays, structs and interfaces cannot be weak targets");
        return Ty::Error;
    }
    return Ty::weakOf(target);
}

Ty TypeResolver::resolveOptionalType(const SyntaxNode &typeNode) {
    Ty inner = resolveType(*typeNode.children[0]);
    if (inner == Ty::Void) {
        report(DiagnosticCode::TypeMismatch, typeNode, "`opt<void>` does not exist");
        return Ty::Error;
    }
    return inner == Ty::Error ? Ty::Error : Ty::optionalOf(inner);
}

// A type written as a single word: a primitive, a struct, a class or an enum.
Ty TypeResolver::resolveNamedType(const SyntaxNode &typeNode) {
    const std::unordered_map<std::string, Ty> &names = primitiveTypes();
    auto it = names.find(std::string(typeNode.text));
    auto userStruct = module_->structs.find(std::string(typeNode.text));
    if (it == names.end() && userStruct != module_->structs.end()) {
        if (!userStruct->second->typeParameters.empty()) {
            report(DiagnosticCode::TypeMismatch, typeNode,
                   "`" + userStruct->second->name + "` is generic: write its type arguments",
                   "for example `" + userStruct->second->name + "<int>`");
            return Ty::Error;
        }
        return Ty::structOf(userStruct->second);
    }
    auto userEnum = module_->enums.find(std::string(typeNode.text));
    if (it == names.end() && userEnum != module_->enums.end())
        return Ty::enumOf(userEnum->second);
    if (it == names.end()) {
        reportUnknownType(typeNode);
        return Ty::Error;
    }
    return it->second;
}

void TypeResolver::reportUnknownType(const SyntaxNode &typeNode) {
    context_.unknownTypeReported = true;
    report(DiagnosticCode::UndefinedType, typeNode,
           "unknown type `" + std::string(typeNode.text) + "`",
           frontend::isForeignFunctionWord(typeNode.text) &&
                   compilerMutation() != 643 // mutation 643: `func f()` gets no hint
               ? std::string(frontend::foreignFunctionHint())
               : std::string());
}

// A primitive, a declared type or a type parameter in scope.
bool TypeResolver::isTypeName(std::string_view name) const {
    for (const TypeParameterInfo *parameter : body_.typeParameters)
        if (parameter->name == name)
            return true;
    std::string key(name);
    return primitiveTypes().count(key) != 0 || module_->structs.count(key) != 0 ||
           module_->enums.count(key) != 0;
}

// A parameter type may be a function type (5.2); its own parameters are parameter types again,
// its return type is not.
Ty TypeResolver::resolveParameterType(const SyntaxNode &typeNode) {
    if (typeNode.kind != NodeKind::FunctionType)
        return resolveType(typeNode);
    Ty returnType = resolveType(*typeNode.children[0]);
    std::vector<Ty> parameters;
    bool broken = returnType == Ty::Error;
    for (size_t i = 1; i < typeNode.children.size(); ++i) {
        Ty parameter = resolveParameterType(*typeNode.children[i]);
        if (parameter == Ty::Void) {
            report(DiagnosticCode::TypeMismatch, *typeNode.children[i],
                   "a parameter cannot have type void");
            parameter = Ty::Error;
        }
        broken = broken || parameter == Ty::Error;
        parameters.push_back(parameter);
    }
    return broken ? Ty::Error : Ty::functionOf(returnType, parameters);
}

// `Name<A, B>`: a generic struct or class with as many type arguments as it declares, each
// meeting its constraint.
Ty TypeResolver::resolveGenericType(const SyntaxNode &typeNode) {
    auto found = module_->structs.find(std::string(typeNode.text));
    StructInfo *info = found == module_->structs.end() ? nullptr : found->second;
    // mutation 646: an unknown generic name "takes no type arguments"
    if (info == nullptr && !isTypeName(typeNode.text) && compilerMutation() != 646) {
        reportUnknownType(typeNode);
        return Ty::Error;
    }
    if (info == nullptr || info->typeParameters.empty()) {
        report(DiagnosticCode::TypeMismatch, typeNode,
               "`" + std::string(typeNode.text) + "` takes no type arguments");
        return Ty::Error;
    }
    if (typeNode.children.size() != info->typeParameters.size()) {
        report(DiagnosticCode::TypeMismatch, typeNode,
               "`" + info->name + "` takes " + std::to_string(info->typeParameters.size()) +
                   " type argument(s), found " + std::to_string(typeNode.children.size()));
        return Ty::Error;
    }
    std::vector<Ty> arguments;
    for (size_t i = 0; i < typeNode.children.size(); ++i) {
        Ty argument = resolveType(*typeNode.children[i]);
        if (argument == Ty::Error)
            return Ty::Error;
        if (argument == Ty::Void) {
            report(DiagnosticCode::TypeMismatch, *typeNode.children[i],
                   "void cannot be a type argument");
            return Ty::Error;
        }
        Constraint constraint = info->typeParameters[i]->constraint;
        if (!satisfies(argument, constraint) && compilerMutation() != 92) { // mutation 92
            report(DiagnosticCode::TypeMismatch, *typeNode.children[i],
                   tyName(argument) + " is not " + constraintName(constraint) + " (needed by `" +
                       info->typeParameters[i]->name + "` of `" + info->name + "`)" +
                       constraintReason(argument, constraint));
            return Ty::Error;
        }
        arguments.push_back(argument);
    }
    return Ty::structOf(info, arguments);
}

Ty TypeResolver::resolveChannelType(const SyntaxNode &typeNode) {
    if (typeNode.children.size() != 1 || program_.channelStruct == nullptr) {
        report(DiagnosticCode::TypeMismatch, typeNode,
               "`channel` takes one type argument: `channel<T>`");
        return Ty::Error;
    }
    Ty element = resolveType(*typeNode.children[0]);
    if (element == Ty::Void) {
        report(DiagnosticCode::TypeMismatch, typeNode, "`channel<void>` does not exist");
        return Ty::Error;
    }
    if (element == Ty::Error || !requireSendable(typeNode, element, "channel type"))
        return Ty::Error;
    return Ty::structOf(program_.channelStruct, {element});
}

Ty TypeResolver::resolveSyncType(const SyntaxNode &typeNode) {
    std::string name(typeNode.text);
    if (typeNode.children.size() != 1) {
        report(DiagnosticCode::TypeMismatch, typeNode,
               "`" + name + "` takes one type argument: `" + name + "<T>`");
        return Ty::Error;
    }
    Ty element = resolveType(*typeNode.children[0]);
    if (element == Ty::Error)
        return Ty::Error;
    if (name == "atomic") {
        if (element != Ty::Int && element != Ty::Long && element != Ty::Uint &&
            element != Ty::Bool && element != Ty::Decimal) {
            report(DiagnosticCode::TypeMismatch, typeNode,
                   "`atomic<T>` holds an int, long, uint, bool or decimal, not " + tyName(element),
                   "use a `mutex` for other data");
            return Ty::Error;
        }
        auto found = program_.syncStructs.find("__Atomic_" + tyName(element));
        if (found == program_.syncStructs.end())
            return Ty::Error;
        program_.usedAtomics.insert(found->second);
        return Ty::structOf(found->second);
    }
    if (element == Ty::Void || element.is(TyKind::Optional) || isHandleTy(element)) {
        report(DiagnosticCode::TypeMismatch, typeNode,
               "`mutex<" + tyName(element) + ">` does not exist");
        return Ty::Error;
    }
    if (!requireSendable(typeNode, element, "mutex type"))
        return Ty::Error;
    auto found = program_.syncStructs.find("__Mutex");
    return found == program_.syncStructs.end() ? Ty::Error : Ty::structOf(found->second, {element});
}

Ty TypeResolver::resolveSharedType(const SyntaxNode &typeNode) {
    Ty element = resolveType(*typeNode.children[0]);
    if (element == Ty::Error)
        return Ty::Error;
    Ty shared = Ty::sharedOf(element);
    if (shared == element) {
        report(DiagnosticCode::TypeMismatch, typeNode,
               "`shared<T>` needs a struct or array, found " + tyName(element));
        return Ty::Error;
    }
    return requireSendable(typeNode, element, "share") ? shared : Ty::Error;
}

std::vector<TypeParameterInfo *> TypeResolver::declareTypeParameters(const SyntaxNode *list) {
    std::vector<TypeParameterInfo *> result;
    if (list == nullptr || list->kind != NodeKind::TypeParameters)
        return result;
    for (const SyntaxNode *node : list->children) {
        auto info = std::make_unique<TypeParameterInfo>();
        info->name = std::string(node->text);
        info->node = node;
        for (const TypeParameterInfo *earlier : result)
            if (earlier->name == info->name)
                report(DiagnosticCode::DuplicateDeclaration, *node,
                       "type parameter `" + info->name + "` is declared twice");
        if (!node->children.empty()) {
            std::string_view name = node->children[0]->text;
            if (name == "Equatable")
                info->constraint = Constraint::Equatable;
            else if (name == "Comparable")
                info->constraint = Constraint::Comparable;
            else if (name == "Serializable")
                info->constraint = Constraint::Serializable;
            else if (name == "Hashable")
                info->constraint = Constraint::Hashable;
            else
                report(DiagnosticCode::NotSupportedYet, *node->children[0],
                       "unknown constraint `" + std::string(name) + "`",
                       "the built-in constraints are "
                       "Equatable, Comparable, Hashable and Serializable");
        }
        result.push_back(info.get());
        program_.typeParameters.push_back(std::move(info));
    }
    return result;
}

const SyntaxNode *TypeResolver::typeParameterList(const SyntaxNode &declaration) {
    if (declaration.kind == NodeKind::Function)
        return declaration.children.size() > 3 ? declaration.children[3] : nullptr;
    if (!declaration.children.empty() && declaration.children[0]->kind == NodeKind::TypeParameters)
        return declaration.children[0];
    return nullptr;
}

// DECISIONS.md L-7.10: Equatable = `==`/`!=` work, Comparable = also `<`, `<=`, `>`, `>=`,
// Hashable (K-158) = `==`/`!=` work and the value can be a key of a `Map`.
bool TypeResolver::satisfies(Ty type, Constraint constraint) {
    if (constraint == Constraint::None)
        return true;
    if (constraint == Constraint::Serializable)
        return serializeProblem(type).empty();
    if (type.is(TyKind::TypeParameter)) {
        Constraint own = type.typeParameter()->constraint;
        if (constraint == Constraint::Equatable) // mutation 981: Hashable does not give `==`
            return own != Constraint::None && own != Constraint::Serializable &&
                   (own != Constraint::Hashable || compilerMutation() != 981);
        return own == constraint;
    }
    if (constraint == Constraint::Hashable) // mutation 980: a double is accepted as a key
        return isHashable(type) || (type == Ty::Double && compilerMutation() == 980);
    return constraint == Constraint::Comparable ? isComparable(type) : isEquatable(type);
}

// The type of `this` in a class: a generic class sees itself with its own type parameters.
Ty TypeResolver::selfType(StructInfo *info) {
    if (info->typeParameters.empty())
        return Ty::structOf(info);
    std::vector<Ty> arguments;
    for (TypeParameterInfo *parameter : info->typeParameters)
        arguments.push_back(Ty::typeParameterOf(parameter));
    return Ty::structOf(info, arguments);
}

} // namespace saqut::compiler
