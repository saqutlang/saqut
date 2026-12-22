// Locking of `mutex<T>` (docs/ADR.md ADR-9/6, 7; DECISIONS.md K-120/6, K-126, K-127). The value of
// a mutex travels as a 64 bit slot; nothing here depends on its size.
#include "runtime/mutex.h"
#include "compiler/CompilerMutation.h"
#include "runtime/cycles.h"
#include "runtime/graph.h"
#include "runtime/heap.h"
#include "runtime/isolate.h"

#include <algorithm>

extern "C" {
void rt_park();
void rt_unpark(int64_t id);
int64_t rt_thread_self();
bool rt_thread_alive(int64_t id);
}

namespace saqut::rt {

namespace {

void destroyMutex(Handle *handle) {
    auto *mutex = static_cast<Mutex *>(handle);
    if (mutex->references)
        releaseReference(reinterpret_cast<ObjHeader *>(mutex->value));
    delete mutex;
}

// The owner of `mutex` gives it up: its value, then the lock.
void store(Mutex &mutex, int64_t next) {
    if (!mutex.references) {
        mutex.value = next;
        return;
    }
    auto *object = reinterpret_cast<ObjHeader *>(next);
    if (next == mutex.value) {
        // the reference the block held goes back; the mutex keeps the object alive, so nothing can
        // have become garbage and no candidate is registered
        if (object && !isHandle(object) && object->rc >= 0)
            object->rc -= 1;
        else
            releaseReference(object);
        return;
    }
    object = enterProtected(*currentMemory(), object);
    auto *old = reinterpret_cast<ObjHeader *>(mutex.value);
    mutex.value = reinterpret_cast<int64_t>(object);
    releaseReference(old);
}

} // namespace

// The mutexes a thread that died of a panic was inside (K-127). Nobody can ever lock them again, so
// their values go as a whole, whatever the dead frames held of them; then the block's reference to
// the mutex itself.
void releaseHeld(Memory &memory) {
    std::vector<void *> held;
    held.swap(memory.heldMutexes);
    for (void *object : held) {
        auto *mutex = static_cast<Mutex *>(object);
        if (mutex->references) {
            freeProtected(reinterpret_cast<ObjHeader *>(mutex->value));
            mutex->value = 0;
        }
        rt_handle_release(static_cast<Handle *>(mutex));
    }
}

} // namespace saqut::rt

extern "C" {

using namespace saqut::rt;

int64_t rt_mutex_new(int64_t references) {
    stackHeadroom();
    auto *mutex = new Mutex();
    handleBorn(*mutex, rt_desc_mutex, destroyMutex);
    mutex->references = references != 0;
    return reinterpret_cast<int64_t>(static_cast<Handle *>(mutex));
}

// False: the owner died holding the lock (poisoned); the lock statement panics.
bool rt_mutex_lock(void *handle) {
    stackHeadroom();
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

// The value with a reference for the lock variable; `unlock` takes it back.
int64_t rt_mutex_get(void *handle) {
    Mutex &mutex = asMutex(handle);
    auto *object = reinterpret_cast<ObjHeader *>(mutex.value);
    if (!mutex.references || !object)
        return mutex.value;
    if (isHandle(object))
        rt_handle_retain(object);
    else if (object->rc >= 0)
        object->rc += 1;
    else
        rt_frozen_retain(object);
    return mutex.value;
}

// Stores `next`, taking over its reference, and lets the waiting threads try again. Also how the
// first value gets in.
void rt_mutex_unlock(void *handle, int64_t next) {
    stackHeadroom();
    Mutex &mutex = asMutex(handle);
    Memory &memory = *currentMemory();
    store(mutex, next);
    if (mutex.references) {
        collectProtected(memory); // while the lock is still held (ADR-9/7)
        if (__builtin_expect(lockChecksEnabled(), 0))
            checkProtected(reinterpret_cast<ObjHeader *>(mutex.value));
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

} // extern "C"
