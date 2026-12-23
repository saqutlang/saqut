// `dec`: an i128 scaled by 10^18. LightIR's decimal operations do not check anything; every check
// is emitted here, on the panic path the integer checks use (DECISIONS.md K-138).
#include "heavyir/LowerDecimal.h"

#include "heavyir/LowerConversions.h"
#include "heavyir/RuntimeDeclarations.h"
#include "support/DecimalText.h"

namespace saqut::hir::lowering {

namespace {

// The largest double whose value times 10^18 still fits i128
constexpr double kLargestDouble = 0x1.2725dd1d243abp+67;

} // namespace

// `pair` is { result, does not fit } of an overflow-checked intrinsic
L::Value *DecimalLowering::checkedResult(L::Value *pair, int disabledBy) {
    auto *v = flow_.carry(b_.extractValue(pair, {0}));
    if (compilerMutation() != disabledBy)
        flow_.check(b_.extractValue(pair, {1}), rt::PANIC_DECIMAL_OVERFLOW);
    return v;
}

L::Value *DecimalLowering::binary(Op op, L::Value *a, L::Value *b) {
    switch (op) {
    case Op::Add: // mutation 310: `+` and `-` are not checked
        return checkedResult(b_.intrinsic(L::Intrin::SAddOv, {a, b}), 310);
    case Op::Sub:
        return checkedResult(b_.intrinsic(L::Intrin::SSubOv, {a, b}), 310);
    case Op::Mul: // mutation 311: `*` is not checked
        return checkedResult(b_.intrinsic(L::Intrin::DMulOv, {a, b}), 311);
    case Op::Div:
        return divide(a, b);
    default:
        return remainder(a, b);
    }
}

L::Value *DecimalLowering::negate(L::Value *a) { // mutation 314: `-MIN` is MIN
    return checkedResult(b_.intrinsic(L::Intrin::SSubOv, {out_.constDecRaw(0), a}), 314);
}

void DecimalLowering::checkDivisor(L::Value *divisor) {
    if (compilerMutation() != 312) // mutation 312: a zero divisor is not checked
        flow_.check(b_.icmp(L::Pred::EQ, divisor, out_.constDecRaw(0)), rt::PANIC_DIV_ZERO);
}

L::Value *DecimalLowering::divide(L::Value *a, L::Value *b) {
    a = flow_.carry(a);
    b = flow_.carry(b);
    checkDivisor(b);
    // mutation 313: `/` does not check that the quotient fits
    return checkedResult(b_.intrinsic(L::Intrin::DDivOv, {a, b}), 313);
}

// The remainder of the raw values is the remainder of the decimals; its sign is the dividend's.
// A divisor of raw -1 (-0.000000000000000001) always leaves 0, and `srem MIN, -1` is undefined:
// divide by 1 instead.
L::Value *DecimalLowering::remainder(L::Value *a, L::Value *b) {
    a = flow_.carry(a);
    b = flow_.carry(b);
    if (compilerMutation() != 319) // mutation 319: `%` does not check for a zero divisor
        checkDivisor(b);
    auto *minusOne = b_.icmp(L::Pred::EQ, b, out_.constDecRaw(-1));
    auto *divisor = b_.select(minusOne, out_.constDecRaw(1), b);
    auto *rest = b_.srem(b_.bitcast(a, lt_.i128()), b_.bitcast(divisor, lt_.i128()));
    return b_.bitcast(rest, lt_.dec());
}

L::Value *DecimalLowering::convert(const Type *S, const Type *D, L::Value *x) {
    if (S == D)
        return x;
    if (D->isDec())
        return S->isInt() ? fromInteger(S, x) : fromDouble(x);
    return D->isInt() ? toInteger(D, x) : toDouble(x);
}

// Every integer type fits dec (|u64| < 1.8e19, dec reaches 1.7e20): no check
L::Value *DecimalLowering::fromInteger(const Type *S, L::Value *x) {
    bool isSigned = S->isSigned || compilerMutation() == 315; // mutation 315: ulong sign-extends
    auto *wide = isSigned ? b_.sext(x, lt_.i128()) : b_.zext(x, lt_.i128());
    return b_.intToDec(wide);
}

// Exact: the double's own binary value times 10^18, cut toward zero. NaN, infinity and values that
// do not fit panic.
L::Value *DecimalLowering::fromDouble(L::Value *x) {
    x = flow_.carry(x);
    auto *absolute = b_.intrinsic(L::Intrin::FAbs, {x});
    auto *fits = b_.fcmp(L::Pred::OLE, absolute, out_.constFloat(lt_.f64(), kLargestDouble));
    if (compilerMutation() != 317) // mutation 317: no range check
        flow_.check(b_.xor_(fits, b_.i1(true)), rt::PANIC_CONV);

    auto *i64 = lt_.i64(), *i128 = lt_.i128();
    auto n = [&](int64_t v) { return b_.intConst(i64, v); };
    auto wide = [&](int64_t v) { return b_.intConst(i128, v); };
    auto *bits = b_.bitcast(x, i64);
    auto *biased = b_.and_(b_.lshr(bits, n(52)), n(0x7ff));
    auto *fraction = b_.and_(bits, n((int64_t(1) << 52) - 1));
    auto *subnormal = b_.icmp(L::Pred::EQ, biased, n(0));
    auto *mantissa = b_.select(subnormal, fraction, b_.or_(fraction, n(int64_t(1) << 52)));
    // x = mantissa * 2^exponent
    auto *exponent = b_.sub(b_.select(subnormal, n(1), biased), n(1075));
    auto *scaled = b_.mul(b_.zext(mantissa, i128), wide((int64_t)decimal::kOne)); // < 2^113
    // both shift amounts stay in 0..127
    auto *upward = b_.icmp(L::Pred::SGT, exponent, n(0));
    auto *up = b_.select(upward, exponent, n(0));
    auto *down = b_.select(upward, n(0), b_.sub(n(0), exponent));
    down = b_.intrinsic(L::Intrin::SMin, {down, n(127)});
    auto *magnitude = b_.lshr(b_.shl(scaled, b_.zext(up, i128)), b_.zext(down, i128));
    auto *negative = b_.icmp(L::Pred::SLT, bits, n(0));
    if (compilerMutation() == 318) { // mutation 318: a negative value is rounded down
        auto *lost = b_.icmp(L::Pred::NE, b_.shl(magnitude, b_.zext(down, i128)), scaled);
        magnitude = b_.add(magnitude, b_.zext(b_.and_(negative, lost), i128));
    }
    auto *raw = b_.select(negative, b_.sub(wide(0), magnitude), magnitude);
    return b_.bitcast(raw, lt_.dec());
}

// The fraction is cut off; a value outside the target stays at its bound, without a panic (what
// `as` does from double, DECISIONS.md L-3.3).
L::Value *DecimalLowering::toInteger(const Type *D, L::Value *x) {
    auto *i128 = lt_.i128();
    L::Value *whole = b_.decToInt(x, i128);
    if (compilerMutation() != 316) { // mutation 316: the low bits are taken
        auto *low = intConstOf(out_, i128, tMin(D));
        auto *high = intConstOf(out_, i128, tMax(D));
        whole = b_.intrinsic(L::Intrin::SMax, {whole, low});
        whole = b_.intrinsic(L::Intrin::SMin, {whole, high});
    }
    return D->bits < 128 ? b_.trunc(whole, lt_.intTy(D->bits)) : whole;
}

// Correctly rounded: the runtime reads the exact text of the value
L::Value *DecimalLowering::toDouble(L::Value *x) {
    auto *callee = out_.getFunction("rt_dec_to_f64");
    if (!callee)
        callee = declareRuntimeFunction(out_, RuntimeId::rt_dec_to_f64);
    return b_.call(callee, {x});
}

} // namespace saqut::hir::lowering
