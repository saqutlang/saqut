// The name queries of Analysis: definition, hover and references, answered from the name index.
#include "compiler/TypeTable.h"
#include "driver/StandardLibrary.h"
#include "language/Analysis.h"
#include "language/HoverText.h"
#include "language/Index.h"
#include "language/Signature.h"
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

} // namespace

std::optional<Definition> Analysis::definitionAt(const frontend::SourceFile &file,
                                                 size_t offset) const {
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

std::optional<Hover> Analysis::hoverAt(const frontend::SourceFile &file, size_t offset) const {
    QueryTypes types(checked_);
    std::vector<Occurrence> index = buildIndex(checked_);
    const Occurrence *found = occurrenceAt(index, file.id(), offset);
    if (found == nullptr)
        return std::nullopt;
    SignatureWriter writer(checked_);
    Hover hover{found->name, hoverSignature(checked_, writer, *found), {}};
    if (hover.signature.empty())
        return std::nullopt;
    const SyntaxNode *target =
        found->definition != nullptr ? found->definition : found->declaration;
    if (target != nullptr)
        hover.documentation = writer.documentation(*target);
    return hover;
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
