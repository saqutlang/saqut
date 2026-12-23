// The foreign functions of std/math.sqt: the C library's, with the rules of IEEE 754 for NaN,
// infinity and signed zero.
#include "ForeignPrototypes.h"
#include "runtime/heap.h"
#include "support/CompilerMutation.h"

#include <cmath>

namespace saqut::rt {

extern "C" {

double rt_math_pow(double base, double exponent) {
    stackHeadroom();
    return std::pow(base, exponent);
}

double rt_math_floor(double value) {
    stackHeadroom();
    return std::floor(value);
}

double rt_math_ceil(double value) {
    stackHeadroom();
    return std::ceil(value);
}

// Halves away from zero, as `as<round>` rounds.
double rt_math_round(double value) {
    stackHeadroom();
    if (compilerMutation() == 383) // mutation 383: halves go up
        return std::floor(value + 0.5);
    return std::round(value);
}

} // extern "C"

} // namespace saqut::rt
