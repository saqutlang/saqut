// The runtime object behind `atomic<decimal>` (docs/research/decimal-slots.md), used by
// atomic_decimal.cpp. It is in a header so that the debugger, which reads it from another process,
// takes the offset with `offsetof` (src/debugger/ValuesHeap.cpp).
#pragma once

#include "runtime/handle.h"

#include <mutex>

namespace saqut::rt {

// 16 bytes have no atomic instruction on every x86-64 (cmpxchg16b is not in the baseline), so
// every operation takes `lock`. Nothing inside it parks, allocates or panics.
struct DecimalAtomic : Handle {
    std::mutex lock;
    __int128 value = 0;
};

} // namespace saqut::rt
