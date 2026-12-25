// ModuleDeclarer: the `struct`s of `extern` blocks (docs/PLAN.md "Dilim 4"). To saQut code one is
// an ordinary struct; its fields also have a place in C memory, decided here by the SysV x86-64
// rules.
#include "compiler/check/ExternTypes.h"
#include "compiler/check/ModuleDeclarer.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <unordered_map>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;
using rt::ForeignKind;

namespace externs {

std::optional<CType> scalarType(std::string_view name) {
    static const std::unordered_map<std::string_view, CType> types = {
        {"bool", {ForeignKind::Bool, Ty::Bool}},
        {"byte", {ForeignKind::Byte, Ty::Byte}},
        {"int", {ForeignKind::Int32, Ty::Int}},
        {"uint", {ForeignKind::Uint32, Ty::Uint}},
        {"long", {ForeignKind::Int64, Ty::Long}},
        {"ulong", {ForeignKind::Uint64, Ty::Ulong}},
        {"double", {ForeignKind::Float64, Ty::Double}},
        // names of C types, only in an `extern` block
        {"f32", {ForeignKind::Float32, Ty::Double}},
        {"i8", {ForeignKind::Int8, Ty::Int}},
        {"i16", {ForeignKind::Int16, Ty::Int}},
        {"u16", {ForeignKind::Uint16, Ty::Int}},
        {"c_long", {ForeignKind::Int64, Ty::Long}},
        {"c_ulong", {ForeignKind::Uint64, Ty::Ulong}},
        {"size_t", {ForeignKind::Uint64, Ty::Ulong}},
    };
    auto found = types.find(name);
    return found == types.end() ? std::nullopt : std::optional<CType>(found->second);
}

bool isWord(const SyntaxNode &type, std::string_view word) {
    return type.kind == NodeKind::NamedType && type.text == word && type.children.empty();
}

bool isOptionalString(const SyntaxNode &type) {
    return type.kind == NodeKind::NamedType && type.text == "opt" && type.children.size() == 1 &&
           isWord(*type.children[0], "string");
}

} // namespace externs

namespace {

uint32_t widthOf(ForeignKind kind) {
    switch (kind) {
    case ForeignKind::Bool:
    case ForeignKind::Byte:
    case ForeignKind::Int8:
        return 1;
    case ForeignKind::Int16:
    case ForeignKind::Uint16:
        return 2;
    case ForeignKind::Int32:
    case ForeignKind::Uint32:
    case ForeignKind::Float32:
        return 4;
    default:
        return 8;
    }
}

// The largest C struct an `extern` block declares.
constexpr uint64_t kMaxStructSize = 1 << 20;

bool holdsText(ForeignKind kind, Ty type) {
    if (kind == ForeignKind::Struct)
        return type.structInfo()->layout->text;
    return kind == ForeignKind::String || kind == ForeignKind::OptionalString;
}

uint32_t alignUp(uint32_t value, uint32_t alignment) {
    return (value + alignment - 1) / alignment * alignment;
}

// The type of a field as C holds it; nothing when a C struct cannot hold it.
std::optional<externs::CType> fieldType(const SyntaxNode &type, const ModuleScope &module) {
    if (externs::isWord(type, "string"))
        return externs::CType{ForeignKind::String, Ty::String};
    if (externs::isOptionalString(type))
        return externs::CType{ForeignKind::OptionalString, Ty::optionalOf(Ty::String)};
    if (type.kind != NodeKind::NamedType || !type.children.empty())
        return std::nullopt;
    auto found = module.structs.find(std::string(type.text));
    if (found != module.structs.end())
        return found->second->layout == nullptr
                   ? std::nullopt
                   : std::optional<externs::CType>(
                         {ForeignKind::Struct, Ty::structOf(found->second), 0});
    return externs::scalarType(type.text);
}

} // namespace

void ModuleDeclarer::declareExternStruct(const SyntaxNode &node) {
    std::string name(node.text);
    if (name.empty())
        return; // the parser reported the missing name
    if (module_->structs.count(name) != 0 || typeKeyword(name) != Ty::Error) {
        report(DiagnosticCode::DuplicateDeclaration, node,
               "type `" + name + "` is already defined");
        return;
    }
    auto info = std::make_unique<StructInfo>();
    info->name = name;
    info->node = &node;
    info->module = module_;
    info->layout = std::make_shared<CLayout>();
    module_->structs[name] = info.get();
    program_.structs.push_back(std::move(info));
}

void ModuleDeclarer::resolveExternStruct(StructInfo &info) {
    module_ = info.module;
    for (const SyntaxNode *field : info.node->children) {
        if (field->kind != NodeKind::Field || field->children.empty())
            continue;
        std::string name(field->text);
        const SyntaxNode &written = *field->children[0];
        std::optional<externs::CType> type = fieldType(written, *module_);
        if (!type && written.kind != NodeKind::Missing) {
            if (written.kind == NodeKind::ArrayType)
                report(DiagnosticCode::NotSupportedYet, written,
                       "an array field in a `struct` of an `extern` block is not in this version "
                       "of saQut");
            else
                report(DiagnosticCode::TypeMismatch, written,
                       "a field of a `struct` of an `extern` block cannot have this type",
                       "a number, bool, a C type such as `f32`, `string`, `opt<string>`, or "
                       "another struct of this file's blocks");
        }
        if (info.fieldIndex(name) >= 0) {
            report(DiagnosticCode::DuplicateDeclaration, *field,
                   "field `" + name + "` is already defined in `" + info.name + "`");
            continue;
        }
        info.fields.push_back({name, type ? type->type : Ty::Error, field});
        info.layout->members.push_back({type ? type->kind : ForeignKind::Int32, 0});
    }
    if (info.fields.empty())
        report(DiagnosticCode::UnsupportedSyntax, *info.node,
               "a `struct` of an `extern` block needs a field: C has no empty struct");
    checkOffsets(info);
}

