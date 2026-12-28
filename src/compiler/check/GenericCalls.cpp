// CallChecker: generic calls and the built-in functions (DECISIONS.md L-7.7, L-8.5).
#include "compiler/check/BodyChecker.h"
#include "compiler/check/NumericRules.h"
#include "compiler/check/Serializable.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

// What to write when `sortBy` of the library is given a comparison instead of a key function.
std::string sortByHint(const FunctionInfo &target, const TypeBindings &bindings) {
    if (target.name != "sortBy" || target.module == nullptr || !target.module->isStandard)
        return {};
    std::string element = "T";
    for (const auto &[parameter, type] : bindings)
        if (parameter == target.typeParameters.front())
            element = tyName(type);
    return "`sortBy` takes a function that gives the key of one element; to compare two elements "
           "write `sort(int(a : " +
           element + ", b : " + element + ") { ... })`";
}

} // namespace

namespace {

// `[1, 2]`: nothing but number literals, so it can take the type another argument shows.
bool isLiteralArray(const SyntaxNode &node) {
    if (node.kind != NodeKind::ArrayLiteral || node.children.empty())
        return false;
    for (const SyntaxNode *element : node.children)
        if (!isLiteralLike(*element))
            return false;
    return true;
}

} // namespace

// A non-empty array literal where the element type is still to be worked out: the elements are
// typed without context and must all be the same.
Ty CallChecker::arrayArgument(const SyntaxNode &argument, Ty hint) {
    Ty element = Ty::Error;
    bool known = true, same = true;
    for (const SyntaxNode *item : argument.children) {
        Ty type = check_.expressions.checkValue(*item, Ty::Error);
        known = known && type != Ty::Error;
        same = same && (element == Ty::Error || type == element);
        if (element == Ty::Error)
            element = type;
    }
    if (!known)
        return Ty::Error;
    if (!same && compilerMutation() != 388) { // mutation 388: the first element decides
        report(DiagnosticCode::TypeMismatch, argument,
               "the element type of this array literal is not known",
               "declare it first: `let values : int[] = [1, 2];`");
        return Ty::Error;
    }
    return record(argument, Ty::arrayOf(element));
}

std::optional<Ty> CallChecker::checkInferredNew(const SyntaxNode &node, StructInfo &generic) {
    const FunctionInfo *constructor = generic.classInfo->constructor;
    size_t count = node.children.size() - 1;
    if (constructor == nullptr || constructor->variadic ||
        constructor->parameters.size() != count ||
        compilerMutation() == 387) // mutation 387: nothing is inferred for `new`
        return std::nullopt;
    for (size_t i = 1; i < node.children.size(); ++i)
        if (node.children[i]->kind == NodeKind::SpreadArgument)
            return std::nullopt;
    FunctionInfo target;
    target.name = generic.name;
    target.parameters = constructor->parameters;
    target.typeParameters = generic.typeParameters;
    TypeBindings bindings;
    std::vector<Ty> actual = bindGenericArguments(node, target, nullptr, bindings);
    for (Ty type : actual)
        if (type == Ty::Error)
            return Ty::Error;
    if (bindings.size() != generic.typeParameters.size()) {
        report(DiagnosticCode::TypeMismatch, *node.children[0],
               "`" + generic.name + "` is generic: write its type arguments",
               "for example `" + generic.name + "<int>`");
        return Ty::Error;
    }
    std::optional<std::vector<Ty>> arguments = typeArgumentsOf(node, target, bindings);
    if (!arguments)
        return Ty::Error;
    bool ok = true;
    for (size_t i = 0; i < count; ++i) {
        Ty expected = substitute(target.parameters[i], bindings);
        if (!types_.accepts(expected, actual[i])) {
            report(DiagnosticCode::TypeMismatch, *node.children[i + 1],
                   "argument " + std::to_string(i + 1) + " of `" + generic.name + "`: expected " +
                       tyName(expected) + ", found " + tyName(actual[i]),
                   TypeResolver::resultHint(expected, actual[i], check_.canPropagate()));
            ok = false;
        }
    }
    return ok ? Ty::structOf(&generic, *arguments) : Ty::Error;
}

