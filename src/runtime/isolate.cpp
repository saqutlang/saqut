#include "runtime/isolate.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/cycles.h"
#include "runtime/terminal_mode.h"

#include "runtime/rt.h"
#include "runtime/scheduler.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <unistd.h>
#include <vector>

#ifdef SAQUT_ASAN_BUILD
#include <sanitizer/common_interface_defs.h>
#endif

#if !defined(__x86_64__)
#error "the green thread runtime supports x86_64 only"
#endif

// rt_call_on_stack(top, function, argument): switches rsp to `top`, calls function(argument),
// switches back.
asm(R"(
    .text
    .globl rt_call_on_stack
    .type rt_call_on_stack, @function
rt_call_on_stack:
    .cfi_startproc
    pushq %rbp
    .cfi_def_cfa_offset 16
    .cfi_offset %rbp, -16
    movq %rsp, %rbp
    .cfi_def_cfa_register %rbp
    movq %rdi, %rsp
    movq %rdx, %rdi
    callq *%rsi
    movq %rbp, %rsp
    popq %rbp
    .cfi_def_cfa %rsp, 8
    ret
    .cfi_endproc
    .size rt_call_on_stack, .-rt_call_on_stack
)");
extern "C" void rt_call_on_stack(void *top, void (*function)(void *), void *argument);

#ifdef SAQUT_ASAN_BUILD
#include <sanitizer/asan_interface.h>
#endif
namespace saqut::rt {

void asanUnpoisonStack([[maybe_unused]] void *low, [[maybe_unused]] size_t size) {
#ifdef SAQUT_ASAN_BUILD
    __asan_unpoison_memory_region(low, size);
#endif
}

void callOnStack(void *top, void (*function)(void *), void *argument) {
    rt_call_on_stack(top, function, argument);
}

namespace {

std::vector<Isolate *> gIsolates;
std::mutex gIsolatesMutex;
uint32_t gNextId = 1;

} // namespace

bool isolateOwnedByCurrentThread(const Isolate *isolate) {
    Worker *worker = workerOfThisOsThread();
    return !isolate->ownerKnown || (worker && worker->isolate == isolate) ||
           pthread_equal(isolate->ownerThread, pthread_self());
}

void checkIsolateThread(const Isolate *isolate) {
    if (isolateOwnedByCurrentThread(isolate))
        return;
    std::fflush(stdout);
    std::fputs("saqut runtime: isolate code ran on another OS thread\n", stderr);
    endProcess(102);
}

Isolate *isolateCreate() {
    auto *isolate = new Isolate();
    isolate->mainMemory = memoryCreate();
    isolate->memories.push_back(isolate->mainMemory);
    schedulerCreate(isolate);
    std::lock_guard<std::mutex> lock(gIsolatesMutex);
    isolate->id = gNextId++;
    gIsolates.push_back(isolate);
    return isolate;
}

extern "C" void rt_isolate_globals(int64_t bytes) {
    Isolate *isolate = currentIsolate();
    if (isolate->globals == nullptr) // once per isolate: @main starts
        isolate->globals = static_cast<char *>(std::calloc(1, (size_t)bytes + 16));
}

void releaseMemory(Isolate *isolate, Memory *memory, bool collect) {
    memory->panicked |= !collect;
    if (--memory->users > 0)
        return;
    // The main thread's memory holds what the globals reference and the program ends with it: it
    // is never swept.
    if (!memory->panicked)
        finishCycles(memory, debugChecksEnabled());
    else if (memory != isolate->mainMemory &&
             compilerMutation() != 214) // mutation 214: no panic cleanup
        reclaimDeadMemory(*memory);
    {
        std::lock_guard<std::mutex> lock(isolate->memoryLock);
        isolate->retiredLive += memory->live;
        auto &all = isolate->memories; // swap with the last: many threads end while many live
        all[memory->registry] = all.back();
        all[memory->registry]->registry = memory->registry;
        all.pop_back();
    }
    memoryRetire(memory); // unlisted: nobody else finds it, so the heap work needs no lock
}

void isolateDestroy(Isolate *isolate) {
    std::free(isolate->globals);
    {
        std::lock_guard<std::mutex> lock(gIsolatesMutex);
        gIsolates.erase(std::remove(gIsolates.begin(), gIsolates.end(), isolate), gIsolates.end());
    }
    for (Memory *memory : isolate->memories)
        memoryDestroy(memory);
    delete isolate;
}

void forEachIsolate(const std::function<void(Isolate &)> &visit) {
    std::lock_guard<std::mutex> lock(gIsolatesMutex);
    for (Isolate *isolate : gIsolates)
        visit(*isolate);
}

int64_t liveAllocationsOfAllIsolates() {
    int64_t total = 0;
    std::lock_guard<std::mutex> registry(gIsolatesMutex);
    for (Isolate *isolate : gIsolates) {
        std::lock_guard<std::mutex> lock(isolate->memoryLock);
        total += isolate->retiredLive;
        for (const Memory *memory : isolate->memories)
            total += memory->live;
    }
    return total;
}

void runOnNewStack(Isolate *isolate, size_t usableBytes, void (*function)(void *), void *argument) {
    installStackOverflowHandler();
    isolate->ownerThread = pthread_self();
    isolate->ownerKnown = true;
    schedulerRun(isolate, usableBytes, function, argument);
}

} // namespace saqut::rt
