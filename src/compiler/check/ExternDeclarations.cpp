// ModuleDeclarer: `extern "library" { ... }` (DECISIONS.md K-164, K-170). The functions are
// ordinary names of the file that wrote the block and of no other; the block is loaded before
// `main`. What C can take and give is decided here.
#include "compiler/check/ModuleDeclarer.h"
#include "support/CompilerMutation.h"

#include <optional>
#include <unordered_map>

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;
using rt::ForeignKind;

namespace {

struct CType {
    ForeignKind kind;
    Ty type; // what saQut code sees
};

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

// `opt<string>`
bool isOptionalString(const SyntaxNode &type) {
    return type.kind == NodeKind::NamedType && type.text == "opt" && type.children.size() == 1 &&
           isWord(*type.children[0], "string");
}

// Number arrays whose elements lie in memory as C expects them.
std::optional<Ty> arrayElement(const SyntaxNode &type) {
    if (type.kind != NodeKind::ArrayType || type.children[0]->kind != NodeKind::NamedType)
        return std::nullopt;
    for (auto [name, element] : {std::pair<std::string_view, Ty>{"byte", Ty::Byte},
                                 {"int", Ty::Int},
                                 {"uint", Ty::Uint},
                                 {"long", Ty::Long},
                                 {"ulong", Ty::Ulong},
                                 {"double", Ty::Double}})
        if (isWord(*type.children[0], name))
            return element;
    return std::nullopt;
}

// The type of a parameter; nothing when C cannot take it.
std::optional<CType> parameterType(const SyntaxNode &type) {
    if (isWord(type, "string"))
        return CType{ForeignKind::String, Ty::String};
    if (isOptionalString(type))
        return CType{ForeignKind::OptionalString, Ty::optionalOf(Ty::String)};
    if (auto element = arrayElement(type))
        return CType{ForeignKind::Array, Ty::arrayOf(*element)};
    if (type.kind == NodeKind::NamedType && type.children.empty())
        return scalarType(type.text);
    return std::nullopt;
}

constexpr const char *kParameterHint =
    "C takes bool, byte, int, uint, long, ulong, double, f32, i8, i16, u16, c_long, c_ulong, "
    "size_t, string, opt<string> and arrays of numbers";

} // namespace

void ModuleDeclarer::declareExternBlock(const SyntaxNode &block) {
    TypedProgram::ExternLibrary library;
    for (const SyntaxNode *item : block.children) {
        if (item->kind != NodeKind::String)
            continue;
        std::string name(item->text.substr(1, item->text.size() - 2));
        // mutation 1075: a path below the current directory is accepted
        bool relative = name.find('/') != std::string::npos && name[0] != '/';
        if (name.empty() || name.find('\\') != std::string::npos)
            report(DiagnosticCode::UnsupportedSyntax, *item,
                   "a library name is a plain file name or a full path");
        else if (relative && compilerMutation() != 1075)
            report(DiagnosticCode::UnsupportedSyntax, *item,
                   "a library path must be a full path, found `" + name + "`",
                   "write a name without `/` to have it searched for: the current directory is "
                   "never used");
        library.names.push_back(name);
    }
    library.location = module_->file->name() + ":" +
                       std::to_string(module_->file->lineColumn(block.span.begin).line);
    if (module_->isStandard)
        report(DiagnosticCode::UnsupportedSyntax, block, "std modules do not use `extern` blocks");
    for (const SyntaxNode *item : block.children)
        if (item->kind == NodeKind::Function)
            registerExtern(resolveExternSignature(*item), *item, library.functions);
    if (!library.names.empty())
        program_.externLibraries.push_back(std::move(library));
}

std::unique_ptr<FunctionInfo> ModuleDeclarer::resolveExternSignature(const SyntaxNode &node) {
    auto info = std::make_unique<FunctionInfo>();
    auto signature = std::make_shared<ForeignSignature>();
    info->name = std::string(node.text);
    info->externName = info->name;
    info->node = &node;
    info->module = module_;
    info->foreign = info->primitive = true; // no body; not a target of `spawn`
    const SyntaxNode &result = *node.children[0];
    if (isWord(result, "void")) {
        info->returnType = Ty::Void;
    } else if (auto type = parameterType(result); type && type->kind != ForeignKind::Array) {
        signature->result = type->kind;
        info->returnType = type->type;
    } else if (result.kind != NodeKind::Missing) {
        info->returnType = Ty::Error;
        report(DiagnosticCode::TypeMismatch, result,
               "a C function of an `extern` block cannot return this type",
               "it returns void, a number, bool, `string` or `opt<string>`");
    }
    const SyntaxNode &parameters = *node.children[1];
    for (const SyntaxNode *parameter : parameters.children) {
        const SyntaxNode &written = *parameter->children[0];
        bool out = parameter->modifier == "out";
        std::optional<CType> type = parameterType(written);
        bool scalar = type && type->kind != ForeignKind::Array &&
                      type->kind != ForeignKind::String &&
                      type->kind != ForeignKind::OptionalString;
        if (written.kind != NodeKind::Missing && (!type || (out && !scalar)))
            report(DiagnosticCode::TypeMismatch, written,
                   std::string(out ? "an `out` parameter" : "a parameter") +
                       " of a C function cannot have this type",
                   out ? "`out` takes a number or bool" : kParameterHint);
        info->parameterNames.push_back(std::string(parameter->text));
        info->parameters.push_back(type ? type->type : Ty::Error);
        signature->parameters.push_back({type ? type->kind : ForeignKind::Int32, out});
    }
    if (parameters.children.size() > rt::kMaxForeignParameters)
        report(DiagnosticCode::UnsupportedSyntax, node,
               "a C function takes at most " + std::to_string(rt::kMaxForeignParameters) +
                   " parameters in this version of saQut");
    info->assignedParameters.assign(info->parameters.size(), false);
    info->capturedParameters.assign(info->parameters.size(), false);
    info->external = std::move(signature);
    return info;
}

void ModuleDeclarer::registerExtern(std::unique_ptr<FunctionInfo> info, const SyntaxNode &node,
                                    std::vector<FunctionInfo *> &declared) {
    const std::string &name = info->name;
    if (name == "main" || name == "print") {
        report(DiagnosticCode::DuplicateDeclaration, node,
               "`" + name + "` cannot be a C function of an `extern` block");
        return;
    }
    if (module_->functions.count(name) != 0 || module_->values.count(name) != 0) {
        report(DiagnosticCode::DuplicateDeclaration, node,
               "`" + name + "` is defined twice in this file",
               "a C function is declared once and is not overloaded");
        return;
    }
    module_->functions[name].push_back(info.get());
    declared.push_back(info.get());
    program_.functions.push_back(std::move(info));
}

} // namespace saqut::compiler
