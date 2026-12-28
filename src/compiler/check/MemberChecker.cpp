// MemberChecker: members of values, type names and enums (DECISIONS.md L-9, L-10).
#include "compiler/BuiltinMembers.h"
#include "compiler/check/BodyChecker.h"
#include "compiler/check/InferredType.h"
#include "frontend/ForeignWordHints.h"
#include "support/CompilerMutation.h"
#include "support/EditDistance.h"
#include <utility>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

MemberChecker::MemberChecker(BodyChecker &check)
    : CheckerPart(check.context()), check_(check), types_(check.types), uses_(check.uses),
      standard_(check.standard) {}

std::optional<MemberSignature> MemberChecker::resolveMember(const SyntaxNode &node, bool asCall) {
    bool writes = std::exchange(body_.assigningField, false); // only this member, not its object
    const SyntaxNode &object = *node.children[0];
    std::string name(node.text);
    if (context_.isProbe(name)) {
        probeMember(node);
        return std::nullopt;
    }
    if (StructInfo *type = classNamed(object))
        return staticValue(node, *type, asCall, writes);
    Ty typeName = typeNameOf(object);
    if (typeName.is(TyKind::Enum)) {
        record(object, typeName);
        return enumMember(node, typeName, asCall);
    }
    MemberLookup lookup;
    if (typeName != Ty::Error) {
        record(object, typeName);
        lookup = typeMemberLookup(node, typeName, name, asCall);
    } else {
        lookup = valueMemberLookup(node, name, asCall, writes);
    }
    if (lookup.decided)
        return lookup.member;
    return acceptMember(node, name, std::move(lookup), asCall);
}

// The value a method is called on. There is no context there, but an array of constants shows its
// element type itself: `[1, 2].map(...)`. A declaration still needs the type written (L-1.1).
Ty MemberChecker::receiverType(const SyntaxNode &object) {
    if (&object == body_.typedReceiver) {
        body_.typedReceiver = nullptr;
        return program_.types.at(&object);
    }
    if (object.kind == NodeKind::Paren)
        return record(object, receiverType(*object.children[0]));
    bool constants = object.kind == NodeKind::ArrayLiteral && !object.children.empty();
    for (const SyntaxNode *element : object.children)
        constants = constants && (literalTypeOf(*element) != Ty::Error ||
                                  compilerMutation() == 649); // mutation 649: any element
    if (constants && compilerMutation() != 648) // mutation 648: constants show no type
        return check_.calls.arrayArgument(object, Ty::Error);
    return check_.expressions.checkValue(object, Ty::Error);
}

// `int.parse`, `int.max`: a member of a type name.
MemberChecker::MemberLookup MemberChecker::typeMemberLookup(const SyntaxNode &node, Ty typeName,
                                                            const std::string &name, bool asCall) {
    MemberLookup lookup;
    if (asCall) // K-89: a type member written in std/ (`int.parse(s)`)
        if (FunctionInfo *function = standard_.standardMemberFor(typeName, name, true)) {
            program_.memberFunctions[&node] = function;
            program_.builtinMembers[&node] = BuiltinMember::StandardFunction;
            std::vector<Ty> parameters(function->parameters.begin() + 1,
                                       function->parameters.end());
            size_t required = parameters.size();
            return found(MemberSignature{BuiltinMember::StandardFunction, true,
                                         function->returnType, std::move(parameters), required});
        }
    lookup.member = typeMember(typeName, name);
    lookup.available = availableTypeMembers(typeName);
    for (const auto &[memberName, functions] : standard_.members()) // K-89: listed too
        for (const FunctionInfo *function : functions)
            if (function->typeMember && function->parameters[0] == typeName)
                lookup.available += (lookup.available.empty() ? "" : ", ") + memberName;
    lookup.owner = "type `" + tyName(typeName) + "`";
    return lookup;
}