// A call of a generic function: arguments that show their type first, bare literals after with
// the worked-out type as their context; every type parameter must be worked out.
Ty CallChecker::checkGenericCall(const SyntaxNode &node, const FunctionInfo &target,
                                 const Ty *receiver, const std::vector<Ty> *written) {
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
    // mutation 971: the written types are not used
    if (written != nullptr && compilerMutation() != 971)
        for (size_t i = 0; i < written->size() && i < target.typeParameters.size(); ++i)
            bindings.push_back({target.typeParameters[i], (*written)[i]});
    std::vector<Ty> actual = bindGenericArguments(node, target, receiver, bindings);
    for (Ty type : actual)
        if (type == Ty::Error)
            return Ty::Error;
    std::optional<std::vector<Ty>> arguments = typeArgumentsOf(node, target, bindings);
    if (!arguments)
        return Ty::Error;
    bool ok = true;
    for (size_t i = first; i < count; ++i) {
        Ty expected = substitute(target.parameters[i], bindings);
        if (!types_.accepts(expected, actual[i])) {
            report(DiagnosticCode::TypeMismatch, *node.children[i - first + 1],
                   "argument " + std::to_string(i - first + 1) + " of `" + target.name +
                       "`: expected " + tyName(expected) + ", found " + tyName(actual[i]),
                   actual[i].is(TyKind::Function)
                       ? sortByHint(target, bindings)
                       : TypeResolver::resultHint(expected, actual[i], check_.canPropagate()));
            ok = false;
        }
    }
    program_.typeArguments[&node] = *arguments;
    return ok ? substitute(target.returnType, bindings) : Ty::Error;
}

// The argument types of a generic call, binding the type parameters on the way.
std::vector<Ty> CallChecker::bindGenericArguments(const SyntaxNode &node,
                                                  const FunctionInfo &target, const Ty *receiver,
                                                  TypeBindings &bindings) {
    size_t first = receiver != nullptr ? 1 : 0;
    size_t count = node.children.size() - 1 + first;
    std::vector<Ty> actual(count, Ty::Error);
    TypeBindings written = bindings;
    if (receiver != nullptr) {
        actual[0] = *receiver;
        types_.unify(target.parameters[0], *receiver, target, bindings);
    }
    for (int round = 0; round < 2; ++round)
        for (size_t i = first; i < count; ++i) {
            const SyntaxNode &argument = *node.children[i - first + 1];
            bool late = isLiteralLike(argument) || argument.kind == NodeKind::Null ||
                        isLiteralArray(argument);
            if (late != (round == 1))
                continue;
            Ty hint = substitute(target.parameters[i], bindings);
            if (!containsTypeParameter(hint))
                actual[i] = checkArgumentValue(argument, hint);
            else if (argument.kind == NodeKind::ArrayLiteral && !argument.children.empty() &&
                     hint.is(TyKind::Array))
                actual[i] = arrayArgument(argument, hint);
            else {
                actual[i] = checkArgumentValue(argument, Ty::Error);
                // `T[]`, `Box<T>`: not an opt parameter, so a narrowed name gives its value
                if (!hint.is(TyKind::TypeParameter) && !hint.is(TyKind::Optional))
                    actual[i] = check_.expressions.demand(argument, actual[i]);
            }
            types_.unify(target.parameters[i], actual[i], target, bindings);
        }
    // The declared types first, so that nothing that compiled changes; only when they do not fit,
    // the narrowed names give their values (DECISIONS.md K-194)
    if (genericFits(target, actual, bindings) ||
        compilerMutation() == 1451) // mutation 1451: no second try
        return actual;
    std::vector<Ty> values = actual;
    for (size_t i = first; i < count; ++i) {
        const SyntaxNode &argument = *node.children[i - first + 1];
        if (values[i].is(TyKind::Optional) && !target.parameters[i].is(TyKind::Optional) &&
            check_.expressions.isNarrowedName(argument))
            values[i] = values[i].element();
    }
    TypeBindings second = written;
    for (size_t i = 0; i < count; ++i) // the receiver first, then in the order written
        types_.unify(target.parameters[i], values[i], target, second);
    if (values == actual || !genericFits(target, values, second))
        return actual; // reported with the declared types
    for (size_t i = first; i < count; ++i)
        if (values[i] != actual[i])
            check_.expressions.demand(*node.children[i - first + 1], actual[i]);
    bindings = second;
    return values;
}

