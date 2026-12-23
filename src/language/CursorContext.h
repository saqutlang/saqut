// Where the cursor stands in the text, read from the tokens alone: inside a comment or a string, or
// inside an `import` statement. It works while the text does not parse.
#pragma once

#include "frontend/SourceFile.h"

#include <cstddef>
#include <optional>

namespace saqut::language {

enum class ImportPlace {
    None,    // not in an import statement
    Nothing, // in one, where no name can be listed
    Names,   // `import { <cursor> }`: an exported name of the module
    From,    // `import { a } <cursor>`
};

ImportPlace importPlace(const frontend::SourceFile &file, size_t offset);

// The word at `offset` follows `new`: only what `new` can create belongs there.
bool afterNew(const frontend::SourceFile &file, size_t offset);

// The word at `offset` is being declared (`let x`, `int x`, `class X`): no existing name belongs
// there.
bool namesSomethingNew(const frontend::SourceFile &file, size_t offset);

// True inside a comment or a string literal; the end of an unterminated one is inside it.
bool inCommentOrString(const frontend::SourceFile &file, size_t offset);

struct PathString {
    size_t begin = 0; // the first byte after the opening quote
    size_t end = 0;   // the closing quote; the cursor when the string is not terminated
    bool terminated = false;
};

// The path string of an `import ... from "..."` that contains `offset`.
std::optional<PathString> importPathAt(const frontend::SourceFile &file, size_t offset);

} // namespace saqut::language
