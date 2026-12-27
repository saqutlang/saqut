// What the threads of a measured program waited for (DECISIONS.md K-179): the kinds of waiting,
// each channel and mutex, the longest waits and the busiest second. Bounded in memory. `Waits`
// is filled under the lab's lock; the counters of an object are atomic and need none.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace saqut::rt::lab {

enum class WaitKind : uint8_t {
    ChannelSend,
    ChannelReceive,
    Mutex,
    Sleep,
    Join,
    AllThreads, // `main` waiting for the threads it spawned
    Yield,
    Preempted,
    Network,
    Blocking, // files, processes and other calls made on their behalf
    Other,
};
inline constexpr size_t kWaitKinds = static_cast<size_t>(WaitKind::Other) + 1;
const char *waitKindName(WaitKind kind);
// The kind of a runtime operation, by the name the report gives it.
WaitKind waitKindOf(const std::string &operation);

// Where something happened: "file:line\tfunction", a constant string of the program; null: not
// known. Two places are the same when their pointers are.
using Site = const char *;
// "produce  x.sqt:12", with " via openssl:101" when the site has a third part.
std::string placeText(Site site);

struct SiteTimes {
    Site site;
    uint64_t times, ticks;
};

struct WaitTimes {
    uint64_t times = 0, ticks = 0;
    std::vector<SiteTimes> sites; // the first kMostSites places
    void add(Site site, uint64_t duration);
    void add(const WaitTimes &other);
};
inline constexpr size_t kMostSites = 16;

// What was waited for at one channel or mutex.
struct ObjectWaits {
    WaitTimes senders, receivers; // of a mutex: `senders` are the threads that wanted the lock
    uint64_t longestHeld = 0;     // ticks
    Site longestHolder = nullptr;
    void held(Site site, uint64_t duration);
};

inline constexpr size_t kChannelSeconds = 61; // the current one and the longest window

// The waits at one channel that ended in one second; [0] to send, [1] to receive.
struct ChannelSecond {
    std::atomic<uint64_t> second{0}, waits[2]{}, ticks[2]{};
};

// A thread that is parked inside an operation of a channel.
struct Parked {
    const void *recorder;
    bool receiving;
    Site place;
    uint64_t since; // ticks, without the time it was awake in between
};

// A channel or a mutex.
struct Object {
    bool channel = true;
    size_t number = 0; // 0: stands for all beyond the limit
    Site created = nullptr;
    int64_t capacity = 0;
    std::atomic<bool> fed{false}; // a channel with a source is not sent to
    std::atomic<uint64_t> sends{0}, receives{0}, values{0}, mostHeld{0}, locks{0};
    ObjectWaits waited;            // filled when the shards are joined
    mutable std::mutex parkedLock; // for the next
    std::vector<Parked> parked;
    std::unique_ptr<ChannelSecond[]> seconds;
};

struct Wait {
    WaitKind kind;
    Object *object; // null: not a channel or a mutex
    Site site;
    uint64_t start, duration;  // ticks
    const std::string *thread; // the thread's origin
    bool unfinished;           // the program ended during it
};

inline constexpr size_t kMostLongest = 30;

struct ListedWait {
    Wait wait;
    std::string thread;
};

// The waits seen by one OS thread. Each has its own, so that no wait takes a lock that the other
// workers take: the report would measure the lab instead of the program.
struct WaitShard {
    WaitTimes kinds[kWaitKinds];
    std::unordered_map<Object *, ObjectWaits> objects;
    std::vector<ListedWait> longest; // a heap with the shortest first
    void record(const Wait &wait, uint64_t leastListed);
    void list(const ListedWait &wait);
};

class Waits {
  public:
    static constexpr size_t kMostObjects = 1000;
    static constexpr size_t kSeconds = 600; // kept one by one, for a window over the last ones

    // Not from two threads at once.
    Object *newObject(bool channel, Site created, int64_t capacity);
    // `second`: since the start, of the end of the wait; `perSecond`: ticks. From any thread.
    void count(const Wait &wait, uint64_t second, double perSecond);
    // Joins what one OS thread saw.
    void absorb(const WaitShard &shard);
    void write(std::FILE *out, uint64_t startTicks, double ticksPerMillisecond) const;
    // Of the waits that ended in the seconds `first` to `last`, by kind. From any thread.
    void window(uint64_t first, uint64_t last, uint64_t (&times)[kWaitKinds],
                uint64_t (&ticks)[kWaitKinds]) const;
    const std::deque<Object> &objects() const { return objects_; }

    uint64_t leastListed = 0; // ticks: shorter waits are counted but not listed among the longest

  private:
    struct Second {
        std::atomic<uint64_t> second{0}, ticks{0}, waits{0};
        std::atomic<uint64_t> kindTicks[kWaitKinds]{}, kindWaits[kWaitKinds]{};
    };
    void addToSecond(const Wait &wait, uint64_t second, uint64_t duration, uint64_t ended);
    void writeKinds(std::FILE *out, double rate) const;
    void writeChannels(std::FILE *out, double rate) const;
    void writeMutexes(std::FILE *out, double rate) const;
    void writeLongest(std::FILE *out, uint64_t startTicks, double rate) const;

    WaitShard all_;
    std::deque<Object> objects_;
    Object others_[2]; // channels and mutexes beyond the limit
    std::vector<Second> seconds_ = std::vector<Second>(kSeconds);
    std::atomic<uint64_t> busiestSecond_{0}, busiestTicks_{0}, busiestWaits_{0};
};

} // namespace saqut::rt::lab
