// Plain text of one stretch of Markdown, and its layout in the columns of a terminal.
#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace saqut::docs {

inline constexpr size_t kTerminalWidth = 80;

// Links keep their text, `<br />` becomes a line end, emphasis marks and escapes are removed.
// Code spans stay as written, with their backticks.
std::string plainText(std::string_view markdown);

// The columns a UTF-8 text takes: one per code point.
size_t columns(std::string_view text);

// Lines of at most `width` columns, broken at spaces outside code spans. A code span that does not
// fit a line of `codeLimit` columns (0: `width`) is also broken after `, `, `; ` or `{ ` inside it;
// one that fits is never broken. A longer word without such a place stays whole.
std::vector<std::string> wrap(std::string_view text, size_t width, size_t codeLimit = 0);

// The rows of a Markdown table (`| a | b |` lines) as aligned columns that fit the terminal.
std::string layoutTable(const std::vector<std::string_view> &rows);

} // namespace saqut::docs
