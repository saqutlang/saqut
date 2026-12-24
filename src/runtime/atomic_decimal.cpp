// `atomic<decimal>` (DECISIONS.md K-120/22, K-138): the operations of `atomic<long>` on a 128 bit
// value, behind the lock of the handle (runtime/atomic.h). `add` and `sub` panic on overflow in
// every build mode: they answer false, leave the value as it was and release the lock, and the
// generated code raises the panic (emit/IntrinsicEmitter.cpp).
#include "runtime/RuntimeFunctions.h"
#include "runtime/atomic.h"
#include "runtime/handle.h"
#include "runtime/isolate.h"
#include "support/CompilerMutation.h"

namespace saqut::rt {

namespace {

void destroyDecimalAtomic(Handle *handle) { delete static_cast<DecimalAtomic *>(handle); }

DecimalAtomic &asDecimalAtomic(int64_t handle) {
    return *static_cast<DecimalAtomic *>(reinterpret_cast<Handle *>(handle));
}

// False: the result does not fit; the value is unchanged.
bool update(int64_t handle, __int128 amount, bool adds) {
    stackHeadroom();
    DecimalAtomic &atomic = asDecimalAtomic(handle);
    bool overflow;
    {
        std::unique_lock<std::mutex> guard(atomic.lock);
        __int128 next = 0;
        overflow = adds ? __builtin_add_overflow(atomic.value, amount, &next)
                        : __builtin_sub_overflow(atomic.value, amount, &next);
        if (compilerMutation() == 785) // mutation 785: an overflow wraps around
            overflow = false;
        if (!overflow)
            atomic.value = next;
        else if (compilerMutation() == 784) // mutation 784: the panic leaves the lock taken
            guard.release();
    }
    return !overflow;
}

} // namespace

extern "C" {

using namespace saqut::rt;

int64_t rt_dec_atomic_new(__int128 value) {
    stackHeadroom();
    auto *atomic = new DecimalAtomic();
    handleBorn(*atomic, rt_desc_atomic_decimal, destroyDecimalAtomic);
    atomic->value = value;
    return reinterpret_cast<int64_t>(static_cast<Handle *>(atomic));
}

__int128 rt_dec_atomic_load(int64_t handle) {
    DecimalAtomic &atomic = asDecimalAtomic(handle);
    std::lock_guard<std::mutex> guard(atomic.lock);
    return atomic.value;
}

void rt_dec_atomic_store(int64_t handle, __int128 value) {
    DecimalAtomic &atomic = asDecimalAtomic(handle);
    std::lock_guard<std::mutex> guard(atomic.lock);
    atomic.value = value;
}

bool rt_dec_atomic_cas(int64_t handle, __int128 expected, __int128 desired) {
    DecimalAtomic &atomic = asDecimalAtomic(handle);
    std::lock_guard<std::mutex> guard(atomic.lock);
    bool equal = atomic.value == expected;
    if (compilerMutation() == 786) // mutation 786: only the low 64 bits are compared
        equal = static_cast<uint64_t>(atomic.value) == static_cast<uint64_t>(expected);
    if (equal)
        atomic.value = desired;
    return equal;
}

bool rt_dec_atomic_add(int64_t handle, __int128 amount) { return update(handle, amount, true); }

bool rt_dec_atomic_sub(int64_t handle, __int128 amount) {
    return update(handle, amount, compilerMutation() == 787); // mutation 787: `sub` adds
}

} // extern "C"
} // namespace saqut::rt
