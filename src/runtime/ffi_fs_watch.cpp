// `watch` of std/fs.sqt: an inotify descriptor behind a `channel<FileChange>`. Events are read only
// when the program receives, and the waiting thread parks in the descriptor watcher. What the
// kernel could not queue is reported as an `Overflow` change, never dropped silently.
#include "ForeignPrototypes.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/channel.h"
#include "runtime/ffi.h"
#include "runtime/heap.h"
#include "runtime/resources.h"
#include "runtime/rt.h"
#include "runtime/sources.h"
#include "runtime/watcher.h"
#include "support/CompilerMutation.h"

#include <cerrno>
#include <cstring>
#include <deque>
#include <mutex>
#include <string>
#include <sys/inotify.h>
#include <unistd.h>

namespace saqut::rt {

namespace {

// The order of `FileChangeKind` in std/fs.sqt.
enum ChangeKind : int32_t { kCreated, kChanged, kRemoved, kRenamed, kOverflow };

constexpr uint32_t kEvents = IN_CREATE | IN_MODIFY | IN_ATTRIB | IN_DELETE | IN_MOVED_FROM |
                             IN_MOVED_TO | IN_DELETE_SELF | IN_MOVE_SELF;
constexpr int kReadsAtOnce = 64; // a writer that never stops must not keep `receive` reading

struct Change {
    std::string path, oldPath; // `oldPath` only for `kRenamed`
    ChangeKind kind;
};

class Watch final : public ChannelSource {
  public:
    Watch(int descriptor, std::string root, const TypeDesc *desc)
        : descriptor_(descriptor), root_(std::move(root)), desc_(desc) {}
    ~Watch() override {
        sourceRemove(id);
        Watch::stop();
    }
    Watch(const Watch &) = delete;
    Watch &operator=(const Watch &) = delete;

    int64_t id = 0; // sources.h

    bool pull(int64_t &value) override {
        rt_yield(); // events that never stop must not keep the worker to itself
        Change change;
        for (;;) {
            {
                std::lock_guard<std::mutex> lock(lock_);
                if (stopped_)
                    return false;
                if (changes_.empty() && !over_ && !read())
                    return false;
                if (!changes_.empty()) {
                    change = std::move(changes_.front());
                    changes_.pop_front();
                    break;
                }
                if (over_) { // the watched path is gone: the channel ends
                    closeAll();
                    return false;
                }
                if (armDescriptor(descriptor_, IoDirection::Read) != WaitResult::Ready)
                    return false;
            }
            awaitDescriptor();
        }
        value = reinterpret_cast<int64_t>(make(change));
        return true;
    }

    void stop() override {
        std::lock_guard<std::mutex> lock(lock_);
        stopped_ = true;
        closeAll();
    }

  private:
    void closeAll() {
        if (descriptor_ >= 0)
            closeDescriptor(descriptor_);
        descriptor_ = -1;
        changes_.clear();
    }

    // Under the lock: turns what the kernel has queued into changes; false when it cannot be read.
    bool read() {
        if (descriptor_ < 0)
            return false;
        std::string bytes;
        alignas(inotify_event) char buffer[4096];
        for (int i = 0; i < kReadsAtOnce; ++i) {
            ssize_t got = ::read(descriptor_, buffer, sizeof buffer);
            if (got < 0 && errno == EINTR)
                continue;
            if (got <= 0) {
                if (got < 0 && errno != EAGAIN && bytes.empty())
                    return false;
                break;
            }
            bytes.append(buffer, static_cast<size_t>(got));
        }
        convert(bytes);
        return true;
    }

