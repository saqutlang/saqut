// An imported name that nothing in the file mentions.
#include "compiler/check/DeadCode.h"
#include "support/CompilerMutation.h"

#include <string>
#include <unordered_set>

namespace saqut::compiler {

namespace {

using frontend::DiagnosticCode;
using frontend::NodeKind;
using frontend::SyntaxNode;

// The texts of these nodes declare or select a name; they do not refer to one.
bool isReference(NodeKind kind) {
    switch (kind) {
    case NodeKind::Member:
    case NodeKind::FieldInitializer:
    case NodeKind::Field:
    case NodeKind::EnumMember:
    case NodeKind::Declarator:
    case NodeKind::Parameter:
        return false;
    default:
        return true;
    }
}

} // namespace

void warnUnusedImports(TypedProgram &program, const SyntaxNode &unit) {
    std::unordered_set<std::string_view> mentioned;
    for (const SyntaxNode *item : unit.children) {
        if (item->kind == NodeKind::Import)
            continue;
        for (const SyntaxNode *node : frontend::collectNodes(*item))
            if (isReference(node->kind) && !node->text.empty())
                mentioned.insert(node->text);
    }
    for (const SyntaxNode *item : unit.children) {
        if (item->kind != NodeKind::Import)
            continue;
        for (const SyntaxNode *specifier : item->children) {
            if (specifier->kind != NodeKind::ImportSpecifier)
                continue;
            std::string_view name =
                specifier->children.empty() ? specifier->text : specifier->children[0]->text;
            // mutation 1265: an unused import is not reported
            if (name.empty() || name.starts_with('_') || mentioned.count(name) != 0 ||
                compilerMutation() == 1265)
                continue;
            program.warnings.push_back({frontend::Severity::Warning, DiagnosticCode::UnusedImport,
                                        specifier->span,
                                        "`" + std::string(name) + "` is imported but never used",
                                        "remove it from the `import`"});
        }
    }
}

} // namespace saqut::compiler
