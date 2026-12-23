// Type checker: enums (DECISIONS.md L-7.8, DECISIONS.md K-49-K-50). `enum Color { Red, Green = 2
// }`; members are read as `Color.Red`; an enum becomes an int only with `as int`; an int becomes an
// enum only through `Color.from(n) : Result<Color>`. No implicit conversion either way.
#include "compiler/TypeChecker.h"
#include "support/CompilerMutation.h"

#include <set>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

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