    void convert(const std::string &bytes) {
        struct Event {
            uint32_t mask, cookie;
            std::string name;
            bool used;
        };
        std::deque<Event> events;
        for (size_t at = 0; at + sizeof(inotify_event) <= bytes.size();) {
            inotify_event head; // the fixed part; the name follows it in the bytes
            std::memcpy(&head, bytes.data() + at, sizeof(inotify_event));
            Event event{head.mask, head.cookie, {}, false};
            if (head.len > 0)
                event.name = bytes.data() + at + sizeof(inotify_event);
            at += sizeof(inotify_event) + head.len;
            events.push_back(std::move(event));
        }
        for (size_t i = 0; i < events.size(); ++i) {
            const Event &event = events[i];
            if (event.used)
                continue;
            uint32_t mask = event.mask;
            std::string path = event.name.empty() ? root_ : inside(event.name);
            if (mask & IN_Q_OVERFLOW) {
                if (compilerMutation() != 946) // mutation 946: lost events are not reported
                    changes_.push_back({root_, "", kOverflow});
            } else if (mask & IN_MOVED_FROM) {
                size_t to = i + 1;
                while (to < events.size() &&
                       !((events[to].mask & IN_MOVED_TO) && events[to].cookie == event.cookie))
                    ++to;
                // mutation 947: the two halves of a rename are reported apart
                if (to < events.size() && compilerMutation() != 947) {
                    events[to].used = true;
                    changes_.push_back({inside(events[to].name), path, kRenamed});
                } else { // moved out of the directory
                    changes_.push_back({path, "", kRemoved});
                }
            } else if (mask & (IN_CREATE | IN_MOVED_TO)) {
                changes_.push_back({path, "", kCreated});
            } else if (mask & (IN_MODIFY | IN_ATTRIB)) {
                changes_.push_back({path, "", kChanged});
            } else if (mask & IN_DELETE) {
                changes_.push_back({path, "", kRemoved});
            } else if (mask & (IN_DELETE_SELF | IN_MOVE_SELF)) {
                changes_.push_back({root_, "", kRemoved});
                over_ = true;
            } else if (mask & (IN_IGNORED | IN_UNMOUNT)) {
                over_ = true;
            }
        }
    }

    std::string inside(const std::string &name) const {
        return root_.back() == '/' ? root_ + name : root_ + "/" + name;
    }

    // A `FileChange` object: path, oldPath (`opt<string>`), kind.
    void *make(const Change &change) {
        auto *object = static_cast<char *>(rt_new(desc_, desc_->size));
        const FieldDesc *fields = desc_->fields;
        *reinterpret_cast<void **>(object + fields[0].offset) = makeString(change.path);
        *reinterpret_cast<void **>(object + fields[1].offset) =
            change.kind == kRenamed ? makeString(change.oldPath) : nullptr;
        int32_t kind = change.kind;
        std::memcpy(object + fields[2].offset, &kind, sizeof kind);
        return object;
    }

    std::mutex lock_;
    int descriptor_;
    bool stopped_ = false;
    bool over_ = false; // no more events will come
    std::deque<Change> changes_;
    const std::string root_;
    const TypeDesc *const desc_;
};

} // namespace

extern "C" {

// `channel` is a new `channel<FileChange>`, `sample` a `FileChange[]` of one element.
bool rt_fs_watch(void *path, void *channel, void *sample) {
    stackHeadroom();
    std::string root(stringBytes(path));
    int error = root.find('\0') != std::string::npos ? kErrorZeroByte : 0;
    int descriptor = -1;
    if (error == 0) {
        descriptor = ::inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
        if (descriptor < 0 || ::inotify_add_watch(descriptor, root.c_str(), kEvents) < 0) {
            error = errno;
            if (descriptor >= 0)
                ::close(descriptor);
        }
    }
    setForeignError(error);
    if (error != 0)
        return false;
    auto *array = static_cast<ArrayHeader *>(sample);
    const TypeDesc *desc = (*static_cast<ObjHeader **>(array->data))->desc;
    auto *watch = new Watch(descriptor, std::move(root), desc);
    static_cast<Channel *>(static_cast<Handle *>(channel))->source = watch;
    watch->id = sourceAdd(watch);
    resourceOwn(sourceStop, watch->id, nullptr);
    return true;
}

} // extern "C"

} // namespace saqut::rt
