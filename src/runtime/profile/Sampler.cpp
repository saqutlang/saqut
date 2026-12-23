// The signal handler (runtime/profile/Sampler.h). It only reads registers and the running stack and
// writes into the mapped buffer: no allocation, no lock, no library call, so errno stays as it was.
#include "runtime/profile/Sampler.h"

#include "runtime/scheduler.h"
#include "support/CompilerMutation.h"
#include "support/ProfileFormat.h"

#include <fcntl.h>
#include <link.h>
#include <sys/mman.h>
#include <ucontext.h>
#include <unistd.h>

namespace saqut::rt::sampler {

namespace {

using profile::Sample;
using profile::SampleHeader;

SampleHeader *gHeader = nullptr;
Sample *gSamples = nullptr;
struct sigaction gProgramAction{};

thread_local uintptr_t tlsStackLow = 0;
thread_local uintptr_t tlsStackHigh = 0;

// The end of the stack `sp` is on, 0 when it is on none that is known (in the middle of a switch).
uintptr_t stackEnd(uintptr_t sp) {
    if (Worker *worker = workerOfThisOsThread())
        if (GreenThread *thread = worker->current.load(std::memory_order_relaxed)) {
            auto low = reinterpret_cast<uintptr_t>(thread->guardHigh);
            auto high = reinterpret_cast<uintptr_t>(thread->stackTop);
            if (sp >= low && sp < high)
                return high;
        }
    return sp >= tlsStackLow && sp < tlsStackHigh ? tlsStackHigh : 0;
}

// The two readers below look at raw stack words, the guard words of a sanitizer among them.
#define SAQUT_READS_RAW_STACK __attribute__((no_sanitize("address", "thread")))

// The chain of frame pointers, each one checked against the stack before it is read.
SAQUT_READS_RAW_STACK void walkFrames(Sample &sample, uintptr_t fp, uintptr_t sp, uintptr_t end) {
    int count = 0;
    // mutation 511: the callers are not recorded
    while (compilerMutation() != 511 && count < profile::kMaxFrames && fp >= sp && fp <= end - 16 &&
           (fp & 7) == 0) {
        auto *frame = reinterpret_cast<const uintptr_t *>(fp);
        sample.frames[count++] = frame[1];
        if (frame[0] <= fp)
            break;
        fp = frame[0];
    }
    sample.frameCount = static_cast<uint16_t>(count);
}

// A function of libc or libgcc keeps no frame: its caller is only found among the words above the
// stack pointer.
SAQUT_READS_RAW_STACK void scanStack(Sample &sample, uintptr_t sp, uintptr_t end) {
    int count = 0;
    uintptr_t limit = end - sp > 2048 ? sp + 2048 : end;
    for (uintptr_t at = (sp + 7) & ~uintptr_t{7};
         at + 8 <= limit && count < profile::kMaxCandidates; at += 8) {
        uintptr_t word = *reinterpret_cast<const uintptr_t *>(at);
        if (word >= gHeader->textLow && word < gHeader->textHigh)
            sample.candidates[count++] = word;
    }
    // mutation 512: no candidates
    sample.candidateCount = compilerMutation() == 512 ? 0 : static_cast<uint16_t>(count);
}

void record(const ucontext_t &context, uint32_t weight) {
    uint64_t index = gHeader->next.fetch_add(1, std::memory_order_relaxed);
    if (index >= gHeader->capacity)
        return;
    Sample &sample = gSamples[index];
    const greg_t *registers = context.uc_mcontext.gregs;
    auto sp = static_cast<uintptr_t>(registers[REG_RSP]);
    sample.pc = static_cast<uint64_t>(registers[REG_RIP]);
    sample.frameCount = sample.candidateCount = 0;
    if (uintptr_t end = stackEnd(sp)) {
        walkFrames(sample, static_cast<uintptr_t>(registers[REG_RBP]), sp, end);
        scanStack(sample, sp, end);
    }
    sample.weight.store(weight, std::memory_order_release);
}

void onSignal(int number, siginfo_t *info, void *context) {
    if (info->si_code != SI_TIMER) { // somebody sent the signal: it is the program's
        if (gProgramAction.sa_handler != SIG_DFL && gProgramAction.sa_handler != SIG_IGN) {
            if (gProgramAction.sa_flags & SA_SIGINFO)
                gProgramAction.sa_sigaction(number, info, context);
            else
                gProgramAction.sa_handler(number);
        }
        return;
    }
    record(*static_cast<const ucontext_t *>(context), 1 + static_cast<uint32_t>(info->si_overrun));
}

// The first object of the list is the executable.
int findCode(dl_phdr_info *object, size_t, void *raw) {
    auto *header = static_cast<SampleHeader *>(raw);
    header->loadBase = object->dlpi_addr;
    for (int i = 0; i < object->dlpi_phnum; ++i) {
        const auto &segment = object->dlpi_phdr[i];
        if (segment.p_type == PT_LOAD && (segment.p_flags & PF_X)) {
            header->textLow = object->dlpi_addr + segment.p_vaddr;
            header->textHigh = header->textLow + segment.p_memsz;
        }
    }
    return 1;
}

} // namespace

extern "C" int __real_sigaction(int, const struct sigaction *, struct sigaction *);

bool open(const char *path) {
    compilerMutation(); // the test switch is read here, not first in the signal handler
    constexpr size_t kBytes = sizeof(SampleHeader) + profile::kSampleCapacity * sizeof(Sample);
    // exclusive: a program that starts itself must not truncate the buffer of its parent
    int file = ::open(path, O_RDWR | O_CREAT | O_EXCL | O_CLOEXEC, 0600);
    if (file < 0)
        return false;
    void *memory = MAP_FAILED;
    if (ftruncate(file, static_cast<off_t>(kBytes)) == 0)
        memory = mmap(nullptr, kBytes, PROT_READ | PROT_WRITE, MAP_SHARED, file, 0);
    close(file);
    if (memory == MAP_FAILED)
        return false;
    gHeader = static_cast<SampleHeader *>(memory);
    gSamples = reinterpret_cast<Sample *>(gHeader + 1);
    gHeader->capacity = profile::kSampleCapacity;
    dl_iterate_phdr(findCode, gHeader);
    struct sigaction action{};
    action.sa_sigaction = onSignal;
    // on the alternate stack: the stack of a green thread is small
    action.sa_flags = SA_SIGINFO | SA_RESTART | SA_ONSTACK;
    sigfillset(&action.sa_mask);
    if (__real_sigaction(profileSignal(), &action, nullptr) != 0) {
        gHeader = nullptr;
        return false;
    }
    gHeader->magic = profile::kSampleMagic;
    return true;
}

bool active() { return gHeader != nullptr; }

void setOsStack(const void *low, size_t size) {
    tlsStackLow = reinterpret_cast<uintptr_t>(low);
    tlsStackHigh = tlsStackLow + size;
}

void countThreadFailure() { gHeader->threadFailures.fetch_add(1, std::memory_order_relaxed); }

struct sigaction &programAction() { return gProgramAction; }

} // namespace saqut::rt::sampler
