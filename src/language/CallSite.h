// The call the cursor is in the arguments of, read from the tokens before the cursor alone: it
// works while the text does not parse.
#pragma once

#include "frontend/SourceFile.h"

#include <cstddef>
#include <string>
#include <vector>

namespace saqut::language {

struct CallSite {
    enum class Kind {
        Name,   // `name(`
        Member, // `object.name(`
        New,    // `new name(`
        Super   // `super(`
    };
    Kind kind = Kind::Name;
    std::string name;
    size_t nameBegin = 0;
    size_t nameEnd = 0;
    size_t argument = 0; // the commas of this call before the cursor
};

// Innermost first. Parentheses that are no calls (`if (`, a declaration, a group) are skipped.
std::vector<CallSite> callsAround(const frontend::SourceFile &file, size_t offset);

} // namespace saqut::language
