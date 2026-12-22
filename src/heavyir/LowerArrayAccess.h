// Access to the array header and elements.
#pragma once

#include "heavyir/LowerFlow.h"

namespace saqut::hir::lowering {

class ArrayAccess {
  public:
    ArrayAccess(const LowerContext &context, TypeLayout &layout, BlockFlow &flow)
        : b_(context.builder), lt_(context.types), layout_(layout), flow_(flow) {}

    enum ArrSlot { ARR_LEN = 2, ARR_CAP = 3, ARR_DATA = 4 };
    L::Value *arrField(L::Value *a, int k) {
        return b_.gep(layout_.arrHdr(), a, {b_.intConst(lt_.i32(), 0), b_.intConst(lt_.i32(), k)});
    }
    // A load of an array header field (len, cap, data): its own alias class, so the backend knows
    // a store to an element cannot change the header and keeps `data` out of loops.
    L::Value *arrayHeaderLoad(L::Type *type, L::Value *a, int field, const char *name = "") {
        return b_.load(type, arrField(a, field), name, L::Ordering::NotAtomic,
                       L::MemoryClass::ArrayHeader);
    }
    // bounds check on array access: an unsigned comparison also catches a negative index
    void boundsCheck(L::Value *a, L::Value *i) {
        auto *len = arrayHeaderLoad(lt_.i64(), a, ARR_LEN, "len");
        flow_.check(b_.icmp(L::Pred::UGE, i, len), rt::PANIC_BOUNDS);
    }
    L::Value *elemPtr(const Type *elem, L::Value *a, L::Value *i) {
        auto *data = arrayHeaderLoad(lt_.ptr(), a, ARR_DATA, "data");
        return b_.gep(layout_.ty(elem), data, {i});
    }

  private:
    L::Builder &b_;
    L::TypeContext &lt_;
    TypeLayout &layout_;
    BlockFlow &flow_;
};

} // namespace saqut::hir::lowering