bool CallChecker::genericFits(const FunctionInfo &target, const std::vector<Ty> &actual,
                              const TypeBindings &bindings) const {
    for (const TypeParameterInfo *parameter : target.typeParameters) {
        Ty bound = Ty::Error;
        for (const auto &[own, type] : bindings)
            if (own == parameter)
                bound = type;
        if (bound == Ty::Error || !TypeResolver::satisfies(bound, parameter->constraint))
            return false;
    }
    for (size_t i = 0; i < actual.size() && i < target.parameters.size(); ++i)
        if (!types_.accepts(substitute(target.parameters[i], bindings), actual[i]))
            return false;
    return true;
}

// Every type parameter must be worked out and meet its constraint. Nothing: reported.
std::optional<std::vector<Ty>> CallChecker::typeArgumentsOf(const SyntaxNode &node,
                                                            const FunctionInfo &target,
                                                            const TypeBindings &bindings) {
    std::vector<Ty> arguments;
    for (const TypeParameterInfo *parameter : target.typeParameters) {
        Ty bound = Ty::Error;
        for (const auto &[own, type] : bindings)
            if (own == parameter)
                bound = type;
        if (bound == Ty::Error) {
            report(DiagnosticCode::TypeMismatch, node,
                   "the type `" + parameter->name + "` of `" + target.name +
                       "` cannot be worked out from the arguments",
                   "write the types: `" + target.name + "<...>(...)`");
            return std::nullopt;
        }
        if (!TypeResolver::satisfies(bound, parameter->constraint) &&
            compilerMutation() != 93) { // mutation 93
            if (parameter->constraint == TypeParameterInfo::Constraint::Serializable) {
                report(DiagnosticCode::TypeMismatch, node,
                       "`" + tyName(bound) + "` cannot be serialized: " + serializeProblem(bound) +
                           " (needed by `" + parameter->name + "` of `" + target.name + "`)",
                       "only numbers, bool, string, decimal, enums, structs, arrays and opts of "
                       "them can be");
                return std::nullopt;
            }
            report(DiagnosticCode::TypeMismatch, node,
                   tyName(bound) + " is not " +
                       TypeResolver::constraintName(parameter->constraint) + " (needed by `" +
                       parameter->name + "` of `" + target.name + "`)" +
                       TypeResolver::constraintReason(bound, parameter->constraint),
                   bound == Ty::Bool ? sortByHint(target, bindings) : std::string());
            return std::nullopt;
        }
        arguments.push_back(bound);
    }
    return arguments;
}

namespace {

// What to write instead of a `print` of a value that has no text.
std::string printHint(Ty type) {
    if (type.is(TyKind::Optional))
        return "test it for `null` first and print a part that has a text";
    if (type.is(TyKind::Result))
        return "open the Result first: `print(value?)`";
    if (type.is(TyKind::Struct) && type.structInfo()->classInfo != nullptr)
        return "give the class a method `public string toString()`, or print a field";
    if (type.is(TyKind::Struct))
        return "print a part that has a text, for example a field: `print(value.name)`";
    return "`print` takes a value that has a `toString()`";
}

} // namespace