// The name of an `extern optional` block of this file, unless a local hides it.
bool MemberChecker::isExternName(const SyntaxNode &node) {
    std::string name(node.text);
    return module_->externNames.count(name) != 0 &&
           check_.scopes.resolveName(node, name, false) == nullptr;
}

// `x.name`: a field or method of the value's class or struct, a std member or a built-in one.
MemberChecker::MemberLookup MemberChecker::valueMemberLookup(const SyntaxNode &node,
                                                             const std::string &name, bool asCall,
                                                             bool writes) {
    const SyntaxNode &object = *node.children[0];
    MemberLookup lookup;
    if (object.kind == NodeKind::Name && isExternName(object)) {
        if (!asCall || name != "load") {
            report(DiagnosticCode::InvalidOperandType, node,
                   "`" + std::string(object.text) + "` has one member: `load()`");
            return found(std::nullopt);
        }
        program_.builtinMembers[&node] = BuiltinMember::ForeignLoad;
        program_.externLoads[&node] = module_->externNames.at(std::string(object.text));
        return found(
            MemberSignature{BuiltinMember::ForeignLoad, true, Ty::resultOf(Ty::Void), {}, 0});
    }
    Ty base = object.kind == NodeKind::This ? record(object, checkThis(object, true))
              : asCall                      ? receiverType(object)
                                            : check_.expressions.checkValue(object, Ty::Error);
    // `x.toString()` of an opt stays what it was; every other member is one of the value
    bool optText = base.is(TyKind::Optional) && asCall && name == "toString" &&
                   check_.calls.textMethodType(base) == Ty::String;
    if (!optText)
        base = check_.expressions.demand(object, base);
    if (base == Ty::Error)
        return found(std::nullopt);
    // the value of a mutex is reached through `lock` only: the methods of the std class behind it
    // are what that statement calls, not the user's (mutation 1116: they are)
    if (isMutexTy(base) && !module_->isStandard && compilerMutation() != 1116) {
        report(DiagnosticCode::UndefinedName, node,
               "`" + tyName(base) + "` has no member `" + name + "`",
               "use `lock (m as value) { ... }`");
        return found(std::nullopt);
    }
    // built in members of `channel<T>`, though the type behind it is a std class
    bool channelMember = isChannelTy(base) && valueMember(base, name).has_value();
    if (!channelMember && base.is(TyKind::Struct) && base.structInfo()->classInfo != nullptr) {
        if (asCall)
            return found(classMethod(node, base));
        Ty field = checkClassField(node, base, writes);
        if (field == Ty::Error)
            return found(std::nullopt);
        return found(MemberSignature{BuiltinMember::StructField, false, field, {}, 0});
    }
    // std may give its own struct members (`process.kill()`); users cannot declare any
    // mutation 409: not even std
    bool standardCall = asCall && base.is(TyKind::Struct) && compilerMutation() != 409 &&
                        standard_.standardMemberFor(base, name) != nullptr;
    if (base.is(TyKind::Struct) && base.structInfo()->externHandle) {
        const StructInfo &handle = *base.structInfo();
        if (asCall && name == "close" && handle.closer != nullptr) {
            program_.builtinMembers[&node] = BuiltinMember::ForeignClose;
            uses_.recordCallTarget(node, *handle.closer);
            return found(MemberSignature{BuiltinMember::ForeignClose, true, Ty::Void, {}, 0});
        }
        report(DiagnosticCode::InvalidOperandType, node,
               "`" + handle.name + "` is a handle of a C library, it has no member `" + name + "`",
               handle.closer != nullptr ? std::string("its only method is `close()`")
               : name != "close"        ? std::string("pass it to a function of the `extern` block")
                                        : "to close it with `close()`, write its closer: `handle " +
                                              handle.name + " close(x) { ... }`");
        return found(std::nullopt);
    }
    if (!channelMember && !standardCall && base.is(TyKind::Struct)) {
        if (asCall) {
            report(DiagnosticCode::InvalidOperandType, node,
                   "`" + tyName(base) + "` has no methods: a struct holds only fields",
                   "write a function that takes the struct as a parameter");
            return found(std::nullopt);
        }
        // the path is kept as a list; reading `stack` writes it out (emit/ErrorEmitter.cpp)
        if (name == "stack" && base.structInfo() == program_.errorStruct) {
            program_.builtinMembers[&node] = BuiltinMember::ErrorStack;
            return found(MemberSignature{BuiltinMember::ErrorStack, false, Ty::String, {}, 0});
        }
        Ty field = checkFieldAccess(node, base);
        if (field == Ty::Error)
            return found(std::nullopt);
        // A cause is given when the Error is built, so a chain of causes never closes on itself
        if (writes && name == "cause" && base.structInfo() == program_.errorStruct) {
            report(DiagnosticCode::InvalidOperandType, node, "the `cause` of an Error is read only",
                   "wrap it instead: `Error(\"message\", cause)`");
        }
        return found(MemberSignature{BuiltinMember::StructField, false, field, {}, 0});
    }
    bool ownText = base.is(TyKind::Enum) || base.is(TyKind::Optional);
    if (asCall && ownText && name == "toString" &&
        check_.calls.textMethodType(base) == Ty::String) {
        program_.builtinMembers[&node] = BuiltinMember::ValueText;
        return found(MemberSignature{BuiltinMember::ValueText, true, Ty::String, {}, 0});
    }
    // a member written in std/ (DECISIONS.md K-78) is looked up before the built-in table
    if (asCall) {
        if (FunctionInfo *function = standard_.standardMemberFor(base, name)) {
            program_.memberFunctions[&node] = function;
            program_.builtinMembers[&node] = BuiltinMember::StandardFunction;
            if (!function->typeParameters.empty()) // checked by checkMethodCall
                return found(
                    MemberSignature{BuiltinMember::StandardFunction, true, Ty::Error, {}, 0});
            std::vector<Ty> parameters(function->parameters.begin() + 1,
                                       function->parameters.end());
            size_t required = parameters.size();
            return found(MemberSignature{BuiltinMember::StandardFunction, true,
                                         function->returnType, std::move(parameters), required});
        }
    }
    if (!asCall && standard_.standardMemberFor(base, name) != nullptr) {
        report(DiagnosticCode::InvalidOperandType, node,
               "`" + name + "` is a method: call it with `(...)`");
        return found(std::nullopt);
    }
    lookup.member = valueMember(base, name);
    lookup.available = availableValueMembers(base);
    int arguments = body_.callArguments;
    body_.callArguments = -1; // a member is listed whatever it takes
    size_t closest = 3;       // edits; a longer way is no typing mistake
    for (const auto &[memberName, functions] : standard_.members()) { // K-78: listed too
        if (standard_.standardMemberFor(base, memberName) == nullptr)
            continue;
        lookup.available += (lookup.available.empty() ? "" : ", ") + memberName;
        size_t distance = editDistance(memberName, name);
        if (distance < closest && distance < name.size()) {
            closest = distance;
            lookup.similar = memberName;
        }
    }
    if (!lookup.member) // while every member still counts, whatever it takes
        lookup.takeOut = heldMemberHint(object, base, name);
    body_.callArguments = arguments;
    lookup.owner = "`" + tyName(base) + "`";
    return lookup;
}

