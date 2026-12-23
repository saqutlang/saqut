// The built-in member table (DECISIONS.md L-9.4, 10.1-10.4). See BuiltinMembers.h.
#include "compiler/BuiltinMembers.h"

#include <unordered_map>

namespace saqut::compiler {

namespace {

std::vector<std::string> valueMemberNames(Ty base) {
    if (base.is(TyKind::Array))
        return {"length", "push"};
    if (base == Ty::String)
        return {"length", "byteLength"};
    return {};
}

std::vector<std::string> typeMemberNames(Ty type) {
    if (isIntegerTy(type))
        return {"max", "min", "create"};
    if (type == Ty::Double || type == Ty::Decimal || type == Ty::Bool || type == Ty::String)
        return {"create"};
    return {};
}

std::string joined(const std::vector<std::string> &names) {
    std::string text;
    for (const std::string &name : names)
        text += (text.empty() ? "" : ", ") + name;
    return text;
}

} // namespace

std::optional<MemberSignature> valueMember(Ty base, const std::string &name) {
    if (base.is(TyKind::Array)) {
        if (name == "length")
            return MemberSignature{BuiltinMember::ArrayLength, false, Ty::Int, {}, 0};
        if (name == "push")
            return MemberSignature{BuiltinMember::ArrayPush, true, Ty::Void, {base.element()}, 1};
    }
    if (isChannelTy(base)) {
        if (name == "length")
            return MemberSignature{BuiltinMember::ChannelLength, false, Ty::Int, {}, 0};
        if (name == "capacity")
            return MemberSignature{BuiltinMember::ChannelCapacity, false, Ty::Int, {}, 0};
    }
    if (base.is(TyKind::Weak) && name == "get")
        return MemberSignature{BuiltinMember::WeakGet, true, Ty::optionalOf(base.element()), {}, 0};
    if (base == Ty::String) {
        if (name == "length")
            return MemberSignature{BuiltinMember::StringLength, false, Ty::Int, {}, 0};
        if (name == "byteLength")
            return MemberSignature{BuiltinMember::StringByteLength, false, Ty::Int, {}, 0};
    }
    return std::nullopt;
}

std::optional<MemberSignature> typeMember(Ty type, const std::string &name) {
    if (isIntegerTy(type) && (name == "max" || name == "min"))
        return MemberSignature{name == "max" ? BuiltinMember::TypeMaximum
                                             : BuiltinMember::TypeMinimum,
                               false,
                               type,
                               {},
                               0};
    if (name == "create" && (isNumericTy(type) || type == Ty::Bool || type == Ty::String))
        return MemberSignature{
            BuiltinMember::TypeCreate, true, Ty::arrayOf(type), {Ty::Int, type}, 1};
    return std::nullopt;
}

std::string availableValueMembers(Ty base) { return joined(valueMemberNames(base)); }

std::string availableTypeMembers(Ty type) { return joined(typeMemberNames(type)); }

Ty typeKeyword(const std::string &text) {
    static const std::unordered_map<std::string, Ty> names = {
        {"bool", Ty::Bool},     {"byte", Ty::Byte},     {"int", Ty::Int},
        {"uint", Ty::Uint},     {"long", Ty::Long},     {"ulong", Ty::Ulong},
        {"double", Ty::Double}, {"string", Ty::String}, {"decimal", Ty::Decimal}};
    auto found = names.find(text);
    return found == names.end() ? Ty::Error : found->second;
}

} // namespace saqut::compiler
