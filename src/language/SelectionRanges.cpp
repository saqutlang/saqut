// `textDocument/selectionRange` ("expand selection"): the word, then every syntax node around it,
// then the whole file.
#include "frontend/Lexer.h"
#include "language/FeatureSupport.h"
#include "language/Features.h"

namespace saqut::language {

namespace json = llvm::json;
using frontend::SourceSpan;

namespace {

constexpr size_t kMaxPositions = 100;

std::vector<SourceSpan> spansAt(const ParsedText &parsed,
                                const std::vector<frontend::Token> &tokens, size_t offset) {
    std::vector<SourceSpan> spans{{parsed.file->id(), 0, parsed.file->size()}};
    // a range must hold the one inside it: what does not (a node of a broken place) is left out
    auto add = [&](SourceSpan span) {
        const SourceSpan &outer = spans.back();
        if (span.begin >= outer.begin && span.end <= outer.end && span.begin < span.end &&
            !(span.begin == outer.begin && span.end == outer.end))
            spans.push_back(span);
    };
    for (const frontend::SyntaxNode *node : nodesAt(*parsed.tree.root, offset))
        add(node->span);
    for (const frontend::Token &token : tokens)
        if (!token.isTrivia() && token.span.begin <= offset && offset <= token.span.end &&
            token.kind != frontend::TokenKind::EndOfFile) {
            bool word = token.kind == frontend::TokenKind::Identifier;
            add(token.span);
            if (word)
                break;
        }
    return spans;
}

} // namespace

json::Value selectionRanges(FeatureContext &context, const json::Object &params) {
    Document *document = context.documents.find(uriOfRequest(params));
    const json::Array *positions = params.getArray("positions");
    if (!document || !positions)
        return nullptr;
    ParsedText parsed = parseText(document->path, document->text);
    frontend::DiagnosticSink sink;
    std::vector<frontend::Token> tokens = frontend::lexAll(*parsed.file, sink);
    LineIndex lines(parsed.file->text());
    json::Array result;
    for (const json::Value &value : *positions) {
        if (result.size() >= kMaxPositions)
            break;
        std::optional<size_t> offset = offsetOfPosition(lines, value.getAsObject());
        json::Value range = nullptr;
        for (const SourceSpan &span : spansAt(parsed, tokens, offset.value_or(0))) {
            json::Object next{{"range", rangeJson(lines, span)}};
            if (range.kind() != json::Value::Null)
                next["parent"] = std::move(range);
            range = std::move(next);
        }
        result.push_back(std::move(range));
    }
    return result;
}

} // namespace saqut::language
