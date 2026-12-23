// The Markdown of a documentation page (and the Starlight boxes and tags it uses) as terminal text.
#pragma once

#include <string>
#include <string_view>

namespace saqut::docs {

// A heading underlined with `mark`; bold when `color`.
std::string heading(std::string_view title, char mark, bool color);

// Blocks of the Markdown, separated by one empty line; ends with a newline unless empty.
std::string renderMarkdown(std::string_view markdown, bool color);

} // namespace saqut::docs
