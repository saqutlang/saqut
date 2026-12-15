// Üst seviye ayrıştırma: SourceUnit ve bildirimler (issue #311 adım 3–4).
#include "frontend/Parser.h"

namespace saqut::frontend {

const SyntaxNode *Parser::parseSourceUnit() {
    SyntaxNode *unit = makeNodeSpan(NodeKind::SourceUnit, file_.span(0, file_.size()));
    while (!atEnd()) {
        size_t mark = progressMark();
        unit->children.push_back(parseTopLevelItem());
        ensureProgress(mark);
    }
    return unit;
}

const SyntaxNode *Parser::parseTopLevelItem() { return parseStatement(); }

} // namespace saqut::frontend
