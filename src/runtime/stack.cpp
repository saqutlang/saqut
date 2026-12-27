// Stacks and thread records of green threads (NEXT-MISSION B1, docs/ADR.md ADR-9/8): a reservation
// aligned to its own size with the record at its lowest address. Records of spawned threads are
// pooled and never unmapped, so a late unpark can always read one; a returned stack gives its
// pages back. A fault in the guard region below the usable part is a stack overflow.
#include "runtime/cycles.h"
#include "runtime/rt.h"
#include "runtime/scheduler.h"
#include "runtime/terminal_mode.h"
#include "runtime/tsan.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <csignal>
#include <cstdio>
#include <mutex>
#include <sys/mman.h>
#include <ucontext.h>
#include <unistd.h>
#include <vector>

namespace saqut::rt {

namespace {

// Never destroyed: a worker may still give a stack back while the process exits.
struct StackPool {
    std::mutex lock;
    std::vector<GreenThread *> warm; // returned last, pages still there
    std::vector<GreenThread *> cold; // pages given back
};
StackPool &stackPool() {
    static StackPool *pool = new StackPool();
    return *pool;
}

[[noreturn]] void outOfMemory(const char *detail) {
    std::fflush(stdout); // what the program printed before
    std::fprintf(stderr, "panic: out of memory%s at <unknown>:0:0\n", detail);
    endProcess(101);
}

char *mapAlignedStack() {
    constexpr size_t kSize = config::kStackAlignBytes;
    void *raw = mmap(nullptr, kSize * 2, PROT_READ | PROT_WRITE,
                     MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (raw == MAP_FAILED)
        outOfMemory("");
    auto start = reinterpret_cast<uintptr_t>(raw);
    uintptr_t aligned = (start + kSize - 1) & ~(uintptr_t)(kSize - 1);
    if (aligned > start)
        munmap(raw, aligned - start);
    if (start + kSize * 2 > aligned + kSize)
        munmap(reinterpret_cast<void *>(aligned + kSize), start + kSize * 2 - aligned - kSize);
    return reinterpret_cast<char *>(aligned);
}

GreenThread *mapThread(size_t usableBytes) {
    char *base = mapAlignedStack();
    char *guardLow = base + config::kStackRecordBytes;
    char *guardHigh = base + config::kStackAlignBytes - usableBytes;
    // Before the first write: a write into a writable reservation may bring in a huge page, whose
    // pages would stay resident in the guard region.
    if (compilerMutation() != 179 && // mutation 179: no guard region below the stack
        mprotect(guardLow, (size_t)(guardHigh - guardLow), PROT_NONE) != 0)
        // The guard splits the mapping, so this is the call that meets the kernel's limit.
        outOfMemory(": cannot map a thread stack, too many live threads for vm.max_map_count");
    madvise(base, config::kStackRecordBytes, MADV_NOHUGEPAGE);
    auto *thread = new (base) GreenThread();
    thread->magic = kThreadMagic;
    thread->stackLow = base;
    thread->stackTop = base + config::kStackAlignBytes;
    thread->usableBytes = usableBytes;
    thread->guardLow = guardLow;
    thread->guardHigh = guardHigh;
    return thread;
}

GreenThread *takePooled() {
    StackPool &pool = stackPool();
    std::lock_guard<std::mutex> lock(pool.lock);
    for (auto *list : {&pool.warm, &pool.cold}) {
        if (list->empty())
            continue;
        GreenThread *thread = list->back();
        list->pop_back();
        return thread;
    }
    return nullptr;
}

// What the next thread on a pooled record must not inherit. Not a fresh construction: a late
// unpark may be reading the atomics right now.
void resetRecord(GreenThread *thread) {
    thread->preempt = 0;
    thread->unparkToken.store(false);
    thread->worker = nullptr;
    thread->entry = nullptr;
    thread->entryWithArgument = nullptr;
    thread->argument = 0;
    thread->joiners.clear();
    thread->held.clear();
    thread->deferred.clear();
    thread->panicDeadline = 0;
    thread->group.reset();
    thread->grouped.store(false);
    thread->panicEndsThread = thread->isCallback = thread->blockingDone = false;
    thread->waitingIo = thread->ioClosed = thread->ioTimedOut = false;
    thread->blockedOn = nullptr;
    thread->spawnSite = nullptr;
    thread->received = 0;
    thread->asanFakeStack = nullptr;
    if (kAsanFibers)
        asanUnpoisonStack(thread->guardHigh, thread->usableBytes);
}

// Entered instead of the faulting frame when a stack overflowed: it runs on the top of that stack,
// whose frames are abandoned anyway (K-120/12). A panic like any other: it ends a spawned thread,
// and the program when `main` overflowed, after writing what was printed.
[[noreturn]] void overflowPanics() {
    if (kAsanFibers)
        asanUnpoisonStack(currentThread()->stackTop - 64 * 1024, 64 * 1024);
    threadHandlePanic(PANIC_STACK_OVERFLOW, nullptr, 0, 0); // returns for `main` only
    // not `rt_panic`: a debugger has reported the fault and would stop there once more
    std::fflush(stdout);
    // no place: nothing here knows which function overflowed, and none is made up
    // mutation 1171: a made-up place is printed
    std::fprintf(stderr, "panic: %s%s\n", panicMessage(PANIC_STACK_OVERFLOW),
                 compilerMutation() == 1171 ? " at <unknown>:0:0" : "");
    endProcess(101);
}

thread_local stack_t tlsPreviousStack{};
thread_local Worker *tlsWorker = nullptr; // read by the signal handler of the same OS thread

void overflowHandler(int, siginfo_t *info, void *context) {
    auto *uc = static_cast<ucontext_t *>(context);
    GreenThread *thread = tlsWorker ? tlsWorker->current.load(std::memory_order_relaxed) : nullptr;
    char *fault = static_cast<char *>(info->si_addr);
    if (thread && fault >= thread->guardLow && fault < thread->guardHigh) {
        // mutation 204: an overflow ends the program at once
        if (compilerMutation() != 204) {
            uintptr_t top = (reinterpret_cast<uintptr_t>(thread->stackTop) - 256) & ~(uintptr_t)15;
            uc->uc_mcontext.gregs[REG_RSP] = static_cast<greg_t>(top - 8);
            uc->uc_mcontext.gregs[REG_RIP] = reinterpret_cast<greg_t>(&overflowPanics);
            return;
        }
        static const char message[] = "panic: stack overflow\n";
        ssize_t ignored = write(STDERR_FILENO, message, sizeof message - 1);
        (void)ignored;
        endProcess(101);
    }
    // not ours: fault again with the default action (which restores a raw terminal first)
    signal(SIGSEGV, defaultSignalHandler());
}

} // namespace

void setWorkerOfThisOsThread(Worker *worker) { tlsWorker = worker; }
Worker *workerOfThisOsThread() { return tlsWorker; }

GreenThread *threadCreate(Isolate *isolate, size_t usableBytes) {
    if (usableBytes == 0)
        usableBytes = config::kDefaultStackBytes;
    usableBytes = std::min(usableBytes, config::kStackAlignBytes - 2 * config::kStackRecordBytes);
    GreenThread *thread = usableBytes == config::kThreadStackBytes ? takePooled() : nullptr;
    if (thread)
        resetRecord(thread);
    else
        thread = mapThread(usableBytes);
    thread->isolate = isolate;
    thread->tsanFiber = tsanNewFiber();
    thread->preempt = rt::preemptPollCounting() ? 1 : 0;
    return thread;
}

void threadDestroy(GreenThread *thread) {
    tsanDeleteFiber(thread->tsanFiber);                     // never the running one
    if (thread->usableBytes != config::kThreadStackBytes) { // only thread 1: no unpark is late
        thread->~GreenThread();
        munmap(thread, config::kStackAlignBytes);
        return;
    }
    thread->group.reset();
    // a pooled record keeps no memory: it is mapped memory, which a leak checker does not look into
    std::vector<void *>().swap(thread->held);
    std::vector<std::pair<void (*)(void *), void *>>().swap(thread->deferred);
    std::vector<std::unique_ptr<uint64_t[]>>().swap(thread->foreign.structs);
    StackPool &pool = stackPool();
    {
        std::lock_guard<std::mutex> lock(pool.lock);
        if (pool.warm.size() < config::kMaxIdleStacks) {
            pool.warm.push_back(thread);
            return;
        }
    }
    // a system call that interrupts every processor: not under the lock the spawns wait for
    madvise(thread->guardHigh, thread->usableBytes, MADV_DONTNEED);
    std::lock_guard<std::mutex> lock(pool.lock);
    pool.cold.push_back(thread);
}

void installAlternateStack() {
    static thread_local std::vector<char> alternate(64 * 1024);
    stack_t stack{};
    stack.ss_sp = alternate.data();
    stack.ss_size = alternate.size();
    sigaltstack(&stack, &tlsPreviousStack);
}

// Before a worker OS thread ends: AddressSanitizer unmaps whatever alternate stack it finds then,
// so it has to find its own again.
void restoreAlternateStack() { sigaltstack(&tlsPreviousStack, nullptr); }

void installStackOverflowHandler() {
    installAlternateStack();
    static std::once_flag once;
    std::call_once(once, [] {
        struct sigaction action{};
        action.sa_sigaction = overflowHandler;
        action.sa_flags = SA_SIGINFO | SA_ONSTACK | SA_NODEFER;
        sigemptyset(&action.sa_mask);
        sigaction(SIGSEGV, &action, nullptr);
    });
}

} // namespace saqut::rt
