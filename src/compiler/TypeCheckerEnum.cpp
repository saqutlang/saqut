// Type checker: enums (docs/LANGUAGE.md 7.8, HANDOFF #49-#50). `enum Color { Red, Green = 2 }`;
// members are read as `Color.Red`; an enum becomes an int only with `as int`; an int becomes an
// enum only through `Color.from(n) : Result<Color>`. No implicit conversion either way.
#include "compiler/CompilerMutation.h"
#include "compiler/TypeChecker.h"

#include <set>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

void TypeChecker::declareEnum(const SyntaxNode &node) {
    std::string name(node.text);
    if (name.empty())
        return;
    if (program_.structsByName.count(name) != 0 || program_.enumsByName.count(name) != 0 ||
        typeKeyword(name) != Ty::Error) {
        report(DiagnosticCode::DuplicateDeclaration, node,
               "type `" + name + "` is already defined");
        return;
    }
    auto info = std::make_unique<EnumInfo>();
    info->name = name;
    info->node = &node;
    int64_t next = 0;
    std::set<int64_t> values;
    for (const SyntaxNode *member : node.children) {
        std::string memberName(member->text);
        if (info->memberIndex(memberName) >= 0) {
            report(DiagnosticCode::DuplicateDeclaration, *member,
                   "`" + name + "." + memberName + "` is defined twice");
            continue;
        }
        int64_t value = member->hasValue ? static_cast<int64_t>(member->integerValue) : next;
        if (value > INT32_MAX) {
            report(DiagnosticCode::LiteralOutOfRange, *member,
                   "an enum value must fit int, found " + std::to_string(value));
            value = 0;
        }
        if (!values.insert(value).second)
            report(DiagnosticCode::DuplicateDeclaration, *member,
                   "the value " + std::to_string(value) + " is used twice in `" + name + "`");
        info->members.push_back({memberName, value});
        next = value + 1;
    }
    program_.enumsByName[name] = info.get();
    program_.enums.push_back(std::move(info));
}

// `Color.Red` and `Color.from(n)`.
std::optional<MemberSignature> TypeChecker::enumMember(const SyntaxNode &node, Ty type,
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
