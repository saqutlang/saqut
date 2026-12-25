// The resolver pool (net_resolve.h): kResolverThreads detached threads and one queue. A query and
// its caller share the request; the eventfd in it belongs to the caller, who alone closes it.
#include "runtime/ffi.h"
#include "runtime/net_resolve.h"

#include "runtime/abandon.h"
#include "runtime/config.h"
#include "runtime/watcher.h"
#include "support/CompilerMutation.h"

#include <cerrno>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <netinet/in.h>
#include <sys/eventfd.h>
#include <thread>
#include <unistd.h>

namespace saqut::rt {

namespace {

struct Request : Abandonable {
    // The caller died while it waited: the eventfd goes, and the answer finds nobody.
    void abandon() override {
        std::lock_guard<std::mutex> guard(lock);
        if (done >= 0)
            closeDescriptor(done);
        done = -1;
    }

    std::string host;
    int port = 0;
    std::mutex lock; // guards the rest
    int done = -1;   // the caller's eventfd; -1: nobody waits any more
    bool answered = false;
    int failure = 0; // of `getaddrinfo`
    int systemError = 0;
    std::vector<SocketAddress> addresses;
};

struct Resolver {
    std::mutex mutex;
    std::condition_variable queued;
    std::deque<std::shared_ptr<Request>> requests;
    size_t started = 0;
    LookupFunction lookup = getaddrinfo;
};
Resolver &resolver() { // never destroyed: a query may still run when the process exits
    static Resolver *instance = new Resolver();
    return *instance;
}

void answer(Request &request, LookupFunction lookup) {
    addrinfo hints{}, *found = nullptr;
    hints.ai_socktype = SOCK_STREAM;
    std::string port = std::to_string(request.port);
    int failure = lookup(request.host.c_str(), port.c_str(), &hints, &found);
    int systemError = errno;
    std::lock_guard<std::mutex> lock(request.lock);
    request.answered = true;
    request.failure = failure;
    request.systemError = systemError;
    for (addrinfo *entry = found; entry; entry = entry->ai_next) {
        SocketAddress address;
        std::memcpy(&address.storage, entry->ai_addr, entry->ai_addrlen);
        address.size = entry->ai_addrlen;
        request.addresses.push_back(address);
    }
    if (found)
        freeaddrinfo(found);
    if (request.done >= 0) {
        uint64_t one = 1;
        ssize_t rung = write(request.done, &one, sizeof one);
        (void)rung;
    }
}

void resolverThread() {
    for (;;) {
        std::shared_ptr<Request> request;
        LookupFunction lookup;
        {
            std::unique_lock<std::mutex> lock(resolver().mutex);
            resolver().queued.wait(lock, [] { return !resolver().requests.empty(); });
            request = resolver().requests.front();
            resolver().requests.pop_front();
            lookup = resolver().lookup;
        }
        {
            std::lock_guard<std::mutex> lock(request->lock);
            if (request->done < 0)
                continue; // its caller left while it was queued
        }
        answer(*request, lookup);
    }
}

void submit(const std::shared_ptr<Request> &request) {
    std::lock_guard<std::mutex> lock(resolver().mutex);
    for (; resolver().started < config::kResolverThreads; ++resolver().started)
        std::thread(resolverThread).detach();
    resolver().requests.push_back(request);
    resolver().queued.notify_one();
}

} // namespace

void replaceLookupForTest(LookupFunction lookup) {
    std::lock_guard<std::mutex> lock(resolver().mutex);
    resolver().lookup = lookup;
}

bool resolveHost(const std::string &host, int port, int64_t deadline,
                 std::vector<SocketAddress> &addresses, std::string &why) {
    auto request = std::make_shared<Request>();
    request->host = host;
    request->port = port;
    request->done = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    if (request->done < 0) {
        why = errorText(errno);
        return false;
    }
    // mutation 814: the lookup is not bounded by the timeout
    if (compilerMutation() == 814)
        deadline = kNoDeadline;
    AbandonGuard guard(request);
    WaitResult armed = armDescriptor(request->done, IoDirection::Read, deadline);
    submit(request);
    WaitResult waited = armed == WaitResult::Ready ? awaitDescriptor() : armed;
    std::lock_guard<std::mutex> lock(request->lock);
    closeDescriptor(request->done);
    request->done = -1;
    if (!request->answered) {
        why = waited == WaitResult::TimedOut ? failedBecause(kErrorTimedOut, "timed out")
                                             : "the name cannot be waited for";
        return false;
    }
    if (request->failure != 0) {
        why = request->failure == EAI_SYSTEM ? errorText(request->systemError)
                                             : failedBecause(kErrorNoHost, gai_strerror(request->failure));
        return false;
    }
    addresses = std::move(request->addresses);
    return true;
}

} // namespace saqut::rt
