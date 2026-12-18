// Type checker: files as modules (DECISIONS.md L-11, DECISIONS.md K-45-K-47). Each file declares its own
// names; `import { a, b as c } from "file.sqt";` adds an exported entity of another file under the
// local name. Module-level `const` is a literal constant, inlined where it is read.
#include "compiler/TypeChecker.h"

#include "compiler/CompilerMutation.h"

namespace saqut::compiler {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

void TypeChecker::declareModuleTypes(ModuleScope &module) {
    module_ = &module;
    for (const SyntaxNode *item : module.unit->children) {
        if (item->kind == NodeKind::Struct)
            declareStruct(*item);
        else if (item->kind == NodeKind::Class || item->kind == NodeKind::Interface)
            declareClass(*item);
        else if (item->kind == NodeKind::Enum)
            declareEnum(*item);
        else
            continue;
        module.ownNames.insert(std::string(item->text));
        if (item->exported)
            module.exportedTypes.insert(std::string(item->text));
    }
}

void TypeChecker::declareModuleValues(ModuleScope &module) {
    module_ = &module;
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
        case NodeKind::Const:
            for (const SyntaxNode *declarator : item->children) {
                declareConstant(*declarator, item->exported);
                module.ownNames.insert(std::string(declarator->text));
            }
            break;
        case NodeKind::Let:
            report(DiagnosticCode::NotSupportedYet, *item, "global variables are not supported yet",
                   "a module-level `const` is supported");
            break;
        case NodeKind::Class:
        case NodeKind::Interface:
            break; // declared with the types
        default:
            report(DiagnosticCode::NotSupportedYet, *item,
                   "top-level statements are not supported yet; put the code in a function");
        }
    }
}

void TypeChecker::declareConstant(const SyntaxNode &declarator, bool exported) {
    std::string name(declarator.text);
    if (name.empty() || declarator.children.empty())
        return; // the parser reported it
    if (module_->constants.count(name) != 0 || module_->functions.count(name) != 0) {
        report(DiagnosticCode::DuplicateDeclaration, declarator,
               "`" + name + "` is already declared in this file");
        return;
    }
    auto info = std::make_unique<ConstantInfo>();
    info->name = name;
    info->type = resolveType(*declarator.children[0]);
    info->value = declarator.children.size() > 1 ? declarator.children[1] : nullptr;
    info->node = &declarator;
    info->module = module_;
    info->exported = exported;
    module_->constants[name] = info.get();
    program_.constants.push_back(std::move(info));
}

// Only a literal for now: it needs no initialization order, so no initializer cycle can exist
// (DECISIONS.md L-11.3 becomes relevant with computed globals).
void TypeChecker::checkConstant(ConstantInfo &constant) {
    module_ = constant.module;
    if (constant.value == nullptr || constant.type == Ty::Error)
        return;
    const SyntaxNode &value = *constant.value;
    bool literal =
        isLiteralLike(value) || value.kind == NodeKind::String || value.kind == NodeKind::Bool;
    if (!literal) {
        report(DiagnosticCode::NotSupportedYet, value,
               "a module-level const must be a literal value for now",
               "compute the value inside a function");
        return;
    }
    Ty type = checkValue(value, constant.type);
    if (type != Ty::Error && !accepts(constant.type, type))
        report(DiagnosticCode::TypeMismatch, value,
               "cannot initialize " + tyName(constant.type) + " const `" + constant.name +
                   "` with " + tyName(type));
}

const ConstantInfo *TypeChecker::findConstant(const std::string &name) const {
    auto found = module_->constants.find(name);
    return found == module_->constants.end() ? nullptr : found->second;
}

// Runs twice: `types` imports structs and enums (before field types are resolved), the second pass
// functions and constants and reports the names that are neither.
void TypeChecker::importNames(ModuleScope &module, bool types) {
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

bool TypeChecker::importType(const SyntaxNode &specifier, const ModuleScope &from,
                             const std::string &name, const std::string &alias) {
    bool visible = from.exportedTypes.count(name) != 0;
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

void TypeChecker::importValue(const SyntaxNode &specifier, const ModuleScope &from,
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
    auto constant = from.constants.find(name);
    ConstantInfo *exportedConstant = nullptr;
    if (constant != from.constants.end() && constant->second->module == &from &&
        (constant->second->exported || compilerMutation() == 67))
        exportedConstant = constant->second;
    if (functions.empty() && exportedConstant == nullptr) {
        if (from.ownNames.count(name) != 0)
            report(DiagnosticCode::InvalidImport, specifier,
                   "`" + name + "` is not exported by " + from.file->name(),
                   "mark it with `export` in that file");
        else
            report(DiagnosticCode::InvalidImport, specifier,
                   "`" + name + "` is not declared in " + from.file->name());
        return;
    }
    if (module_->functions.count(alias) != 0 || module_->constants.count(alias) != 0) {
        report(DiagnosticCode::DuplicateDeclaration, specifier,
               "`" + alias + "` is already declared in this file",
               "import it under another name with `as`");
        return;
    }
    if (!functions.empty())
        module_->functions[alias] = functions;
    else
        module_->constants[alias] = exportedConstant;
}

} // namespace saqut::compiler