// `struct Ad(size)` places every field by hand; a struct without a size places none.
void ModuleDeclarer::checkOffsets(const StructInfo &info) {
    bool sized = info.node->hasValue;
    if (sized && (info.node->integerValue == 0 || info.node->integerValue > kMaxStructSize))
        report(DiagnosticCode::UnsupportedSyntax, *info.node,
               "the size of a C struct is from 1 to " + std::to_string(kMaxStructSize) + " bytes");
    for (const FieldInfo &field : info.fields)
        // mutation 1098: offsets may be written for some fields only
        if (field.node->hasValue != sized && compilerMutation() != 1098) {
            report(DiagnosticCode::UnsupportedSyntax, *field.node,
                   sized ? "every field of a struct with a size says where it is: `" + field.name +
                               " : type at offset;`"
                         : "`at` is written only in a struct with a size: `struct " + info.name +
                               "(size)`");
            return;
        }
}

// The inner structs first. One that contains itself was reported by checkStructCycles; here it only
// has to end. A field lies where C puts it (SysV x86-64), or where `at` says; overlapping fields of
// a sized struct are the members of a C union.
void ModuleDeclarer::layOutExternStruct(StructInfo &info) {
    CLayout &layout = *info.layout;
    if (layout.alignment != 0)
        return;
    layout.alignment = 1; // already being laid out
    bool sized = info.node->hasValue;
    uint64_t size = std::min<uint64_t>(info.node->integerValue, kMaxStructSize);
    uint64_t cursor = 0;
    uint32_t alignment = 1;
    for (size_t i = 0; i < layout.members.size(); ++i) {
        CLayout::Member &member = layout.members[i];
        uint32_t width = widthOf(member.kind), align = width;
        if (member.kind == ForeignKind::Struct) {
            StructInfo &inner = *info.fields[i].type.structInfo();
            layOutExternStruct(inner);
            width = inner.layout->size;
            align = inner.layout->alignment;
        }
        module_ = info.module; // where this struct is reported
        layout.text = layout.text || holdsText(member.kind, info.fields[i].type);
        alignment = std::max(alignment, std::max(align, 1u));
        const SyntaxNode &written = *info.fields[i].node;
        if (!sized) {
            cursor = alignUp(static_cast<uint32_t>(cursor), std::max(align, 1u));
            member.offset = static_cast<uint32_t>(cursor);
            cursor = std::min<uint64_t>(cursor + width, kMaxStructSize + 1);
        } else if (written.hasValue) {
            // mutation 1099: a field may reach past the end of its struct
            if ((written.integerValue > size || width > size - written.integerValue) &&
                compilerMutation() != 1099)
                report(DiagnosticCode::UnsupportedSyntax, written,
                       "the field `" + info.fields[i].name + "` ends after the " +
                           std::to_string(size) + " bytes of `" + info.name + "`");
            else
                member.offset = static_cast<uint32_t>(written.integerValue);
        }
    }
    module_ = info.module;
    layout.alignment = alignment;
    if (!sized) {
        size = alignUp(static_cast<uint32_t>(cursor), alignment);
        if (size > kMaxStructSize)
            report(DiagnosticCode::UnsupportedSyntax, *info.node,
                   "the size of a C struct is from 1 to " + std::to_string(kMaxStructSize) +
                       " bytes");
    }
    layout.size = static_cast<uint32_t>(std::min<uint64_t>(size, kMaxStructSize));
    if (sized)
        rejectOverlappingText(info);
}

// The member of a C union that was not written holds whatever the other one left there: read as an
// address of text it would end the program.
void ModuleDeclarer::rejectOverlappingText(const StructInfo &info) {
    const CLayout &layout = *info.layout;
    auto end = [&](size_t i) {
        const CLayout::Member &member = layout.members[i];
        return member.offset + (member.kind == ForeignKind::Struct
                                    ? info.fields[i].type.structInfo()->layout->size
                                    : widthOf(member.kind));
    };
    for (size_t i = 0; i < layout.members.size(); ++i) {
        if (!holdsText(layout.members[i].kind, info.fields[i].type))
            continue;
        for (size_t other = 0; other < layout.members.size(); ++other)
            // mutation 1100: a text may lie over another field
            if (other != i && layout.members[other].offset < end(i) &&
                layout.members[i].offset < end(other) && compilerMutation() != 1100) {
                report(DiagnosticCode::UnsupportedSyntax, *info.fields[i].node,
                       "the field `" + info.fields[i].name +
                           "` holds a `string` and cannot lie "
                           "over `" +
                           info.fields[other].name + "`");
                return;
            }
    }
}

} // namespace saqut::compiler
