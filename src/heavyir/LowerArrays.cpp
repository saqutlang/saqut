// array (every access is bounds checked)
#include "heavyir/LowerFamilies.h"

namespace saqut::hir::lowering {

void ArrayLowering::arrayNew(const Instruction &I) {
    const Type *T = I.aux;
    values_.define(I, b_.call(runtime_.rtArrNew_,
                              {descriptors_.desc(const_cast<TypeContext &>(hm_.types).arrayTy(
                                   const_cast<Type *>(T))),
                               op(I, 0)}));
}

void ArrayLowering::arrayNewZero(const Instruction &I) {
    const Type *T = I.aux;
    // n < 0 and n * sizeof(T) overflow give a located panic; zeroing happens in the runtime
    // (calloc), not in a loop
    auto *n = flow_.carry(op(I, 0));
    flow_.check(b_.icmp(L::Pred::SLT, n, b_.i64(0)), rt::PANIC_CAPACITY);
    auto *r = b_.intrinsic(L::Intrin::UMulOv, {n, out_.sizeOf(layout_.ty(T))});
    flow_.check(b_.extractValue(r, {1}), rt::PANIC_CAPACITY);
    values_.define(I, b_.call(runtime_.rtArrNewZero_,
                              {descriptors_.desc(const_cast<TypeContext &>(hm_.types).arrayTy(
                                   const_cast<Type *>(T))),
                               n}));
}

// the same checks; the runtime uses malloc, nothing is zeroed
void ArrayLowering::arrayNewUninit(const Instruction &I) {
    const Type *T = I.aux;
    auto *n = flow_.carry(op(I, 0));
    flow_.check(b_.icmp(L::Pred::SLT, n, b_.i64(0)), rt::PANIC_CAPACITY);
    auto *r = b_.intrinsic(L::Intrin::UMulOv, {n, out_.sizeOf(layout_.ty(T))});
    flow_.check(b_.extractValue(r, {1}), rt::PANIC_CAPACITY);
    values_.define(I, b_.call(runtime_.rtArrNewUninit_,
                              {descriptors_.desc(const_cast<TypeContext &>(hm_.types).arrayTy(
                                   const_cast<Type *>(T))),
                               n}));
}

void ArrayLowering::arrayLength(const Instruction &I) {
    values_.define(I, arrays_.arrayHeaderLoad(lt_.i64(), op(I, 0), ArrayAccess::ARR_LEN));
}

void ArrayLowering::arrayGet(const Instruction &I) {
    const Type *T = I.aux;
    auto *a = flow_.carry(op(I, 0)), *i = flow_.carry(op(I, 1));
    arrays_.boundsCheck(a, i);
    values_.define(I, b_.load(layout_.ty(T), arrays_.elemPtr(T, a, i), "", L::Ordering::NotAtomic,
                              L::MemoryClass::ArrayElement));
}

void ArrayLowering::arrayGetUnchecked(const Instruction &I) {
    const Type *T = I.aux;
    auto *a = flow_.carry(op(I, 0)), *i = flow_.carry(op(I, 1));
    values_.define(I, b_.load(layout_.ty(T), arrays_.elemPtr(T, a, i), "", L::Ordering::NotAtomic,
                              L::MemoryClass::ArrayElement));
}

void ArrayLowering::arraySet(const Instruction &I) {
    const Type *T = I.aux;
    auto *a = flow_.carry(op(I, 0)), *i = flow_.carry(op(I, 1)), *v = flow_.carry(op(I, 2));
    arrays_.boundsCheck(a, i);
    b_.store(v, arrays_.elemPtr(T, a, i), L::Ordering::NotAtomic, L::MemoryClass::ArrayElement);
}

void ArrayLowering::arraySetUnchecked(const Instruction &I) {
    const Type *T = I.aux;
    auto *a = flow_.carry(op(I, 0)), *i = flow_.carry(op(I, 1)), *v = flow_.carry(op(I, 2));
    b_.store(v, arrays_.elemPtr(T, a, i), L::Ordering::NotAtomic, L::MemoryClass::ArrayElement);
}

// a plain store into a slot beyond the length: no header access at
void ArrayLowering::arrayFill(const Instruction &I) {
    const Type *T = I.aux;
    // all
    auto *a = flow_.carry(op(I, 0)), *i = flow_.carry(op(I, 1)), *v = flow_.carry(op(I, 2));
    b_.store(v, arrays_.elemPtr(T, a, i), L::Ordering::NotAtomic, L::MemoryClass::ArrayElement);
}

// the one header write of a filled array
void ArrayLowering::arraySetLength(const Instruction &I) {
    b_.store(compilerMutation() == 147 ? b_.i64(0) : op(I, 1),
             arrays_.arrField(flow_.carry(op(I, 0)), ArrayAccess::ARR_LEN), L::Ordering::NotAtomic,
             L::MemoryClass::ArrayHeader); // mutation 147: length stays 0
}

void ArrayLowering::arrayReserve(const Instruction &I) {
    b_.call(runtime_.rtArrReserve_, {flow_.carry(op(I, 0)), op(I, 1)});
}

// release the last element, then len--; empty: bounds panic
void ArrayLowering::arrayPop(const Instruction &I) {
    const Type *T = I.aux;
    auto *a = flow_.carry(op(I, 0));
    auto *len = flow_.carry(arrays_.arrayHeaderLoad(lt_.i64(), a, ArrayAccess::ARR_LEN, "len"));
    flow_.check(b_.icmp(L::Pred::EQ, len, b_.i64(0)), rt::PANIC_BOUNDS);
    auto *last = flow_.carry(b_.sub(len, b_.i64(1)));
    if (T->hasRefs() && compilerMutation() != 131) // mutation 131: no release
        counters_.release(T, b_.load(layout_.ty(T), arrays_.elemPtr(T, a, last)));
    b_.store(last, arrays_.arrField(a, ArrayAccess::ARR_LEN), L::Ordering::NotAtomic,
             L::MemoryClass::ArrayHeader);
}

void ArrayLowering::arrayPush(const Instruction &I) {
    const Type *T = I.aux;
    auto *a = flow_.carry(op(I, 0)), *v = flow_.carry(op(I, 1));
    if (I.op == Op::ArrayPush) {
        auto *len = arrays_.arrayHeaderLoad(lt_.i64(), a, ArrayAccess::ARR_LEN, "len");
        auto *cap = arrays_.arrayHeaderLoad(lt_.i64(), a, ArrayAccess::ARR_CAP, "cap");
        flow_.when(
            b_.icmp(L::Pred::EQ, len, cap), "grow", [&] { b_.call(runtime_.rtArrGrow_, {a}); },
            L::BranchHint::Unlikely);
    }
    auto *n = arrays_.arrayHeaderLoad(lt_.i64(), a, ArrayAccess::ARR_LEN, "len");
    b_.store(v, arrays_.elemPtr(T, a, n), L::Ordering::NotAtomic, L::MemoryClass::ArrayElement);
    if (!(I.op == Op::ArrayPushReserved && compilerMutation() == 141)) // mutation 141
        b_.store(b_.add(n, b_.i64(1)), arrays_.arrField(a, ArrayAccess::ARR_LEN),
                 L::Ordering::NotAtomic, L::MemoryClass::ArrayHeader);
}

} // namespace saqut::hir::lowering
