// ModuleDeclarer: `extern "library" { ... }` (DECISIONS.md K-164, K-170). The functions are
// ordinary names of the file that wrote the block and of no other; the block is loaded before
// `main`. What C can take and give is decided here.
#include "compiler/check/ExternTypes.h"
#include "compiler/check/ModuleDeclarer.h"
#include "support/CompilerMutation.h"

#include <optional>

namespace saqut::compiler {

using externs::CType;
using externs::isOptionalString;
using externs::isWord;
using externs::scalarType;
using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;
using rt::ForeignKind;

namespace {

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

// `S` or `opt<S>` of a `struct` of this file's blocks.
std::optional<CType> structType(const SyntaxNode &type, const ModuleScope &module) {
    bool optional =
        type.kind == NodeKind::NamedType && type.text == "opt" && type.children.size() == 1;
    const SyntaxNode &named = optional ? *type.children[0] : type;
    if (named.kind != NodeKind::NamedType || !named.children.empty())
        return std::nullopt;
    auto found = module.structs.find(std::string(named.text));
    if (found == module.structs.end() || found->second->layout == nullptr)
        return std::nullopt;
    Ty value = Ty::structOf(found->second);
    return CType{optional ? ForeignKind::OptionalStruct : ForeignKind::Struct,
                 optional ? Ty::optionalOf(value) : value, 0};
}

// `S[]` or `opt<S[]>` of a `struct` of this file's blocks.
bool isStructArray(const SyntaxNode &type, const ModuleScope &module) {
    if (type.kind == NodeKind::NamedType && type.text == "opt" && type.children.size() == 1)
        return isStructArray(*type.children[0], module);
    return type.kind == NodeKind::ArrayType && structType(*type.children[0], module).has_value();
}

// Of `S` or `opt<S>`.
const CLayout &structLayout(Ty type) {
    return *(type.is(TyKind::Optional) ? type.element() : type).structInfo()->layout;
}

// The type of a parameter; nothing when C cannot take it.
std::optional<CType> parameterType(const SyntaxNode &type, const ModuleScope &module) {
    if (auto handle = handleType(type, module))
        return handle;
    if (auto value = structType(type, module))
        return value;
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
    "size_t, string, opt<string>, arrays of numbers, opt of them, the handles of this file and "
    "the structs of this file's blocks";

// A second line for the message of a missing library; std/*.sqt cannot write it.
std::string installHint(const std::string &module) {
    if (module == "sqlite")
        return "\n  install SQLite 3: the package `libsqlite3-0` (Debian, Ubuntu), `sqlite-libs` "
               "(Fedora) or `sqlite` (Arch)";
    if (module == "openssl")
        return "\n  install OpenSSL 3: the package `libssl3` (Debian, Ubuntu), `openssl-libs` "
               "(Fedora) or `openssl` (Arch)";
    if (module == "http")
        return installHint("openssl");
    if (module == "zlib")
        return "\n  install zlib: the package `zlib1g` (Debian, Ubuntu), `zlib` (Fedora, Arch)";
    return "";
}

} // namespace

void ModuleDeclarer::declareExternHandles(const SyntaxNode &block) {
    for (const SyntaxNode *item : block.children) {
        if (item->kind == NodeKind::Struct)
            declareExternStruct(*item);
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
    library.standard = module_->isStandard;
    // libssl brings its libcrypto, which no block names (std/http.sqt)
    if (module_->isStandard && !block.text.empty() && block.text == "httpTlsLibrary")
        library.note = ", with the libcrypto of the same OpenSSL (only for https:// addresses)";
    // A library that a std module needs is named at the user's `import`, with what to install.
    // Mutation 1126: at the line of std/*.sqt
    if (module_->isStandard && !module_->importedAt.empty() && compilerMutation() != 1126) {
        std::string name = module_->file->name();
        name = name.substr(name.rfind('/') + 1);
        name = name.substr(0, name.rfind('.'));
        library.location = module_->importedAt + " (imports \"" + name + "\")" + installHint(name);
    }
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
    } else if (isStructArray(result, *module_)) {
        info->returnType = Ty::Error;
        report(DiagnosticCode::NotSupportedYet, result,
               "an array of structs is not in this version of saQut");
    } else if (result.kind != NodeKind::Missing) {
        info->returnType = Ty::Error;
        report(DiagnosticCode::TypeMismatch, result,
               "a C function of an `extern` block cannot return this type",
               "it returns void, a number, bool, `string`, `opt<string>`, a handle or a struct of "
               "the block");
    }
    signature->borrowedResult = node.borrowed;
    if (node.borrowed && info->returnType != Ty::Error &&
        signature->result != ForeignKind::Handle &&
        signature->result != ForeignKind::OptionalHandle)
        report(DiagnosticCode::TypeMismatch, node,
               "`borrowed` is written before a function that returns a handle");
    signature->frees = std::string(node.modifier);
    if (!signature->frees.empty() && signature->result != ForeignKind::String &&
        signature->result != ForeignKind::OptionalString &&
        signature->result != ForeignKind::Struct &&
        signature->result != ForeignKind::OptionalStruct)
        report(DiagnosticCode::TypeMismatch, node,
               "`frees` is written after a function that returns `string`, `opt<string>` or a "
               "struct");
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
        if (closes && handle)
            program_.externHandles[type->handle]->closedByFunction = true;
        bool structure = type && (type->kind == ForeignKind::Struct ||
                                  type->kind == ForeignKind::OptionalStruct);
        bool scalar = type && !handle && !structure && type->kind != ForeignKind::Array &&
                      type->kind != ForeignKind::OptionalArray &&
                      type->kind != ForeignKind::String &&
                      type->kind != ForeignKind::OptionalString;
        if (isStructArray(written, *module_))
            report(DiagnosticCode::NotSupportedYet, written,
                   "an array of structs is not in this version of saQut");
        else if (written.kind != NodeKind::Missing &&
                 (!type || (out && !scalar && !handle && !structure)))
            report(DiagnosticCode::TypeMismatch, written,
                   std::string(out ? "an `out` parameter" : "a parameter") +
                       " of a C function cannot have this type",
                   out ? "`out` takes a number, bool, handle or struct" : kParameterHint);
        // mutation 1101: C is given the address of a saQut text
        if (structure && structLayout(type->type).text && compilerMutation() != 1101)
            report(DiagnosticCode::TypeMismatch, written,
                   "C is given no struct with a `string` field: it may keep the address",
                   "such a struct only comes from C, as a result");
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
