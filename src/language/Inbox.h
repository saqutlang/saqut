// The queue between the thread that reads the client's messages and the one that handles them.
// Cancellations are noted on arrival, so they reach a request that still waits in the queue.
#pragma once

#include "support/MessageStream.h"

#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <string>
#include <thread>

namespace saqut::language {

class Inbox {
  public:
    // Starts reading; stops at the end of input or after an `exit` notification.
    void start(MessageStream &stream);
    void join();

    // The next message. With `wait`, gives up after that long. `ended` is set once the input is
    // over and everything was taken.
    std::optional<llvm::json::Value> take(std::optional<std::chrono::milliseconds> wait,
                                          bool &ended);
    // True when a change of some document is waiting.
    bool hasPendingEdit();
    // True (once) when the request with this id was cancelled.
    bool takeCancelled(const llvm::json::Value &id);

  private:
    void readAll(MessageStream &stream);

    std::mutex lock_;
    std::condition_variable arrived_;
    std::deque<llvm::json::Value> messages_;
    std::deque<std::string> cancelled_;
    bool ended_ = false;
    std::thread reader_;
};

} // namespace saqut::language
