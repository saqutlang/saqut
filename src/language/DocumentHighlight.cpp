// `textDocument/documentHighlight`: every use of the name under the cursor in this file, written
// ones (declaration, assignment target) told apart from read ones.
#include "language/FeatureSupport.h"
#include "language/Features.h"

#include <set>

namespace saqut::language {

namespace json = llvm::json;
using frontend::NodeKind;
using frontend::SyntaxNode;

namespace {

constexpr int kRead = 2;
constexpr int kWrite = 3;

// Where the names that are assigned to begin.
std::set<size_t> writtenTargets(const frontend::SourceFile &file, const SyntaxNode &unit) {
    std::set<size_t> result;
    for (const SyntaxNode *node : frontend::collectNodes(unit)) {
        if (node->kind != NodeKind::Assignment || node->children.empty())
            continue;
        const SyntaxNode &target = *node->children[0];
        frontend::SourceSpan name;
        if ((target.kind == NodeKind::Name || target.kind == NodeKind::Member) &&
            writtenName(file, target, name))
            result.insert(name.begin);
    }
    return result;
}

} // namespace

json::Value documentHighlights(FeatureContext &context, const json::Object &params) {
    FeatureTarget target = featureTarget(context.documents, uriOfRequest(params));
    if (!target.file)
        return nullptr;
    LineIndex lines(target.file->text());
    std::optional<size_t> offset = offsetOfPosition(lines, params.getObject("position"));
    if (!offset)
        return nullptr;
    std::vector<Location> uses = target.analysis->referencesAt(*target.file, *offset);
    json::Array result;
    if (uses.empty())
        return result;
    std::optional<Definition> definition = target.analysis->definitionAt(*target.file, *offset);
    const SyntaxNode &unit = *target.analysis->checked().sources().modules[target.file->id()].unit;
    std::set<size_t> written = writtenTargets(*target.file, unit);
    for (const Location &use : uses) {
        if (use.span.file != target.file->id())
            continue;
        bool declares = definition && definition->name.span.file == use.span.file &&
                        definition->name.span.begin == use.span.begin;
        bool write = declares || written.count(use.span.begin) != 0;
        result.push_back(
            json::Object{{"range", rangeJson(lines, use.span)}, {"kind", write ? kWrite : kRead}});
    }
    return result;
}

} // namespace saqut::language
