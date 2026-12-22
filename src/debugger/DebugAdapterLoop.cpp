// `saqut dap` (DebugAdapter.h): a reader thread and the engine's events feed one loop.
#include "debugger/DebugAdapter.h"
#include "support/MessageStream.h"

#include <condition_variable>
#include <csignal>
#include <deque>
#include <fcntl.h>
#include <thread>
#include <unistd.h>

namespace saqut::debugger {

namespace {

struct Inbox {
    std::mutex lock;
    std::condition_variable changed;
    std::deque<llvm::json::Value> messages;
    bool closed = false;
};

void ignoreSignal(int) {}

} // namespace

int runDebugAdapter() {
    // stdout carries the protocol only: anything else printed in this process goes to stderr
    int protocol = fcntl(1, F_DUPFD_CLOEXEC, 3);
    if (protocol < 0 || dup2(2, 1) < 0)
        return 1;
    // a handler, not SIG_IGN: the debugged program must get the default again
    std::signal(SIGPIPE, ignoreSignal);
    // shared with the reader thread, which may still wait for input when this function returns
    auto stream = std::make_shared<MessageStream>(0, protocol);
    auto inbox = std::make_shared<Inbox>();
    bool gone = false;
    DebugAdapter adapter([&](llvm::json::Value message) { gone = gone || !stream->write(message); },
                         [](Listener &listener) { return createDebugger(listener); },
                         [inbox] {
                             std::lock_guard<std::mutex> guard(inbox->lock);
                             inbox->changed.notify_one();
                         });
    std::thread([stream, inbox] {
        while (auto message = stream->read()) {
            std::lock_guard<std::mutex> guard(inbox->lock);
            inbox->messages.push_back(std::move(*message));
            inbox->changed.notify_one();
        }
        std::lock_guard<std::mutex> guard(inbox->lock);
        inbox->closed = true;
        inbox->changed.notify_one();
    }).detach();
    while (!adapter.finished() && !gone) {
        std::optional<llvm::json::Value> message;
        {
            std::unique_lock<std::mutex> guard(inbox->lock);
            inbox->changed.wait(guard, [&] {
                return !inbox->messages.empty() || inbox->closed || adapter.hasEvents();
            });
            if (!inbox->messages.empty()) {
                message = std::move(inbox->messages.front());
                inbox->messages.pop_front();
            } else if (inbox->closed && !adapter.hasEvents())
                break;
        }
        adapter.deliverEvents();
        if (message)
            adapter.handle(*message);
    }
    return 0; // the adapter's debugger kills a program that still runs
}

} // namespace saqut::debugger