// What was looked up must exist and be used as what it is (called or read).
std::optional<MemberSignature> MemberChecker::acceptMember(const SyntaxNode &node,
                                                           const std::string &name,
                                                           MemberLookup lookup, bool asCall) {
    if (!lookup.member && name == "bytes" &&
        compilerMutation() == 119 && // mutation 119: bytes() works anywhere
        lookup.owner == "`" + tyName(Ty::String) + "`")
        lookup.member = MemberSignature{BuiltinMember::StringByteLength, true, Ty::Int, {}, 0};
    if (!lookup.member && name == "bytes" && lookup.owner == "`" + tyName(Ty::String) + "`") {
        report(DiagnosticCode::InvalidOperandType, node,
               "`bytes()` is only valid as a for-each source",
               "write `for (const b : byte in s.bytes())`");
        return std::nullopt;
    }
    if (!lookup.member) {
        std::string hint = lookup.similar.empty() ? "" : "did you mean `" + lookup.similar + "`? ";
        hint += lookup.available.empty() ? "" : "available: " + lookup.available;
        if (name == "toString" && lookup.owner.rfind("`opt<", 0) == 0)
            hint = "an opt has a `toString` when what it holds has a public one: test it for "
                   "`null` first";
        else if (!lookup.takeOut.empty())
            hint = lookup.takeOut;
        else if (std::string other = frontend::foreignMemberHint(
                     std::string_view(lookup.owner).substr(1, lookup.owner.size() - 2), name);
                 !other.empty())
            hint = other; // `owner` is the type between backticks
        report(DiagnosticCode::UndefinedName, node, lookup.owner + " has no member `" + name + "`",
               hint);
        return std::nullopt;
    }
    if (lookup.member->isMethod != asCall) {
        report(DiagnosticCode::InvalidOperandType, node,
               lookup.member->isMethod ? "`" + name + "` is a method: call it with `(...)`"
                                       : "`" + name + "` is not a method: remove the `(...)`");
        return std::nullopt;
    }
    program_.builtinMembers[&node] = lookup.member->member;
    return lookup.member;
}

