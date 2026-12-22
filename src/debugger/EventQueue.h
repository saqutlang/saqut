// What the engine's tracing thread waits for: a change of a traced thread, output of the program,
// or a call of the interface. One queue, so that one thread can sleep on all of them.
#pragma once

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <sys/types.h>

namespace saqut::debugger {

struct Event {
    enum class Kind { Wait, Output, Command };
    Kind kind = Kind::Command;
    pid_t thread = 0; // Wait
    int status = 0;   // Wait: as `waitpid` gave it
    std::string text; // Output
    bool isError = false;
    std::function<void()> command;
};

class EventQueue {
  public:
    void push(Event event) {
        {
            std::lock_guard<std::mutex> lock(lock_);
            events_.push_back(std::move(event));
        }
        ready_.notify_one();
    }

    Event pop() {
        std::unique_lock<std::mutex> lock(lock_);
        ready_.wait(lock, [this] { return !events_.empty(); });
        Event event = std::move(events_.front());
        events_.pop_front();
        return event;
    }

    // The next change of a traced thread; calls and output stay queued.
    Event popWait() {
        std::unique_lock<std::mutex> lock(lock_);
        for (;;) {
            for (auto it = events_.begin(); it != events_.end(); ++it)
                if (it->kind == Event::Kind::Wait) {
                    Event event = std::move(*it);
                    events_.erase(it);
                    return event;
                }
            ready_.wait(lock);
        }
    }

    // Removes and returns the queued output, in order.
    std::deque<Event> takeOutput() {
        std::lock_guard<std::mutex> lock(lock_);
        std::deque<Event> output, rest;
        for (Event &event : events_)
            (event.kind == Event::Kind::Output ? output : rest).push_back(std::move(event));
        events_.swap(rest);
        return output;
    }

  private:
    std::mutex lock_;
    std::condition_variable ready_;
    std::deque<Event> events_;
};

} // namespace saqut::debugger
