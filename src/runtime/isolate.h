// Isolates and green threads of the runtime (NEXT-MISSION B1). An isolate owns a heap, the dead-object
// list, the leak counter and its threads; no state is thread_local. The running green thread is found from
// the stack pointer: every stack is a reservation aligned to its own size and the `GreenThread` record sits
// at its lowest address, so `current = sp & ~(kStackAlignBytes - 1)`.
#pragma once

#include "runtime/config.h"
#include "runtime/heap.h"

#include <cstddef>
#include <cstdint>

namespace saqut::rt {

struct Isolate;

// The first two words are read by generated code (B4): the magic and the isolate pointer stay in place.
struct GreenThread {
    uint64_t magic;
    Isolate *isolate;
    char *stackLow;       // the reservation (== this record)
    char *stackTop;       // highest usable address
    size_t usableBytes;
    char *guardLow;       // PROT_NONE range [guardLow, guardHigh): a fault in it is a stack overflow
    char *guardHigh;
    uint8_t preempt;      // set by the sysmon thread, read at safepoints (T-C)
    void *savedStackPointer; // context switch state (T-C)
};

// `globals` stays the first field: generated code reads it at offset 0 of the isolate (B4).
struct Isolate {
    char *globals = nullptr;  // the module's global variables of this isolate (zeroed, allocated at @main start)
    uint32_t id = 0;
    Heap *heap = nullptr;
    int64_t live = 0;         // live allocations: the leak counter
    void *deadHead = nullptr; // dead objects waiting for the drain loop
    bool draining = false;
};

static_assert(sizeof(void *) == 8, "generated code reads the isolate at offset 8 of the thread record");
inline constexpr uint64_t kThreadMagic = 0x5351545F54485244ull; // "SQT_THRD"

// The thread record found from the current stack pointer; only valid on a runtime stack.
inline GreenThread *currentThread() {
    uintptr_t stackPointer; // not __builtin_frame_address: that would force a frame pointer into every caller
    asm("movq %%rsp, %0" : "=r"(stackPointer));
    return reinterpret_cast<GreenThread *>(stackPointer & ~(uintptr_t)(config::kStackAlignBytes - 1));
}
inline Isolate *currentIsolate() { return currentThread()->isolate; }

Isolate *isolateCreate();
void isolateDestroy(Isolate *isolate); // frees the heap and the stacks of the isolate
int64_t liveAllocationsOfAllIsolates();

// A new stack with a thread record, a guard region and `usableBytes` of usable stack (0: the default).
GreenThread *threadCreate(Isolate *isolate, size_t usableBytes);
void threadDestroy(GreenThread *thread);

// Runs `function(argument)` on a fresh stack of `isolate` and returns when it returns; the host stack waits.
void runOnNewStack(Isolate *isolate, size_t usableBytes, void (*function)(void *), void *argument);

// Installs the SIGSEGV handler (on an alternate stack) that turns a guard-region fault into
// `panic: stack overflow`. Idempotent.
void installStackOverflowHandler();

} // namespace saqut::rt
