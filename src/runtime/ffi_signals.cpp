// `signals(numbers)` of std/process.sqt: the handler writes the number of the signal into a pipe, a
// channel reads it. A pipe, once made, stays for the next subscriber: a handler that runs late
// can then never write into a descriptor that means something else.
#include "ForeignPrototypes.h"
#include "runtime/channel.h"
#include "runtime/ffi.h"
#include "runtime/heap.h"
#include "runtime/pipe_source.h"
#include "runtime/rt.h"
#include "runtime/terminal_mode.h"
#include "support/CompilerMutation.h"

#include <atomic>
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <mutex>
#include <unistd.h>

namespace saqut::rt {

namespace {

constexpr int kSlots = 64;   // subscribers at one time, a bit each in `deliver`
constexpr int kSignals = 64; // signal numbers are 1 to 64

struct Slot {
    std::atomic<uint64_t> mask{0}; // 0: free
    std::atomic<int> write{-1};
    int read = -1;
};
Slot gSlots[kSlots];
// `signalHandlerLock` guards the subscriptions below.
int gListeners[kSignals + 1];
struct sigaction gBefore[kSignals + 1];

uint64_t bit(int number) { return uint64_t{1} << (number - 1); }

// The receivers are chosen before the first of them is woken: a program that subscribes again once
// it has the signal would otherwise get the same signal a second time.
void deliver(int number) {
    int saved = errno;
    uint64_t receivers = 0;
    for (int i = 0; i < kSlots; ++i)
        if (gSlots[i].mask.load() & bit(number))
            receivers |= uint64_t{1} << i;
    for (int i = 0; i < kSlots; ++i)
        if ((receivers >> i & 1) != 0 && (gSlots[i].mask.load() & bit(number)) != 0) {
            char byte = static_cast<char>(number);
            // a full pipe already tells that there are signals
            [[maybe_unused]] ssize_t written = write(gSlots[i].write.load(), &byte, 1);
        }
    errno = saved;
}

// What cannot be caught, and what means that the program itself is broken.
bool allowed(int number) {
    switch (number) {
    case SIGKILL:
    case SIGSTOP:
    case SIGSEGV:
    case SIGBUS:
    case SIGFPE:
    case SIGILL:
        return false;
    default: // the two signals below SIGRTMIN belong to the C library
        return number >= 1 && number <= kSignals && (number < 32 || number >= SIGRTMIN);
    }
}

void unsubscribe(Slot &slot) {
    std::lock_guard<std::mutex> lock(signalHandlerLock());
    uint64_t mask = slot.mask.exchange(0);
    for (int number = 1; number <= kSignals; ++number)
        // mutation 412: the handler stays, the signal keeps being swallowed
        if ((mask & bit(number)) && --gListeners[number] == 0 && compilerMutation() != 412)
            sigaction(number, &gBefore[number], nullptr);
    // what was put back may be a default from before raw mode was first used
    if (compilerMutation() != 906) // mutation 906: it stays unguarded
        guardTerminalSignals();
}

// A free slot listening to `mask`, its read end in `read`; 0 or the error.
int subscribe(uint64_t mask, Slot *&taken, int &read) {
    std::lock_guard<std::mutex> lock(signalHandlerLock());
    for (Slot &slot : gSlots) {
        if (slot.mask.load() != 0)
            continue;
        if (slot.read < 0) {
            int ends[2];
            if (pipe2(ends, O_CLOEXEC | O_NONBLOCK) != 0)
                return errno;
            for (int &end : ends)
                if (end <= 2) {
                    int moved = fcntl(end, F_DUPFD_CLOEXEC, 3);
                    close(end);
                    end = moved;
                }
            slot.read = ends[0];
            slot.write.store(ends[1]);
        }
        char old[64];
        while (::read(slot.read, old, sizeof old) > 0) { // of the subscriber before
        }
        read = fcntl(slot.read, F_DUPFD_CLOEXEC, 3);
        if (read < 0)
            return errno;
        slot.mask.store(mask);
        for (int number = 1; number <= kSignals; ++number) {
            if (!(mask & bit(number)) || gListeners[number]++ != 0)
                continue;
            struct sigaction action{};
            action.sa_handler = deliver;
            action.sa_flags = SA_RESTART | SA_ONSTACK;
            sigaction(number, &action, &gBefore[number]);
        }
        taken = &slot;
        return 0;
    }
    return EMFILE;
}

class Signals final : public PipeSource {
  public:
    Signals(int descriptor, Slot &slot) : PipeSource(descriptor), slot_(slot) {}
    ~Signals() override { Signals::stop(); }
    void stop() override {
        if (!stopped_.exchange(true))
            unsubscribe(slot_);
        PipeSource::stop();
    }

  private:
    int64_t make(const char *bytes, size_t) override {
        return static_cast<unsigned char>(bytes[0]);
    }
    size_t limit() const override { return 1; }

    Slot &slot_;
    std::atomic<bool> stopped_{false};
};

} // namespace

extern "C" {

// `numbers` is an `int[]`, `channel` a new `channel<int>`.
bool rt_process_signals(void *numbers, void *channel) {
    stackHeadroom();
    auto *array = static_cast<ArrayHeader *>(numbers);
    uint64_t mask = 0;
    int error = array->len == 0 ? EINVAL : 0;
    for (int64_t i = 0; i < array->len && error == 0; ++i) {
        int number = static_cast<const int32_t *>(array->data)[i];
        if (allowed(number))
            mask |= bit(number);
        else
            error = EINVAL;
    }
    Slot *slot = nullptr;
    int read = -1;
    if (error == 0)
        error = subscribe(mask, slot, read);
    if (error == 0)
        static_cast<Channel *>(static_cast<Handle *>(channel))->source = new Signals(read, *slot);
    setForeignError(error);
    return error == 0;
}

} // extern "C"

} // namespace saqut::rt
