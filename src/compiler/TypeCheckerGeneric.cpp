// Type checker: generics (DECISIONS.md L-7.7, 7.10; monomorphization DECISIONS.md K-41). A generic
// body is checked once with `T` as an opaque type: only what its constraint allows works on it
// (`==`/`!=` with Equatable, also `<`... with Comparable). At a call the type arguments are worked
// out from the arguments; the emitter makes one copy per set of type arguments.
#include "compiler/CompilerMutation.h"
#include "compiler/TypeChecker.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;
using Constraint = TypeParameterInfo::Constraint;

std::vector<TypeParameterInfo *> TypeChecker::declareTypeParameters(const SyntaxNode *list) {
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
            else
                report(DiagnosticCode::NotSupportedYet, *node->children[0],
                       "unknown constraint `" + std::string(name) + "`",
                       "the built-in constraints are Equatable and Comparable");
        }
        result.push_back(info.get());
        program_.typeParameters.push_back(std::move(info));
    }
    return result;
}

const SyntaxNode *TypeChecker::typeParameterList(const SyntaxNode &declaration) {
    if (declaration.kind == NodeKind::Function)
        return declaration.children.size() > 3 ? declaration.children[3] : nullptr;
    if (!declaration.children.empty() && declaration.children[0]->kind == NodeKind::TypeParameters)
        return declaration.children[0];
    return nullptr;
}

// DECISIONS.md L-7.10: Equatable = `==`/`!=` work, Comparable = also `<`, `<=`, `>`, `>=`.
bool TypeChecker::satisfies(Ty type, Constraint constraint) {
    if (constraint == Constraint::None)
        return true;
    if (type.is(TyKind::TypeParameter)) {
        Constraint own = type.typeParameter()->constraint;
        return own == Constraint::Comparable ||
               (constraint == Constraint::Equatable && own == Constraint::Equatable);
    }
    if (constraint == Constraint::Comparable)
        return isNumericTy(type) || type == Ty::String; // K-91: string compares by bytes
    return isNumericTy(type) || type == Ty::Bool || type == Ty::String || type.is(TyKind::Enum);
}

static const char *constraintName(Constraint constraint) {
    return constraint == Constraint::Comparable ? "Comparable" : "Equatable";
}

// The type of `this` in a class: a generic class sees itself with its own type parameters.
Ty TypeChecker::selfType(StructInfo *info) {
    if (info->typeParameters.empty())
        return Ty::structOf(info);
    std::vector<Ty> arguments;
    for (TypeParameterInfo *parameter : info->typeParameters)
        arguments.push_back(Ty::typeParameterOf(parameter));
    return Ty::structOf(info, arguments);
}

// `Name<A, B>`: a generic struct or class with as many type arguments as it declares, each
// meeting its constraint.
Ty TypeChecker::resolveGenericType(const SyntaxNode &typeNode) {
    auto found = module_->structs.find(std::string(typeNode.text));
    StructInfo *info = found == module_->structs.end() ? nullptr : found->second;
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
                       info->typeParameters[i]->name + "` of `" + info->name + "`)");
            return Ty::Error;
        }
        arguments.push_back(argument);
    }
    return Ty::structOf(info, arguments);
}

// Binds the callee's type parameters by matching a parameter type against an argument type.
void TypeChecker::unify(Ty parameter, Ty actual, const FunctionInfo &target,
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

// A call of a generic function: arguments that show their type first, bare literals after with
// the worked-out type as their context; every type parameter must be worked out.
Ty TypeChecker::checkGenericCall(const SyntaxNode &node, const FunctionInfo &target,
                                 const Ty *receiver) {
    // a member call `a.map(f)` passes the receiver as the first parameter: it is already checked
    size_t first = receiver != nullptr ? 1 : 0;
    size_t given = node.children.size() - 1;
    size_t count = given + first;
    if (count != target.parameters.size()) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "function `" + target.name + "` takes " +
                   std::to_string(target.parameters.size() - first) + " argument(s), found " +
                   std::to_string(given));
        for (size_t i = 1; i < node.children.size(); ++i)
            argumentType(*node.children[i]);
        return Ty::Error;
    }
    TypeBindings bindings;
    std::vector<Ty> actual(count, Ty::Error);
    if (receiver != nullptr) {
        actual[0] = *receiver;
        unify(target.parameters[0], *receiver, target, bindings);
    }
    for (int round = 0; round < 2; ++round)
        for (size_t i = first; i < count; ++i) {
            const SyntaxNode &argument = *node.children[i - first + 1];
            bool late = isLiteralLike(argument) || argument.kind == NodeKind::Null;
            if (late != (round == 1))
                continue;
            Ty hint = substitute(target.parameters[i], bindings);
            actual[i] =
                checkArgumentValue(argument, containsTypeParameter(hint) ? Ty::Error : hint);
            unify(target.parameters[i], actual[i], target, bindings);
        }
    for (Ty type : actual)
        if (type == Ty::Error)
            return Ty::Error;
    std::vector<Ty> arguments;
    for (const TypeParameterInfo *parameter : target.typeParameters) {
        Ty bound = Ty::Error;
        for (const auto &[own, type] : bindings)
            if (own == parameter)
                bound = type;
        if (bound == Ty::Error) {
            report(DiagnosticCode::TypeMismatch, node,
                   "the type `" + parameter->name + "` of `" + target.name +
                       "` cannot be worked out from the arguments");
            return Ty::Error;
        }
        if (!satisfies(bound, parameter->constraint) && compilerMutation() != 93) { // mutation 93
            report(DiagnosticCode::TypeMismatch, node,
                   tyName(bound) + " is not " + constraintName(parameter->constraint) +
                       " (needed by `" + parameter->name + "` of `" + target.name + "`)");
            return Ty::Error;
        }
        arguments.push_back(bound);
    }
    bool ok = true;
    for (size_t i = first; i < count; ++i) {
        Ty expected = substitute(target.parameters[i], bindings);
        if (!accepts(expected, actual[i])) {
            report(DiagnosticCode::TypeMismatch, *node.children[i - first + 1],
                   "argument " + std::to_string(i - first + 1) + " of `" + target.name + "`: expected " +
                       tyName(expected) + ", found " + tyName(actual[i]));
            ok = false;
        }
    }
    program_.typeArguments[&node] = arguments;
    return ok ? substitute(target.returnType, bindings) : Ty::Error;
}

// A copy of a signature with the bindings of a generic receiver (methods, constructors).
FunctionInfo TypeChecker::boundSignature(const FunctionInfo &function, Ty owner) {
    FunctionInfo copy;
    copy.name = function.name;
    copy.parameterNames = function.parameterNames;
    TypeBindings bindings = bindingsOf(owner);
    copy.returnType = substitute(function.returnType, bindings);
    for (Ty parameter : function.parameters)
        copy.parameters.push_back(substitute(parameter, bindings));
    return copy;
}

} // namespace saqut::compiler
