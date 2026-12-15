// Strict UTF-8 validation: overlong encodings, surrogates and values above U+10FFFF are invalid.
// Shared by SourceFile loading and the Lexer (issue #311 step 1).
#pragma once

#include <cstddef>
#include <string_view>

namespace saqut::frontend {

// Byte length (1..4) of the valid UTF-8 character at `position`; 0 if it is invalid.
size_t utf8SequenceLength(std::string_view text, size_t position);

} // namespace saqut::frontend
