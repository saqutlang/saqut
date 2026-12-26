// The runtime object behind `mutex<T>` (docs/ADR.md ADR-9/6, 7), shared by the lock (mutex.cpp) and
// by the rules for what gets into and out of its value (lock_guard.cpp).
#pragma once

#include "runtime/handle.h"
#include "runtime/isolate.h"

#include <atomic>
#include <deque>
#include <mutex>

namespace saqut::rt {

struct Memory;
#ifdef SAQUT_LAB
namespace lab {
struct Object;
}
#endif

inline constexpr uint64_t kWaiting = uint64_t(1) << 63;

struct MutexWaiter {
    ThreadRef thread;
    bool grouped; // of a callback group: it may be dropped before it runs
};

struct Mutex : Handle {
    // The id of the green thread inside `lock` (0: free), with `kWaiting` set while others wait.
    // Free to taken and back is one compare-and-swap each; only the waiting bit leads to `lock`.
    std::atomic<uint64_t> owner{0};
    std::mutex lock;                 // guards `waiting` and every change of the waiting bit
    std::deque<MutexWaiter> waiting; // an unlock takes the first one out and wakes it
    bool poisoned = false;           // the owner died inside (guarded by `lock`)
    int64_t value = 0;
    bool references = false;
#ifdef SAQUT_LAB
    lab::Object *lab = nullptr;
#endif
};

inline Mutex &asMutex(void *handle) { return *static_cast<Mutex *>(static_cast<Handle *>(handle)); }

// `value` gets into a protected value: what is new in it becomes moved and protected, a string that
// someone else holds is copied. Takes one reference and returns one.
ObjHeader *enterProtected(Memory &memory, ObjHeader *value);
// Debug checking: everything the value reaches is protected and nothing outside holds a string.
void checkProtected(ObjHeader *root);
// Frees a protected value nobody can ever reach again (its mutex is poisoned).
void freeProtected(ObjHeader *root);

} // namespace saqut::rt