MemberChecker::MemberLookup MemberChecker::found(std::optional<MemberSignature> member) {
    MemberLookup lookup;
    lookup.member = std::move(member);
    lookup.decided = true;
    return lookup;
}

Ty MemberChecker::checkMember(const SyntaxNode &node) {
    std::optional<MemberSignature> member = resolveMember(node, false);
    return member ? check_.threads.throughShared(*node.children[0], member->result) : Ty::Error;
}

// `a.push(v)`, `int.create(n, v)`: the arguments are checked against the member's parameters.
Ty MemberChecker::checkMethodCall(const SyntaxNode &node) {
    const SyntaxNode &callee = *node.children[0];
    body_.callArguments = static_cast<int>(node.children.size()) - 1;
    if (callee.text == "onMessage" && node.children.size() == 2 &&
        node.children[1]->kind == NodeKind::Lambda)
        body_.callbackLambda = node.children[1];
    std::optional<MemberSignature> member = resolveMember(callee, true);
    body_.callArguments = -1;
    size_t count = node.children.size() - 1;
    if (!member) {
        for (size_t i = 1; i < node.children.size(); ++i)
            check_.expressions.checkValue(*node.children[i], Ty::Error);
        return Ty::Error;
    }
    auto base = program_.types.find(callee.children[0]);
    if (base != program_.types.end() && base->second.isShared() && base->second.is(TyKind::Array)) {
        report(DiagnosticCode::WriteAfterShare, node,
               "a shared array has no methods: read it by index or with for-each",
               "`copy` it to get a value you can write");
        return Ty::Error;
    }
    if (member->member == BuiltinMember::StandardFunction) {
        FunctionInfo &function = *program_.memberFunctions.at(&callee);
        if (!function.typeParameters.empty()) { // a generic std member (monomorphized)
            Ty receiver = program_.types.at(callee.children[0]);
            Ty result = check_.calls.checkGenericCall(node, function, &receiver);
            if (result != Ty::Error)
                uses_.recordCallTarget(node, function);
            return result;
        }
    }
    if (member->member == BuiltinMember::StandardFunction) {
        std::vector<FunctionInfo *> overloads = standard_.standardOverloadsFor(
            program_.types.at(callee.children[0]), std::string(callee.text), count);
        if (overloads.size() > 1)
            return check_.threads.rejectTransferKeywords(node)
                       ? Ty::Error
                       : checkStandardOverload(node, overloads);
    }
    if (count < member->requiredParameters || count > member->parameters.size()) {
        report(DiagnosticCode::WrongArgumentCount, node,
               "`" + std::string(callee.text) + "` takes " +
                   std::to_string(member->requiredParameters) +
                   (member->parameters.size() > member->requiredParameters
                        ? " or " + std::to_string(member->parameters.size())
                        : "") +
                   " argument(s), found " + std::to_string(count));
        return Ty::Error;
    }
    Ty receiver = Ty::Error;
    if (member->member == BuiltinMember::ClassMethod) {
        auto found = program_.types.find(callee.children[0]);
        if (found != program_.types.end())
            receiver = found->second;
    }
    if (isChannelTy(receiver) && callee.text == "send")
        return check_.threads.checkSendArgument(node, receiver) ? member->result : Ty::Error;
    if (check_.threads.rejectTransferKeywords(node))
        return Ty::Error;
    bool ok = checkMemberArguments(node, *member);
    if (ok && member->member == BuiltinMember::StandardFunction)
        uses_.recordCallTarget(node, *program_.memberFunctions.at(&callee));
    return ok ? member->result : Ty::Error;
}

