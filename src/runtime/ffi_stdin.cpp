// The body of std/stdin.sqt (DECISIONS.md K-129, K-132). One buffer for the process, so lines are
// never split between threads. A pipe or a terminal is waited for in the descriptor watcher and
// read only when `poll` says so; a file is read by the blocking pool (epoll cannot watch it). The
// flags of descriptor 0 are never changed: a shell and other processes share it.
#include "ForeignPrototypes.h"

#include "runtime/RuntimeFunctions.h"
#include "runtime/blocking.h"
#include "runtime/heap.h"
#include "runtime/rt.h"
#include "runtime/watcher.h"
#include "support/CompilerMutation.h"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <poll.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace saqut::rt {

namespace {

constexpr int kInput = 0;
constexpr size_t kChunk = 65536;
enum Mode { kLine = 0, kAll = 1 };

// Never destroyed: a pool thread may still read when the process exits.
struct Input {
    std::mutex mutex;
    std::string buffer; // [start, size) is not handed out yet
    size_t start = 0;
    size_t scanned = 0; // no `\n` in [start, scanned)
    bool ended = false; // end of input was seen; it stays
};
Input &input() {
    static Input *instance = new Input();
    return *instance;
}

// Under the lock: true when the request can be answered; `status` is 0 (data in `taken`) or 1.
bool take(Input &state, int mode, std::string &taken, int &status) {
    size_t length, consumed;
    if (mode == kLine) {
        size_t newline = state.buffer.find('\n', state.scanned);
        if (newline != std::string::npos) {
            length = newline - state.start;
            consumed = length + 1;
        } else {
            state.scanned = state.buffer.size();
            if (!state.ended)
                return false;
            length = consumed = state.buffer.size() - state.start;
            if (compilerMutation() == 374) // mutation 374: a last line without `\n` is lost
                length = 0, state.buffer.resize(state.start), consumed = 0;
        }
    } else {
        if (!state.ended)
            return false;
        length = consumed = state.buffer.size() - state.start;
    }
    // the end of the input: nothing left (an empty line has its `\n`)
    status = consumed == 0 ? 1 : 0;
    taken.assign(state.buffer, state.start, length);
    state.start += consumed;
    if (state.scanned < state.start)
        state.scanned = state.start;
    if (state.start > state.buffer.size() / 2) { // keep the buffer from growing without end
        state.buffer.erase(0, state.start);
        state.scanned -= state.start;
        state.start = 0;
    }
    return true;
}

// Under the lock: one `read`; 0, or the error number.
int fill(Input &state) {
    size_t size = state.buffer.size();
    state.buffer.resize(size + kChunk);
    ssize_t count = read(kInput, state.buffer.data() + size, kChunk);
    int error = count < 0 ? errno : 0;
    state.buffer.resize(size + (count > 0 ? static_cast<size_t>(count) : 0));
    if (count == 0)
        state.ended = true;
    // another reader of the same pipe or terminal was faster, or a signal
    if (error == EAGAIN || error == EINTR)
        error = 0;
    return error;
}

struct FileRead : BlockingJob {
    int error = 0;
    void run() override {
        std::lock_guard<std::mutex> lock(input().mutex);
        if (!input().ended)
            error = fill(input());
    }
};

// Under the lock, which it releases: brings more input or parks until there may be some.
// 0, or the error number.
int more(Input &state, std::unique_lock<std::mutex> &lock) {
    struct stat kind{};
    if (fstat(kInput, &kind) != 0)
        return errno;
    if (!S_ISREG(kind.st_mode) && !S_ISBLK(kind.st_mode)) {
        pollfd ready{kInput, POLLIN, 0};
        if (poll(&ready, 1, 0) != 0) {
            int error = ready.revents & POLLNVAL ? EBADF : fill(state);
            lock.unlock();
            // a reader that armed after this data arrived gets no event once it is read
            wakeWaiters(kInput);
            rt_yield(); // an input that is always ready must not keep the worker to itself
            return error;
        }
        WaitResult armed = armDescriptor(kInput, IoDirection::Read);
        if (armed == WaitResult::Ready) {
            lock.unlock();
            awaitDescriptor();
            return 0;
        }
        if (armed != WaitResult::NotPollable)
            return EBADF;
    }
    lock.unlock();
    auto job = std::make_shared<FileRead>();
    runBlocking(job);
    return job->error;
}

} // namespace

extern "C" int32_t rt_stdin_read(int32_t mode, void *data) {
    stackHeadroom();
    std::fflush(stdout); // a prompt printed before is seen before the program waits
    std::string taken;
    int status = 0;
    for (;;) {
        std::unique_lock<std::mutex> lock(input().mutex);
        if (take(input(), mode, taken, status))
            break;
        if (int error = more(input(), lock))
            return -error;
    }
    if (!taken.empty()) {
        rt_array_reserve(data, static_cast<int64_t>(taken.size()));
        auto *array = static_cast<ArrayHeader *>(data);
        std::memcpy(array->data, taken.data(), taken.size());
        array->len = static_cast<int64_t>(taken.size());
    }
    return status;
}

} // namespace saqut::rt
