// The handle behind `atomic<T>` (DECISIONS.md K-120/22; docs/ADR.md ADR-9/6): a 64 bit word after
// the handle's header.
#include "runtime/handle.h"
#include "runtime/isolate.h"

#include <atomic>

namespace saqut::rt {

namespace {

struct Atomic : Handle {
    std::atomic<int64_t> value{0};
};

void destroyAtomic(Handle *handle) { delete static_cast<Atomic *>(handle); }

Atomic &asAtomic(void *handle) { return *static_cast<Atomic *>(static_cast<Handle *>(handle)); }

} // namespace
} // namespace saqut::rt

extern "C" {

using namespace saqut::rt;

int64_t rt_atomic_new(int64_t value) {
    stackHeadroom();
    auto *atomic = new Atomic();
    handleBorn(*atomic, rt_desc_atomic, destroyAtomic);
    atomic->value.store(value);
    return reinterpret_cast<int64_t>(static_cast<Handle *>(atomic));
}
int64_t rt_atomic_get(void *handle) { return asAtomic(handle).value.load(); }
void rt_atomic_set(void *handle, int64_t value) { asAtomic(handle).value.store(value); }
bool rt_atomic_cas(void *handle, int64_t expected, int64_t desired) {
    return asAtomic(handle).value.compare_exchange_strong(expected, desired);
}

} // extern "C"
