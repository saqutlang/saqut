// See DeclarationText.h.
#include "frontend/DeclarationText.h"

#include <algorithm>

namespace saqut::frontend {

namespace {

std::string_view trimmed(std::string_view line) {
    while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
        line.remove_prefix(1);
    return line;
}

} // namespace

std::string oneLineSource(const SourceFile &file, size_t begin, size_t end) {
    if (end < begin || begin > file.size())
        return {};
    std::string result;
    bool space = false;
    for (char c : file.text().substr(begin, end - begin)) {
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            space = !result.empty();
            continue;
        }
        if (space)
            result += ' ';
        space = false;
        result += c;
    }
    while (!result.empty() && (result.back() == '{' || result.back() == ' ' ||
                               result.back() == ';' || result.back() == ','))
        result.pop_back();
    if (result.rfind("export ", 0) == 0)
        result.erase(0, 7);
    return result;
}

std::string declarationHeader(const SourceFile &file, const SyntaxNode &declaration) {
    size_t end = declaration.span.end;
    if (declaration.kind == NodeKind::Function || declaration.kind == NodeKind::Method) {
        const SyntaxNode *body =
            declaration.children.size() > 2 ? declaration.children[2] : nullptr;
        if (body != nullptr && body->kind != NodeKind::Missing)
            end = body->span.begin;
    } else {
        end = std::min(file.text().find('{', declaration.span.begin), end);
    }
    return oneLineSource(file, declaration.span.begin, end);
}

std::string commentAbove(const SourceFile &file, const SyntaxNode &declaration) {
    std::string result;
    for (size_t line = file.lineColumn(declaration.span.begin).line; line > 1; --line) {
        std::string_view text = trimmed(file.lineText(line - 1));
        if (text.substr(0, 2) != "//")
            break;
        while (!text.empty() && text.front() == '/')
            text.remove_prefix(1);
        if (!text.empty() && text.front() == ' ')
            text.remove_prefix(1);
        result = std::string(text) + (result.empty() ? "" : "\n") + result;
    }
    return result;
}

} // namespace saqut::frontend
