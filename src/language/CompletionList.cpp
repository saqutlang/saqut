// What may be written where the checker met the placeholder: members of a type, or the names in
// scope with the keywords; in `import { }` the exported names of that file.
#include "compiler/BuiltinMembers.h"
#include "compiler/ProgramInfo.h"
#include "language/CompletionItems.h"
#include "support/CompilerMutation.h"

#include <unordered_set>

namespace saqut::language {

using compiler::Probe;
using compiler::Ty;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

const char *const kKeywords[] = {
    "let",      "const", "if",        "else",    "while",   "for",    "return", "break",
    "continue", "yield", "switch",    "case",    "default", "new",    "true",   "false",
    "null",     "spawn", "defer",     "lock",    "catch",   "import", "export", "struct",
    "class",    "enum",  "interface", "void",    "bool",    "byte",   "int",    "uint",
    "long",     "ulong", "double",    "decimal", "string",  "extern", "as",     "in"};

SymbolKind structKind(const compiler::StructInfo &info) {
    if (info.classInfo == nullptr)
        return SymbolKind::Struct;
    return info.classInfo->isInterface ? SymbolKind::Interface : SymbolKind::Class;
}

void addNames(CompletionItems &items, const compiler::ModuleScope &module, bool typesOnly) {
    for (const auto &[name, info] : module.structs)
        items.declared(name, info->node, structKind(*info));
    for (const auto &[name, info] : module.enums)
        items.declared(name, info->node, SymbolKind::Enum);
    if (typesOnly)
        return;
    for (const auto &[name, functions] : module.functions)
        if (!functions.empty())
            items.declared(name, functions.front()->node, SymbolKind::Function);
    for (const auto &[name, value] : module.values)
        items.declared(name, value->node,
                       value->isConst ? SymbolKind::Constant : SymbolKind::Variable);
}

void names(CompletionItems &items, const Probe &probe) {
    // locals first: the first entry of a name wins, so they shadow the module's names
    for (const auto &[name, node] : probe.locals)
        if (node != nullptr)
            items.declared(name, node,
                           node->kind == NodeKind::Parameter ? SymbolKind::Parameter
                                                             : SymbolKind::Variable);
    addNames(items, *probe.module, false);
    items.plain("print", "void print(any value)", SymbolKind::Function);
    items.plain("Error", "Error Error(message : string, type : ErrorType, code : string)",
                SymbolKind::Function);
    items.plain("weak", "weak<T> weak(object : T)", SymbolKind::Function);
    for (const char *keyword : kKeywords)
        items.plain(keyword, "keyword", SymbolKind::Keyword);
    if (probe.currentClass != nullptr)
        items.plain("this", "keyword", SymbolKind::Keyword);
}

// The exported names of the file an `import { <cursor> } from` names.
void imports(CompletionItems &items, const compiler::CheckedProgram &checked) {
    for (const auto &module : checked.program().modules)
        for (const auto &[node, target] : module->importTargets)
            for (const SyntaxNode *specifier : node->children) {
                if (specifier->text != compiler::kProbeName)
                    continue;
                std::unordered_set<std::string_view> written; // imported already
                for (const SyntaxNode *other : node->children)
                    if (compilerMutation() !=
                        428) // mutation 428: an imported name is offered again
                        written.insert(other->text);
                for (const auto &[name, functions] : target->functions)
                    if (!functions.empty() && functions.front()->exported &&
                        functions.front()->module == target && written.count(name) == 0)
                        items.declared(name, functions.front()->node, SymbolKind::Function);
                for (const auto &[name, value] : target->values)
                    if (value->exported && value->module == target && written.count(name) == 0)
                        items.declared(name, value->node, SymbolKind::Constant);
                for (const std::string &name : target->exportedTypes) {
                    if (written.count(name) != 0)
                        continue;
                    if (target->structs.count(name) != 0)
                        items.declared(name, target->structs.at(name)->node,
                                       structKind(*target->structs.at(name)));
                    if (target->enums.count(name) != 0)
                        items.declared(name, target->enums.at(name)->node, SymbolKind::Enum);
                }
            }
}

} // namespace

std::vector<Completion> listCompletions(const compiler::CheckedProgram &checked) {
    QueryTypes types(checked);
    CompletionItems items(checked);
    const Probe &probe = checked.program().record.probe;
    switch (probe.kind) {
    case Probe::Kind::Member:
        valueMembers(items, checked, probe);
        break;
    case Probe::Kind::TypeMember:
        typeMembers(items, checked, probe.subject);
        break;
    case Probe::Kind::StaticMember:
        staticMembers(items, probe);
        break;
    case Probe::Kind::Name:
        names(items, probe);
        break;
    case Probe::Kind::Type:
        addNames(items, *probe.module, true);
        for (const char *name :
             {"void", "bool", "byte", "int", "uint", "long", "ulong", "double", "decimal", "string",
              "opt", "Result", "channel", "mutex", "atomic", "shared", "weak"})
            items.plain(name, "type", SymbolKind::Keyword);
        break;
    case Probe::Kind::Field:
        fieldNames(items, probe.subject);
        break;
    case Probe::Kind::ExternBlock:
        items.plain("load", "Result<void> load()", SymbolKind::Method,
                    compiler::foreignLoadMember().summary);
        break;
    case Probe::Kind::None:
        imports(items, checked);
        break;
    }
    return items.take();
}

std::vector<Completion> topLevelCompletions(const compiler::CheckedProgram &checked,
                                            size_t module) {
    if (module >= checked.program().modules.size())
        return {};
    QueryTypes types(checked);
    CompletionItems items(checked);
    Probe probe;
    probe.module = checked.program().modules[module].get();
    names(items, probe);
    return items.take();
}

} // namespace saqut::language
