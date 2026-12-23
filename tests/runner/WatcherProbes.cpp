// Hidden primitives for the tests of the descriptor watcher (src/runtime/watcher.h): pipes and
// socket pairs made by the test programs themselves (tests/std/watch.sqt). Only `saqut-tests`
// has them.
#include "compiler/TestPrimitives.h"
#include "runner/Tests.h"
#include "runtime/rt.h"
#include "runtime/watcher.h"

#include <chrono>
#include <cstdio>
#include <fcntl.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <thread>
#include <unistd.h>

namespace {

using saqut::rt::IoDirection;

void allowDescriptors() {
    rlimit limit{};
    if (getrlimit(RLIMIT_NOFILE, &limit) == 0 && limit.rlim_cur < limit.rlim_max) {
        limit.rlim_cur = limit.rlim_max;
        setrlimit(RLIMIT_NOFILE, &limit);
    }
}

// Two descriptors in one number: the low half is read, the high half written (a socket pair: both
// ends do both).
int64_t pairOf(const int ends[2]) { return ends[0] | (static_cast<int64_t>(ends[1]) << 32); }

extern "C" {

int64_t watchTestPipe(int64_t socket) {
    allowDescriptors();
    int ends[2];
    int made = socket ? socketpair(AF_UNIX, SOCK_STREAM, 0, ends) : pipe(ends);
    return made == 0 ? pairOf(ends) : -1;
}

// A descriptor of a regular file.
int64_t watchTestFile(int64_t) {
    std::FILE *file = std::tmpfile();
    return file ? fileno(file) : -1;
}

int64_t watchTestWaitRead(int64_t descriptor) {
    return static_cast<int64_t>(saqut::rt::waitForDescriptor(descriptor, IoDirection::Read));
}

int64_t watchTestWaitWrite(int64_t descriptor) {
    return static_cast<int64_t>(saqut::rt::waitForDescriptor(descriptor, IoDirection::Write));
}

int64_t watchTestWrite(int64_t descriptor) { return write(descriptor, "x", 1); }

// Bytes read: 0 is the end of the input.
int64_t watchTestRead(int64_t descriptor) {
    char buffer[4096];
    return read(descriptor, buffer, sizeof buffer);
}

// Writes until the descriptor takes no more; its flags are restored.
int64_t watchTestFill(int64_t descriptor) {
    int flags = fcntl(descriptor, F_GETFL);
    fcntl(descriptor, F_SETFL, flags | O_NONBLOCK);
    char buffer[4096] = {};
    int64_t total = 0;
    for (ssize_t count; (count = write(descriptor, buffer, sizeof buffer)) > 0;)
        total += count;
    fcntl(descriptor, F_SETFL, flags);
    return total;
}

// Reads all that is there without waiting.
int64_t watchTestDrain(int64_t descriptor) {
    char buffer[4096];
    int64_t total = 0;
    for (ssize_t count; (count = recv(descriptor, buffer, sizeof buffer, MSG_DONTWAIT)) > 0;)
        total += count;
    return total;
}

int64_t watchTestClose(int64_t descriptor) {
    saqut::rt::closeDescriptor(descriptor);
    return 0;
}

// An event from outside the program: a plain OS thread writes a byte after a while.
int64_t watchTestWriteLater(int64_t descriptor) {
    std::thread([descriptor] {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        ssize_t written = write(descriptor, "x", 1);
        (void)written;
    }).detach();
    return 0;
}

} // extern "C"

} // namespace

namespace saqut::driver {

void registerWatcherProbes() {
    static const struct {
        const char *name, *symbol;
        int64_t (*function)(int64_t);
    } probes[] = {
        {"__watch_pipe", "watch_test_pipe", &watchTestPipe},
        {"__watch_file", "watch_test_file", &watchTestFile},
        {"__watch_wait_read", "watch_test_wait_read", &watchTestWaitRead},
        {"__watch_wait_write", "watch_test_wait_write", &watchTestWaitWrite},
        {"__watch_write", "watch_test_write", &watchTestWrite},
        {"__watch_read", "watch_test_read", &watchTestRead},
        {"__watch_fill", "watch_test_fill", &watchTestFill},
        {"__watch_drain", "watch_test_drain", &watchTestDrain},
        {"__watch_close", "watch_test_close", &watchTestClose},
        {"__watch_write_later", "watch_test_write_later", &watchTestWriteLater},
    };
    for (const auto &probe : probes) {
        compiler::registerTestPrimitive({probe.name, probe.symbol});
        rt::registerSymbol(probe.symbol, reinterpret_cast<void *>(probe.function));
    }
}

} // namespace saqut::driver
