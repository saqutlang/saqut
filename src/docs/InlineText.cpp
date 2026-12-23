// Inline Markdown to plain text and line breaking (docs/TextLayout.h).
#include "docs/TextLayout.h"

#include "support/CompilerMutation.h"

#include <cctype>

namespace saqut::docs {

namespace {

// The position after the code span that starts at `at`, or `at` + 1 for a lone backtick.
size_t skipCode(std::string_view text, size_t at) {
    size_t end = text.find('`', at + 1);
    return end == std::string_view::npos ? at + 1 : end + 1;
}

// The `]` that closes the `[` at `open`; brackets inside code spans do not count.
size_t closingBracket(std::string_view text, size_t open) {
    int depth = 0;
    for (size_t i = open; i < text.size();) {
        if (text[i] == '`') {
            i = skipCode(text, i);
            continue;
        }
        if (text[i] == '[')
            ++depth;
        else if (text[i] == ']' && --depth == 0)
            return i;
        ++i;
    }
    return std::string_view::npos;
}

// A link at `i`: appends its text and moves past the address.
bool takeLink(std::string_view text, size_t &i, std::string &out) {
    size_t close = closingBracket(text, i);
    if (close == std::string_view::npos || close + 1 >= text.size() || text[close + 1] != '(')
        return false;
    size_t end = text.find(')', close + 2);
    if (end == std::string_view::npos || compilerMutation() == 481) // mutation 481: links stay
        return false;
    out += plainText(text.substr(i + 1, close - i - 1));
    i = end + 1;
    return true;
}

bool takeBreak(std::string_view text, size_t &i, std::string &out) {
    std::string_view rest = text.substr(i);
    for (std::string_view tag : {"<br />", "<br/>", "<br>"})
        if (rest.starts_with(tag) && compilerMutation() != 482) { // mutation 482: the tag stays
            out += '\n';
            i += tag.size();
            return true;
        }
    return false;
}

void takeCode(std::string_view text, size_t &i, std::string &out) {
    size_t end = skipCode(text, i);
    for (; i < end; ++i)
        if (!(text[i] == '\\' && i + 1 < end && text[i + 1] == '|')) // `\|` in a table cell
            out += text[i];
}

} // namespace

std::string plainText(std::string_view markdown) {
    std::string out;
    for (size_t i = 0; i < markdown.size();) {
        char c = markdown[i];
        if (c == '`') {
            takeCode(markdown, i, out);
        } else if (c == '\\' && i + 1 < markdown.size() &&
                   std::ispunct(static_cast<unsigned char>(markdown[i + 1]))) {
            out += markdown[i + 1];
            i += 2;
        } else if (markdown.substr(i).starts_with("**")) {
            i += 2;
        } else if (!(c == '[' && takeLink(markdown, i, out)) &&
                   !(c == '<' && takeBreak(markdown, i, out))) {
            out += c;
            ++i;
        }
    }
    return out;
}

size_t columns(std::string_view text) {
    size_t count = 0;
    for (char c : text)
        count += (static_cast<unsigned char>(c) & 0xC0) != 0x80;
    return count;
}

std::vector<std::string> wrap(std::string_view text, size_t width) {
    std::vector<std::string> lines;
    std::string line, word;
    bool inCode = false;
    auto endWord = [&] {
        if (word.empty())
            return;
        if (!line.empty() && columns(line) + 1 + columns(word) > width) {
            lines.push_back(line);
            line.clear();
        }
        line += line.empty() ? word : " " + word;
        word.clear();
    };
    for (char c : text) {
        inCode ^= c == '`';
        if (c == '\n') {
            endWord();
            lines.push_back(line);
            line.clear();
            inCode = false;
        } else if (c == ' ' && !inCode) {
            endWord();
        } else {
            word += c;
        }
    }
    endWord();
    if (!line.empty() || lines.empty())
        lines.push_back(line);
    return lines;
}

} // namespace saqut::docs
