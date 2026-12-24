// The one reading and writing of decimal text: a fixed-point i128 scaled by 10^18
// (DECISIONS.md K-138). Used by LightIR, HeavyIR, the runtime and the debugger. `dec` -> string
// is a hot path: no 128-bit division (`__udivti3`), no temporary strings.
#pragma once

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <string>
#include <string_view>

namespace saqut::decimal {

inline constexpr unsigned kScale = 18;
inline constexpr uint64_t kOne = 1'000'000'000'000'000'000ULL;

namespace detail {

using u128 = unsigned __int128;

inline constexpr uint64_t kPowers[20] = {1ULL,
                                         10ULL,
                                         100ULL,
                                         1'000ULL,
                                         10'000ULL,
                                         100'000ULL,
                                         1'000'000ULL,
                                         10'000'000ULL,
                                         100'000'000ULL,
                                         1'000'000'000ULL,
                                         10'000'000'000ULL,
                                         100'000'000'000ULL,
                                         1'000'000'000'000ULL,
                                         10'000'000'000'000ULL,
                                         100'000'000'000'000ULL,
                                         1'000'000'000'000'000ULL,
                                         10'000'000'000'000'000ULL,
                                         100'000'000'000'000'000ULL,
                                         1'000'000'000'000'000'000ULL,
                                         10'000'000'000'000'000'000ULL};

inline constexpr char kPairs[] = "00010203040506070809101112131415161718192021222324"
                                 "25262728293031323334353637383940414243444546474849"
                                 "50515253545556575859606162636465666768697071727374"
                                 "75767778798081828384858687888990919293949596979899";

// floor(x / 10^18) for x <= 2^127, by multiplication: x / 10^18 = (x >> 18) / 5^18, and
// M = ceil(2^152 / 5^18) is exact for a dividend below 2^110 (Granlund-Montgomery).
inline u128 divideByOne(u128 x) {
    constexpr uint64_t mHigh = 0x49c97747490eULL, mLow = 0xae839d7f99173122ULL;
    u128 y = x >> 18;
    uint64_t high = (uint64_t)(y >> 64), low = (uint64_t)y;
    u128 lowLow = (u128)low * mLow, lowHigh = (u128)low * mHigh;
    u128 highLow = (u128)high * mLow, highHigh = (u128)high * mHigh;
    u128 middle = (lowLow >> 64) + (uint64_t)lowHigh + (uint64_t)highLow;
    u128 top = highHigh + (lowHigh >> 64) + (highLow >> 64) + (middle >> 64); // bits 128..
    // x * M >> 152 = (the bits from 128 up) >> 24
    return top >> 24;
}

inline unsigned digitCount(uint64_t v) {
    unsigned bits = 64 - (unsigned)__builtin_clzll(v | 1);
    unsigned guess = bits * 1233 >> 12; // log10(2) ~ 1233 / 4096
    return guess + 1 - ((v | 1) < kPowers[guess]);
}

// the `count` low digits of v, ending at `end` (leading zeros included)
inline void writeDigits(char *end, uint64_t v, unsigned count) {
    for (; count >= 2; count -= 2) {
        end -= 2;
        std::memcpy(end, kPairs + 2 * (v % 100), 2);
        v /= 100;
    }
    if (count)
        end[-1] = (char)('0' + v % 10);
}

} // namespace detail

// A value taken apart for writing: `-` top low . fraction
struct Text {
    uint64_t top, low, fraction; // whole part = top * 10^18 + low
    unsigned topDigits, lowDigits, fractionDigits;
    bool negative;