// Several std members of one name and arity: exactly one takes exactly the argument types, as with
// overloaded functions. A number literal takes its context only where every candidate agrees.
Ty MemberChecker::checkStandardOverload(const SyntaxNode &node,
                                        const std::vector<FunctionInfo *> &overloads) {
    const SyntaxNode &callee = *node.children[0];
    std::vector<Ty> arguments = {overloads.front()->parameters[0]};
    std::vector<size_t> deferred, wide;
    for (size_t i = 1; i < node.children.size(); ++i) {
        Ty shared = CallChecker::sharedParameter(overloads, i);
        if (shared == Ty::Error && CallChecker::compositeLiteral(*node.children[i]) != nullptr) {
            deferred.push_back(i);
            arguments.push_back(Ty::Error);
        } else if (shared == Ty::Error && CallChecker::isWideLiteral(*node.children[i])) {
            wide.push_back(i);
            arguments.push_back(Ty::Error);
        } else {
            arguments.push_back(check_.calls.checkArgumentValue(*node.children[i], shared));
        }
    }
    if (!wide.empty() && !check_.calls.checkWideLiterals(node, overloads, arguments, wide, 1))
        return Ty::Error;
    if (!deferred.empty())
        check_.calls.checkDeferredLiterals(node, overloads, arguments, deferred, 1);
    for (Ty argument : arguments)
        if (argument == Ty::Error)
            return Ty::Error;
    for (FunctionInfo *candidate : overloads)
        if (candidate->parameters == arguments) {
            program_.memberFunctions[&callee] = candidate;
            uses_.recordCallTarget(node, *candidate);
            return candidate->returnType;
        }
    std::string called, available;
    for (size_t i = 1; i < arguments.size(); ++i)
        called += (i == 1 ? "" : ", ") + tyName(arguments[i]);
    for (const FunctionInfo *candidate : overloads) {
        std::string parameters;
        for (size_t i = 1; i < candidate->parameters.size(); ++i)
            parameters += (i == 1 ? "" : ", ") + tyName(candidate->parameters[i]);
        available += (available.empty() ? "" : ", ") + candidate->name + "(" + parameters + ")";
    }
    report(DiagnosticCode::NoMatchingOverload, node,
           "no matching overload for " + std::string(callee.text) + "(" + called +
               "); available: " + available,
           "convert explicitly, for example `5 as long`");
    return Ty::Error;
}

bool MemberChecker::checkMemberArguments(const SyntaxNode &node, const MemberSignature &member) {
    const SyntaxNode &callee = *node.children[0];
    size_t count = node.children.size() - 1;
    bool ok = true;
    for (size_t i = 0; i < count; ++i) {
        Ty expected = member.parameters[i];
        Ty actual = check_.calls.checkArgumentValue(*node.children[i + 1], expected);
        if (actual == Ty::Error) {
            ok = false;
        } else if (!types_.accepts(expected, actual)) {
            report(DiagnosticCode::TypeMismatch, *node.children[i + 1],
                   "argument " + std::to_string(i + 1) + " of `" + std::string(callee.text) +
                       "`: expected " + tyName(expected) + ", found " + tyName(actual),
                   TypeResolver::resultHint(expected, actual, check_.canPropagate()));
            ok = false;
        }
    }
    return ok;
}

