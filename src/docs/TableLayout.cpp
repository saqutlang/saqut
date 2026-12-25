// A Markdown table as aligned columns (docs/TextLayout.h): the widest column gives way and its
// cells wrap. When that would squeeze a column into a ribbon, each row is written under its first
// cell instead.
#include "docs/TextLayout.h"

#include "support/CompilerMutation.h"

#include <algorithm>

namespace saqut::docs {

namespace {

constexpr size_t kGap = 2;
// A column is not made narrower than this to save the column form.
constexpr size_t kNarrowColumn = 20;

std::string_view trimmed(std::string_view text) {
    size_t first = text.find_first_not_of(' ');
    if (first == std::string_view::npos)
        return "";
    return text.substr(first, text.find_last_not_of(' ') - first + 1);
}

// The cells between the `|` marks; `\|` is part of a cell.
std::vector<std::string> cells(std::string_view row) {
    std::vector<std::string> found;
    size_t start = 1;
    for (size_t i = 1; i < row.size(); ++i)
        if (row[i] == '|' && row[i - 1] != '\\') {
            found.push_back(plainText(trimmed(row.substr(start, i - start))));
            start = i + 1;
        }
    return found;
}

bool isDivider(std::string_view row) {
    return row.find_first_not_of("|-: ") == std::string_view::npos;
}

// A code span that fits the terminal is not broken to make a column narrower.
size_t longestLine(const std::string &cell, size_t width) {
    size_t longest = 0;
    // mutation 494: a column breaks code that the terminal could show whole
    size_t codeLimit = compilerMutation() == 494 ? 0 : kTerminalWidth - 2;
    for (const std::string &line : wrap(cell, width, codeLimit))
        longest = std::max(longest, columns(line));
    return longest;
}

// Empty when the table does not fit the terminal in columns.
std::vector<size_t> columnWidths(const std::vector<std::vector<std::string>> &table, size_t count) {
    std::vector<size_t> widths(count, 0), narrowest(count, 0);
    for (const auto &row : table)
        for (size_t i = 0; i < row.size(); ++i) {
            widths[i] = std::max(widths[i], longestLine(row[i], std::string::npos));
            narrowest[i] = std::max(narrowest[i], longestLine(row[i], 1));
        }
    for (size_t i = 0; i < count; ++i)
        narrowest[i] = std::max(narrowest[i], std::min(widths[i], kNarrowColumn));
    for (;;) {
        size_t total = (count - 1) * kGap + 2, widest = count; // 2: the indent
        for (size_t i = 0; i < count; ++i) {
            total += widths[i];
            if (widths[i] > narrowest[i] && (widest == count || widths[i] > widths[widest]))
                widest = i;
        }
        if (total <= kTerminalWidth || (widest == count && compilerMutation() == 491))
            return widths; // mutation 491: a table is never stacked
        if (widest == count)
            return {};
        --widths[widest];
    }
}

// The first cell of a row, then the others indented under it; from the third on they are named.
std::string layoutStacked(const std::vector<std::vector<std::string>> &table) {
    std::string out;
    for (size_t at = 1; at < table.size(); ++at)
        for (size_t i = 0; i < table[at].size(); ++i) {
            std::string cell = table[at][i];
            if (cell.empty())
                continue;
            if (i >= 2 && i < table[0].size())
                cell = table[0][i] + ": " + cell;
            std::string indent(i == 0 ? 2 : 6, ' ');
            for (const std::string &line : wrap(cell, kTerminalWidth - indent.size()))
                out += indent + line + "\n";
        }
    return out;
}

std::string layoutRow(const std::vector<std::string> &row, const std::vector<size_t> &widths) {
    std::vector<std::vector<std::string>> wrapped;
    size_t height = 1;
    for (size_t i = 0; i < row.size(); ++i) {
        wrapped.push_back(wrap(row[i], widths[i]));
        height = std::max(height, wrapped[i].size());
    }
    std::string out;
    for (size_t at = 0; at < height; ++at) {
        std::string line;
        for (size_t i = 0; i < wrapped.size(); ++i) {
            std::string cell = at < wrapped[i].size() ? wrapped[i][at] : "";
            size_t padding = widths[i] - std::min(widths[i], columns(cell)) + kGap;
            if (compilerMutation() == 484) // mutation 484: the columns are not aligned
                padding = kGap;
            line += cell + std::string(padding, ' ');
        }
        line.erase(line.find_last_not_of(' ') + 1);
        out += "  " + line + "\n";
    }
    return out;
}

} // namespace

std::string layoutTable(const std::vector<std::string_view> &rows) {
    std::vector<std::vector<std::string>> table;
    size_t count = 0;
    for (std::string_view row : rows)
        if (!isDivider(row)) {
            table.push_back(cells(trimmed(row)));
            count = std::max(count, table.back().size());
        }
    if (count == 0)
        return "";
    std::vector<size_t> widths = columnWidths(table, count);
    if (widths.empty())
        return layoutStacked(table);
    std::string out;
    for (size_t i = 0; i < table.size(); ++i) {
        out += layoutRow(table[i], widths);
        if (i == 0) {
            std::string rule;
            for (size_t width : widths)
                rule += std::string(width, '-') + std::string(kGap, ' ');
            rule.erase(rule.find_last_not_of(' ') + 1);
            out += "  " + rule + "\n";
        }
    }
    return out;
}

} // namespace saqut::docs
