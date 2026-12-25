// ModuleDeclarer: the `struct`s of `extern` blocks (docs/PLAN.md "Dilim 4"). To saQut code one is
// an ordinary struct; its fields also have a place in C memory, decided here by the SysV x86-64
// rules.
#include "compiler/check/ExternTypes.h"
#include "compiler/check/ModuleDeclarer.h"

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

uint32_t alignUp(uint32_t value, uint32_t alignment) {
    return (value + alignment - 1) / alignment * alignment;
}

// The type of a field as C holds it; nothing when a C struct cannot hold it.
std::optional<externs::CType> fieldType(const SyntaxNode &type, const ModuleScope &module) {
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
                       "a number, bool, a C type such as `f32`, or another struct of this file's "
                       "blocks");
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
}

// The inner structs first. One that contains itself was reported by checkStructCycles; here it only
// has to end.
void ModuleDeclarer::layOutExternStruct(StructInfo &info) {
    CLayout &layout = *info.layout;
    if (layout.alignment != 0)
        return;
    layout.alignment = 1; // already being laid out
    uint32_t cursor = 0, alignment = 1;
    for (size_t i = 0; i < layout.members.size(); ++i) {
        CLayout::Member &member = layout.members[i];
        uint32_t width = widthOf(member.kind), align = width;
        if (member.kind == ForeignKind::Struct) {
            StructInfo &inner = *info.fields[i].type.structInfo();
            layOutExternStruct(inner);
            width = inner.layout->size;
            align = inner.layout->alignment;
        }
        member.offset = alignUp(cursor, align);
        cursor = member.offset + width;
        alignment = std::max(alignment, align);
    }
    layout.alignment = alignment;
    layout.size = alignUp(cursor, alignment);
}

} // namespace saqut::compiler
