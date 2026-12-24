// CastEmitter: see CastEmitter.h.
#include "compiler/emit/CastEmitter.h"
#include "compiler/CastRules.h"
#include "compiler/emit/ExpressionEmitter.h"
#include "compiler/emit/StringEmitter.h"
#include "compiler/emit/TypeEmitter.h"
#include "support/CompilerMutation.h"
#include "support/DecimalText.h"

#include <cstdint>

namespace saqut::compiler::emit {

using frontend::NodeKind;
using frontend::SyntaxNode;

Val CastEmitter::emitCast(const frontend::SyntaxNode &node) {
    Val value = expressions_.emitExpression(*node.children[0]);
    Ty from = context_.typeOf(*node.children[0]), to = context_.typeOf(node);
    CastRule rule = castRule(from, to, node.text);
    context_.locate(node);
    switch (rule.action) {
    case CastAction::StringToBytes:
    case CastAction::StringToCodePoints:
    case CastAction::BytesToString:
    case CastAction::ParseInteger:
    case CastAction::BoolToString:
    case CastAction::FormatInteger:
    case CastAction::StringToDouble:
    case CastAction::DoubleToString:
    case CastAction::StringToDecimal:
    case CastAction::DecimalToString:
        return strings_.emitStringConversion(node, rule.action, value, from, to);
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
        if (from == Ty::Decimal)
            return {roundDecimal(rule.action, to, value.value), Own::Plain, to};
        return {roundDouble(rule.action, to, value.value), Own::Plain, to};
    default: // Checked (the checker let no Invalid through)
        return {builder_.conv(types_.hirType(from), value.value, types_.hirType(to)), Own::Plain,
                to};
    }
}

// decimal -> integer with a rounding mode, the meaning double has. `conv` cuts toward zero and
// saturates; the fraction `x % 1` (exact, sign of x) then moves the result one step, unless it
// already stands at the bound it would pass.
hir::Value *CastEmitter::roundDecimal(CastAction mode, Ty to, hir::Value *value) {
    hir::Type *decimalT = types_.hirType(Ty::Decimal), *toT = types_.hirType(to);
    hir::Type *boolT = types_.hirType(Ty::Bool);
    hir::Value *whole = builder_.conv(decimalT, value, toT);
    if (mode == CastAction::Truncate)
        return whole;
    __int128 one = decimal::kOne;
    hir::Value *fraction = builder_.binary(hir::Op::Rem, decimalT, value, builder_.constDec(one));
    auto constant = [&](__int128 number) -> hir::Value * {
        if (isSignedIntegerTy(to))
            return builder_.constSigned(toT, static_cast<int64_t>(number));
        return builder_.constInt(toT, static_cast<uint64_t>(number));
    };
    auto step = [&](hir::Value *from, hir::Op op, __int128 bound, __int128 amount) {
        __int128 limit = amount > 0 ? integerMaximum(to) : integerMinimum(to);
        hir::Value *wanted = builder_.compare(op, decimalT, fraction, builder_.constDec(bound));
        hir::Value *room = builder_.compare(hir::Op::Ne, toT, whole, constant(limit));
        if (compilerMutation() == 328) // mutation 328: a step past the bound wraps
            room = builder_.constBool(true);
        hir::Value *moved = builder_.addWrap(
            toT, whole,
            constant(amount > 0 ? 1 : (isSignedIntegerTy(to) ? -1 : integerMaximum(to))));
        return builder_.select(toT, builder_.bitAnd(boolT, wanted, room), moved, from);
    };
    __int128 half = one / 2;
    if (mode == CastAction::Floor)
        return step(whole, hir::Op::Lt, 0, -1);
    if (mode == CastAction::Ceil)
        return step(whole, hir::Op::Gt, 0, 1);
    bool away = compilerMutation() != 327; // mutation 327: halves toward zero
    hir::Value *up = step(whole, away ? hir::Op::Ge : hir::Op::Gt, half, 1);
    return step(up, away ? hir::Op::Le : hir::Op::Lt, -half, -1);
}

// `as<wrap>`: the low bits of the value, read in the target's signedness (two's complement), as
// one unchecked `conv_wrap`.
hir::Value *CastEmitter::wrapInteger(Ty from, Ty to, hir::Value *value) {
    if (from == to)
        return value;
    // mutation 35: a signed source is first reread as the unsigned type of its width, so widening
    // zero-extends instead of sign-extends
    if (compilerMutation() == 35 && isSignedIntegerTy(from) && bitsOf(to) > bitsOf(from)) {
        Ty unsignedFrom = from == Ty::Int ? Ty::Uint : Ty::Ulong;
        value = builder_.convWrap(types_.hirType(from), value, types_.hirType(unsignedFrom));
        from = unsignedFrom;
    }
    return builder_.convWrap(types_.hirType(from), value, types_.hirType(to));
}

// `as<clamp>`: values below/above the target range become its minimum/maximum. A bound is only
// compared when the source type can go past it; the bound is then representable in the source.
hir::Value *CastEmitter::clampInteger(Ty from, Ty to, hir::Value *value) {
    hir::Type *fromT = types_.hirType(from);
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
    return builder_.conv(fromT, result, types_.hirType(to));
}

// double -> integer with a rounding mode. `r = x % 1.0` (frem: exact, sign of x) and `t = x - r`
// (exact: the integral part, -0.0 for -0.5). The mode adds -1, 0 or +1 to t; saturate() then maps
// NaN, infinity (frem gives NaN) and values outside the target range. For |x| >= 2^52, r is 0, so
// the +-1 never meets an inexact double.
hir::Value *CastEmitter::roundDouble(CastAction mode, Ty to, hir::Value *value) {
    hir::Type *doubleT = types_.hirType(Ty::Double);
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
hir::Value *CastEmitter::saturateToInteger(hir::Value *original, hir::Value *rounded, Ty to) {
    hir::Type *doubleT = types_.hirType(Ty::Double), *toT = types_.hirType(to);
    double lower = static_cast<double>(integerMinimum(to));
    double upper = static_cast<double>(integerMaximum(to) + 1); // exclusive
    hir::Value *zero = builder_.constFloat(doubleT, 0.0);
    hir::Type *boolT = types_.hirType(Ty::Bool);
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

} // namespace saqut::compiler::emit