// What `value.toString()` gives for a value of this type; nothing if there is no such method.
std::optional<Ty> CallChecker::textMethodType(Ty type) {
    if (type.is(TyKind::Struct) && type.structInfo()->classInfo != nullptr) {
        MethodInfo *method = TypeResolver::findMethod(type.structInfo(), "toString");
        if (method == nullptr)
            return std::nullopt;
        FunctionInfo bound = TypeResolver::boundSignature(*method->function, type);
        if (!bound.parameters.empty())
            return std::nullopt;
        return bound.returnType;
    }
    // an enum has the names of its values; an opt has a text when what it holds has one
    if (type.is(TyKind::Enum))
        return Ty::String;
    if (type.is(TyKind::Optional)) {
        Ty inner = type.element();
        if (inner.is(TyKind::Struct) && inner.structInfo()->classInfo != nullptr) {
            MethodInfo *method = TypeResolver::findMethod(inner.structInfo(), "toString");
            if (method == nullptr || method->access != "public")
                return std::nullopt;
            uses_.noteMethodCall(*method);
        }
        std::optional<Ty> held = textMethodType(inner);
        return held == Ty::String ? held : std::nullopt;
    }
    int arguments = body_.callArguments; // of the call this question is asked for
    body_.callArguments = 0;
    FunctionInfo *member = standard_.standardMemberFor(type, "toString");
    body_.callArguments = arguments;
    if (member == nullptr)
        return std::nullopt;
    // the one generic `toString` is that of the arrays, and it gives a string
    return member->typeParameters.empty() ? member->returnType : Ty::String;
}

// `print(x)` of anything but a string or an int is `print(x.toString())`: the call is written into
// the tree, so every later stage sees an ordinary method call (ownership, locks, panics).
Ty CallChecker::checkPrint(const SyntaxNode &node) {
    size_t argumentCount = node.children.size() - 1;
    if (argumentCount != 1) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "print takes exactly one argument, found " + std::to_string(argumentCount),
               "available: print(value)");
        for (size_t i = 1; i < node.children.size(); ++i)
            check_.expressions.checkValue(*node.children[i], Ty::Error);
        return Ty::Error;
    }
    const SyntaxNode &argument = *node.children[1];
    Ty type = check_.members.receiverType(argument);
    if (type == Ty::Error)
        return Ty::Error;
    for (auto &builtin : program_.builtins) {
        if (builtin->parameters[0] == type) {
            program_.callTargets[&node] = builtin.get();
            return Ty::Void;
        }
    }
    std::optional<Ty> text = textMethodType(type);
    // mutation 967: a `toString` that gives no plain string is taken too
    if (!text || (*text != Ty::String && compilerMutation() != 967)) {
        bool fails = text && text->is(TyKind::Result);
        report(DiagnosticCode::NoMatchingOverload, node,
               "`print` cannot write " + tyName(type) + ": " +
                   (text ? "its `toString()` gives " + tyName(*text) + ", not string"
                         : "it has no `toString()`"),
               // mutation 765: the old hint, which does not compile for most types
               compilerMutation() == 765
                   ? std::string("convert explicitly, for example `print(value as int)`")
               : fails ? std::string("open the Result first: `print(value.toString()?)`")
                       : printHint(type));
        return Ty::Error;
    }
    const SyntaxNode *receiver = &argument;
    while (receiver->kind == NodeKind::Paren)
        receiver = receiver->children[0];
    SyntaxNode *member = program_.synthesized.create(NodeKind::Member, argument.span, "toString");
    member->children = {receiver};
    SyntaxNode *call = program_.synthesized.create(NodeKind::Call, argument.span);
    call->children = {member};
    body_.typedReceiver = receiver->kind == NodeKind::This ? nullptr : receiver;
    Ty written = check_.expressions.checkValue(*call, Ty::Error);
    body_.typedReceiver = nullptr;
    if (written == Ty::Error)
        return Ty::Error;
    const_cast<SyntaxNode &>(node).children[1] = call;
    for (auto &builtin : program_.builtins)
        if (builtin->parameters[0] == Ty::String)
            program_.callTargets[&node] = builtin.get();
    return Ty::Void;
}

