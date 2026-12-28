// `textDocument/rangeFormatting`: the whole text is formatted as `saqut fmt` does it, and only the
// blanks in front of what stands on the selected lines are taken over. The formatter changes
// blanks and line breaks only, so the tokens of the two texts stand in the same order.
#include "frontend/Lexer.h"
#include "language/FeatureSupport.h"
#include "language/Features.h"

#include <algorithm>

namespace saqut::language {

namespace json = llvm::json;

namespace {

std::vector<frontend::Token> solidTokens(const frontend::SourceFile &file) {
    frontend::DiagnosticSink sink;
    std::vector<frontend::Token> tokens = frontend::lexAll(file, sink);
    std::erase_if(tokens, [](const frontend::Token &token) {
        return token.kind == frontend::TokenKind::Whitespace;
    });
    return tokens;
}

std::string without(std::string_view text, std::string_view dropped) {
    std::string result;
    for (char c : text)
        if (dropped.find(c) == std::string_view::npos)
            result += c;
    return result;
}

} // namespace

json::Value rangeFormatting(FeatureContext &context, const json::Object &params) {
    Document *document = context.documents.find(uriOfRequest(params));
    const json::Object *range = params.getObject("range");
    if (!document || !range)
        return nullptr;
    const json::Object *start = range->getObject("start");
    const json::Object *stop = range->getObject("end");
    if (!start || !stop)
        return nullptr;
    int64_t first = start->getInteger("line").value_or(-1);
    int64_t last = stop->getInteger("line").value_or(-1);
    if (first < 0 || last < first)
        return nullptr;
    if (last > first && stop->getInteger("character").value_or(0) == 0)
        --last; // a selection of whole lines ends at the start of the next one
    std::optional<std::string> formatted = formattedText(document->text, document->path);
    if (!formatted)
        return nullptr;

    frontend::SourceFile before(document->path, document->text);
    frontend::SourceFile after(document->path, *formatted);
    std::vector<frontend::Token> old = solidTokens(before), fresh = solidTokens(after);
    if (old.size() != fresh.size())
        return nullptr;
    bool windows = document->text.find("\r\n") != std::string::npos;
    LineIndex lines(before.text());
    json::Array edits;
    auto replace = [&](size_t begin, size_t end, std::string_view text) {
        std::string written;
        for (char c : text) {
            if (c == '\n' && windows)
                written += '\r';
            written += c;
        }
        edits.push_back(json::Object{{"range", rangeJson(lines, {0, begin, end})},
                                     {"newText", jsonText(written)}});
    };
    size_t previous = 0, previousFresh = 0;
    for (size_t i = 0; i < old.size(); ++i) {
        std::string_view oldGap = before.text().substr(previous, old[i].span.begin - previous);
        std::string_view newGap =
            after.text().substr(previousFresh, fresh[i].span.begin - previousFresh);
        previous = old[i].span.end;
        previousFresh = fresh[i].span.end;
        bool end = old[i].kind == frontend::TokenKind::EndOfFile;
        if (end != (fresh[i].kind == frontend::TokenKind::EndOfFile) ||
            without(old[i].text, " \t\r\n") != without(fresh[i].text, " \t\r\n"))
            return nullptr;
        int64_t line = lines.positionAt(old[i].span.begin).line;
        // the final newline belongs to a selection that reaches the last line
        if (end)
            line = old.size() > 1 ? lines.positionAt(old[i - (i > 0)].span.end).line : 0;
        if (line < first || line > last)
            continue;
        if (without(oldGap, "\r") != newGap)
            replace(old[i].span.begin - oldGap.size(), old[i].span.begin, newGap);
        if (without(old[i].text, "\r") != fresh[i].text)
            replace(old[i].span.begin, old[i].span.end, fresh[i].text);
    }
    return edits;
}

} // namespace saqut::language
