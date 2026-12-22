// Isolates and green threads of the runtime (NEXT-MISSION B1). An isolate owns its globals and its
// threads; heaps and collector state belong to the threads (memory.h). No state is thread_local.
// The running green thread is found from the stack pointer: every stack is a reservation aligned to
// its own size and the `GreenThread` record sits at its lowest address, so `current = sp &
// ~(kStackAlignBytes - 1)`.
#pragma once

#include "runtime/config.h"
#include "runtime/heap.h"
#include "runtime/memory.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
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

enum class ThreadState : uint8_t { Ready, Running, Parked, Sleeping, Done };

struct GreenThread;

// A thread and the callback threads it registered: only the holder of the baton runs
// (callback.cpp).
struct CallbackGroup {
    GreenThread *holder = nullptr;
    std::vector<int64_t> members; // thread ids, the registering thread first
};

// The first words are read by generated code and the context switch: the magic (0), the isolate (8)
// and the preemption flag (16, read at safepoints) stay in place (static_asserts below).
struct GreenThread {
    uint64_t magic;
    Isolate *isolate;
    uint8_t preempt; // set by the sysmon thread, read at safepoints (K-103)
    ThreadState state;
    bool unparkToken; // an unpark that arrived before the park
    int64_t id;
    void *savedStackPointer; // context switch state: where the stack pointer was saved
    Memory *memory;          // heap and collector of this thread (shared by a callback group)
    char *stackLow;          // the reservation (== this record)
    char *stackTop;          // highest usable address
    size_t usableBytes;
    char *guardLow; // PROT_NONE range [guardLow, guardHigh): a fault in it is a stack overflow
    char *guardHigh;
    void (*entry)();               // a spawned thread runs this, then finishes
    int64_t wakeAtNanos;           // Sleeping: the monotonic time to wake at
    std::vector<int64_t> joiners;  // threads parked until this one is Done
    void *asanFakeStack = nullptr; // AddressSanitizer fiber bookkeeping (ASan builds only)
    void (*entryWithArgument)(int64_t) = nullptr; // `spawn`: used instead of `entry`
    int64_t argument = 0;
    bool panicEndsThread = false; // a language thread: a panic ends only it (runtime/thread.cpp)
    std::shared_ptr<CallbackGroup> group; // null: no `onMessage` involved
    bool isCallback = false;
    int64_t received = 0; // the value `rt_channel_receive` took (read right after it)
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
    std::vector<Memory *> memories;      // every live one, `mainMemory` first
    int64_t retiredLive = 0;             // leak counters of the threads that ended
    std::vector<void *> immortalStrings; // computed `const` strings, freed when the program ends
    pthread_t ownerThread{};             // the OS thread that runs this isolate (C5.3)
    bool ownerKnown = false;
    // scheduler (runtime/scheduler.cpp): one OS thread runs all the green threads of an isolate
    std::vector<GreenThread *> threads; // by id; id 1 is the thread @main starts on
    GreenThread *current = nullptr;
    std::deque<GreenThread *> ready;
    std::atomic<size_t> readyCount{0}; // mirror of ready.size() for the sysmon thread
    std::vector<GreenThread *> sleepers;
    int64_t sliceStartNanos = 0; // when the current thread was switched in (sysmon reads it)
    int64_t liveThreads = 0;
    int pendingBlocking = 0; // blocking calls handed to the pool and not yet completed
    int wakeFd = -1;         // eventfd the blocking pool writes to
    std::vector<GreenThread *>
        zombies;            // finished threads whose stacks are freed from another stack
    bool mainWaits = false; // `main` returned and is parked until the other threads are done
};

static_assert(sizeof(void *) == 8,
              "generated code reads the isolate at offset 8 of the thread record");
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
// The last thread of `memory` died of a panic: everything it did not hand over is released, and one
// reference of everything it held that others count (runtime/unwind.cpp).
void reclaimDeadMemory(Memory &memory);
// Lets go of the mutexes a dead thread was inside, and of their values (runtime/mutex.cpp).
// `pinHeld` comes before the sweep of the dead memory, `releaseHeld` after it.
void pinHeld(const Memory &memory);
void releaseHeld(Memory &memory);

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
std::vector<Isolate *>
isolatesSnapshot(); // a copy of the registry, safe to read from the sysmon thread

// A new stack with a thread record, a guard region and `usableBytes` of usable stack (0: the
// default).
GreenThread *threadCreate(Isolate *isolate, size_t usableBytes);
void threadDestroy(GreenThread *thread);

// Scheduler (runtime/scheduler.cpp): the thread @main starts on becomes thread 1; at the end every
// thread's stack is given back (a thread still alive then is abandoned).
void registerMainThread(Isolate *isolate, GreenThread *main);
void unparkThread(Isolate *isolate,
                  int64_t id); // wake `id`, or leave it a token if it is not parked yet
void destroyAllThreads(Isolate *isolate);
// Every waiter looks at its condition again (they all wait in loops): a dead thread may have held a
// lock.
void unparkAllThreads(Isolate *isolate);
// A green thread that runs `entry(argument)` and is ended alone by a panic.
// `shared`: the memory of the registering thread (a callback); null: a memory of its own.
int64_t spawnThreadWithArgument(Isolate *isolate, void (*entry)(int64_t), int64_t argument,
                                Memory *shared = nullptr);
// The current thread ends here without returning (its stack is abandoned, frames are not unwound).
[[noreturn]] void abandonCurrentThread(Isolate *isolate, bool panicked);
void asanUnpoisonStack(void *low, size_t size);
// Runs `function(argument)` with the stack pointer at `top` (16-byte aligned).
void callOnStack(void *top, void (*function)(void *), void *argument);
// Removes a thread that is not running: its stack and everything on it are dropped.
void discardThread(Isolate *isolate, GreenThread *thread);
// Callback threads (runtime/callback.cpp)
bool mayRun(const GreenThread *thread);
void releaseBaton(GreenThread *thread);
int64_t spawnCallbackThread(Isolate *isolate, void (*entry)(int64_t), int64_t argument);
void dropCallbackGroup(Isolate *isolate);
bool anyCallbackThread(const Isolate *isolate);
// Language threads (runtime/thread.cpp)
bool threadHandlePanic(int32_t code, const char *file, int32_t line,
                       int32_t col); // true: never returns

// Runs `function(argument)` on a fresh stack of `isolate` and returns when it returns; the host
// stack waits.
void runOnNewStack(Isolate *isolate, size_t usableBytes, void (*function)(void *), void *argument);

// Installs the SIGSEGV handler (on an alternate stack) that turns a guard-region fault into
// `panic: stack overflow`. Idempotent.
void installStackOverflowHandler();

} // namespace saqut::rt
