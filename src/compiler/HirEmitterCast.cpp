// HIR generation: `as` conversions (#332 step 3, DECISIONS.md L-3, K-58). CastRules.cpp decides
// what a conversion does; this file lowers each action with existing HIR instructions only (no
// backend change). `conv` panics when the value does not fit (docs/heavyir-lowering.md), so every
// `conv` below is applied to a value proven to fit: an `as` never panics.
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
    case CastAction::StringToBytes:
    case CastAction::StringToCodePoints:
    case CastAction::BytesToString:
    case CastAction::ParseInteger:
    case CastAction::FormatInteger:
    case CastAction::StringToDouble:
    case CastAction::DoubleToString:
        return emitStringConversion(node, rule.action, value, from, to);
    case CastAction::Identity: // also enum -> int: the same i32
        return {value.value, value.own, to};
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

// `as<wrap>`: the low bits of the value, read in the target's signedness (two's complement), as
// one unchecked `conv_wrap`.
hir::Value *HirEmitter::wrapInteger(Ty from, Ty to, hir::Value *value) {
    if (from == to)
        return value;
    // mutation 35: a signed source is first reread as the unsigned type of its width, so widening
    // zero-extends instead of sign-extends
    if (compilerMutation() == 35 && isSignedIntegerTy(from) && bitsOf(to) > bitsOf(from)) {
        Ty unsignedFrom = from == Ty::Int ? Ty::Uint : Ty::Ulong;
        value = builder_.convWrap(hirType(from), value, hirType(unsignedFrom));
        from = unsignedFrom;
    }
    return builder_.convWrap(hirType(from), value, hirType(to));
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
// (exact: the integral part, -0.0 for -0.5). The mode adds -1, 0 or +1 to t; saturate() then maps
// NaN, infinity (frem gives NaN) and values outside the target range. For |x| >= 2^52, r is 0, so
// the +-1 never meets an inexact double.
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
    // Infinity became NaN in `whole`; the original value decides the side.
    return saturateToInteger(value, rounded, to);
}

// An integral double -> integer that never panics (DECISIONS.md L-3.3): below the range gives the
// minimum, above it the maximum, NaN gives 0. The rounded value is compared; the original too,
// because an infinity's `rounded` is NaN. The bounds are powers of two, exact in a double; the
// `conv` only sees values that fit.
hir::Value *HirEmitter::saturateToInteger(hir::Value *original, hir::Value *rounded, Ty to) {
    hir::Type *doubleT = hirType(Ty::Double), *toT = hirType(to);
    double lower = static_cast<double>(integerMinimum(to));
    double upper = static_cast<double>(integerMaximum(to) + 1); // exclusive
    hir::Value *zero = builder_.constFloat(doubleT, 0.0);
    hir::Type *boolT = hirType(Ty::Bool);
    auto outside = [&](hir::Op op, double bound) { // the rounded value, or an infinite original
        hir::Value *limit = builder_.constFloat(doubleT, bound);
        return builder_.bitOr(boolT, builder_.compare(op, doubleT, rounded, limit),
                              builder_.compare(op, doubleT, original, limit));
    };
    hir::Value *tooHigh = outside(hir::Op::Ge, upper);
    hir::Value *tooLow = outside(hir::Op::Lt, lower);
    hir::Value *isNumber = builder_.compare(hir::Op::Eq, doubleT, rounded, rounded); // NaN: false
    if (compilerMutation() == 36) // mutation 36: no saturation (out of range panics again)
        return builder_.conv(doubleT, rounded, toT);
    hir::Value *safe = builder_.select(doubleT, isNumber, rounded, zero);
    safe = builder_.select(doubleT, tooHigh, zero, safe);
    safe = builder_.select(doubleT, tooLow, zero, safe);
    hir::Value *converted = builder_.conv(doubleT, safe, toT);
    auto constant = [&](__int128 number) -> hir::Value * {
        if (isSignedIntegerTy(to))
            return builder_.constSigned(toT, static_cast<int64_t>(number));
        return builder_.constInt(toT, static_cast<uint64_t>(number));
    };
    hir::Value *result = builder_.select(toT, tooHigh, constant(integerMaximum(to)), converted);
    return builder_.select(toT, tooLow, constant(integerMinimum(to)), result);
}

} // namespace saqut::compiler