std::string MemberChecker::fieldList(const StructInfo &info) {
    std::string text;
    for (const FieldInfo &field : info.fields)
        text += (text.empty() ? "" : ", ") + field.name;
    return text;
}

// `object.<cursor>`
void MemberChecker::probeMember(const SyntaxNode &node) {
    const SyntaxNode &object = *node.children[0];
    if (object.kind == NodeKind::Name && isExternName(object)) {
        context_.probe(Probe::Kind::ExternBlock, Ty::Void); // `name.` of `extern optional`
        return;
    }
    if (StructInfo *type = classNamed(object)) {
        context_.probe(Probe::Kind::StaticMember, TypeResolver::selfType(type));
        return;
    }
    Ty typeName = typeNameOf(object);
    if (typeName != Ty::Error) {
        context_.probe(Probe::Kind::TypeMember, typeName);
        return;
    }
    Ty base = object.kind == NodeKind::This ? checkThis(object, true) : receiverType(object);
    base = check_.expressions.demand(object, base);
    context_.probe(Probe::Kind::Member, base);
}

// `p.field`: the field's type; the emitter reads it by index.
Ty MemberChecker::checkFieldAccess(const SyntaxNode &node, Ty base) {
    const StructInfo &info = *base.structInfo();
    std::string name(node.text);
    int index = info.fieldIndex(name);
    if (index < 0) {
        std::string hint = staticMemberHint(&info, name);
        report(DiagnosticCode::UndefinedName, node,
               "`" + info.name + "` has no field `" + name + "`",
               hint.empty() ? "available: " + fieldList(info) : hint);
        return Ty::Error;
    }
    program_.fieldIndices[&node] = index;
    return substitute(info.fields[index].type, bindingsOf(base)); // `Pair<int, string>.first`
}

// A Name that is a type keyword and not a variable: `int` in `int.max`.
Ty MemberChecker::typeNameOf(const SyntaxNode &node) const {
    if (node.kind != NodeKind::Name || check_.scopes.lookup(std::string(node.text)) != nullptr)
        return Ty::Error;
    auto userEnum = module_->enums.find(std::string(node.text));
    if (userEnum != module_->enums.end())
        return Ty::enumOf(userEnum->second);
    return typeKeyword(std::string(node.text));
}

// `Color.Red` and `Color.from(n)`.
std::optional<MemberSignature> MemberChecker::enumMember(const SyntaxNode &node, Ty type,
                                                         bool asCall) {
    const EnumInfo &info = *type.enumInfo();
    std::string name(node.text);
    if (name == "from") {
        if (!asCall) {
            report(DiagnosticCode::InvalidOperandType, node,
                   "`from` is a method: call it with `(...)`");
            return std::nullopt;
        }
        program_.builtinMembers[&node] = BuiltinMember::EnumFrom;
        return enumFromMember(type);
    }
    int index = info.memberIndex(name);
    if (index < 0 || asCall) {
        std::string members;
        for (const EnumMember &member : info.members)
            members += (members.empty() ? "" : ", ") + member.name;
        report(DiagnosticCode::UndefinedName, node,
               "`" + info.name + "` has no member `" + name + "`" + (asCall ? " to call" : ""),
               "available: " + members + (members.empty() ? "" : ", ") + "from");
        return std::nullopt;
    }
    program_.builtinMembers[&node] = BuiltinMember::EnumValue;
    program_.enumValues[&node] = info.members[index].value;
    return MemberSignature{BuiltinMember::EnumValue, false, type, {}, 0};
}

} // namespace saqut::compiler
