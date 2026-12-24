// The deadlines of the descriptor watcher (watcher.cpp), ordered by time: adding, removing and
// taking the next one cost the logarithm of their number. The watcher's lock guards it.
#pragma once

#include <cstdint>
#include <map>
#include <utility>

namespace saqut::rt {

class WatcherDeadlines {
  public:
    struct Due {
        int descriptor = -1;
        uint64_t ticket = 0;
    };

    void add(int64_t deadline, uint64_t ticket, int descriptor) {
        entries_.emplace(std::pair{deadline, ticket}, descriptor);
    }
    void remove(int64_t deadline, uint64_t ticket) { entries_.erase({deadline, ticket}); }
    void clear() { entries_.clear(); }
    // INT64_MAX: there is none.
    int64_t earliest() const {
        return entries_.empty() ? INT64_MAX : entries_.begin()->first.first;
    }
    // The timeout of `epoll_wait`: -1 for none, rounded up so that it does not wake too early.
    int millisecondsUntilEarliest(int64_t now) const {
        if (entries_.empty())
            return -1;
        int64_t left = earliest() - now;
        if (left <= 0)
            return 0;
        int64_t milliseconds = left / 1000000 + (left % 1000000 != 0);
        return milliseconds > INT32_MAX ? INT32_MAX : static_cast<int>(milliseconds);
    }
    // Takes the earliest deadline if it has passed.
    bool takeDue(int64_t now, Due &due) {
        if (earliest() > now)
            return false;
        due = {entries_.begin()->second, entries_.begin()->first.second};
        entries_.erase(entries_.begin());
        return true;
    }

  private:
    std::map<std::pair<int64_t, uint64_t>, int> entries_; // (time, ticket) -> descriptor
};

} // namespace saqut::rt
