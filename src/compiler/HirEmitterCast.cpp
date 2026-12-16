// HIR generation: `as` conversions (#332 step 3). CastRules.cpp decides what a conversion does;
// this file lowers each action with existing HIR instructions only (no backend change). The one
// checked instruction is `conv` (docs/heavyir-lowering.md: it panics when the value does not fit);
// every `conv` below except the plain `as` is applied to a value proven to fit, so it never panics.
#include "compiler/CastRules.h"
#include "compiler/CompilerMutation.h"
#include "compiler/HirEmitter.h"

#include <cstdint>

namespace saqut::compiler {

HirEmitter::Val HirEmitter::emitCast(const frontend::SyntaxNode &node) {
    Val value = emitExpression(*node.children[0]);
    Ty from = typeOf(*node.children[0]), to = typeOf(node);
    CastRule rule = castRule(from, to, node.text);
    locate(node);
    switch (rule.action) {
    case CastAction::Identity:
        return value;
    case CastAction::Wrap:
        return {wrapInteger(from, to, value.value), Own::Plain, to};
    case CastAction::Clamp:
        return {clampInteger(from, to, value.value), Own::Plain, to};
    case CastAction::Truncate:
    case CastAction::Round:
    case CastAction::Floor:
    case CastAction::Ceil:
        return {roundDouble(rule.action, to, value.value), Own::Plain, to};
    default: // Checked (the checker let no Invalid through)
        return {builder_.conv(hirType(from), value.value, hirType(to)), Own::Plain, to};
    }
}

// The 64 bits of an integer as a ulong, without a check: a signed value is sign-extended to long,
// then its low 63 bits and its sign bit are moved separately (a long -> ulong `conv` would panic
// on a negative value).
hir::Value *HirEmitter::bitPattern(Ty from, hir::Value *value) {
    hir::Type *ulongT = hirType(Ty::Ulong), *longT = hirType(Ty::Long);
    if (!isSignedIntegerTy(from))
        return from == Ty::Ulong ? value : builder_.conv(hirType(from), value, ulongT);
    hir::Value *wide = from == Ty::Long ? value : builder_.conv(hirType(from), value, longT);
    hir::Value *low = builder_.bitAnd(longT, wide, builder_.constSigned(longT, INT64_MAX));
    hir::Value *negative =
        builder_.compare(hir::Op::Lt, longT, wide, builder_.constSigned(longT, 0));
    hir::Value *sign = builder_.select(ulongT, negative, builder_.constInt(ulongT, 1ULL << 63),
                                       builder_.constInt(ulongT, 0));
    return builder_.bitOr(ulongT, builder_.conv(longT, low, ulongT), sign);
}

// `as<wrap>`: the low bits of the value, read in the target's signedness (two's complement).
hir::Value *HirEmitter::wrapInteger(Ty from, Ty to, hir::Value *value) {
    hir::Type *ulongT = hirType(Ty::Ulong), *longT = hirType(Ty::Long);
    unsigned bits = bitsOf(to);
    hir::Value *pattern = bitPattern(from, value);
    if (bits < 64)
        pattern = builder_.bitAnd(ulongT, pattern, builder_.constInt(ulongT, (1ULL << bits) - 1));
    if (!isSignedIntegerTy(to) || compilerMutation() == 35) // mutation 35: no sign extension
        return to == Ty::Ulong ? pattern : builder_.conv(ulongT, pattern, hirType(to));
    if (bits == 64) { // ulong -> long: the same 64 bits
        hir::Value *low = builder_.bitAnd(ulongT, pattern, builder_.constInt(ulongT, INT64_MAX));
        hir::Value *negative =
            builder_.compare(hir::Op::Ge, ulongT, pattern, builder_.constInt(ulongT, 1ULL << 63));
        hir::Value *sign = builder_.select(longT, negative, builder_.constSigned(longT, INT64_MIN),
                                           builder_.constSigned(longT, 0));
        return builder_.bitOr(longT, builder_.conv(ulongT, low, longT), sign);
    }
    // sign extension of a `bits`-wide pattern: (pattern ^ m) - m with m = the target's sign bit
    uint64_t signBit = 1ULL << (bits - 1);
    hir::Value *flipped = builder_.bitXor(ulongT, pattern, builder_.constInt(ulongT, signBit));
    hir::Value *shifted = builder_.conv(ulongT, flipped, longT);
    hir::Value *extended = builder_.binary(
        hir::Op::Sub, longT, shifted, builder_.constSigned(longT, static_cast<int64_t>(signBit)));
    return builder_.conv(longT, extended, hirType(to));
}

// `as<clamp>`: values below/above the target range become its minimum/maximum. A bound is only
// compared when the source type can go past it; the bound is then representable in the source.
hir::Value *HirEmitter::clampInteger(Ty from, Ty to, hir::Value *value) {
    hir::Type *fromT = hirType(from);
    auto constant = [&](__int128 number) -> hir::Value * {
        if (isSignedIntegerTy(from))
            return builder_.constSigned(fromT, static_cast<int64_t>(number));
        return builder_.constInt(fromT, static_cast<uint64_t>(number));
    };
    hir::Value *result = value;
    if (integerMinimum(to) > integerMinimum(from)) {
        hir::Value *minimum = constant(integerMinimum(to));
        hir::Value *below = builder_.compare(hir::Op::Lt, fromT, value, minimum);
        result = builder_.select(fromT, below, minimum, result);
    }
    if (integerMaximum(to) < integerMaximum(from)) {
        hir::Value *maximum = constant(integerMaximum(to));
        hir::Value *above = builder_.compare(hir::Op::Gt, fromT, value, maximum);
        result = builder_.select(fromT, above, maximum, result);
    }
    return builder_.conv(fromT, result, hirType(to));
}

// double -> integer with a rounding mode. `r = x % 1.0` (frem: exact, sign of x) and `t = x - r`
// (exact: the integral part, -0.0 for -0.5). The mode adds -1, 0 or +1 to t; then the checked
// `conv` panics on NaN, infinity (frem gives NaN) and values outside the target range. For
// |x| >= 2^52, r is 0, so the +-1 never meets an inexact double.
hir::Value *HirEmitter::roundDouble(CastAction mode, Ty to, hir::Value *value) {
    hir::Type *doubleT = hirType(Ty::Double);
    hir::Value *fraction =
        builder_.binary(hir::Op::Rem, doubleT, value, builder_.constFloat(doubleT, 1.0));
    hir::Value *whole = builder_.binary(hir::Op::Sub, doubleT, value, fraction);
    auto step = [&](hir::Op op, double bound, double amount, hir::Value *otherwise) {
        hir::Value *condition =
            builder_.compare(op, doubleT, fraction, builder_.constFloat(doubleT, bound));
        return builder_.select(doubleT, condition, builder_.constFloat(doubleT, amount), otherwise);
    };
    hir::Value *zero = builder_.constFloat(doubleT, 0.0);
    hir::Value *adjust = nullptr;
    if (mode == CastAction::Floor)
        adjust = step(hir::Op::Lt, 0.0, -1.0, zero);
    else if (mode == CastAction::Ceil)
        adjust = step(hir::Op::Gt, 0.0, 1.0, zero);
    else if (mode == CastAction::Round &&
             compilerMutation() != 33) // mutation 33: halves toward zero
        adjust = step(hir::Op::Ge, 0.5, 1.0, step(hir::Op::Le, -0.5, -1.0, zero));
    else if (mode == CastAction::Round)
        adjust = step(hir::Op::Gt, 0.5, 1.0, step(hir::Op::Lt, -0.5, -1.0, zero));
    hir::Value *rounded =
        adjust == nullptr ? whole : builder_.binary(hir::Op::Add, doubleT, whole, adjust);
    return builder_.conv(doubleT, rounded, hirType(to));
}

} // namespace saqut::compiler
