// `dec`: an i128 scaled by 10^18. LightIR's decimal operations do not check anything; every check
// is emitted here, on the panic path the integer checks use (DECISIONS.md K-138).
#include "heavyir/LowerDecimal.h"

#include "heavyir/LowerConversions.h"
#include "heavyir/RuntimeDeclarations.h"
#include "support/DecimalText.h"

namespace saqut::hir::lowering {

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

// The runtime reads the double's shortest text (K-138: 0.1 is 0.1); its answer for NaN,
// infinity and values that do not fit is the smallest raw value, which panics here.
L::Value *DecimalLowering::fromDouble(L::Value *x) {
    auto *callee = out_.getFunction("rt_f64_to_dec");
    if (!callee)
        callee = declareRuntimeFunction(out_, RuntimeId::rt_f64_to_dec);
    auto *raw = flow_.carry(b_.call(callee, {x}));
    if (compilerMutation() != 317) { // mutation 317: a value that does not fit is not checked
        auto *smallest =
            out_.constDecRaw(static_cast<__int128>(static_cast<unsigned __int128>(1) << 127));
        flow_.check(b_.icmp(L::Pred::EQ, raw, smallest), rt::PANIC_CONV);
    }
    return raw;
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
