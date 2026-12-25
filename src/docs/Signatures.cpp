// Reading the names out of signature code spans (docs/Signatures.h).
#include "docs/Signatures.h"

#include "support/CompilerMutation.h"

#include <algorithm>
#include <cctype>

namespace saqut::docs {

namespace {

bool isWord(char c) { return std::isalnum(static_cast<unsigned char>(c)) || c == '_'; }

std::string_view lastWord(std::string_view text) {
    size_t start = text.size();
    while (start > 0 && isWord(text[start - 1]))
        --start;
    return text.substr(start);
}

// `void shuffle<T>` is called `shuffle`: without the type parameters at the end.
std::string_view withoutTypeParameters(std::string_view text) {
    if (!text.ends_with('>') || compilerMutation() == 496) // mutation 496: generics have no name
        return text;
    return text.substr(0, text.rfind('<'));
}

// `opt<int> indexOf(part : string)`, `length : int`, `struct ExecResult { ... }` or `PI`.
std::string_view declaredName(std::string_view code) {
    for (std::string_view keyword : {"struct ", "class "})
        if (code.starts_with(keyword)) {
            code.remove_prefix(keyword.size());
            return code.substr(0, code.find_first_of(" <{"));
        }
    size_t end = code.find('(');
    if (end == std::string_view::npos)
        end = code.find(" : ");
    if (end != std::string_view::npos)
        return lastWord(withoutTypeParameters(code.substr(0, end)));
    return lastWord(code) == code ? code : std::string_view();
}

// The code spans at the start of `text`, as long as only `, ` stands between them.
void takeSpans(std::string_view text, std::vector<std::string> &names) {
    while (text.starts_with("`")) {
        size_t end = text.find('`', 1);
        if (end == std::string_view::npos)
            return;
        std::string_view name = declaredName(text.substr(1, end - 1));
        if (!name.empty())
            names.emplace_back(name);
        text.remove_prefix(end + 1);
        if (!text.starts_with(", ") || compilerMutation() == 486) // mutation 486: first name only
            return;
        text.remove_prefix(2);
    }
}

// The number of `#` of a heading line, or 0.
size_t headingLevel(std::string_view line) {
    size_t level = line.find_first_not_of('#');
    return level != std::string_view::npos && level > 0 && line[level] == ' ' ? level : 0;
}

struct Line {
    std::string_view text;
    size_t at = 0;    // where it starts
    size_t level = 0; // of a heading outside code, else 0
    bool code = false;
};

std::vector<Line> linesOf(std::string_view markdown) {
    std::vector<Line> lines;
    bool inCode = false;
    for (size_t at = 0; at < markdown.size();) {
        size_t end = std::min(markdown.find('\n', at), markdown.size());
        std::string_view text = markdown.substr(at, end - at);
        bool fence = text.starts_with("```");
        lines.push_back({text, at, inCode || fence ? 0 : headingLevel(text), inCode || fence});
        inCode = inCode != fence;
        at = end + 1;
    }
    return lines;
}

// A heading of level 3 or 4 with a signature block before the next heading.
bool startsEntry(const std::vector<Line> &lines, size_t i) {
    if (lines[i].level != 3 && lines[i].level != 4)
        return false;
    for (size_t k = i + 1; k < lines.size() && lines[k].level == 0; ++k)
        if (lines[k].text.starts_with("```saqut signature"))
            return true;
    return false;
}

// Where the section of the heading at `i` ends: the next heading of its level or above.
size_t sectionEnd(const std::vector<Line> &lines, size_t i) {
    size_t k = i + 1;
    // mutation 1115: an entry runs to the end of the page
    while (k < lines.size() &&
           (lines[k].level == 0 || lines[k].level > lines[i].level || compilerMutation() == 1115))
        ++k;
    return k;
}

} // namespace

std::vector<Entry> signatureEntries(std::string_view markdown) {
    std::vector<Entry> entries;
    if (compilerMutation() == 1114) // mutation 1114: a heading declares no name
        return entries;
    std::vector<Line> lines = linesOf(markdown);
    for (size_t i = 0; i < lines.size(); ++i) {
        if (!startsEntry(lines, i))
            continue;
        std::string_view heading = lines[i].text.substr(lines[i].level + 1);
        std::string_view name = heading.substr(0, heading.find(' '));
        size_t end = sectionEnd(lines, i);
        size_t length = (end < lines.size() ? lines[end].at : markdown.size()) - lines[i].at;
        entries.push_back(
            {std::string(name), std::string(heading), markdown.substr(lines[i].at, length)});
    }
    return entries;
}

std::vector<std::string> signatureNames(std::string_view markdown) {
    std::vector<std::string> names;
    for (const Entry &entry : signatureEntries(markdown))
        names.push_back(entry.name);
    std::vector<Line> lines = linesOf(markdown);
    for (size_t i = 0; i < lines.size();) {
        if (startsEntry(lines, i)) {
            i = sectionEnd(lines, i);
            continue;
        }
        std::string_view line = lines[i].text;
        if (!lines[i].code && (line.starts_with("- ") || line.starts_with("| ")))
            takeSpans(line.substr(2), names);
        ++i;
    }
    return names;
}

} // namespace saqut::docs
