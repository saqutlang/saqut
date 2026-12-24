// Hidden primitives for the tests of `net` (tests/std/netprobe.sqt): names that need no network and
// a port that never answers. Only `saqut-tests` has them.
#include "compiler/TestPrimitives.h"
#include "runner/Tests.h"
#include "runtime/net_resolve.h"
#include "runtime/rt.h"

#include <arpa/inet.h>
#include <chrono>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

namespace {

int addressOf(const char *text, const char *port, const addrinfo *hints, addrinfo **found) {
    addrinfo numeric = *hints;
    numeric.ai_flags = AI_NUMERICHOST;
    return getaddrinfo(text, port, &numeric, found);
}

int fakeLookup(const char *host, const char *port, const addrinfo *hints, addrinfo **found) {
    if (std::strcmp(host, "slow.test") == 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1500));
        return addressOf("127.0.0.1", port, hints, found);
    }
    if (std::strcmp(host, "fail.test") == 0)
        return EAI_NONAME;
    if (std::strcmp(host, "multi.test") == 0) {
        addrinfo *second = nullptr;
        if (int failure = addressOf("127.0.0.2", port, hints, found))
            return failure;
        if (int failure = addressOf("127.0.0.1", port, hints, &second))
            return failure;
        (*found)->ai_next = second; // glibc frees a list entry by entry
        return 0;
    }
    return EAI_FAIL; // the tests never ask a real name server
}

extern "C" {

int64_t netTestFakeNames(int64_t) {
    saqut::rt::replaceLookupForTest(fakeLookup);
    return 0;
}

int64_t netTestInheritable(int64_t) {
    int64_t count = 0;
    for (int descriptor = 3; descriptor < 1024; ++descriptor) {
        struct stat status{};
        if (fstat(descriptor, &status) == 0 && S_ISSOCK(status.st_mode) &&
            (fcntl(descriptor, F_GETFD) & FD_CLOEXEC) == 0)
            ++count;
    }
    return count;
}

int64_t netTestDeafPort(int64_t) {
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    socklen_t size = sizeof address;
    int listener = socket(AF_INET, SOCK_STREAM, 0);
    if (listener < 0 || bind(listener, reinterpret_cast<sockaddr *>(&address), size) != 0 ||
        listen(listener, 0) != 0 ||
        getsockname(listener, reinterpret_cast<sockaddr *>(&address), &size) != 0)
        return -1;
    for (int i = 0; i < 4; ++i) { // the first fills the queue, the rest wait in vain
        int filler = socket(AF_INET, SOCK_STREAM | SOCK_NONBLOCK, 0);
        if (filler >= 0 && connect(filler, reinterpret_cast<sockaddr *>(&address), size) != 0)
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
    return ntohs(address.sin_port);
}

} // extern "C"

} // namespace

namespace saqut::driver {

void registerNetProbes() {
    static const struct {
        const char *name, *symbol;
        int64_t (*function)(int64_t);
    } probes[] = {
        {"__net_fake_names", "net_test_fake_names", &netTestFakeNames},
        {"__net_inheritable", "net_test_inheritable", &netTestInheritable},
        {"__net_deaf_port", "net_test_deaf_port", &netTestDeafPort},
    };
    for (const auto &probe : probes) {
        compiler::registerTestPrimitive({probe.name, probe.symbol});
        rt::registerSymbol(probe.symbol, reinterpret_cast<void *>(probe.function));
    }
}

} // namespace saqut::driver
