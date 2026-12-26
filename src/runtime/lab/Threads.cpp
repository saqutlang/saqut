// The life of the recorders: made with their thread, joined to the program when it ends, and the
// report when the process does (DECISIONS.md K-179).
#include "lab/Layout.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/channel.h"
#include "runtime/foreign_library.h"
#include "runtime/isolate.h"
#include "runtime/lab/Hooks.h"
#include "runtime/lab/Program.h"
#include "runtime/mutex.h"
#include "runtime/rt.h"
#include "support/CompilerMutation.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <unistd.h>
#include <unordered_set>

namespace saqut::rt {

static_assert(sizeof(GreenThread) <= saqut::lab::kCountsSlot, "the lab's slots are free");

namespace lab {

namespace {

constexpr size_t kDefaultNodeLimit = 20000;

struct Session {
    std::mutex lock;
    Program program;
    std::unordered_set<Recorder *> running;
    std::string output;
    pid_t owner = getpid();
    uint64_t startTicks = ticks();
    double startMilliseconds = 0;
    bool written = false;
    std::unordered_map<uint32_t, std::string> definitions; // places of functions, as sites
};

// Never destroyed: other threads may still run while the process exits.
Session *gSession = nullptr;

double monotonicMilliseconds() {
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec * 1e3 + now.tv_nsec / 1e6;
}

template <typename T> T *&slot(GreenThread *thread, size_t offset) {
    return *reinterpret_cast<T **>(reinterpret_cast<char *>(thread) + offset);
}

std::string originOf(const GreenThread *thread) {
    if (thread->id.load() == 1)
        return "main thread";
    std::string origin = thread->isCallback ? "callback thread" : "thread";
    if (thread->spawnSite) {
        const char *site = stringText(thread->spawnSite);
        const char *slash = std::strrchr(site, '/');
        origin += std::string(thread->isCallback ? " of the thread" : "") + " spawned at " +
                  (slash ? slash + 1 : site);
    }
    return origin;
}

std::vector<Entry> parseTable(const char *table, size_t &functions) {
    std::vector<Entry> entries;
    functions = 0;
    for (const char *line = table; *line;) {
        const char *end = std::strchr(line, '\n');
        const char *number = line + 2;
        const char *file = std::strchr(number, '\t') + 1;
        const char *name = std::strchr(file, '\t') + 1;
        entries.push_back({line[0], static_cast<unsigned>(std::atoi(number)),
                           std::string(file, name - 1), std::string(name, end)});
        functions += line[0] != 'r';
        line = end + 1;
    }
    return entries;
}

// The shortest wait listed among the longest, in milliseconds.
double leastWait() {
    const char *text = std::getenv("SAQUT_LAB_MIN_WAIT");
    double wanted = text ? std::atof(text) : -1;
    return wanted >= 0 ? wanted : 1;
}

// Ticks per millisecond so far: the threshold and the seconds are needed before the run ends.
double ticksSoFar(const Session &session) {
    double milliseconds = monotonicMilliseconds() - session.startMilliseconds;
    double rate = (ticks() - session.startTicks) / (milliseconds > 0 ? milliseconds : 1);
    return rate > 0 ? rate : 1;
}

// Where `recorder` is: the call of its running operation, or else (the call is inside the standard
// library only) the definition of the innermost function of the program. The lock is held.
Site placeOf(Session &session, const Recorder &recorder) {
    if (recorder.site)
        return recorder.site;
    auto user = [&](const Node *node) {
        return recorder.isFunction(node->number) &&
               session.program.entries[node->number].kind == 'u';
    };
    const Node *node = recorder.current;
    for (size_t i = recorder.callers.size(); !user(node); node = recorder.callers[--i])
        if (i == 0)
            return nullptr;
    std::string &site = session.definitions[node->number];
    if (site.empty()) {
        const Entry &entry = session.program.entries[node->number];
        site = entry.file + ":" + std::to_string(entry.line) + "\t" + entry.name;
    }
    return site.c_str();
}

// The session's lock is held.
void addWait(Session &session, Recorder &recorder, uint64_t start, uint64_t duration,
             bool preempted, bool unfinished) {
    Wait wait{WaitKind::Preempted, nullptr, nullptr, start, duration, &recorder.origin, unfinished};
    if (!preempted) {
        wait.kind = waitKindOf(session.program.entries[recorder.operation].name);
        wait.object = recorder.object;
        wait.site = placeOf(session, recorder);
    }
    double rate = ticksSoFar(session);
    session.program.waits.leastListed = static_cast<uint64_t>(leastWait() * rate);
    double seconds = (monotonicMilliseconds() - session.startMilliseconds) / 1000;
    session.program.waits.record(wait, static_cast<uint64_t>(seconds), rate * 1000);
}

// What was still waited for when the program ended.
void addUnfinished(Session &session, Recorder &recorder) {
    if (!recorder.waiting)
        return;
    bool preempted = recorder.operation == kRootNumber;
    uint64_t now = ticks(), since = recorder.switchedAt;
    uint64_t duration = (now > since ? now - since : 0) + recorder.operationWaited;
    // mutation 1148: a wait the program ended in is left out
    if (compilerMutation() != 1148)
        addWait(session, recorder, preempted ? since : recorder.waitStart, duration, preempted,
                true);
}

size_t nodeLimit() {
    const char *text = std::getenv("SAQUT_LAB_NODES");
    long long wanted = text ? std::atoll(text) : 0;
    return wanted > 0 ? static_cast<size_t>(wanted) : kDefaultNodeLimit;
}

void writeOut(Session &session) {
    double milliseconds = monotonicMilliseconds() - session.startMilliseconds;
    double rate = (ticks() - session.startTicks) / (milliseconds > 0 ? milliseconds : 1);
    std::FILE *out = stderr;
    if (!session.output.empty()) {
        out = std::fopen(session.output.c_str(), "we");
        if (!out) {
            std::fprintf(stderr, "saqut lab: cannot write '%s': %s\n", session.output.c_str(),
                         std::strerror(errno));
            out = stderr;
        }
    }
    writeReport(out, session.program, milliseconds, session.startTicks, rate > 0 ? rate : 1);
    if (out != stderr)
        std::fclose(out);
    else
        std::fflush(stderr);
}

Recorder *recorderHere() { return slot<Recorder>(currentThread(), saqut::lab::kRecorderSlot); }

Object *newObject(bool channel, int64_t capacity) {
    Recorder *recorder = recorderHere();
    std::lock_guard<std::mutex> lock(gSession->lock);
    Site created = recorder ? placeOf(*gSession, *recorder) : nullptr;
    return gSession->program.waits.newObject(channel, created, capacity);
}

// The running operation works on `object`.
void operatesOn(Object *object) {
    if (Recorder *recorder = recorderHere())
        recorder->object = object;
}

void atLeast(std::atomic<uint64_t> &most, uint64_t value) {
    uint64_t seen = most.load(std::memory_order_relaxed);
    while (seen < value && !most.compare_exchange_weak(seen, value, std::memory_order_relaxed)) {
    }
}

} // namespace

void recordWait(Recorder &recorder, uint64_t start, uint64_t duration, bool preempted,
                bool unfinished) {
    std::lock_guard<std::mutex> lock(gSession->lock);
    addWait(*gSession, recorder, start, duration, preempted, unfinished);
}

void channelCreated(Channel &channel) {
    if (gSession)
        channel.lab = newObject(true, channel.capacity);
}

void channelSending(Channel &channel) {
    if (!channel.lab)
        return;
    channel.lab->sends.fetch_add(1, std::memory_order_relaxed);
    operatesOn(channel.lab);
}

void channelSent(Channel &channel) {
    // mutation 1149: how full a channel got is not kept
    if (channel.lab && compilerMutation() != 1149)
        atLeast(channel.lab->mostHeld, channel.items.size());
}

void channelReceiving(Channel &channel) {
    if (!channel.lab)
        return;
    channel.lab->receives.fetch_add(1, std::memory_order_relaxed);
    if (channel.source)
        channel.lab->fed.store(true, std::memory_order_relaxed);
    operatesOn(channel.lab);
}

void channelReceived(Channel &channel) {
    if (channel.lab)
        channel.lab->values.fetch_add(1, std::memory_order_relaxed);
}

void mutexCreated(Mutex &mutex) {
    if (gSession)
        mutex.lab = newObject(false, 0);
}

void mutexLocking(Mutex &mutex) {
    if (mutex.lab)
        operatesOn(mutex.lab);
}

void mutexLocked(Mutex &mutex) {
    Recorder *recorder = recorderHere();
    if (!mutex.lab || !recorder)
        return;
    mutex.lab->locks.fetch_add(1, std::memory_order_relaxed);
    recorder->held.push_back({mutex.lab, ticks(), recorder->site});
}

// Also how a mutex gets its first value: then nothing is held.
void mutexUnlocking(Mutex &mutex) {
    Recorder *recorder = recorderHere();
    if (!mutex.lab || !recorder)
        return;
    for (size_t i = recorder->held.size(); i-- > 0;) {
        if (recorder->held[i].mutex != mutex.lab)
            continue;
        uint64_t duration = ticks() - recorder->held[i].since;
        std::lock_guard<std::mutex> lock(gSession->lock);
        gSession->program.waits.held(*mutex.lab, recorder->held[i].site, duration);
        recorder->held.erase(recorder->held.begin() + i);
        return;
    }
}

void threadStarted(GreenThread *thread) {
    Session *session = gSession;
    Recorder *recorder = nullptr;
    if (session) {
        recorder =
            new Recorder(session->program.functions, session->program.limit, originOf(thread));
        std::lock_guard<std::mutex> lock(session->lock);
        session->running.insert(recorder);
    }
    slot<Recorder>(thread, saqut::lab::kRecorderSlot) = recorder;
    slot<uint64_t>(thread, saqut::lab::kCountsSlot) = recorder ? recorder->counts.data() : nullptr;
}

void threadEnded(GreenThread *thread) {
    Recorder *&held = slot<Recorder>(thread, saqut::lab::kRecorderSlot);
    Recorder *recorder = held;
    if (!recorder)
        return;
    held = nullptr;
    recorder->settle();
    std::lock_guard<std::mutex> lock(gSession->lock);
    gSession->running.erase(recorder);
    gSession->program.add(*recorder, false);
    delete recorder;
}

void programEnding() {
    Session *session = gSession;
    if (!session || session->owner != getpid()) // a forked child writes nothing
        return;
    // a signal handler may end the process while this very thread holds the lock: do not hang
    for (int attempt = 0; !session->lock.try_lock(); ++attempt) {
        if (attempt == 1000)
            return;
        usleep(1000);
    }
    if (!session->written) {
        session->written = true;
        // mutation 1136: threads that have not ended are left out
        if (compilerMutation() != 1136)
            for (Recorder *recorder : session->running) {
                session->program.add(*recorder, true);
                addUnfinished(*session, *recorder);
            }
        writeOut(*session);
    }
    session->lock.unlock();
}

} // namespace lab

extern "C" {

void rt_lab_start(const char *output, const char *table, const char *programFolder,
                  const char *compilerFolder) {
    size_t functions = 0, limit = lab::nodeLimit();
    std::vector<lab::Entry> entries = lab::parseTable(table, functions);
    lab::gSession = new lab::Session{.program = lab::Program(std::move(entries), functions, limit),
                                     .output = output};
    lab::gSession->startMilliseconds = lab::monotonicMilliseconds();
    setForeignSearchFolders(programFolder, compilerFolder);
}

} // extern "C"
} // namespace saqut::rt
