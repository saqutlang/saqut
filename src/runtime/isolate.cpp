#include "runtime/isolate.h"
#include "runtime/cycles.h"

#include "compiler/CompilerMutation.h"
#include "runtime/rt.h"

#include <algorithm>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <sys/mman.h>
#include <ucontext.h>
#include <unistd.h>
#include <unordered_set>
#include <vector>

#ifdef SAQUT_ASAN_BUILD
#include <sanitizer/common_interface_defs.h>
#endif

#if !defined(__x86_64__)
#error "the green thread runtime supports x86_64 only (docs: PLAN.md)"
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
std::unordered_set<uintptr_t>
    gStacks; // bases of the live reservations (the signal handler reads it)
std::vector<GreenThread *> gIdleStacks;
uint32_t gNextId = 1;

char *mapAlignedStack() {
    constexpr size_t kSize = config::kStackAlignBytes;
    void *raw = mmap(nullptr, kSize * 2, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (raw == MAP_FAILED) {
        std::fputs("panic: out of memory at <unknown>:0:0\n", stderr);
        _exit(101);
    }
    auto start = reinterpret_cast<uintptr_t>(raw);
    uintptr_t aligned = (start + kSize - 1) & ~(uintptr_t)(kSize - 1);
    if (aligned > start)
        munmap(raw, aligned - start);
    if (start + kSize * 2 > aligned + kSize)
        munmap(reinterpret_cast<void *>(aligned + kSize), start + kSize * 2 - aligned - kSize);
    return reinterpret_cast<char *>(aligned);
}

// Entered instead of the faulting frame when a spawned thread overflowed: it runs on the top of
// that thread's stack, whose frames are abandoned anyway (K-120/12).
[[noreturn]] void overflowEndsThread() {
    if (kAsanFibers)
        asanUnpoisonStack(currentThread()->stackTop - 64 * 1024, 64 * 1024);
    threadHandlePanic(PANIC_STACK_OVERFLOW, nullptr, 0, 0);
    _exit(101);
}

void overflowHandler(int, siginfo_t *info, void *context) {
    auto *uc = static_cast<ucontext_t *>(context);
    auto sp = (uintptr_t)uc->uc_mcontext.gregs[REG_RSP];
    uintptr_t base = sp & ~(uintptr_t)(config::kStackAlignBytes - 1);
    if (gStacks.count(base) != 0) {
        auto *thread = reinterpret_cast<GreenThread *>(base);
        char *fault = static_cast<char *>(info->si_addr);
        if (thread->magic == kThreadMagic && fault >= thread->guardLow &&
            fault < thread->guardHigh) {
            if (thread->panicEndsThread && compiler::compilerMutation() != 204) { // mutation 204
                uintptr_t top =
                    (reinterpret_cast<uintptr_t>(thread->stackTop) - 256) & ~(uintptr_t)15;
                uc->uc_mcontext.gregs[REG_RSP] = static_cast<greg_t>(top - 8);
                uc->uc_mcontext.gregs[REG_RIP] = reinterpret_cast<greg_t>(&overflowEndsThread);
                return;
            }
            static const char message[] = "panic: stack overflow at <unknown>:0:0\n";
            ssize_t ignored = write(STDERR_FILENO, message, sizeof message - 1);
            (void)ignored;
            _exit(101);
        }
    }
    signal(SIGSEGV, SIG_DFL); // not ours: fault again with the default action
}

} // namespace

bool isolateOwnedByCurrentThread(const Isolate *isolate) {
    return !isolate->ownerKnown || pthread_equal(isolate->ownerThread, pthread_self());
}

void checkIsolateThread(const Isolate *isolate) {
    if (isolateOwnedByCurrentThread(isolate))
        return;
    std::fflush(stdout);
    std::fputs("saqut runtime: isolate code ran on another OS thread\n", stderr);
    _exit(102);
}

Isolate *isolateCreate() {
    auto *isolate = new Isolate();
    isolate->id = gNextId++;
    isolate->mainMemory = memoryCreate();
    isolate->memories.push_back(isolate->mainMemory);
    std::lock_guard<std::mutex> lock(gIsolatesMutex);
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
             compiler::compilerMutation() != 214) // mutation 214: no panic cleanup
        reclaimDeadMemory(*memory);
    isolate->retiredLive += memory->live;
    auto &all = isolate->memories; // swap with the last: many threads end while many live
    all[memory->registry] = all.back();
    all[memory->registry]->registry = memory->registry;
    all.pop_back();
    memoryRetire(memory);
}

