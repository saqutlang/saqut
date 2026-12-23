// string
#include "heavyir/LowerFamilies.h"
#include "runtime/letters.h"
#include "runtime/rt.h"

namespace saqut::hir::lowering {

void StringLowering::stringLiteral(const Instruction &I) {
    values_.define(I, literals_.stringConst(I.str));
}

void StringLowering::stringLength(const Instruction &I) {
    values_.define(I, b_.load(lt_.i64(), b_.gep(layout_.strHdr(), op(I, 0), {i32c(0), i32c(2)})));
}

// one memchr over [from, length); the offset of the hit, or -1
void StringLowering::bytesFind(const Instruction &I) {
    auto *object = flow_.carry(op(I, 0)), *byteValue = op(I, 1), *from = flow_.carry(op(I, 2));
    bool isString = I.ops[0]->type->isString();
    auto *length = isString
                       ? b_.load(lt_.i64(), b_.gep(layout_.strHdr(), object, {i32c(0), i32c(2)}))
                       : arrays_.arrayHeaderLoad(lt_.i64(), object, ArrayAccess::ARR_LEN);
    auto *base = isString ? b_.gep(layout_.strHdr(), object, {i32c(0), i32c(4), b_.i64(0)})
                          : arrays_.arrayHeaderLoad(lt_.ptr(), object, ArrayAccess::ARR_DATA);
    auto *inside = b_.icmp(L::Pred::ULT, from, length); // a negative `from` is huge: outside
    auto *count = b_.select(inside, b_.sub(length, from), b_.i64(0));
    auto *start = b_.gep(lt_.i8(), base, {b_.select(inside, from, b_.i64(0))});
    auto *hit = b_.call(runtime_.memchr_, {start, b_.zext(byteValue, lt_.i32()), count});
    auto *found = b_.icmp(L::Pred::NE, hit, b_.null());
    auto *offset = b_.sub(b_.ptrToInt(hit), b_.ptrToInt(base));
    values_.define(I,
                   b_.select(found, compilerMutation() == 146 ? b_.add(offset, b_.i64(1)) : offset,
                             b_.i64(-1))); // mutation 146: the offset is one too large
}

void StringLowering::stringLetters(const Instruction &I) {
    values_.define(I, b_.load(lt_.i64(), b_.gep(layout_.strHdr(), op(I, 0), {i32c(0), i32c(3)})));
}

void StringLowering::setStringLetters(const Instruction &I) {
    b_.store(compilerMutation() == 139 ? b_.sub(op(I, 1), b_.i64(1)) : op(I, 1), // mutation 139
             b_.gep(layout_.strHdr(), op(I, 0), {i32c(0), i32c(3)}));
}

// byte read, bounds checked (a negative index is caught too)
void StringLowering::stringGet(const Instruction &I) {
    auto *s = flow_.carry(op(I, 0)), *i = flow_.carry(op(I, 1));
    auto *len = b_.load(lt_.i64(), b_.gep(layout_.strHdr(), s, {i32c(0), i32c(2)}), "len");
    flow_.check(b_.icmp(L::Pred::UGE, i, len), rt::PANIC_BOUNDS);
    values_.define(I, b_.load(lt_.i8(), b_.gep(layout_.strHdr(), s, {i32c(0), i32c(4), i})));
}

// byte read, no bounds check (the frontend proves the index)
void StringLowering::stringGetUnchecked(const Instruction &I) {
    auto *s = flow_.carry(op(I, 0)), *i = flow_.carry(op(I, 1));
    values_.define(I, b_.load(lt_.i8(), b_.gep(layout_.strHdr(), s, {i32c(0), i32c(4), i})));
}

// like string_new, but only the tail is zeroed, not the n bytes
// header + n + the zero tail; the n bytes and the tail start zeroed
void StringLowering::stringNew(const Instruction &I) {
    auto *n = flow_.carry(op(I, 0));
    flow_.check(b_.icmp(L::Pred::SLT, n, b_.i64(0)), rt::PANIC_CAPACITY);
    flow_.check(b_.icmp(L::Pred::UGT, n, b_.i64(INT64_C(0x3fffffffffffffff))), rt::PANIC_CAPACITY);
    // the letter table (runtime/letters.h): one i64 for every 256 bytes of text
    auto *table = b_.shl(b_.lshr(n, b_.i64(rt::kLetterBlockShift)), b_.i64(3));
    auto *fixed = b_.add(n, b_.i64((int64_t)sizeof(int64_t) * 4 + rt::kStringTailBytes));
    // mutation 451: no room for the table
    auto *total = compilerMutation() == 451 ? fixed : b_.add(fixed, table);
    auto *s = flow_.carry(b_.call(runtime_.rtNew_, {runtime_.rtDescString_, total}));
    b_.store(n, b_.gep(layout_.strHdr(), s, {i32c(0), i32c(2)}));
    b_.store(b_.i64(-1),
             b_.gep(layout_.strHdr(), s, {i32c(0), i32c(3)})); // letter count: not known yet
    bool zeroBody = I.op == Op::StringNew;
    auto *bytes = b_.gep(layout_.strHdr(), s, {i32c(0), i32c(4), zeroBody ? b_.i64(0) : n});
    b_.intrinsic(L::Intrin::Memset, {bytes, b_.intConst(lt_.i8(), 0),
                                     zeroBody ? b_.add(n, b_.i64(rt::kStringTailBytes))
                                              : b_.i64(rt::kStringTailBytes)});
    values_.define(I, s);
}

// only on a string that string_new just made
void StringLowering::stringSetByte(const Instruction &I) {
    auto *s = flow_.carry(op(I, 0)), *i = flow_.carry(op(I, 1));
    b_.store(op(I, 2), b_.gep(layout_.strHdr(), s, {i32c(0), i32c(4), i}));
}

// one memcpy: LLVM sees a real copy, not a loop it must prove
void StringLowering::bytesCopy(const Instruction &I) {
    auto *to = flow_.carry(op(I, 0)), *toStart = flow_.carry(op(I, 1)),
         *from = flow_.carry(op(I, 2));
    auto *start = flow_.carry(op(I, 3)), *n = flow_.carry(op(I, 4));
    auto pointer = [&](const Value *holder, L::Value *object, L::Value *offset) {
        if (holder->type->isString())
            return b_.gep(layout_.strHdr(), object, {i32c(0), i32c(4), offset});
        return b_.gep(lt_.i8(), arrays_.arrayHeaderLoad(lt_.ptr(), object, ArrayAccess::ARR_DATA),
                      {offset});
    };
    b_.intrinsic(L::Intrin::Memcpy,
                 {pointer(I.ops[0], to, compilerMutation() == 137 ? b_.i64(0) : toStart),
                  pointer(I.ops[2], from, start), n});
}

void StringLowering::stringConcat(const Instruction &I) {
    values_.define(I, b_.call(runtime_.rtConcat_, {op(I, 0), op(I, 1)}));
}

void StringLowering::stringEquals(const Instruction &I) {
    values_.define(
        I, b_.icmp(L::Pred::NE, b_.call(runtime_.rtStrEq_, {op(I, 0), op(I, 1)}), b_.i64(0)));
}

} // namespace saqut::hir::lowering
