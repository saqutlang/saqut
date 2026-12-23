// Block by block: headings, code, tables, lists, boxes and paragraphs (docs/TerminalPage.h).
#include "docs/TerminalPage.h"

#include "docs/TextLayout.h"
#include "support/CompilerMutation.h"

#include <cctype>
#include <vector>

namespace saqut::docs {

namespace {

using Lines = std::vector<std::string_view>;

Lines splitLines(std::string_view text) {
    Lines lines;
    while (!text.empty()) {
        size_t end = text.find('\n');
        lines.push_back(text.substr(0, end));
        text.remove_prefix(end == std::string_view::npos ? text.size() : end + 1);
    }
    return lines;
}

std::string_view unindented(std::string_view line) {
    size_t first = line.find_first_not_of(' ');
    return first == std::string_view::npos ? std::string_view() : line.substr(first);
}

// The length of the `- ` or `12. ` that starts a list item, or 0.
size_t listMarker(std::string_view line) {
    if (line.starts_with("- ") || line.starts_with("* "))
        return 2;
    size_t digits = 0;
    while (digits < line.size() && std::isdigit(static_cast<unsigned char>(line[digits])))
        ++digits;
    return digits > 0 && line.substr(digits).starts_with(". ") ? digits + 2 : 0;
}

bool startsBlock(std::string_view line) {
    std::string_view text = unindented(line);
    return text.empty() || text.starts_with("```") || text.starts_with("#") ||
           text.starts_with("|") || text.starts_with(":::") || text.starts_with("<details") ||
           text.starts_with("</details") || text.starts_with("<summary") || listMarker(text) > 0;
}

std::string prefixed(std::string_view text, const std::string &first, const std::string &rest) {
    std::string out;
    size_t width = kTerminalWidth - columns(first);
    const std::string *prefix = &first;
    for (const std::string &line : wrap(plainText(text), width)) {
        out += line.empty() ? "\n" : *prefix + line + "\n";
        prefix = &rest;
    }
    return out;
}

// What the fence line says above the code: the file name, or what the text is.
std::string codeLabel(std::string_view info) {
    size_t title = info.find("title=\"");
    if (title != std::string_view::npos) {
        std::string_view name = info.substr(title + 7);
        if (compilerMutation() == 483) // mutation 483: the file name is lost
            return "";
        return std::string(name.substr(0, name.find('"'))) + ":";
    }
    if (info == "text output")
        return "Output:";
    if (info == "text error")
        return "Compile error:";
    if (info == "text panic")
        return "Panic:";
    if (info == "text input")
        return "Input:";
    if (info == "text stderr")
        return "Standard error:";
    return "";
}

std::string takeCodeBlock(const Lines &lines, size_t &i) {
    std::string_view fence = unindented(lines[i]);
    std::string label = codeLabel(fence.substr(3));
    std::string out = label.empty() ? "" : "  " + label + "\n";
    for (++i; i < lines.size() && !unindented(lines[i]).starts_with("```"); ++i)
        out += lines[i].empty() ? "\n" : "    " + std::string(lines[i]) + "\n";
    ++i;
    return out;
}

std::string takeTable(const Lines &lines, size_t &i) {
    Lines rows;
    for (; i < lines.size() && unindented(lines[i]).starts_with("|"); ++i)
        rows.push_back(unindented(lines[i]));
    return layoutTable(rows);
}

std::string takeList(const Lines &lines, size_t &i) {
    std::string out;
    for (; i < lines.size(); ++i) {
        std::string_view text = unindented(lines[i]);
        size_t marker = listMarker(text);
        if (marker == 0)
            break;
        std::string indent(2 + lines[i].size() - text.size(), ' ');
        out += prefixed(text.substr(marker), indent + std::string(text.substr(0, marker)),
                        indent + std::string(marker, ' '));
    }
    return out;
}

// `:::tip[Title]` is the line "Tip: Title"; the closing `:::` says nothing.
std::string boxTitle(std::string_view line) {
    std::string_view kind = line.substr(3);
    size_t bracket = kind.find('[');
    std::string_view title;
    if (bracket != std::string_view::npos) {
        title = kind.substr(bracket + 1, kind.rfind(']') - bracket - 1);
        kind = kind.substr(0, bracket);
    }
    if (kind.empty())
        return "";
    std::string out(kind);
    out[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(out[0])));
    return out + ":" + (title.empty() ? "" : " " + plainText(title)) + "\n";
}

std::string takeParagraph(const Lines &lines, size_t &i) {
    std::string text(lines[i]);
    for (++i; i < lines.size() && !startsBlock(lines[i]); ++i)
        text += " " + std::string(unindented(lines[i]));
    return prefixed(text, "", "");
}

std::string takeBlock(const Lines &lines, size_t &i, bool color) {
    std::string_view line = unindented(lines[i]);
    if (line.starts_with("```"))
        return takeCodeBlock(lines, i);
    if (line.starts_with("|"))
        return takeTable(lines, i);
    if (listMarker(line) > 0)
        return takeList(lines, i);
    if (line.starts_with("#")) {
        size_t level = line.find_first_not_of('#');
        ++i;
        return heading(plainText(unindented(line.substr(level))), level <= 2 ? '-' : '~', color);
    }
    if (line.starts_with(":::") && compilerMutation() != 485) { // mutation 485: boxes stay
        ++i;
        return boxTitle(line);
    }
    if (line.starts_with("<summary>")) {
        ++i;
        std::string_view title = line.substr(9);
        return std::string(title.substr(0, title.find("</summary>"))) + ":\n";
    }
    if (line.starts_with("<details") || line.starts_with("</details") || line.empty()) {
        ++i;
        return "";
    }
    return takeParagraph(lines, i);
}

} // namespace

std::string heading(std::string_view title, char mark, bool color) {
    std::string out = color ? "\033[1m" + std::string(title) + "\033[0m" : std::string(title);
    return out + "\n" + std::string(columns(title), mark) + "\n";
}

std::string renderMarkdown(std::string_view markdown, bool color) {
    Lines lines = splitLines(markdown);
    std::string out;
    for (size_t i = 0; i < lines.size();) {
        std::string block = takeBlock(lines, i, color);
        if (block.empty())
            continue;
        if (!out.empty())
            out += "\n";
        out += block;
    }
    return out;
}

} // namespace saqut::docs