// `Error(message)`, `Error(message, kind)`, `Error(message, kind, code)` and `Error(message,
// cause)`: a value of the built-in Error struct (DECISIONS.md K-169). The emitter tells the forms
// apart by the type of the second argument.
Ty CallChecker::checkErrorCall(const SyntaxNode &node) {
    const std::string forms =
        "write `Error(\"message\")`, `Error(\"message\", ErrorType.NotFound)`, "
        "`Error(\"message\", ErrorType.NotFound, \"code\")` or "
        "`Error(\"message\", cause)`";
    size_t count = node.children.size() - 1;
    if (count < 1 || count > 3) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "`Error` takes 1 to 3 arguments, found " + std::to_string(count), forms);
        for (size_t i = 1; i < node.children.size(); ++i)
            check_.expressions.checkValue(*node.children[i], Ty::Error);
        return Ty::Error;
    }
    bool valid = true;
    Ty message = check_.expressions.checkValue(*node.children[1], Ty::String);
    if (message != Ty::Error && message != Ty::String) {
        report(DiagnosticCode::TypeMismatch, *node.children[1],
               "the message of `Error` must be a string, found " + tyName(message), forms);
        valid = false;
    }
    Ty second = Ty::Error;
    if (count >= 2) {
        second = check_.expressions.checkValue(*node.children[2], Ty::Error);
        bool isKind = second == Ty::enumOf(program_.errorTypeEnum);
        bool isCause = second == types_.errorType();
        if (second == Ty::Error) {
            valid = false;
        } else if (!isKind && !isCause) {
            std::string hint = forms;
            if (second == Ty::optionalOf(types_.errorType()))
                hint = "unwrap the cause first: it may be null";
            else if (second == Ty::String)
                hint = "a code comes third: `Error(\"message\", ErrorType.Other, \"code\")`";
            report(DiagnosticCode::TypeMismatch, *node.children[2],
                   "the second argument of `Error` must be an ErrorType or the Error it wraps, "
                   "found " +
                       tyName(second),
                   hint);
            valid = false;
        }
    }
    if (count == 3) {
        Ty code = check_.expressions.checkValue(*node.children[3], Ty::String);
        if (second == types_.errorType()) {
            report(DiagnosticCode::WrongArgumentCount, *node.children[3],
                   "a wrapped Error gives its own code: `Error(\"message\", cause)` takes "
                   "nothing else");
            valid = false;
        } else if (code != Ty::Error && code != Ty::String) {
            report(DiagnosticCode::TypeMismatch, *node.children[3],
                   "the code of `Error` must be a string, found " + tyName(code), forms);
            valid = false;
        }
    }
    program_.errorCalls.insert(&node);
    return !valid || message == Ty::Error ? Ty::Error : types_.errorType();
}

// `weak(x)`: a weak reference to the class object x (docs/ADR.md ADR-5). x must be a class value,
// not an opt: unwrap it first, so the program decides what a missing object means.
Ty CallChecker::checkWeakCall(const SyntaxNode &node) {
    size_t count = node.children.size() - 1;
    if (count != 1) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "`weak` takes 1 argument (the object), found " + std::to_string(count));
        for (size_t i = 1; i < node.children.size(); ++i)
            check_.expressions.checkValue(*node.children[i], Ty::Error);
        return Ty::Error;
    }
    Ty target = check_.expressions.checkValue(*node.children[1], Ty::Error);
    if (target == Ty::Error)
        return Ty::Error;
    if (!isWeakTarget(target)) {
        report(DiagnosticCode::TypeMismatch, *node.children[1],
               "`weak(x)` needs a class object, found " + tyName(target),
               target.is(TyKind::Optional) ? "unwrap the opt first"
                                           : "only class objects can be weak targets");
        return Ty::Error;
    }
    program_.weakCalls.insert(&node);
    return Ty::weakOf(target);
}

} // namespace saqut::compiler
