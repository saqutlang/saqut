// `read`, `write` and the half close of a connection (net.h). Every operation tries first and only
// then waits: a transport may hold bytes while its socket is silent. A timeout is the longest wait
// without progress; a deadline that passes gets one more try, so data that is there is not lost.
#include "runtime/ffi.h"
#include "runtime/net.h"

#include "runtime/RuntimeFunctions.h"
#include "runtime/config.h"
#include "runtime/heap.h"
#include "runtime/net_socket.h"
#include "runtime/net_table.h"
#include "runtime/scheduler.h"
#include "runtime/watcher.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cerrno>

namespace saqut::rt {

namespace {

constexpr const char *kClosed = "the connection is closed";

enum class Progress { Moved, Waited, Failed };

int64_t deadlineAfter(int milliseconds) {
    return milliseconds > 0 ? nowNanos() + milliseconds * 1000000ll : kNoDeadline;
}

// One try of a step under the record's lock, or the wait it asked for. `expired` says that the
// last wait ran out; `deadline` is that of the next wait, 0 for "from now".
template <class Step>
Progress advance(NetRecord &record, Step step, TransportStep &done, int64_t &deadline,
                 bool &expired, std::string &why) {
    {
        std::lock_guard<std::mutex> lock(record.lock);
        if (record.descriptor < 0) {
            why = failedBecause(kErrorClosed, kClosed);
            return Progress::Failed;
        }
        if (record.timeoutMillis < 0) {
            why = failedBecause(kErrorArgument, "the timeout must not be negative");
            return Progress::Failed;
        }
        done = step(record.descriptor);
        if (done.state == StepState::Done)
            return Progress::Moved;
        if (done.state == StepState::Failed) {
            why = done.reason ? failedBecause(kErrorData, done.reason) : errorText(done.error);
            return Progress::Failed;
        }
        if (expired) {
            why = failedBecause(kErrorTimedOut, "timed out");
            return Progress::Failed;
        }
        if (deadline == 0)
            deadline = deadlineAfter(record.timeoutMillis);
        IoDirection wanted =
            done.state == StepState::WantsRead ? IoDirection::Read : IoDirection::Write;
        if (armDescriptor(record.descriptor, wanted, deadline) != WaitResult::Ready) {
            why = failedBecause(0, "the connection cannot be watched");
            return Progress::Failed;
        }
    }
    expired = awaitDescriptor() == WaitResult::TimedOut;
    return Progress::Waited;
}

// Writes of one connection take turns, so their bytes do not mix. A writer that was dropped with
// its callback group left an unknown part of its bytes behind: the stream is of no use any more.
bool takeWriteTurn(NetRecord &record, std::string &why) {
    ThreadRef self = currentRef();
    for (;;) {
        {
            std::lock_guard<std::mutex> lock(record.lock);
            if (record.descriptor < 0) {
                why = failedBecause(kErrorClosed, kClosed);
                return false;
            }
            bool taken = record.writer.thread != nullptr;
            // mutation 825: the next writer goes on where the dropped one stopped
            if (taken && record.writer.thread->id.load() != record.writer.id) {
                if (compilerMutation() != 825) {
                    why = failedBecause(kErrorClosed, "an earlier write was cut off");
                    return false;
                }
                taken = false;
            }
            // mutation 806: writers do not wait for each other
            if (!taken || compilerMutation() == 806) {
                record.writer = self;
                return true;
            }
            record.writersWaiting.push_back(self);
        }
        rt_park();
    }
}

void giveWriteTurn(NetRecord &record) {
    std::lock_guard<std::mutex> lock(record.lock);
    record.writer = {nullptr, 0};
    netWakeWriters(record);
}

// With the write turn held.
bool writeAll(NetRecord &record, const std::string &data, std::string &why) {
    size_t written = 0;
    int64_t deadline = 0;
    bool expired = false;
    while (written < data.size()) {
        TransportStep done;
        auto step = [&](int descriptor) {
            return record.transport->write(descriptor, data.data() + written,
                                           data.size() - written);
        };
        switch (advance(record, step, done, deadline, expired, why)) {
        case Progress::Failed:
            return false;
        case Progress::Waited:
            break;
        case Progress::Moved:
            written += done.count;
            expired = false;
            // mutation 822: the timeout bounds the whole write, not the wait without progress
            if (compilerMutation() != 822)
                deadline = 0;
            // mutation 805: what did not fit at once is dropped
            if (compilerMutation() == 805)
                return true;
            if (written < data.size())
                rt_yield(); // a fast peer must not keep the worker to this thread
            break;
        }
    }
    return true;
}

} // namespace

bool netRead(int64_t id, int64_t max, std::string &into, std::string &why) {
    // mutation 818: a `max` below 1 reads nothing, which looks like the end
    if (max < 1 && compilerMutation() != 818) {
        why = failedBecause(kErrorArgument, "`max` must be at least 1");
        return false;
    }
    std::shared_ptr<NetRecord> record = netFind(id, NetKind::Connection);
    if (!record) {
        why = failedBecause(kErrorClosed, kClosed);
        return false;
    }
    size_t size = static_cast<size_t>(
        std::clamp<int64_t>(max, 0, static_cast<int64_t>(config::kNetReadChunkBytes)));
    std::unique_ptr<char[]> buffer(new char[size]); // not on the small stack of a green thread
    int64_t deadline = 0;
    bool expired = false;
    TransportStep done;
    auto step = [&](int descriptor) {
        return record->transport->read(descriptor, buffer.get(), size);
    };
    Progress progress;
    do
        progress = advance(*record, step, done, deadline, expired, why);
    while (progress == Progress::Waited);
    if (progress == Progress::Failed)
        return false;
    into.assign(buffer.get(), done.count);
    return true;
}

bool netWrite(int64_t id, const std::string &data, std::string &why) {
    std::shared_ptr<NetRecord> record = netFind(id, NetKind::Connection);
    if (!record) {
        why = failedBecause(kErrorClosed, kClosed);
        return false;
    }
    if (!takeWriteTurn(*record, why)) {
        netCloseConnection(id);
        return false;
    }
    bool finished;
    {
        std::lock_guard<std::mutex> lock(record->lock);
        finished = record->writingFinished;
    }
    bool sent = !finished && writeAll(*record, data, why);
    if (finished)
        why = failedBecause(kErrorClosed, "writing has been finished");
    giveWriteTurn(*record);
    // how much went out is unknown: the stream is of no use any more; mutation 817: it stays
    if (!sent && !finished && compilerMutation() != 817)
        netCloseConnection(id);
    return sent;
}

bool netFinishWriting(int64_t id, std::string &why) {
    std::shared_ptr<NetRecord> record = netFind(id, NetKind::Connection);
    if (!record) {
        why = failedBecause(kErrorClosed, kClosed);
        return false;
    }
    if (!takeWriteTurn(*record, why)) { // a write under way goes out first
        netCloseConnection(id);
        return false;
    }
    bool ended = true;
    {
        std::lock_guard<std::mutex> lock(record->lock);
        if (record->descriptor < 0) {
            why = failedBecause(kErrorClosed, kClosed);
            ended = false;
        } else if (!record->writingFinished) {
            TransportStep done = record->transport->finishWriting(record->descriptor);
            ended = done.state == StepState::Done;
            if (!ended)
                why = errorText(done.error);
            record->writingFinished = ended;
        }
    }
    giveWriteTurn(*record);
    return ended;
}

} // namespace saqut::rt
