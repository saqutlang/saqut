// The runtime object behind `mutex<T>` (docs/ADR.md ADR-9/6, 7), shared by the lock (mutex.cpp) and
// by the rules for what gets into and out of its value (lock_guard.cpp).
#pragma once

#include "runtime/handle.h"

#include <mutex>
#include <vector>

namespace saqut::rt {

struct Memory;

struct Mutex : Handle {
    std::mutex lock; // guards `owner` and `waiting`; the value belongs to the owner
    std::vector<int64_t> waiting;
    int64_t owner = 0; // the id of the green thread inside `lock`, 0: free
    int64_t value = 0;
    bool references = false;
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
