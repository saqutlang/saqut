// The handle behind `atomic<T>` (DECISIONS.md K-120/22; docs/ADR.md ADR-9/6): a 64 bit word after
// the handle's header.
#include "runtime/RuntimeFunctions.h"
#include "runtime/handle.h"
#include "runtime/isolate.h"
#include "runtime/rt.h"

#include <atomic>
#include <cstddef>

namespace saqut::rt {

namespace {

struct Atomic : Handle {
    std::atomic<int64_t> value{0};
};

void destroyAtomic(Handle *handle) { delete static_cast<Atomic *>(handle); }

static_assert(sizeof(Handle) == kAtomicValueOffset && sizeof(std::atomic<int64_t>) == 8);

} // namespace

extern "C" {

using namespace saqut::rt;

int64_t rt_atomic_new(int64_t value) {
    stackHeadroom();
    auto *atomic = new Atomic();
    handleBorn(*atomic, rt_desc_atomic, destroyAtomic);
    atomic->value.store(value);
    return reinterpret_cast<int64_t>(static_cast<Handle *>(atomic));
}
} // extern "C"
} // namespace saqut::rt
