// MemberChecker: members of values, type names and enums (DECISIONS.md L-9, L-10).
#include "compiler/BuiltinMembers.h"
#include "compiler/check/BodyChecker.h"
#include "support/CompilerMutation.h"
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
    Ty typeName = typeNameOf(object);
    std::optional<MemberSignature> member;
    std::string available;
    std::string owner;
    if (typeName.is(TyKind::Enum)) {
        record(object, typeName);
        return enumMember(node, typeName, asCall);
    }
    if (typeName != Ty::Error) {
        record(object, typeName);
        if (asCall) // K-89: a type member written in std/ (`int.parse(s)`)
            if (FunctionInfo *function = standard_.standardMemberFor(typeName, name, true)) {
                program_.memberFunctions[&node] = function;
                program_.builtinMembers[&node] = BuiltinMember::StandardFunction;
                std::vector<Ty> parameters(function->parameters.begin() + 1,
                                           function->parameters.end());
                size_t required = parameters.size();
                return MemberSignature{BuiltinMember::StandardFunction, true, function->returnType,
                                       std::move(parameters), required};
            }
        member = typeMember(typeName, name);
        available = availableTypeMembers(typeName);
        for (const auto &[memberName, functions] : standard_.members()) // K-89: listed too
            for (const FunctionInfo *function : functions)
                if (function->typeMember && function->parameters[0] == typeName)
                    available += (available.empty() ? "" : ", ") + memberName;
        owner = "type `" + tyName(typeName) + "`";
    } else {
        Ty base = object.kind == NodeKind::This ? record(object, checkThis(object, true))
                                                : check_.expressions.checkValue(object, Ty::Error);
        if (base == Ty::Error)
            return std::nullopt;
        // built in members of `channel<T>`, though the type behind it is a std class
        bool channelMember = isChannelTy(base) && valueMember(base, name).has_value();
        if (!channelMember && base.is(TyKind::Struct) && base.structInfo()->classInfo != nullptr) {
            if (asCall)
                return classMethod(node, base);
            Ty field = checkClassField(node, base, writes);
            if (field == Ty::Error)
                return std::nullopt;
            return MemberSignature{BuiltinMember::StructField, false, field, {}, 0};
        }
        if (!channelMember && base.is(TyKind::Struct)) {
            if (asCall) {
                report(DiagnosticCode::InvalidOperandType, node,
                       "`" + tyName(base) + "` has no methods: a struct holds only fields",
                       "write a function that takes the struct as a parameter");
                return std::nullopt;
            }
            Ty field = checkFieldAccess(node, base);
            if (field == Ty::Error)
                return std::nullopt;
            return MemberSignature{BuiltinMember::StructField, false, field, {}, 0};
        }
        // a member written in std/ (DECISIONS.md K-78) is looked up before the built-in table
        if (asCall) {
            if (FunctionInfo *function = standard_.standardMemberFor(base, name)) {
                program_.memberFunctions[&node] = function;
                program_.builtinMembers[&node] = BuiltinMember::StandardFunction;
                if (!function->typeParameters.empty()) // checked by checkMethodCall
                    return MemberSignature{BuiltinMember::StandardFunction, true, Ty::Error, {}, 0};
                std::vector<Ty> parameters(function->parameters.begin() + 1,
                                           function->parameters.end());
                size_t required = parameters.size();
                return MemberSignature{BuiltinMember::StandardFunction, true, function->returnType,
                                       std::move(parameters), required};
            }
        }
        if (!asCall && standard_.standardMemberFor(base, name) != nullptr) {
            report(DiagnosticCode::InvalidOperandType, node,
                   "`" + name + "` is a method: call it with `(...)`");
            return std::nullopt;
        }
        member = valueMember(base, name);
        available = availableValueMembers(base);
        for (const auto &[memberName, functions] : standard_.members()) // K-78: listed too
            for (const FunctionInfo *function : functions)
                if (!function->typeMember && function->parameters[0] == base)
                    available += (available.empty() ? "" : ", ") + memberName;
        owner = "`" + tyName(base) + "`";
    }
    if (!member && name == "bytes" &&
        compilerMutation() == 119 && // mutation 119: bytes() works anywhere
        owner == "`" + tyName(Ty::String) + "`")
        member = MemberSignature{BuiltinMember::StringByteLength, true, Ty::Int, {}, 0};
    if (!member && name == "bytes" && owner == "`" + tyName(Ty::String) + "`") {
        report(DiagnosticCode::InvalidOperandType, node,
               "`bytes()` is only valid as a for-each source",
               "write `for (const b : byte in s.bytes())`");
        return std::nullopt;
    }
    if (!member) {
        report(DiagnosticCode::UndefinedName, node, owner + " has no member `" + name + "`",
               available.empty() ? "" : "available: " + available);
        return std::nullopt;
    }
    if (member->isMethod != asCall) {
        report(DiagnosticCode::InvalidOperandType, node,
               member->isMethod ? "`" + name + "` is a method: call it with `(...)`"
                                : "`" + name + "` is not a method: remove the `(...)`");
        return std::nullopt;
    }
    program_.builtinMembers[&node] = member->member;
    return member;
}

Ty MemberChecker::checkMember(const SyntaxNode &node) {
    std::optional<MemberSignature> member = resolveMember(node, false);
    return member ? check_.expressions.throughShared(*node.children[0], member->result) : Ty::Error;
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
    bool ok = true;
    Ty receiver = Ty::Error;
    if (member->member == BuiltinMember::ClassMethod) {
        auto found = program_.types.find(callee.children[0]);
        if (found != program_.types.end())
            receiver = found->second;
    }
    if (isChannelTy(receiver) && callee.text == "send")
        return check_.expressions.checkSendArgument(node, receiver) ? member->result : Ty::Error;
    if (check_.expressions.rejectTransferKeywords(node))
        return Ty::Error;
    for (size_t i = 0; i < count; ++i) {
        Ty expected = member->parameters[i];
        Ty actual = check_.calls.checkArgumentValue(*node.children[i + 1], expected);
        if (actual == Ty::Error) {
            ok = false;
        } else if (!types_.accepts(expected, actual)) {
            report(DiagnosticCode::TypeMismatch, *node.children[i + 1],
                   "argument " + std::to_string(i + 1) + " of `" + std::string(callee.text) +
                       "`: expected " + tyName(expected) + ", found " + tyName(actual));
            ok = false;
        }
    }
    if (ok && member->member == BuiltinMember::StandardFunction)
        uses_.recordCallTarget(node, *program_.memberFunctions.at(&callee));
    return ok ? member->result : Ty::Error;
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
    Ty typeName = typeNameOf(object);
    if (typeName != Ty::Error) {
        context_.probe(Probe::Kind::TypeMember, typeName);
        return;
    }
    Ty base = object.kind == NodeKind::This ? checkThis(object, true)
                                            : check_.expressions.checkValue(object, Ty::Error);
    context_.probe(Probe::Kind::Member, base);
}

// `p.field`: the field's type; the emitter reads it by index.
Ty MemberChecker::checkFieldAccess(const SyntaxNode &node, Ty base) {
    const StructInfo &info = *base.structInfo();
    std::string name(node.text);
    int index = info.fieldIndex(name);
    if (index < 0) {
        report(DiagnosticCode::UndefinedName, node,
               "`" + info.name + "` has no field `" + name + "`", "available: " + fieldList(info));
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
        return MemberSignature{BuiltinMember::EnumFrom, true, Ty::resultOf(type), {Ty::Int}, 1};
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
