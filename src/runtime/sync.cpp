// `mutex<T>` and `atomic<T>` (DECISIONS.md K-120/6, 22, K-121/13; docs/ADR.md ADR-9/6, 7). The
// value of a mutex is a 64 bit slot. Everything reachable from it is marked moved and protected, so
// no heap walk of a thread takes it, and it shares no string with the outside: strings are
// separated at every unlock and `get` of a string hands out a copy (K-126/2).
#include "compiler/CompilerMutation.h"
#include "runtime/cycles.h"
#include "runtime/graph.h"
#include "runtime/handle.h"
#include "runtime/isolate.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <unordered_set>
#include <vector>

extern "C" {
void rt_park();
void rt_unpark(int64_t id);
int64_t rt_thread_self();
bool rt_thread_alive(int64_t id);
}

namespace saqut::rt {

namespace {

struct Mutex : Handle {
    std::mutex lock; // guards `owner` and `waiting`; the value belongs to the owner
    std::vector<int64_t> waiting;
    int64_t owner = 0; // the id of the green thread inside `lock`, 0: free
    int64_t value = 0;
    bool references = false;
    int walk = -1; // whether an unlock has to walk the value; -1: not known yet
};

struct Atomic : Handle {
    std::atomic<int64_t> value{0};
};

void destroyMutex(Handle *handle) {
    auto *mutex = static_cast<Mutex *>(handle);
    if (mutex->references)
        releaseReference(reinterpret_cast<ObjHeader *>(mutex->value));
    delete mutex;
}

void destroyAtomic(Handle *handle) { delete static_cast<Atomic *>(handle); }

// A value of this type can hold a string, or an object that can be on a cycle: only then an unlock
// has something to do with it.
bool typeNeedsWalk(const TypeDesc *desc, std::unordered_set<const TypeDesc *> &seen);

bool slotNeedsWalk(uint32_t code, const TypeDesc *type,
                   std::unordered_set<const TypeDesc *> &seen) {
    if (code != CODE_REF && code != CODE_OPT && code != CODE_STRUCT)
        return false;
    return type == nullptr || typeNeedsWalk(type, seen); // no descriptor: only the object knows
}

bool typeNeedsWalk(const TypeDesc *desc, std::unordered_set<const TypeDesc *> &seen) {
    if (desc->kind == KIND_STRING || (desc->flags & TYPEDESC_MAY_CYCLE))
        return true;
    if ((desc->flags & TYPEDESC_HANDLE) || !seen.insert(desc).second)
        return false;
    if (desc->kind == KIND_ARRAY)
        return slotNeedsWalk(desc->elemCode, desc->elem, seen);
    for (uint32_t i = 0; i < desc->fieldCount; ++i)
        if (slotNeedsWalk(desc->fields[i].code, desc->fields[i].type, seen))
            return true;
    return false;
}

// Before the lock is given up: nothing in the value is shared with what the thread keeps.
void protect(Memory &memory, ObjHeader *root) {
    if (!root || root->rc < 0 || isHandle(root) || isString(root))
        return;
    constexpr int64_t kSeen = static_cast<int64_t>(COLOR_GRAY) << RC_COLOR_SHIFT;
    std::vector<ObjHeader *> work;
    auto enter = [&](ObjHeader *node) {
        if (node->rc & RC_BUFFERED) {
            candidateDied(memory, node, (node->rc & RC_MOVED) != 0);
            node->rc &= ~RC_BUFFERED;
        }
        node->rc = (node->rc & ~RC_COLOR_MASK) | kSeen | RC_PROTECTED;
        if (compiler::compilerMutation() != 216) // mutation 216: no moved bit
            node->rc |= RC_MOVED;
        work.push_back(node);
    };
    enter(root);
    for (size_t i = 0; i < work.size(); ++i)
        forEachSlot(work[i], [&](ObjHeader **slot) {
            ObjHeader *child = *slot;
            if (child->rc < 0 || isHandle(child))
                return;
            if (isString(child)) {
                if ((child->rc & RC_COUNT_MASK) > 1 &&
                    compiler::compilerMutation() != 211) { // mutation 211
                    *slot = copyString(child);
                    child->rc -= 1;
                }
                (*slot)->rc |= RC_MOVED;
                return;
            }
            if ((child->rc & RC_COLOR_MASK) != kSeen)
                enter(child);
        });
    for (ObjHeader *node : work)
        node->rc &= ~RC_COLOR_MASK;
}

Mutex &asMutex(void *handle) { return *static_cast<Mutex *>(static_cast<Handle *>(handle)); }
Atomic &asAtomic(void *handle) { return *static_cast<Atomic *>(static_cast<Handle *>(handle)); }

} // namespace
} // namespace saqut::rt

