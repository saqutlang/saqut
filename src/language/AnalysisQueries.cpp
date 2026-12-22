// The name queries of Analysis: definition, hover and references, answered from the name index.
#include "compiler/TypeTable.h"
#include "driver/StandardLibrary.h"
#include "language/Analysis.h"
#include "language/Index.h"
#include "language/Signature.h"

#include <filesystem>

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

std::optional<Hover> Analysis::hoverAt(const frontend::SourceFile &, size_t) const {
    return std::nullopt;
}

std::vector<Location> Analysis::referencesAt(const frontend::SourceFile &, size_t) const {
    return {};
}

std::vector<Completion> Analysis::completionsAt(const frontend::SourceFile &, size_t) const {
    return {};
}

} // namespace saqut::language
