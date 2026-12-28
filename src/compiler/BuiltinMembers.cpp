// The built-in member table (DECISIONS.md L-9.4, 10.1-10.4). See BuiltinMembers.h.
#include "compiler/BuiltinMembers.h"
#include "support/CompilerMutation.h"

#include <unordered_map>
#include <utility>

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

using Parameters = std::vector<std::pair<const char *, Ty>>;

// The only way a row is written: a parameter cannot be given without its name.
MemberSignature property(BuiltinMember member, Ty type, const char *summary) {
    return MemberSignature{member, false, type, {}, 0, {}, summary};
}

MemberSignature method(BuiltinMember member, Ty result, const Parameters &parameters,
                       size_t required, const char *summary) {
    MemberSignature signature{member, true, result, {}, required, {}, summary};
    for (const auto &[name, type] : parameters) {
        signature.names.emplace_back(name);
        signature.parameters.push_back(type);
    }
    return signature;
}

} // namespace

std::vector<std::string> writtenParameters(const MemberSignature &member, size_t count) {
    std::vector<std::string> written;
    for (size_t i = 0; i < count && i < member.parameters.size(); ++i) {
        std::string type = tyName(member.parameters[i]);
        // mutation 1453: the names are lost
        written.push_back(i < member.names.size() && compilerMutation() != 1453
                              ? member.names[i] + " : " + type
                              : type);
    }
    return written;
}

std::string writtenMember(const MemberSignature &member, const std::string &name, size_t count) {
    std::string text = tyName(member.result) + " " + name + "(";
    std::vector<std::string> parameters = writtenParameters(member, count);
    for (size_t i = 0; i < parameters.size(); ++i)
        text += (i == 0 ? "" : ", ") + parameters[i];
    return text + ")";
}

MemberSignature enumFromMember(Ty type) {
    return method(BuiltinMember::EnumFrom, Ty::resultOf(type), {{"value", Ty::Int}}, 1,
                  "The member with the number `value`; an error if there is none.");
}

MemberSignature textMember() {
    return method(BuiltinMember::ValueText, Ty::String, {}, 0, "The value written as text.");
}

MemberSignature foreignCloseMember() {
    return method(BuiltinMember::ForeignClose, Ty::Void, {}, 0,
                  "Closes the handle now; it cannot be used afterwards.");
}

MemberSignature foreignLoadMember() {
    return method(BuiltinMember::ForeignLoad, Ty::resultOf(Ty::Void), {}, 0,
                  "Loads the optional library; an error if it is not there.");
}

std::optional<MemberSignature> valueMember(Ty base, const std::string &name) {
    if (base.is(TyKind::Array)) {
        if (name == "length")
            return property(BuiltinMember::ArrayLength, Ty::Int, "The number of elements.");
        if (name == "push")
            return method(BuiltinMember::ArrayPush, Ty::Void, {{"value", base.element()}}, 1,
                          "Adds `value` at the end of the array.");
    }
    if (isChannelTy(base)) {
        if (name == "length")
            return property(BuiltinMember::ChannelLength, Ty::Int,
                            "The number of values waiting to be received.");
        if (name == "capacity")
            return property(BuiltinMember::ChannelCapacity, Ty::Int,
                            "The capacity given when the channel was made.");
    }
    if (base.is(TyKind::Weak) && name == "get")
        return method(BuiltinMember::WeakGet, Ty::optionalOf(base.element()), {}, 0,
                      "The object while it is alive, else `null`.");
    if (base == Ty::String) {
        if (name == "length")
            return property(BuiltinMember::StringLength, Ty::Int,
                            "The number of Unicode code points.");
        if (name == "byteLength")
            return property(BuiltinMember::StringByteLength, Ty::Int, "The number of UTF-8 bytes.");
    }
    return std::nullopt;
}

std::optional<MemberSignature> typeMember(Ty type, const std::string &name) {
    if (isIntegerTy(type) && name == "max")
        return property(BuiltinMember::TypeMaximum, type, "The largest value of the type.");
    if (isIntegerTy(type) && name == "min")
        return property(BuiltinMember::TypeMinimum, type, "The smallest value of the type.");
    if (name == "create" && (isNumericTy(type) || type == Ty::Bool || type == Ty::String))
        return method(BuiltinMember::TypeCreate, Ty::arrayOf(type),
                      {{"length", Ty::Int}, {"value", type}}, 1,
                      "A new array of `length` elements, each `value`; without `value` each is "
                      "zero, `false` or empty. A negative `length` panics.");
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