extern "C" {

using namespace saqut::rt;

int64_t rt_mutex_new(int64_t references) {
    auto *mutex = new Mutex();
    handleBorn(*mutex, rt_desc_mutex, destroyMutex);
    mutex->references = references != 0;
    return reinterpret_cast<int64_t>(static_cast<Handle *>(mutex));
}

// False: the owner died holding the lock (poisoned); the lock statement panics.
bool rt_mutex_lock(void *handle) {
    Mutex &mutex = asMutex(handle);
    std::unique_lock<std::mutex> guard(mutex.lock);
    while (mutex.owner != 0) {
        if (!rt_thread_alive(mutex.owner))
            return false;
        mutex.waiting.push_back(rt_thread_self());
        guard.unlock();
        rt_park(); // an unpark since the unlock above left a token
        guard.lock();
    }
    mutex.owner = rt_thread_self();
    currentMemory()->heldMutexes.push_back(&mutex);
    return true;
}

// The value with a reference of its own.
int64_t rt_mutex_get(void *handle) {
    Mutex &mutex = asMutex(handle);
    auto *object = reinterpret_cast<ObjHeader *>(mutex.value);
    if (!mutex.references || !object)
        return mutex.value;
    if (isHandle(object))
        rt_handle_retain(object);
    else if (object->rc >= 0 && isString(object))
        return reinterpret_cast<int64_t>(copyString(object));
    else if (object->rc >= 0)
        object->rc += 1;
    else
        rt_frozen_retain(object);
    return mutex.value;
}

// Stores `next` (taking over its reference; the block may have replaced the value) and lets the
// waiting threads try again. Also how the first value gets in.
void rt_mutex_unlock(void *handle, int64_t next) {
    Mutex &mutex = asMutex(handle);
    Memory &memory = *currentMemory();
    if (mutex.references) {
        auto *object = reinterpret_cast<ObjHeader *>(next);
        if (object && isString(object))
            next = reinterpret_cast<int64_t>(crossBoundary(object));
        auto *old = reinterpret_cast<ObjHeader *>(mutex.value);
        mutex.value = next;
        releaseReference(old);
        object = reinterpret_cast<ObjHeader *>(next);
        if (object && mutex.walk < 0) {
            std::unordered_set<const TypeDesc *> seen;
            mutex.walk = typeNeedsWalk(object->desc, seen);
        }
        if (mutex.walk > 0)
            protect(memory, object);
        collectProtected(memory); // while the lock is still held (ADR-9/7)
    } else {
        mutex.value = next;
    }
    auto held = std::find(memory.heldMutexes.rbegin(), memory.heldMutexes.rend(), &mutex);
    if (held != memory.heldMutexes.rend())
        memory.heldMutexes.erase(std::next(held).base());
    std::lock_guard<std::mutex> guard(mutex.lock);
    mutex.owner = 0;
    for (int64_t id : mutex.waiting)
        rt_unpark(id);
    mutex.waiting.clear();
}

int64_t rt_atomic_new(int64_t value) {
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
