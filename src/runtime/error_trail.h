// The path an Error took (DECISIONS.md K-169): a persistent list, newest place first, that
// compiled code builds and these functions extend and write. A `?` gets a new Error with one
// more place, so an Error held elsewhere keeps its own path.
#pragma once

#include "runtime/rt.h"

#include <cstdint>

namespace saqut::rt {

// The places recorded in one path: the one that built the Error and the first `?`s after it.
inline constexpr int32_t kErrorTrailLimit = 32;

// The layout of the compiler's `ErrorTrail` (check/TypeDeclarer.cpp).
struct ErrorTrail {
    ObjHeader header;
    void *site;         // string: "function (file:line:column)"
    ErrorTrail *before; // null at the place that built the Error
    int32_t count;      // places recorded here and before
    int32_t skipped;    // not 0: only says how many places did not fit, its `site` is unused
};

// The layout of the built-in `Error`.
struct ErrorObject {
    ObjHeader header;
    void *message;
    int32_t type;
    void *code;
    ErrorObject *cause;
    ErrorTrail *stack;
};

} // namespace saqut::rt