void isolateDestroy(Isolate *isolate) {
    destroyAllThreads(isolate);
    std::free(isolate->globals);
    {
        std::lock_guard<std::mutex> lock(gIsolatesMutex);
        gIsolates.erase(std::remove(gIsolates.begin(), gIsolates.end(), isolate), gIsolates.end());
    }
    for (GreenThread *idle : gIdleStacks)
        threadDestroy(idle);
    gIdleStacks.clear();
    for (Memory *memory : isolate->memories)
        memoryDestroy(memory);
    delete isolate;
}

std::vector<Isolate *> isolatesSnapshot() {
    std::lock_guard<std::mutex> lock(gIsolatesMutex);
    return gIsolates;
}

int64_t liveAllocationsOfAllIsolates() {
    int64_t total = 0;
    for (Isolate *isolate : gIsolates) {
        total += isolate->retiredLive;
        for (const Memory *memory : isolate->memories)
            total += memory->live;
    }
    return total;
}

GreenThread *threadCreate(Isolate *isolate, size_t usableBytes) {
    if (usableBytes == 0)
        usableBytes = config::kDefaultStackBytes;
    usableBytes = std::min(usableBytes, config::kStackAlignBytes - 2 * config::kStackRecordBytes);
    char *base = mapAlignedStack();
    auto *thread = reinterpret_cast<GreenThread *>(base);
    new (thread) GreenThread();
    thread->magic = kThreadMagic;
    thread->isolate = isolate;
    thread->preempt = rt::preemptPollCounting() ? 1 : 0;
    thread->memory = isolate->mainMemory;
    thread->stackLow = base;
    thread->stackTop = base + config::kStackAlignBytes;
    thread->usableBytes = usableBytes;
    thread->guardLow = base + config::kStackRecordBytes;
    thread->guardHigh = thread->stackTop - usableBytes;
    if (compiler::compilerMutation() != 179 && // mutation 179: no guard region below the stack
        mprotect(thread->guardLow, (size_t)(thread->guardHigh - thread->guardLow), PROT_NONE) != 0)
        _exit(101);
    gStacks.insert(reinterpret_cast<uintptr_t>(base));
    return thread;
}

void threadDestroy(GreenThread *thread) {
    auto base = reinterpret_cast<uintptr_t>(thread);
    thread->~GreenThread();
    gStacks.erase(base);
    munmap(thread, config::kStackAlignBytes);
}

namespace {
struct Call {
    void (*function)(void *);
    void *argument;
    const void *hostBottom = nullptr; // AddressSanitizer: the stack we return to
    size_t hostSize = 0;
};
void callTrampoline(void *raw) {
    auto *call = static_cast<Call *>(raw);
#ifdef SAQUT_ASAN_BUILD
    __sanitizer_finish_switch_fiber(nullptr, &call->hostBottom, &call->hostSize);
#endif
    call->function(call->argument);
#ifdef SAQUT_ASAN_BUILD
    __sanitizer_start_switch_fiber(nullptr, call->hostBottom,
                                   call->hostSize); // back to the host stack
#endif
}
} // namespace

void runOnNewStack(Isolate *isolate, size_t usableBytes, void (*function)(void *), void *argument) {
    installStackOverflowHandler();
    GreenThread *thread = threadCreate(isolate, usableBytes);
    isolate->ownerThread = pthread_self();
    isolate->ownerKnown = true;
    registerMainThread(isolate, thread);
    Call call{function, argument};
#ifdef SAQUT_ASAN_BUILD
    void *hostFake = nullptr;
    __sanitizer_start_switch_fiber(&hostFake, thread->guardHigh, thread->usableBytes);
#endif
    rt_call_on_stack(thread->stackTop, callTrampoline, &call);
#ifdef SAQUT_ASAN_BUILD
    __sanitizer_finish_switch_fiber(hostFake, nullptr, nullptr);
#endif
    destroyAllThreads(isolate);
}

void installStackOverflowHandler() {
    static bool installed = false;
    if (installed)
        return;
    installed = true;
    static char alternate[64 * 1024];
    stack_t stack{};
    stack.ss_sp = alternate;
    stack.ss_size = sizeof alternate;
    sigaltstack(&stack, nullptr);
    struct sigaction action{};
    action.sa_sigaction = overflowHandler;
    action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
    sigemptyset(&action.sa_mask);
    sigaction(SIGSEGV, &action, nullptr);
}

} // namespace saqut::rt
