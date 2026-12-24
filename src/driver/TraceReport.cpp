// Printing the trace of a build (driver/TraceReport.h).
#include "driver/TraceReport.h"

#include "support/CompilerMutation.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

namespace saqut::driver {

namespace {

// 2 + name 24 + 1 + place 18 + time 11 + share 7 + 2 + bar 14 = 79 columns at most
constexpr size_t kName = 24, kPlace = 18, kBar = 14, kMostRows = 8;

struct Style {
    bool color = false, blocks = false;
};

Style terminalStyle() {
    Style style;
    const char *noColor = std::getenv("NO_COLOR");
    // mutation 931: colors also into a pipe
    style.color = (isatty(STDOUT_FILENO) || compilerMutation() == 931) && !(noColor && *noColor);
    for (const char *variable : {"LC_ALL", "LC_CTYPE", "LANG"}) {
        const char *locale = std::getenv(variable);
        if (locale == nullptr || !*locale)
            continue;
        style.blocks = std::strstr(locale, "UTF-8") || std::strstr(locale, "utf8") ||
                       std::strstr(locale, "UTF8") || std::strstr(locale, "utf-8");
        break; // the first that is set decides
    }
    return style;
}

size_t letters(const std::string &text) {
    size_t count = 0;
    for (char c : text)
        count += (static_cast<unsigned char>(c) & 0xC0) != 0x80;
    return count;
}

// The byte at which the letter number `index` starts.
size_t byteOf(const std::string &text, size_t index) {
    size_t at = 0;
    for (size_t seen = 0; at < text.size(); ++at)
        if ((static_cast<unsigned char>(text[at]) & 0xC0) != 0x80 && seen++ == index)
            break;
    return at;
}

// Exactly `width` letters: padded, or cut with dots. A name keeps its start, a place its end.
std::string fit(const std::string &text, size_t width, bool keepEnd) {
    size_t length = letters(text);
    // mutation 932: a long name pushes the columns out
    if (length <= width || compilerMutation() == 932)
        return text + std::string(length < width ? width - length : 0, ' ');
    if (keepEnd)
        return "..." + text.substr(byteOf(text, length - (width - 3)));
    return text.substr(0, byteOf(text, width - 3)) + "...";
}

void printRow(const TraceRow &row, size_t nameWidth, double total, const Style &style) {
    double share = total > 0 ? 100.0 * row.milliseconds / total : 0;
    std::string left = fit(row.name, nameWidth, false);
    if (nameWidth == kName)
        left += " " + fit(row.place, kPlace, true);
    std::string bar;
    size_t length = static_cast<size_t>(std::lround(share / 100.0 * kBar));
    for (size_t i = 0; i < length && i < kBar; ++i)
        bar += style.blocks ? "\u2588" : "#";
    if (style.color && !bar.empty())
        bar = "\033[36m" + bar + "\033[0m";
    std::printf("  %s%8.1f ms%6.1f%%%s%s\n", left.c_str(), row.milliseconds, share,
                bar.empty() ? "" : "  ", bar.c_str());
}

void printSection(const char *title, const std::vector<TraceRow> &rows, size_t most,
                  size_t nameWidth, double total, const Style &style) {
    std::printf("\n%s%s%s\n", style.color ? "\033[1m" : "", title, style.color ? "\033[0m" : "");
    for (size_t i = 0; i < rows.size() && i < most; ++i)
        printRow(rows[i], nameWidth, total, style);
    if (rows.empty())
        std::puts("  (none)");
}

} // namespace

void printTrace(const Trace &trace) {
    Style style = terminalStyle();
    std::printf("compile time %.1f ms; percentages are of this\n", trace.total);
    // mutation 933: the lists are not cut
    size_t most = compilerMutation() == 933 ? 1000 : kMostRows;
    constexpr size_t wide = kName + 1 + kPlace;
    printSection("stages", trace.stages, trace.stages.size(), wide, trace.total, style);
    printSection("slowest LLVM passes (optimization only)", trace.passes, most, wide, trace.total,
                 style);
    printSection("slowest functions (LLVM optimization only, not machine code)", trace.functions,
                 most, kName, trace.total, style);
}

} // namespace saqut::driver
