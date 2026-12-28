// The foreign functions of std/math.sqt: the C library's, with the rules of IEEE 754 for NaN,
// infinity and signed zero.
#include "ForeignPrototypes.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/heap.h"
#include "runtime/rt.h"
#include "support/CompilerMutation.h"

#include <cmath>
#include <cstring>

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
    if (compilerMutation() == 1438) // mutation 1438: `ceil` rounds down
        return std::floor(value);
    return std::ceil(value);
}

// Halves away from zero, as `as<round>` rounds.
double rt_math_round(double value) {
    stackHeadroom();
    if (compilerMutation() == 383) // mutation 383: halves go up
        return std::floor(value + 0.5);
    if (compilerMutation() == 1439) // mutation 1439: `round` cuts the fraction
        return std::trunc(value);
    return std::round(value);
}

double rt_math_sin(double value) {
    stackHeadroom();
    return std::sin(value);
}

double rt_math_cos(double value) {
    stackHeadroom();
    return std::cos(value);
}

double rt_math_tan(double value) {
    stackHeadroom();
    return std::tan(value);
}

double rt_math_asin(double value) {
    stackHeadroom();
    return std::asin(value);
}

double rt_math_acos(double value) {
    stackHeadroom();
    return std::acos(value);
}

double rt_math_atan(double value) {
    stackHeadroom();
    return std::atan(value);
}

double rt_math_sinh(double value) {
    stackHeadroom();
    return std::sinh(value);
}

double rt_math_cosh(double value) {
    stackHeadroom();
    return std::cosh(value);
}

double rt_math_tanh(double value) {
    stackHeadroom();
    return std::tanh(value);
}

double rt_math_exp(double value) {
    stackHeadroom();
    return std::exp(value);
}

double rt_math_log(double value) {
    stackHeadroom();
    return std::log(value);
}

double rt_math_log2(double value) {
    stackHeadroom();
    return std::log2(value);
}

double rt_math_log10(double value) {
    stackHeadroom();
    return std::log10(value);
}

double rt_math_log1p(double value) {
    stackHeadroom();
    return std::log1p(value);
}

double rt_math_expm1(double value) {
    stackHeadroom();
    return std::expm1(value);
}

double rt_math_cbrt(double value) {
    stackHeadroom();
    return std::cbrt(value);
}

double rt_math_trunc(double value) {
    stackHeadroom();
    return std::trunc(value);
}

double rt_math_atan2(double y, double x) {
    stackHeadroom();
    if (compilerMutation() == 960) // mutation 960: the arguments are swapped
        return std::atan2(x, y);
    return std::atan2(y, x);
}

double rt_math_hypot(double a, double b) {
    stackHeadroom();
    return std::hypot(a, b);
}

double rt_math_fmod(double a, double b) {
    stackHeadroom();
    return std::fmod(a, b);
}

// The fraction with the sign of the value; 0 for an infinity (`value - trunc(value)` would be NaN).
double rt_math_fract(double value) {
    stackHeadroom();
    double whole = 0;
    return std::modf(value, &whole);
}

uint64_t rt_math_bits_of(double value) {
    stackHeadroom();
    return static_cast<uint64_t>(rt_bits_of_f64(value));
}

double rt_math_from_bits(uint64_t bits) {
    stackHeadroom();
    return rt_f64_of_bits(static_cast<int64_t>(bits));
}

// IEEE 754 single precision (std/buffer.sqt): the nearest float, and back without loss.
uint32_t rt_float_bits(double value) {
    stackHeadroom();
    float narrow = static_cast<float>(value);
    uint32_t bits = 0;
    std::memcpy(&bits, &narrow, sizeof bits);
    return bits;
}

double rt_float_from_bits(uint32_t bits) {
    stackHeadroom();
    if (saqut::compilerMutation() == 1457) // mutation 1457: the bits read as a number
        return bits;
    float narrow = 0;
    std::memcpy(&narrow, &bits, sizeof narrow);
    return narrow;
}

// The two limits of the range panic that follows (std/math.sqt, std/random.sqt).
void rt_math_range_note(void *low, void *high) {
    stackHeadroom();
    setRangePanic(stringBytes(low), stringBytes(high));
}

} // extern "C"

} // namespace saqut::rt
