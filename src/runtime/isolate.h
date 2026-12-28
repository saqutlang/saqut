// Isolates and green threads of the runtime (NEXT-MISSION B1). An isolate owns its globals and its
// threads; heaps and collector state belong to the threads (memory.h). No state is thread_local.
// The running green thread is found from the stack pointer: every stack is a reservation aligned to
// its own size and the `GreenThread` record sits at its lowest address, so `current = sp &
// ~(kStackAlignBytes - 1)`.
#pragma once

#include "runtime/config.h"
#include "runtime/foreign_types.h"
#include "runtime/heap.h"
#include "runtime/memory.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <pthread.h>
#include <vector>

namespace saqut::rt {

struct Isolate;

// AddressSanitizer must be told about every stack switch (fibers), or its stack bookkeeping goes
// wrong and every panic prints a warning (docs: https://github.com/google/sanitizers/issues/189).
#ifdef SAQUT_ASAN_BUILD
inline constexpr bool kAsanFibers = true;
#else
inline constexpr bool kAsanFibers = false;
#endif

// `ParkedMember`: parked while in a callback group. Waking it takes the scheduler lock, because a
// panic in the group may drop it; a plain `Parked` thread can be woken without the lock, and
// whoever wins the change to `Ready` is the only one that can touch the record until it is queued.
enum class ThreadState : uint8_t { Ready, Running, Parked, Sleeping, Done, ParkedMember };
inline bool isParked(ThreadState state) {
    return state == ThreadState::Parked || state == ThreadState::ParkedMember;
}

struct GreenThread;
struct Handle;
struct Scheduler; // runtime/scheduler.h
struct Worker;

// A thread record with the number of the thread that was meant. Records are pooled and never
// unmapped (stack.cpp), so a stale reference can always be read: its number no longer matches.
struct ThreadRef {
    GreenThread *thread;
    int64_t id;
};

// A thread and the callback threads it registered: only the holder of the baton runs
// (callback.cpp). Guarded by the scheduler's lock.
struct CallbackGroup {
    GreenThread *holder = nullptr;     // the member that runs or sits in the run queue
    std::deque<GreenThread *> waiting; // ready members without the baton
    std::vector<ThreadRef> members;    // the registering thread first
};

// The first words are read by generated code and the context switch: the magic (0), the isolate (8)
// and the preemption flag (16, read at safepoints) stay in place (static_asserts below).
struct GreenThread {
    uint64_t magic = 0;
    Isolate *isolate = nullptr;
    uint8_t preempt = 0; // set by the sysmon thread, read at safepoints (K-103)
    std::atomic<ThreadState> state{ThreadState::Done};
    std::atomic<bool> unparkToken{false}; // an unpark that the park has not seen yet
    std::atomic<int64_t> id{0};           // 0: the record is free
    void *savedStackPointer = nullptr;    // context switch state: where the stack pointer was saved
    Memory *memory = nullptr; // heap and collector of this thread (shared by a callback group)
    Worker *worker = nullptr; // the worker that runs it, written by its scheduler loop
    char *stackLow = nullptr; // the reservation (== this record)
    char *stackTop = nullptr; // highest usable address
    size_t usableBytes = 0;
    char *guardLow = nullptr;  // PROT_NONE range [guardLow, guardHigh): a fault in it is a stack
    char *guardHigh = nullptr; // overflow
    void (*entry)() = nullptr; // a spawned thread runs this, then finishes
    int64_t wakeAtNanos = 0;   // Sleeping: the monotonic time to wake at
    uint64_t readyStamp = 0;   // order in which threads became ready
    std::vector<ThreadRef> joiners; // threads parked until this one is Done
    void *asanFakeStack = nullptr;  // AddressSanitizer fiber bookkeeping (ASan builds only)
    void (*entryWithArgument)(int64_t) = nullptr; // `spawn`: used instead of `entry`
    int64_t argument = 0;
    bool panicEndsThread = false; // a language thread: a panic ends only it (runtime/thread.cpp)
    std::shared_ptr<CallbackGroup> group; // null: no `onMessage` involved
    bool isCallback = false;
    std::atomic<bool> grouped{false}; // `group` is set; read by wakers without the lock
    bool blockingDone = false;        // the blocking call handed to the pool has completed
    bool waitingIo = false;           // registered with the descriptor watcher (watcher.cpp)
    bool ioClosed = false;            // the descriptor was closed while it waited
    bool ioTimedOut = false;          // the deadline of its wait passed
    int foreignError = 0;             // why the last foreign call of this thread failed (ffi.h)
    Handle *blockedOn = nullptr;      // the channel whose sender queue it waits in (channel.cpp)
    int64_t blockedPlace = 0;
    // the number of the thread an unlock took out of a mutex's wait list and woke. Only raised:
    // a late write for a dropped thread cannot undo the one for a later thread on this record.
    std::atomic<int64_t> mutexWoken{0};
    int64_t received = 0; // the value `rt_channel_receive` took (read right after it)
    // `file:line:column` of the `spawn` that started this thread (a callback thread: of the thread
    // that registered it), a constant string of the program; printed when it panics (K-128).
    const void *spawnSite = nullptr;
    void *tsanFiber = nullptr; // ThreadSanitizer builds only (tsan.h)
    std::vector<void *> held;  // what the running frames own (held.cpp)
    // the `defer`s reached and not yet run, the latest last, and when a panic stops waiting for
    // them (0: no panic); runtime/defer.cpp
    std::vector<std::pair<void (*)(void *), void *>> deferred;
    int64_t panicDeadline = 0;
    ForeignFrame foreign; // the `extern` call being prepared (foreign_call.cpp)
};
static_assert(offsetof(GreenThread, isolate) == 8 && offsetof(GreenThread, preempt) == 16 &&
                  offsetof(GreenThread, savedStackPointer) == 32 &&
                  offsetof(GreenThread, memory) == 40,
              "generated code and the context switch read these fields at fixed offsets");

// `globals` stays the first field: generated code reads it at offset 0 of the isolate (B4).
struct Isolate {
    char *globals =
        nullptr; // the module's global variables of this isolate (zeroed, allocated at @main start)
    uint32_t id = 0;
    Memory *mainMemory = nullptr;        // of the thread @main starts on
    std::mutex memoryLock;               // guards the three fields below
    std::vector<Memory *> memories;      // every live one, `mainMemory` first
    int64_t retiredLive = 0;             // leak counters of the threads that ended
    std::vector<void *> immortalStrings; // computed `const` strings, freed when the program ends
    pthread_t ownerThread{};             // the OS thread that started this isolate (C5.3)
    bool ownerKnown = false;
    Scheduler *scheduler = nullptr; // never deleted: a late blocking call may still look at it
};

inline constexpr uint64_t kThreadMagic = 0x5351545F54485244ull; // "SQT_THRD"

// The thread record found from the current stack pointer; only valid on a runtime stack.
inline GreenThread *currentThread() {
    uintptr_t stackPointer; // not __builtin_frame_address: that would force a frame pointer into
                            // every caller
    asm("movq %%rsp, %0" : "=r"(stackPointer));
    return reinterpret_cast<GreenThread *>(stackPointer &
                                           ~(uintptr_t)(config::kStackAlignBytes - 1));
}
inline Isolate *currentIsolate() { return currentThread()->isolate; }
inline Memory *currentMemory() { return currentThread()->memory; }
// The reference `spawn` gave a thread that did not run to its end: reclaimed with its memory
// (runtime/unwind.cpp).
void dropSpawnArgument(GreenThread *thread);
// The thread will not run its frames to their end: what they own goes to its memory (held.cpp).
void keepDeadHeld(GreenThread *thread);
// The last thread of `memory` died of a panic: everything it did not hand over is released, and one
// reference of everything it held that others count (runtime/unwind.cpp).
void reclaimDeadMemory(Memory &memory);
// Lets go of the mutexes a dead thread was inside, and of their values (runtime/mutex.cpp).
// `pinHeld` comes before the sweep of the dead memory, `releaseHeld` after it.
void pinHeld(const Memory &memory);
void releaseHeld(Memory &memory);
// Before a panic runs the `defer`s: what the running thread is inside counts as poisoned from now
// on, so a `defer` that locks it panics at once instead of waiting for its own thread.
void poisonOwnHeld(const Memory &memory);

// A thread stops using its memory; the last one retires it. `collect`: a last cycle collection, run
// by the ending thread itself.
void releaseMemory(Isolate *isolate, Memory *memory, bool collect);

// Isolate code runs only on the isolate's own OS thread (K-107). True when the caller is that
// thread.
bool isolateOwnedByCurrentThread(const Isolate *isolate);
// Debug checking: ends the process (exit 102) when isolate code runs on another OS thread.
void checkIsolateThread(const Isolate *isolate);

Isolate *isolateCreate();
void isolateDestroy(Isolate *isolate); // frees the heap and the stacks of the isolate
int64_t liveAllocationsOfAllIsolates();
void forEachIsolate(const std::function<void(Isolate &)> &visit); // none dies meanwhile

// A thread record with a stack: a guard region and `usableBytes` of usable stack (0: the
// default). Stacks of the spawned size are pooled; a returned one gives its pages back.
GreenThread *threadCreate(Isolate *isolate, size_t usableBytes);
void threadDestroy(GreenThread *thread);

// Scheduler (runtime/scheduler.cpp, threading.cpp).
void schedulerCreate(Isolate *isolate);
// Runs `entry(argument)` as thread 1 and schedules until it returns; then every other thread's
// stack is given back (a thread still alive then is abandoned).
void schedulerRun(Isolate *isolate, size_t usableBytes, void (*entry)(void *), void *argument);
ThreadRef currentRef();
void unparkThread(ThreadRef thread); // wake it, or leave it a token if it is not parked yet
// A green thread that runs `entry(argument)` and is ended alone by a panic.
// `shared`, `owner`: the memory and the registering thread of a callback; null: a thread of its
// own.
int64_t spawnThreadWithArgument(Isolate *isolate, void (*entry)(int64_t), int64_t argument,
                                Memory *shared = nullptr, GreenThread *owner = nullptr,
                                const void *spawnSite = nullptr);
// The current thread ends here without returning (its stack is abandoned, frames are not unwound).
[[noreturn]] void abandonCurrentThread(bool panicked);
void asanUnpoisonStack(void *low, size_t size);
// Runs `function(argument)` with the stack pointer at `top` (16-byte aligned).
void callOnStack(void *top, void (*function)(void *), void *argument);
// Callback threads (runtime/callback.cpp)
int64_t spawnCallbackThread(Isolate *isolate, void (*entry)(int64_t), int64_t argument);
void dropCallbackGroup(Isolate *isolate);
// A thread that waited for room in `channel` will never run: the room goes to the next one.
void channelAbandon(Handle &channel, int64_t place);
// Language threads (runtime/thread.cpp)
bool threadHandlePanic(int32_t code, const char *file, int32_t line,
                       int32_t col); // true: never returns

// Runs `function(argument)` as the first thread of `isolate` and returns when it returns.
void runOnNewStack(Isolate *isolate, size_t usableBytes, void (*function)(void *), void *argument);

// Installs the SIGSEGV handler that turns a guard-region fault into `panic: stack overflow`
// (idempotent), and gives the calling OS thread its alternate signal stack.
void installStackOverflowHandler();
void installAlternateStack();
void restoreAlternateStack(); // of a worker thread that is about to end

} // namespace saqut::rt
