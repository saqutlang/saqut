// The `as` conversion table (#332 step 3): source type x target type x mode -> what happens. This
// is the only place that decides it; the checker reports the rule's error and the emitter lowers
// the rule's action. Changing one cell of the table is a one-line change here plus its test.
// No implicit conversions anywhere. A plain `as` never panics (DECISIONS.md L-3, round 8).
#pragma once

#include "compiler/ProgramInfo.h"

#include <string>
#include <string_view>

namespace saqut::compiler {

enum class CastAction {
    Invalid,  // compile error (message/hint below)
    Identity, // same type: no instruction
    Checked,  // HIR `conv` of a value that always fits (widening, integer -> double)
    Wrap,     // integer -> integer: keep the low bits (modular)
    Clamp,    // integer -> integer: saturate to the target range
    Truncate, // double -> integer: toward zero (every rounding action saturates, NaN -> 0)
    Round,    // double -> integer: nearest, halves away from zero (C `round`)
    Floor,    // double -> integer: toward -infinity
    Ceil,     // double -> integer: toward +infinity
    // string conversions (DECISIONS.md L-3.10-3.13); the radix comes from the mode text
    StringToBytes,      // string -> byte[]: a copy of the UTF-8 bytes
    StringToCodePoints, // string -> uint[]: a copy of the code points
    BytesToString,      // byte[] -> string: no validation, no repair, no panic (L-3.11)
    ParseInteger,       // string -> integer: the valid leading part, 0 when there is none (L-3.5)
    BoolToString,       // bool -> string: "true" / "false", what `toString()` gives
    FormatInteger,      // integer -> string: decimal, or the bit pattern for hexadecimal/binary
    StringToDouble,     // string -> double: the one runtime call (L-3.13)
    DoubleToString,     // double -> string: shortest text that reads back the same (L-3.13)
    StringToDecimal,    // string -> decimal: panics on a bad text (K-79, K-138)
    DecimalToString,    // decimal -> string: the shortest exact text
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