    explicit Text(__int128 raw) {
        using detail::u128;
        negative = raw < 0;
        u128 magnitude = negative ? (u128)0 - (u128)raw : (u128)raw;
        u128 whole = detail::divideByOne(magnitude);
        fraction = (uint64_t)magnitude - (uint64_t)whole * kOne;
        // the whole part can pass 2^64 (it goes up to 1.7e20)
        if (whole < kOne) {
            top = 0;
            low = (uint64_t)whole;
            topDigits = 0;
            lowDigits = detail::digitCount(low);
        } else {
            top = (uint64_t)detail::divideByOne(whole);
            low = (uint64_t)whole - top * kOne;
            topDigits = detail::digitCount(top);
            lowDigits = kScale;
        }
        fractionDigits = 0;
        if (fraction) { // drop the trailing zeros: at most 17
            fractionDigits = kScale;
            auto drop = [&](uint64_t power, unsigned zeros) {
                if (fraction % power == 0) {
                    fraction /= power;
                    fractionDigits -= zeros;
                }
            };
            drop(10'000'000'000'000'000ULL, 16);
            drop(100'000'000ULL, 8);
            drop(10'000ULL, 4);
            drop(100ULL, 2);
            drop(10ULL, 1);
        }
    }

    size_t length() const {
        return negative + topDigits + lowDigits + (fractionDigits ? 1 + fractionDigits : 0);
    }

    // exactly length() bytes
    void write(char *out) const {
        if (negative)
            *out++ = '-';
        if (topDigits)
            detail::writeDigits(out += topDigits, top, topDigits);
        detail::writeDigits(out += lowDigits, low, lowDigits);
        if (fractionDigits) {
            *out++ = '.';
            detail::writeDigits(out + fractionDigits, fraction, fractionDigits);
        }
    }
};

// The shortest exact text: no trailing zeros, no point for a whole number.
inline std::string format(__int128 raw) {
    Text text(raw);
    std::string result(text.length(), '\0');
    text.write(result.data());
    return result;
}

enum class Parse { Ok, Syntax, Precision, Range };

// `-? digits [. digits]` with at least one digit; nothing else. `separators` (constants in IR
// text) also allows `_` and a leading `+`. More than 18 fraction digits or a value outside i128 is
// an error, never rounded or wrapped. `out` is written only on Ok. The digits are gathered in 64
// bits: no 128-bit division.
inline Parse parse(std::string_view input, __int128 &out, bool separators) {
    using detail::u128;
    const char *p = input.data(), *end = p + input.size();
    bool negative = false;
    if (p < end && (*p == '-' || (separators && *p == '+')))
        negative = *p++ == '-';
    uint64_t head = 0, tail = 0, fraction = 0; // whole part: up to 19 digits, then 2 more
    unsigned headDigits = 0, tailDigits = 0, fractionDigits = 0;
    bool any = false, point = false, tooLarge = false, tooPrecise = false;
    for (; p < end; ++p) {
        unsigned digit = (unsigned)(*p - '0');
        if (digit > 9) {
            if (separators && *p == '_')
                continue;
            if (*p != '.' || point)
                return Parse::Syntax;
            point = true;
            continue;
        }
        any = true;
        if (point) {
            if (fractionDigits < kScale) {
                fraction = fraction * 10 + digit;
                ++fractionDigits;
            } else {
                tooPrecise = true;
            }
        } else if (headDigits < 19) {
            head = head * 10 + digit;
            headDigits += head != 0; // leading zeros do not count
        } else if (tailDigits < 2) {
            tail = tail * 10 + digit;
            ++tailDigits;
        } else {
            tooLarge = true;
        }
    }
    if (!any)
        return Parse::Syntax;
    if (tooPrecise)
        return Parse::Precision;
    u128 whole = (u128)head * detail::kPowers[tailDigits] + tail;
    fraction *= detail::kPowers[kScale - fractionDigits];
    const u128 limit = ((u128)1 << 127) - (negative ? 0 : 1);
    constexpr u128 wholeLimit = (((u128)1 << 127) - 1) / kOne; // a compile-time division
    if (tooLarge || whole > wholeLimit)
        return Parse::Range;
    u128 value = whole * kOne + fraction;
    if (value > limit)
        return Parse::Range;
    out = (__int128)(negative ? (u128)0 - value : value);
    return Parse::Ok;
}

// A number literal with an exponent (`1e3`, `-2.5E-4`), read exactly: the point is moved in the
// text, never through `double`. The fraction digits of the moved form count, as if it had been
// written that way. `input` is a literal the lexer accepted, with an optional `-`. `lenient` (a
// mutation of the compiler) cuts the digits past the 18th.
inline Parse parseExponent(std::string_view input, __int128 &out, bool lenient = false) {
    size_t at = input.find_first_of("eE");
    std::string_view number = input.substr(0, at), power = input.substr(at + 1);
    bool negative = !number.empty() && number.front() == '-';
    number.remove_prefix(negative);
    if (!power.empty() && power.front() == '+')
        power.remove_prefix(1);
    long long exponent = 0;
    auto read = std::from_chars(power.data(), power.data() + power.size(), exponent);
    constexpr long long kFar = 1'000'000; // past every limit, and no overflow below
    if (read.ec == std::errc::result_out_of_range || exponent > kFar || exponent < -kFar)
        exponent = !power.empty() && power.front() == '-' ? -kFar : kFar;
    std::string digits;
    long long point = -1;
    for (char c : number) {
        if (c == '.')
            point = static_cast<long long>(digits.size());
        else if (c != '_')
            digits += c;
    }
    long long count = static_cast<long long>(digits.size());
    long long whole = (point < 0 ? count : point) + exponent; // digits before the new point
    if (count - whole > static_cast<long long>(kScale) && !lenient)
        return Parse::Precision;
    size_t first = digits.find_first_not_of('0');
    if (first == std::string::npos) {
        out = 0;
        return Parse::Ok;
    }
    if (whole - static_cast<long long>(first) > 21)
        return Parse::Range; // at least 1e21
    std::string plain = negative ? "-" : "";
    for (long long i = 0; i < whole; ++i)
        plain += i < count ? digits[static_cast<size_t>(i)] : '0';
    plain += whole <= 0 ? "0." : ".";
    for (long long i = whole; i < count && i < whole + static_cast<long long>(kScale); ++i)
        plain += i < 0 ? '0' : digits[static_cast<size_t>(i)];
    if (plain.back() == '.')
        plain.pop_back();
    return parse(plain, out, false);
}

// `double` -> `dec`: the number that `double as string` writes (std::to_chars without a precision:
// the shortest text that reads back), cut toward zero after 18 fraction digits. So 0.1 is 0.1 and
// not the binary value next to it. False for NaN, infinity and values that do not fit.
inline bool fromDouble(double value, __int128 &out, bool binary = false) {
    char shortest[512]; // `binary` (a mutation of the runtime): the exact binary value
    char *end = binary ? std::to_chars(shortest, std::end(shortest), value,
                                       std::chars_format::fixed, (int)kScale + 8)
                             .ptr
                       : std::to_chars(shortest, std::end(shortest), value).ptr;
    const char *p = shortest;
    bool negative = *p == '-';
    p += negative;
    char digits[512]; // the digits without the point
    int count = 0, point = -1;
    for (; p < end && *p != 'e'; ++p) {
        if (*p == '.')
            point = count;
        else if (*p >= '0' && *p <= '9')
            digits[count++] = *p;
        else
            return false; // inf, nan
    }
    int exponent = 0;
    if (p < end) { // e+NN / e-NN
        p += p[1] == '+' ? 2 : 1;
        std::from_chars(p, end, exponent);
    }
    point = (point < 0 ? count : point) + exponent; // digits before the point
    if (point > 21)
        return false; // at least 1e21
    char text[80];
    int length = 0;
    if (negative)
        text[length++] = '-';
    for (int i = 0; i < point; ++i)
        text[length++] = i < count ? digits[i] : '0';
    if (point <= 0)
        text[length++] = '0';
    text[length++] = '.';
    for (int i = point; i < point + (int)kScale && i < count; ++i)
        text[length++] = i < 0 ? '0' : digits[i];
    return parse(std::string_view(text, (size_t)length), out, false) == Parse::Ok;
}

} // namespace saqut::decimal
