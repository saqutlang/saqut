// See DeclarationText.h.
#include "frontend/DeclarationText.h"

#include <algorithm>
#include <string_view>
#include <vector>

namespace saqut::frontend {

namespace {

std::string_view trimmed(std::string_view line) {
    while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
        line.remove_prefix(1);
    return line;
}

std::string_view withoutTrailingSpace(std::string_view text) {
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r'))
        text.remove_suffix(1);
    return text;
}

// The block comment that ends `text`, if nothing but space stands before it on its line; empty
// otherwise. Comments nest, so the matching `/*` is searched.
std::string_view blockAtEnd(std::string_view text) {
    if (text.size() < 4 || text.substr(text.size() - 2) != "*/")
        return {};
    size_t depth = 1;
    size_t at = text.size() - 2;
    while (depth > 0) {
        if (at < 2)
            return {};
        std::string_view pair = text.substr(at - 2, 2);
        bool mark = pair == "/*" || pair == "*/";
        depth += pair == "*/" ? 1 : 0;
        depth -= pair == "/*" ? 1 : 0;
        at -= mark ? 2 : 1;
    }
    size_t lineStart = text.find_last_of('\n', at) + 1; // npos + 1 is 0
    if (!trimmed(text.substr(lineStart, at - lineStart)).empty())
        return {}; // it belongs to the code before it
    return text.substr(at);
}

std::vector<std::string_view> linesOf(std::string_view text) {
    std::vector<std::string_view> lines;
    while (true) {
        size_t end = text.find('\n');
        lines.push_back(withoutTrailingSpace(text.substr(0, end)));
        if (end == std::string_view::npos)
            return lines;
        text.remove_prefix(end + 1);
    }
}

// The space, or the space and the `*`, that every line below the first one begins with.
struct Margin {
    bool star = true;
    size_t indent = std::string_view::npos;
};

Margin marginOf(const std::vector<std::string_view> &lines) {
    Margin margin;
    for (size_t i = 1; i < lines.size(); ++i) {
        std::string_view text = trimmed(lines[i]);
        if (text.empty())
            continue;
        margin.star = margin.star && text.front() == '*';
        margin.indent = std::min(margin.indent, lines[i].size() - text.size());
    }
    return margin;
}

std::string_view withoutMargin(std::string_view line, const Margin &margin) {
    if (!margin.star)
        return line.substr(std::min(margin.indent, line.size()));
    line = trimmed(line);
    if (!line.empty())
        line.remove_prefix(1);
    if (!line.empty() && line.front() == ' ')
        line.remove_prefix(1);
    return line;
}

// What is written between `/*` and `*/`.
std::string blockText(std::string_view block) {
    block = block.substr(2, block.size() - 4);
    while (!block.empty() && block.front() == '*')
        block.remove_prefix(1);
    while (!block.empty() && block.back() == '*')
        block.remove_suffix(1);
    std::vector<std::string_view> lines = linesOf(block);
    Margin margin = marginOf(lines);
    std::string result;
    for (size_t i = 0; i < lines.size(); ++i) {
        std::string_view line = i == 0 ? trimmed(lines[0]) : withoutMargin(lines[i], margin);
        if (!result.empty())
            result += '\n';
        result += line; // empty lines at the top add nothing
    }
    while (!result.empty() && result.back() == '\n')
        result.pop_back();
    return result;
}

// The block comment above the declaration, or before it on its line.
std::string_view blockAbove(const SourceFile &file, size_t declaration) {
    std::string_view before = std::string_view(file.text()).substr(0, declaration);
    size_t lineStart = before.find_last_of('\n') + 1; // npos + 1 is 0
    std::string_view sameLine = blockAtEnd(withoutTrailingSpace(before));
    if (!sameLine.empty() || lineStart == 0)
        return sameLine;
    return blockAtEnd(withoutTrailingSpace(before.substr(0, lineStart - 1)));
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
    if (std::string_view block = blockAbove(file, declaration.span.begin); !block.empty())
        return blockText(block);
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
