// ModuleDeclarer: files as modules (DECISIONS.md L-11, K-45-K-47). Each file declares its own
// names; `import { a, b as c } from "file.sqt";` adds an exported entity of another file under the
// local name. Module-level `const` is a literal constant, inlined where it is read.
#include "compiler/check/ModuleDeclarer.h"
#include "compiler/check/InferredType.h"
#include "compiler/check/NumericRules.h"
#include "support/CompilerMutation.h"

namespace saqut::compiler {

namespace {

// Names a std module had in 2.0.0 and no longer has (K-198): the way to what replaced them.
std::string removedNameHint(const std::string &name) {
    if (name == "newBuffer" || name == "newBufferReader" || name == "BufferReader")
        return "removed in 2.0.1: wrap a byte array with `createBuffer(byte.create(n))`";
    return {};
}

} // namespace

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

void ModuleDeclarer::declareModuleTypes(ModuleScope &module) {
    module_ = &module;
    for (const SyntaxNode *item : module.unit->children) {
        if (item->kind == NodeKind::ExternBlock) {
            declareExternHandles(*item);
            continue;
        }
        if (item->kind == NodeKind::Struct)
            declarer_.declareStruct(*item);
        else if (item->kind == NodeKind::Class || item->kind == NodeKind::Interface)
            declarer_.declareClass(*item);
        else if (item->kind == NodeKind::Enum)
            declarer_.declareEnum(*item);
        else
            continue;
        module.ownNames.insert(std::string(item->text));
        if (item->exported)
            module.exportedTypes.insert(std::string(item->text));
    }
    if (module.isStandard && module.structs.count("__Channel") != 0)
        program_.channelStruct = module.structs.at("__Channel");
    if (module.isStandard && module.structs.count("__Mutex") != 0)
        for (const auto &entry : module.structs)
            program_.syncStructs[entry.first] = entry.second;
}

void ModuleDeclarer::declareModuleValues(ModuleScope &module) {
    module_ = &module;
    module.initializer = std::make_unique<FunctionInfo>();
    module.initializer->name = "initializer";
    module.initializer->returnType = Ty::Void;
    module.initializer->module = &module;
    for (const SyntaxNode *item : module.unit->children) {
        switch (item->kind) {
        case NodeKind::Struct:
        case NodeKind::Enum:
        case NodeKind::Import:
            break;
        case NodeKind::Function:
            declareFunction(*item);
            module.ownNames.insert(std::string(item->text));
            break;
        case NodeKind::ExternBlock:
            declareExternBlock(*item);
            break;
        case NodeKind::Const:
        case NodeKind::Let:
            for (const SyntaxNode *declarator : item->children) {
                declareModuleValue(*declarator, item->exported, item->kind == NodeKind::Const);
                module.ownNames.insert(std::string(declarator->text));
            }
            break;
        case NodeKind::Class:
            declareStaticMembers(*item);
            break; // the rest is declared with the types
        case NodeKind::Interface:
            break;
        default:
            if (compilerMutation() == 113) // mutation 113: top-level code is ignored silently
                break;
            // DECISIONS.md K-47: there is no script mode, every statement lives in a function
            report(DiagnosticCode::TopLevelCode, *item,
                   "top-level code is not allowed: put the code in main",
                   "only declarations (function, struct, class, enum, let, const, import) can be "
                   "written at the top of a file");
        }
    }
}

void ModuleDeclarer::declareModuleValue(const SyntaxNode &declarator, bool exported, bool isConst) {
    std::string name(declarator.text);
    if (name.empty() || declarator.children.empty())
        return; // the parser reported it
    if (module_->values.count(name) != 0 || module_->functions.count(name) != 0) {
        report(DiagnosticCode::DuplicateDeclaration, declarator,
               "`" + name + "` is already declared in this file");
        return;
    }
    ModuleValueInfo &value = createModuleValue(declarator, name, isConst);
    value.exported = exported;
    module_->values[name] = &value;
}

ModuleValueInfo &ModuleDeclarer::createModuleValue(const SyntaxNode &declarator,
                                                   const std::string &name, bool isConst) {
    auto info = std::make_unique<ModuleValueInfo>();
    info->name = name;
    // without a written type a literal gives it here; anything else when its value is checked
    info->type = isUntypedDeclarator(declarator) ? literalTypeOf(*declarator.children[1])
                                                 : types_.resolveType(*declarator.children[0]);
    info->value = declarator.children.size() > 1 ? declarator.children[1] : nullptr;
    info->node = &declarator;
    info->module = module_;
    info->isConst = isConst;
    // a literal const is inlined where it is read; everything else is a global (K-72)
    info->inlined = isConst && info->value != nullptr &&
                    (isLiteralLike(*info->value) || info->value->kind == NodeKind::String ||
                     info->value->kind == NodeKind::Bool);
    ModuleValueInfo &result = *info;
    program_.values.push_back(std::move(info));
    return result;
}

// Runs twice: `types` imports structs and enums (before field types are resolved), the second pass
// functions and values and reports the names that are neither.
void ModuleDeclarer::importNames(ModuleScope &module, bool types) {
    module_ = &module;
    std::unordered_set<std::string> localNames;
    for (const SyntaxNode *item : module.unit->children) {
        if (item->kind != NodeKind::Import)
            continue;
        auto target = module.importTargets.find(item);
        for (const SyntaxNode *specifier : item->children) {
            if (specifier->kind != NodeKind::ImportSpecifier)
                continue;
            std::string name(specifier->text);
            std::string alias =
                specifier->children.empty() ? name : std::string(specifier->children[0]->text);
            bool fresh = localNames.insert(alias).second || compilerMutation() == 70; // mutation 70
            if (types && !fresh) {
                report(DiagnosticCode::InvalidImport, *specifier,
                       "`" + alias + "` is imported twice", "give one of them a name with `as`");
                resolvedImports_.insert(specifier);
            }
            if (target == module.importTargets.end() || resolvedImports_.count(specifier) != 0)
                continue; // a file that could not be read was reported by the loader
            if (types && !importType(*specifier, *target->second, name, alias))
                continue;
            if (!types)
                importValue(*specifier, *target->second, name, alias);
            resolvedImports_.insert(specifier);
        }
    }
}

bool ModuleDeclarer::importType(const SyntaxNode &specifier, const ModuleScope &from,
                                const std::string &name, const std::string &alias) {
    // `__Mutex`, `__Channel`, ...: the classes behind the keywords, which have no names of their
    // own outside std/ (mutation 1117: they can be imported)
    bool hidden = from.isStandard && !module_->isStandard && name.starts_with("__") &&
                  compilerMutation() != 1117;
    bool visible = from.exportedTypes.count(name) != 0 && !hidden;
    if (compilerMutation() == 72) // mutation 72: a private struct or enum can be imported
        visible = visible || (from.ownNames.count(name) != 0 &&
                              (from.structs.count(name) != 0 || from.enums.count(name) != 0));
    if (!visible)
        return false;
    if (module_->structs.count(alias) != 0 || module_->enums.count(alias) != 0 ||
        typeKeyword(alias) != Ty::Error) {
        report(DiagnosticCode::DuplicateDeclaration, specifier,
               "type `" + alias + "` is already defined in this file",
               "import it under another name with `as`");
        return true;
    }
    auto structInfo = from.structs.find(name);
    if (structInfo != from.structs.end())
        module_->structs[alias] = structInfo->second;
    else
        module_->enums[alias] = from.enums.at(name);
    return true;
}

void ModuleDeclarer::importValue(const SyntaxNode &specifier, const ModuleScope &from,
                                 const std::string &name, const std::string &alias) {
    // Only the file's own declarations count: a name it imported itself is not re-exported.
    std::vector<FunctionInfo *> functions;
    auto overloads = from.functions.find(name);
    if (overloads != from.functions.end())
        for (FunctionInfo *info : overloads->second) {
            bool own = info->module == &from || compilerMutation() == 73; // mutation 73: re-export
            if (own && (info->exported || compilerMutation() == 67)) // mutation 67: private too
                functions.push_back(info);
        }
    auto constant = from.values.find(name);
    ModuleValueInfo *exportedConstant = nullptr;
    if (constant != from.values.end() && constant->second->module == &from &&
        (constant->second->exported || compilerMutation() == 67))
        exportedConstant = constant->second;
    if (functions.empty() && exportedConstant == nullptr) {
        if (overloads != from.functions.end() && overloads->second.front()->external)
            report(DiagnosticCode::InvalidImport, specifier,
                   "`" + name + "` is a C function of an `extern` block and cannot be imported",
                   "export a function of " + from.file->name() + " that calls it");
        else if (from.isStandard && standard_.members().count(name) != 0)
            report(DiagnosticCode::InvalidImport, specifier,
                   "`" + name + "` is a member of a type, not a function you can import",
                   "call it on a value: `value." + name + "(...)`");
        else if (from.ownNames.count(name) != 0 && !(from.isStandard && name.starts_with("__")))
            report(DiagnosticCode::InvalidImport, specifier,
                   "`" + name + "` is not exported by " + from.file->name(),
                   "mark it with `export` in that file");
        else
            report(DiagnosticCode::InvalidImport, specifier,
                   "`" + name + "` is not declared in " + from.file->name(),
                   from.isStandard ? removedNameHint(name) : std::string());
        return;
    }
    if (module_->functions.count(alias) != 0 || module_->values.count(alias) != 0) {
        report(DiagnosticCode::DuplicateDeclaration, specifier,
               "`" + alias + "` is already declared in this file",
               "import it under another name with `as`");
        return;
    }
    if (!functions.empty())
        module_->functions[alias] = functions;
    else
        module_->values[alias] = exportedConstant;
}

} // namespace saqut::compiler
