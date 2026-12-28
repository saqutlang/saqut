// Locking of `mutex<T>` (docs/ADR.md ADR-9/6, 7; DECISIONS.md K-120/6, K-126, K-127). The value of
// a mutex travels as a 64 bit slot; nothing here depends on its size.
#include "runtime/mutex.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/cycles.h"
#include "runtime/defer.h"
#include "runtime/graph.h"
#include "runtime/heap.h"
#include "runtime/isolate.h"
#include "runtime/lab/Hooks.h"
#include "runtime/scheduler.h"
#include "support/CompilerMutation.h"

#include <algorithm>

namespace saqut::rt {

namespace {

// An entry of `Memory::heldMutexes`: the mutex, its low bit set when the block holds a reference.
Mutex *mutexOf(void *entry) {
    return reinterpret_cast<Mutex *>(reinterpret_cast<uintptr_t>(entry) & ~uintptr_t(1));
}
bool holdsReference(void *entry) { return reinterpret_cast<uintptr_t>(entry) & 1; }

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

constexpr int kSpinsBeforePark = 100;

// A moment of watching before the thread queues: a short `lock` block is left again sooner than a
// park and a wake-up take. Not with one worker (the owner cannot run meanwhile), and not past a
// queue (the waiting bit).
bool spinForOwner(Mutex &mutex, uint64_t self) {
    Scheduler &scheduler = *currentIsolate()->scheduler;
    if (usableWorkers(scheduler) < 2)
        return false;
    for (int i = 0; i < kSpinsBeforePark; ++i) {
        uint64_t seen = mutex.owner.load(std::memory_order_relaxed);
        if (seen & kWaiting)
            return false;
        if (seen == 0 && mutex.owner.compare_exchange_weak(seen, self, std::memory_order_acquire,
                                                           std::memory_order_relaxed))
            return true;
        __builtin_ia32_pause();
    }
    return false;
}

// Lists the thread and parks it until an unlock takes it out of the list again. A thread that was
// woken before and lost the race goes to the front: it has waited longest.
void waitInList(Mutex &mutex, std::unique_lock<std::mutex> &guard, bool wokenBefore) {
    GreenThread *self = currentThread();
    MutexWaiter waiter{currentRef(), self->group != nullptr};
    self->mutexWoken.store(0, std::memory_order_relaxed);
    if (wokenBefore)
        mutex.waiting.push_front(waiter);
    else
        mutex.waiting.push_back(waiter);
    while (self->mutexWoken.load(std::memory_order_relaxed) != waiter.thread.id) {
        guard.unlock();
        parkForPeer(); // an unpark since the unlock above left a token
        guard.lock();
    }
}

// The slow way in. The waiting bit is set and the thread listed while `lock` is held, and the
// owner clears a word with that bit only under `lock` too. So the owner's one compare-and-swap
// either fails on the bit, and it wakes a thread that is listed already, or comes first, and then
// setting the bit fails and the waiter sees the free mutex: no wake-up is lost, on any number of
// processors. An unlock wakes one waiter only, so: while the list is not empty, the owner's word
// has the bit or a woken waiter has not looked yet. That waiter either takes the mutex, keeping
// the bit for the rest of the list, or sets the bit again and waits.
bool waitForOwner(Mutex &mutex, uint64_t self) {
    std::unique_lock<std::mutex> guard(mutex.lock);
    uint64_t seen = mutex.owner.load(std::memory_order_relaxed);
    bool woken = false;
    for (;;) {
        if (seen == 0) {
            // mutation 740: the threads still waiting are forgotten by the next unlock
            bool others = !mutex.waiting.empty() && compilerMutation() != 740;
            if (mutex.owner.compare_exchange_weak(seen, others ? self | kWaiting : self,
                                                  std::memory_order_acquire,
                                                  std::memory_order_relaxed))
                return true;
            continue;
        }
        // The dying owner says so itself (releaseHeld). Asking whether the thread in `seen` still
        // lives would be wrong: an owner unlocks without `lock` and may have ended since.
        if (mutex.poisoned)
            return false;
        if (compilerMutation() != 222 && !(seen & kWaiting) && // 222: the bit is not set
            !mutex.owner.compare_exchange_weak(seen, seen | kWaiting, std::memory_order_relaxed))
            continue;
        waitInList(mutex, guard, woken);
        woken = true;
        seen = mutex.owner.load(std::memory_order_relaxed);
    }
}

// Under `mutex.lock`: tells a thread it is out of the list and wakes it.
void wakeListed(ThreadRef waiter) {
    std::atomic<int64_t> &woken = waiter.thread->mutexWoken;
    int64_t seen = woken.load(std::memory_order_relaxed);
    while (seen < waiter.id &&
           !woken.compare_exchange_weak(seen, waiter.id, std::memory_order_relaxed)) {
    }
    unparkThread(waiter);
}

// Under `mutex.lock`: takes the first waiter out and wakes it. A member of a callback group may be
// dropped (a panic of another member) before it gets to run, so the next one is woken as well.
void wakeFirstWaiter(Mutex &mutex) {
    while (!mutex.waiting.empty()) {
        MutexWaiter waiter = mutex.waiting.front();
        mutex.waiting.pop_front();
        if (waiter.thread.thread->id.load() == waiter.thread.id) {
            wakeListed(waiter.thread);
            if (!waiter.grouped)
                return;
        }
    }
}

void wakeAllWaiters(Mutex &mutex) {
    for (const MutexWaiter &waiter : mutex.waiting)
        wakeListed(waiter.thread);
    mutex.waiting.clear();
}

void releaseContended(Mutex &mutex) {
    std::lock_guard<std::mutex> guard(mutex.lock);
    mutex.owner.store(0, std::memory_order_release);
    wakeFirstWaiter(mutex);
}

} // namespace

void drainMutex(Handle &handle) {
    auto &mutex = static_cast<Mutex &>(handle);
    if (!mutex.references)
        return;
    auto *value = reinterpret_cast<ObjHeader *>(mutex.value);
    mutex.value = 0;
    releaseReference(value);
}

// The sweep drops the handle references the dead objects held, and a held mutex must outlive it:
// its value is let go afterwards, by `releaseHeld`.
void pinHeld(const Memory &memory) {
    for (void *entry : memory.heldMutexes)
        rt_handle_retain(static_cast<Handle *>(mutexOf(entry)));
}

// Only the flag: the waiters are woken by `releaseHeld`, as the thread dies.
void poisonOwnHeld(const Memory &memory) {
    if (compilerMutation() == 1389) // mutation 1389: a `defer` waits for its own thread
        return;
    auto self = static_cast<uint64_t>(rt_thread_self());
    for (void *entry : memory.heldMutexes) {
        Mutex *mutex = mutexOf(entry);
        std::lock_guard<std::mutex> guard(mutex->lock);
        if ((mutex->owner.load(std::memory_order_relaxed) & ~kWaiting) == self)
            mutex->poisoned = true;
    }
}

// The mutexes a thread that died of a panic was inside (K-127). Nobody can ever lock them again, so
// their values go as a whole, whatever the dead frames held of them; then the block's reference to
// the mutex itself.
void releaseHeld(Memory &memory) {
    std::vector<void *> held;
    held.swap(memory.heldMutexes);
    for (void *entry : held) {
        Mutex *mutex = mutexOf(entry);
        { // only the threads that wait for this mutex have to look again
            std::lock_guard<std::mutex> guard(mutex->lock);
            mutex->poisoned = true;
            wakeAllWaiters(*mutex);
        }
        if (mutex->references) {
            freeProtected(reinterpret_cast<ObjHeader *>(mutex->value));
            mutex->value = 0;
        }
        if (holdsReference(entry))
            rt_handle_release(static_cast<Handle *>(mutex));
        rt_handle_release(static_cast<Handle *>(mutex)); // the pin
    }
}

extern "C" {

using namespace saqut::rt;

int64_t rt_mutex_new(int64_t references) {
    stackHeadroom();
    auto *mutex = new Mutex();
    handleBorn(*mutex, rt_desc_mutex, destroyMutex);
    mutex->references = references != 0;
    SAQUT_LAB_HOOK(mutexCreated(*mutex));
    return reinterpret_cast<int64_t>(static_cast<Handle *>(mutex));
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

// Stores `next`, taking over its reference, and lets a waiting thread try again. Also how the
// first value gets in.
void rt_mutex_unlock(void *handle, int64_t next) {
    stackHeadroom();
    Mutex &mutex = asMutex(handle);
    Memory &memory = *currentMemory();
    SAQUT_LAB_HOOK(mutexUnlocking(mutex));
    store(mutex, next);
    if (mutex.references) {
        collectProtected(memory); // while the lock is still held (ADR-9/7)
        if (__builtin_expect(lockChecksEnabled(), 0))
            checkProtected(reinterpret_cast<ObjHeader *>(mutex.value));
    }
    auto &held = memory.heldMutexes;
    if (!held.empty() && mutexOf(held.back()) == &mutex) // the usual, nested order
        held.pop_back();
    else if (auto at = std::find_if(held.begin(), held.end(),
                                    [&](void *entry) { return mutexOf(entry) == &mutex; });
             at != held.end())
        held.erase(at);
    uint64_t mine = mutex.owner.load(std::memory_order_relaxed);
    if (!(mine & kWaiting) && mutex.owner.compare_exchange_strong(
                                  mine, 0, std::memory_order_release, std::memory_order_relaxed))
        return;
    releaseContended(mutex);
}

// False: the owner died holding the lock (poisoned); the lock statement panics. `holds`: the block
// has a reference of the mutex of its own.
bool rt_mutex_lock(void *handle, int64_t holds) {
    stackHeadroom();
    Mutex &mutex = asMutex(handle);
    SAQUT_LAB_HOOK(mutexLocking(mutex));
    auto self = static_cast<uint64_t>(rt_thread_self());
    uint64_t free = 0;
    if (!mutex.owner.compare_exchange_strong(free, self, std::memory_order_acquire,
                                             std::memory_order_relaxed) &&
        !spinForOwner(mutex, self) && !waitForOwner(mutex, self))
        return false;
    currentMemory()->heldMutexes.push_back(
        reinterpret_cast<void *>(reinterpret_cast<uintptr_t>(&mutex) | (holds != 0 ? 1 : 0)));
    SAQUT_LAB_HOOK(mutexLocked(mutex));
    return true;
}

} // extern "C"
} // namespace saqut::rt
