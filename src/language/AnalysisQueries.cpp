// The queries of Analysis. Integration branch only: they answer "nothing" until the reference index
// of the checker lands here.
#include "language/Analysis.h"

namespace saqut::language {

std::optional<Definition> Analysis::definitionAt(const frontend::SourceFile &, size_t) const {
    return std::nullopt;
}
std::optional<Hover> Analysis::hoverAt(const frontend::SourceFile &, size_t) const {
    return std::nullopt;
}
std::vector<Location> Analysis::referencesAt(const frontend::SourceFile &, size_t) const {
    return {};
}
std::vector<Symbol> Analysis::symbols(const frontend::SourceFile &) const { return {}; }
std::vector<Completion> Analysis::completionsAt(const frontend::SourceFile &, size_t) const {
    return {};
}

} // namespace saqut::language
