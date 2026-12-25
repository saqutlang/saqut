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
    int32_t handle = 0;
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

// `opt<byte[]>`
std::optional<Ty> optionalArrayElement(const SyntaxNode &type) {
    if (type.kind != NodeKind::NamedType || type.text != "opt" || type.children.size() != 1)
        return std::nullopt;
    return arrayElement(*type.children[0]);
}

// `Ad` or `opt<Ad>` of a handle that this file declares.
std::optional<CType> handleType(const SyntaxNode &type, const ModuleScope &module) {
    bool optional =
        type.kind == NodeKind::NamedType && type.text == "opt" && type.children.size() == 1;
    const SyntaxNode &named = optional ? *type.children[0] : type;
    if (named.kind != NodeKind::NamedType || !named.children.empty())
        return std::nullopt;
    auto found = module.structs.find(std::string(named.text));
    if (found == module.structs.end() || !found->second->externHandle)
        return std::nullopt;
    Ty handle = Ty::structOf(found->second);
    return CType{optional ? ForeignKind::OptionalHandle : ForeignKind::Handle,
                 optional ? Ty::optionalOf(handle) : handle, found->second->handleType};
}

// The type of a parameter; nothing when C cannot take it.
std::optional<CType> parameterType(const SyntaxNode &type, const ModuleScope &module) {
    if (auto handle = handleType(type, module))
        return handle;
    if (isWord(type, "string"))
        return CType{ForeignKind::String, Ty::String};
    if (isOptionalString(type))
        return CType{ForeignKind::OptionalString, Ty::optionalOf(Ty::String)};
    if (auto element = arrayElement(type))
        return CType{ForeignKind::Array, Ty::arrayOf(*element)};
    if (auto element = optionalArrayElement(type))
        return CType{ForeignKind::OptionalArray, Ty::optionalOf(Ty::arrayOf(*element))};
    if (type.kind == NodeKind::NamedType && type.children.empty())
        return scalarType(type.text);
    return std::nullopt;
}

constexpr const char *kParameterHint =
    "C takes bool, byte, int, uint, long, ulong, double, f32, i8, i16, u16, c_long, c_ulong, "
    "size_t, string, opt<string>, arrays of numbers, opt of them and the handles of this file";

} // namespace

void ModuleDeclarer::declareExternHandles(const SyntaxNode &block) {
    for (const SyntaxNode *item : block.children) {
        if (item->kind != NodeKind::ExternHandle)
            continue;
        std::string name(item->text);
        if (module_->structs.count(name) != 0 || typeKeyword(name) != Ty::Error) {
            report(DiagnosticCode::DuplicateDeclaration, *item,
                   "type `" + name + "` is already defined");
            continue;
        }
        auto info = std::make_unique<StructInfo>();
        info->name = name;
        info->node = item;
        info->module = module_;
        info->externHandle = true;
        info->handleType = static_cast<int32_t>(program_.externHandles.size());
        info->fields.push_back({"#id", Ty::Long, nullptr}); // no source text can name it
        module_->structs[name] = info.get();
        program_.externHandles.push_back(info.get());
        program_.structs.push_back(std::move(info));
    }
}

// The closer is an ordinary saQut function that only `close()` and the runtime call.
void ModuleDeclarer::declareExternCloser(const SyntaxNode &handle) {
    auto found = module_->structs.find(std::string(handle.text));
    if (found == module_->structs.end() || !found->second->externHandle ||
        found->second->closer != nullptr)
        return; // reported with the duplicate
    const SyntaxNode &node = *handle.children[0];
    auto info = std::make_unique<FunctionInfo>();
    info->name = "close of " + found->second->name; // no source text can call it by name
    info->node = &node;
    info->module = module_;
    info->returnType = Ty::Void;
    info->parameters = {Ty::structOf(found->second)};
    info->parameterNames = {std::string(node.children[1]->children[0]->text)};
    info->assignedParameters.assign(1, false);
    info->capturedParameters.assign(1, false);
    found->second->closer = info.get();
    module_->functions[info->name].push_back(info.get());
    program_.functions.push_back(std::move(info));
}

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
        if (item->kind == NodeKind::ExternHandle && !item->children.empty())
            declareExternCloser(*item);
    for (const SyntaxNode *item : block.children)
        if (item->kind == NodeKind::Function)
            registerExtern(resolveExternSignature(*item), *item, library.functions);
    library.optional = !block.text.empty();
    if (library.optional) {
        std::string alias(block.text);
        if (module_->externNames.count(alias) != 0 || module_->functions.count(alias) != 0 ||
            module_->values.count(alias) != 0 || module_->structs.count(alias) != 0)
            report(DiagnosticCode::DuplicateDeclaration, block,
                   "`" + alias + "` is defined twice in this file");
        module_->externNames.emplace(alias, program_.externLibraries.size());
    }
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
    } else if (auto type = parameterType(result, *module_);
               type && type->kind != ForeignKind::Array &&
               type->kind != ForeignKind::OptionalArray) {
        signature->result = type->kind;
        signature->resultHandle = type->handle;
        info->returnType = type->type;
    } else if (result.kind != NodeKind::Missing) {
        info->returnType = Ty::Error;
        report(DiagnosticCode::TypeMismatch, result,
               "a C function of an `extern` block cannot return this type",
               "it returns void, a number, bool, `string`, `opt<string>` or a handle");
    }
    signature->borrowedResult = node.borrowed;
    if (node.borrowed && info->returnType != Ty::Error &&
        signature->result != ForeignKind::Handle &&
        signature->result != ForeignKind::OptionalHandle)
        report(DiagnosticCode::TypeMismatch, node,
               "`borrowed` is written before a function that returns a handle");
    signature->frees = std::string(node.modifier);
    if (!signature->frees.empty() && signature->result != ForeignKind::String &&
        signature->result != ForeignKind::OptionalString)
        report(DiagnosticCode::TypeMismatch, node,
               "`frees` is written after a function that returns `string` or `opt<string>`");
    const SyntaxNode &parameters = *node.children[1];
    for (const SyntaxNode *parameter : parameters.children) {
        const SyntaxNode &written = *parameter->children[0];
        bool out = parameter->modifier == "out";
        bool closes = parameter->modifier == "closes";
        std::optional<CType> type = parameterType(written, *module_);
        bool handle = type && (type->kind == ForeignKind::Handle ||
                               type->kind == ForeignKind::OptionalHandle);
        if (closes && !handle && written.kind != NodeKind::Missing)
            report(DiagnosticCode::TypeMismatch, written, "`closes` takes a handle");
        bool scalar = type && !handle && type->kind != ForeignKind::Array &&
                      type->kind != ForeignKind::OptionalArray &&
                      type->kind != ForeignKind::String &&
                      type->kind != ForeignKind::OptionalString;
        if (written.kind != NodeKind::Missing && (!type || (out && !scalar && !handle)))
            report(DiagnosticCode::TypeMismatch, written,
                   std::string(out ? "an `out` parameter" : "a parameter") +
                       " of a C function cannot have this type",
                   out ? "`out` takes a number, bool or handle" : kParameterHint);
        info->parameterNames.push_back(std::string(parameter->text));
        info->parameters.push_back(type ? type->type : Ty::Error);
        signature->parameters.push_back(
            {type ? type->kind : ForeignKind::Int32, out, closes, type ? type->handle : 0});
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
