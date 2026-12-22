// Converts between byte offsets into a UTF-8 text and LSP positions: 0-based lines and columns
// counted in UTF-16 code units. CRLF, LF and a lone CR end a line, as in frontend::SourceFile.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace saqut::language {

struct Position {
    uint32_t line = 0;
    uint32_t character = 0;
};

// Built once per text; `text` must outlive it.
class LineIndex {
  public:
    explicit LineIndex(std::string_view text);

    // A position past the text or past its line is clamped; one inside a surrogate pair gives the
    // start of that character.
    size_t offsetAt(Position position) const;
    // An offset inside a character or a line ending gives the position before it.
    Position positionAt(size_t offset) const;

  private:
    // Past the last byte of the line, before its ending.
    size_t lineEnd(size_t line) const;

    std::string_view text_;
    std::vector<size_t> starts_;
};

} // namespace saqut::language
