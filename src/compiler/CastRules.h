// The `as` conversion table (#332 step 3): source type x target type x mode -> what happens. This
// is the only place that decides it; the checker reports the rule's error and the emitter lowers
// the rule's action. Changing one cell of the table is a one-line change here plus its test.
// No implicit conversions anywhere (HANDOFF #13: a plain narrowing that does not fit panics).
#pragma once

#include "compiler/ProgramInfo.h"

#include <string>
#include <string_view>

namespace saqut::compiler {

enum class CastAction {
    Invalid,  // compile error (message/hint below)
    Identity, // same type: no instruction
    Checked,  // HIR `conv`: panics when the value does not fit (int->int, int->double never does)
    Wrap,     // integer -> integer: keep the low bits (modular)
    Clamp,    // integer -> integer: saturate to the target range
    Truncate, // double -> integer: toward zero
    Round,    // double -> integer: nearest, halves away from zero (C `round`)
    Floor,    // double -> integer: toward -infinity
    Ceil,     // double -> integer: toward +infinity
};

struct CastRule {
    CastAction action = CastAction::Invalid;
    // the error is about the mode (InvalidCastMode), not the types (InvalidCast)
    bool badMode = false;
    std::string message;
    std::string hint;
};

// `mode` is the text inside `as<...>`, empty for a plain `as`. Neither type is Ty::Error.
CastRule castRule(Ty source, Ty target, std::string_view mode);

// The range of an integer type, wide enough for ulong.
__int128 integerMinimum(Ty type);
__int128 integerMaximum(Ty type);

} // namespace saqut::compiler
