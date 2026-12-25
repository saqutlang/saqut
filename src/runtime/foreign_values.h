// The bits of a value on the C side of an `extern` call, shared by the arguments of a call
// (foreign_call.cpp) and the fields of a C `struct` (foreign_struct.cpp). DECISIONS.md K-164.
#pragma once

#include "runtime/foreign_types.h"

#include <cstdint>
#include <string>

namespace saqut::rt {

// Panics at the call site of the running `extern` call.
[[noreturn]] void foreignRaise(int32_t code);
// The message is set apart from the panic: a panic leaves the frames without running a destructor,
// so no `std::string` may be alive at it. `setForeignPanic(...)` ends its temporaries with its
// statement; then `foreignFail()`.
[[noreturn]] void foreignFail();
std::string foreignFunctionName();

// The bits of a value as C holds it, checked against the range of its C type.
uint64_t foreignIntegerBits(int64_t value, ForeignKind kind);
uint64_t foreignRealBits(double value, ForeignKind kind);
// The saQut value of what C holds in `bits`, extended to 64 bits.
int64_t foreignFromBits(uint64_t bits, ForeignKind kind);
double foreignRealFromBits(uint64_t bits, ForeignKind kind);

} // namespace saqut::rt
