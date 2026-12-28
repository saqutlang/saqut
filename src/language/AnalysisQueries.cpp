// The name queries of Analysis: definition, hover and references, answered from the name index.
#include "compiler/TypeTable.h"
#include "driver/StandardLibrary.h"
#include "language/Analysis.h"
#include "language/ConversionHover.h"
#include "language/HoverBody.h"
#include "language/HoverText.h"
#include "language/Index.h"
#include "language/Signature.h"
#include "language/WordHover.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <filesystem>
#include <tuple>

namespace saqut::language {

using frontend::SyntaxNode;

namespace {

// An embedded std file does not exist on disk; one opened by its path does.
bool isEmbedded(const compiler::CheckedProgram &checked, uint32_t id) {
    const auto &module = checked.sources().modules[id];
    std::string stem = std::filesystem::path(module.file->name()).stem().string();
    return module.isStandard && module.file->name() == driver::standardFileName(stem);
}

Location locationOf(const compiler::CheckedProgram &checked, const frontend::SourceSpan &span) {
    return {checked.sources().fileById(span.file), span, isEmbedded(checked, span.file)};
}

struct ImportedModule {
    frontend::SourceSpan path; // the string that names it
    uint32_t module = 0;
    std::string written;
};

// The module whose path string is under the cursor.
std::optional<ImportedModule> importedAt(const compiler::CheckedProgram &checked,
                                         const frontend::SourceFile &file, size_t offset) {
    if (compilerMutation() == 431) // mutation 431: a path string names nothing
        return std::nullopt;
    const compiler::SourceModule &module = checked.sources().modules[file.id()];
    for (const auto &[item, target] : module.imports) {
        const SyntaxNode &path = *item->children.back();
        if (offset >= path.span.begin && offset < path.span.end)
            return ImportedModule{path.span, static_cast<uint32_t>(target), std::string(path.text)};
    }
    return std::nullopt;
}

// Whether a file other than the declaring one can name what `node` declares.
bool isShared(const compiler::CheckedProgram &checked, const SyntaxNode &node) {
    using frontend::NodeKind;
    switch (node.kind) {
    case NodeKind::Parameter:
    case NodeKind::TypeParameter:
    case NodeKind::ForEachStatement:
    case NodeKind::ForEachExpression:
    case NodeKind::ForEachValue:
    case NodeKind::Catch:
    case NodeKind::LockStatement:
        return false;
    case NodeKind::Declarator: // only a module level variable
        for (const auto &module : checked.program().modules)
            if (auto found = module->values.find(std::string(node.text));
                found != module->values.end() && found->second->node == &node)
                return true;
        return false;
    default:
        return true;
    }
}

} // namespace

std::optional<Definition> Analysis::definitionAt(const frontend::SourceFile &file,
                                                 size_t offset) const {
    if (auto imported = importedAt(checked_, file, offset)) {
        Location start = locationOf(checked_, {imported->module, 0, 0});
        return Definition{start, start};
    }
    QueryTypes types(checked_);
    std::vector<Occurrence> index = buildIndex(checked_);
    const Occurrence *found = occurrenceAt(index, file.id(), offset);
    if (found == nullptr)
        return std::nullopt;
    const SyntaxNode *target =
        found->definition != nullptr ? found->definition : found->declaration;
    frontend::SourceSpan name;
    if (target == nullptr || !nameSpanOf(checked_, *target, name))
        return std::nullopt;
    return Definition{locationOf(checked_, name), locationOf(checked_, target->span)};
}

// A read where an opt local is known to hold a value shows the value's type (DECISIONS.md K-194).
static void showNarrowed(const compiler::TypedProgram &program, const Occurrence &found,
                         std::string &signature) {
    if (found.node == nullptr || found.declaration == nullptr || found.isDeclaration ||
        program.narrowableReads.count(found.node) == 0)
        return;
    auto declared = program.record.declaredTypes.find(found.declaration);
    if (declared == program.record.declaredTypes.end())
        return;
    std::string written = compiler::tyName(declared->second);
    size_t at = signature.rfind(written);
    if (at != std::string::npos && compilerMutation() != 1449) // mutation 1449
        signature.replace(at, written.size(), compiler::tyName(declared->second.element()));
}

std::optional<Hover> Analysis::hoverAt(const frontend::SourceFile &file, size_t offset) const {
    if (auto conversion = conversionHoverAt(checked_, file, offset))
        return conversion;
    if (auto imported = importedAt(checked_, file, offset))
        return Hover{imported->path, "module " + imported->written, {}, {}};
    QueryTypes types(checked_);
    std::vector<Occurrence> index = buildIndex(checked_);
    const Occurrence *found = occurrenceAt(index, file.id(), offset);
    SignatureWriter writer(checked_);
    if (found == nullptr) {
        if (auto word = wordHover(file, offset))
            return word;
        return externBlockHover(checked_, writer, file, offset);
    }
    std::string summary; // of a built-in member, which has no comment to read
    std::string signature = hoverSignature(checked_, writer, *found, summary);
    Hover hover{found->name, std::move(signature), std::move(summary)};
    if (hover.signature.empty())
        return std::nullopt;
    showNarrowed(checked_.program(), *found, hover.signature);
    const SyntaxNode *target =
        found->definition != nullptr ? found->definition : found->declaration;
    if (target != nullptr)
        hover.documentation = writer.documentation(*target);
    hover.body = hoverBody(checked_, writer, *found, file, offset);
    return hover;
}

std::optional<Location> Analysis::sharedDeclarationAt(const frontend::SourceFile &file,
                                                      size_t offset) const {
    std::vector<Occurrence> index = buildIndex(checked_);
    const Occurrence *found = occurrenceAt(index, file.id(), offset);
    frontend::SourceSpan name;
    if (found == nullptr || found->declaration == nullptr ||
        !isShared(checked_, *found->declaration) ||
        !nameSpanOf(checked_, *found->declaration, name))
        return std::nullopt;
    return locationOf(checked_, name);
}

std::vector<Location> Analysis::referencesAt(const frontend::SourceFile &file,
                                             size_t offset) const {
    std::vector<Occurrence> index = buildIndex(checked_);
    const Occurrence *found = occurrenceAt(index, file.id(), offset);
    if (found == nullptr || found->declaration == nullptr)
        return {};
    const SyntaxNode *entity = found->declaration;
    std::vector<const Occurrence *> uses;
    for (const Occurrence &occurrence : index)
        if (occurrence.declaration == entity || occurrence.definition == entity)
            uses.push_back(&occurrence);
    auto order = [](const Occurrence *a, const Occurrence *b) { // the declaration first
        bool mixed = compilerMutation() == 287; // mutation 287: the declaration is not first
        return std::make_tuple(mixed || !a->isDeclaration, a->name.file, a->name.begin) <
               std::make_tuple(mixed || !b->isDeclaration, b->name.file, b->name.begin);
    };
    std::sort(uses.begin(), uses.end(), order);
    std::vector<Location> result;
    for (const Occurrence *use : uses)
        if (result.empty() || !(result.back().span == use->name))
            result.push_back(locationOf(checked_, use->name));
    return result;
}

} // namespace saqut::language
