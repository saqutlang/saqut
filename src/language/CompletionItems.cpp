// See CompletionItems.h.
#include "language/CompletionItems.h"

namespace saqut::language {

void CompletionItems::plain(std::string name, std::string detail, SymbolKind kind,
                            std::string summary) {
    if (name.empty() || isHiddenName(name) || !seen_.insert(name).second)
        return;
    items_.push_back({std::move(name), std::move(detail), std::move(summary), kind});
}

void CompletionItems::declared(const std::string &name, const frontend::SyntaxNode *node,
                               SymbolKind kind) {
    if (node == nullptr) {
        plain(name, "built in", kind);
        return;
    }
    if (name.empty() || isHiddenName(name) || !seen_.insert(name).second)
        return;
    items_.push_back({name, writer_.signature(*node), writer_.documentation(*node), kind});
}

} // namespace saqut::language
