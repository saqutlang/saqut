// The life of the recorders: made with their thread, joined to the program when it ends, and the
// report when the process does (DECISIONS.md K-179).
#include "lab/Layout.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/foreign_library.h"
#include "runtime/isolate.h"
#include "runtime/lab/Hooks.h"
#include "runtime/lab/Live.h"
#include "runtime/lab/Session.h"
#include "runtime/rt.h"
#include "runtime/scheduler.h"
#include "support/CompilerMutation.h"

#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <map>
#include <mutex>
#include <tuple>
#include <unistd.h>

// Written into the program by the compiler (lab/Instrument.cpp).
extern "C" const char saqut_lab_rc_keys[];

namespace saqut::rt {

static_assert(sizeof(GreenThread) <= saqut::lab::kLowestSlot, "the lab's slots are free");

namespace lab {

Session *gSession = nullptr;

double monotonicMilliseconds() {
    timespec now{};
    clock_gettime(CLOCK_MONOTONIC, &now);
    return now.tv_sec * 1e3 + now.tv_nsec / 1e6;
}

Shard &shardHere() {
    thread_local Shard *mine = nullptr;
    thread_local Session *of = nullptr;
    if (of != gSession) {
        std::lock_guard<std::mutex> lock(gSession->lock);
        mine = &gSession->shards.emplace_back();
        of = gSession;
    }
    return *mine;
}

uint32_t firstExtern(const std::vector<Entry> &entries) {
    for (size_t i = 0; i < entries.size(); ++i)
        if (entries[i].kind == 'x')
            return i;
    return UINT32_MAX;
}

uint32_t functionOf(const Recorder &recorder, bool own) {
    const Node *node = recorder.current;
    for (size_t i = recorder.callers.size();; node = recorder.callers[--i]) {
        if (recorder.isFunction(node->number) &&
            (!own || gSession->program.entries[node->number].kind == 'u'))
            return node->number;
        if (i == 0)
            return kRootNumber;
    }
}

namespace {

// The line of the program that led here through the library, or null.
Site calledFrom(const Recorder &recorder) {
    const Node *node = recorder.current;
    for (size_t i = recorder.calledFrom.size(); i > 0; node = recorder.callers[--i]) {
        if (recorder.calledFrom[i - 1])
            return recorder.calledFrom[i - 1];
        if (recorder.isFunction(node->number) &&
            gSession->program.entries[node->number].kind == 'u')
            break;
    }
    return nullptr;
}

// A thread that has no function open: before its first one or after its last one.
constexpr char kNoFunction[] = "\tstart or end of the thread";

} // namespace

Site placeOf(Session &session, const Recorder &recorder) {
    Site site = recorder.site;
    if (site && site[0] != '\t')
        return site;
    Site line = calledFrom(recorder);
    if (line && !site)
        return line;
    // no line is known: the function of the program, said to be its definition
    uint32_t number = line ? kRootNumber : functionOf(recorder, true);
    thread_local std::map<std::tuple<Site, uint32_t, Site>, Site> known;
    Site &joined = known[{line, number, site}];
    if (!joined) {
        // a thread of the library alone: its function there
        if (!line && number == kRootNumber)
            number = functionOf(recorder, false);
        std::string text = line ? line : kNoFunction;
        if (number != kRootNumber)
            text = session.definitions[number];
        if (site)
            text += site + 1; // "\tlibrary:line"
        std::lock_guard<std::mutex> lock(session.combinedLock);
        joined = session.combined.insert(text).first->c_str();
    }
    return joined;
}

namespace {

constexpr size_t kDefaultNodeLimit = 20000;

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
        functions += line[0] == 'u' || line[0] == 's';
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

// Where a thread that was made to give up the processor was: no line is known there, the function
// is. Nothing is allocated: the thread was stopped in the middle of its own code.
Site preemptedPlace(const Session &session, const Recorder &recorder) {
    uint32_t number = functionOf(recorder, true);
    if (number == kRootNumber)
        number = functionOf(recorder, false);
    return number == kRootNumber ? kNoFunction : session.definitions[number].c_str();
}

// Into the shard of the calling OS thread.
void addWait(Session &session, Recorder &recorder, uint64_t start, uint64_t duration,
             bool preempted, bool unfinished) {
    Wait wait{WaitKind::Preempted, nullptr, nullptr, start, duration, &recorder.origin, unfinished};
    // mutation 1200: where a preempted thread was is not said
    if (preempted && compilerMutation() != 1200)
        wait.site = preemptedPlace(session, recorder);
    if (!preempted) {
        wait.kind = waitKindOf(session.program.entries[recorder.operation].name);
        wait.object = recorder.object;
        wait.site = placeOf(session, recorder);
    }
    double rate = ticksSoFar(session);
    double seconds = (monotonicMilliseconds() - session.startMilliseconds) / 1000;
    session.program.waits.count(wait, static_cast<uint64_t>(seconds), rate * 1000);
    Shard &shard = shardHere();
    std::lock_guard<std::mutex> lock(shard.lock);
    shard.waits.record(wait, static_cast<uint64_t>(leastWait() * rate));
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
    rate = rate > 0 ? rate : 1;
    session.program.waits.leastListed = static_cast<uint64_t>(leastWait() * rate);
    for (Shard &shard : session.shards) {
        std::lock_guard<std::mutex> lock(shard.lock);
        // mutation 1160: only the waits of the ending OS thread are in the report
        if (compilerMutation() != 1160 || &shard == &shardHere())
            session.program.waits.absorb(shard.waits);
    }
    writeReport(out, session, milliseconds, rate);
    if (out != stderr)
        std::fclose(out);
    else
        std::fflush(stderr);
}

} // namespace

void showExtern(const ExternCall &call) {
    if (!gSession->live)
        return;
    Shard &shard = shardHere();
    std::lock_guard<std::mutex> lock(shard.lock);
    shard.recent.externCalled(call);
}

Site placeHere(const Recorder &recorder) { return placeOf(*gSession, recorder); }

void recordWait(Recorder &recorder, uint64_t start, uint64_t duration, bool preempted,
                bool unfinished) {
    addWait(*gSession, recorder, start, duration, preempted, unfinished);
}

// What the run that ends now was in.
void keepPlace(GreenThread *thread, Recorder &recorder) {
    recorder.settle();
    uint32_t number = recorder.mostRun();
    if (number == kRootNumber)
        number = functionOf(recorder, false);
    slot<Site>(thread, saqut::lab::kPlaceSlot) =
        number == kRootNumber ? nullptr : gSession->definitions[number].c_str();
}

void threadStarted(GreenThread *thread) {
    Session *session = gSession;
    Recorder *recorder = nullptr;
    if (session) {
        recorder =
            new Recorder(session->program.functions, session->program.limit, originOf(thread));
        recorder->often.prepare(session->program.functions, session->program.rcKeys.size(),
                                session->firstExtern);
        std::lock_guard<std::mutex> lock(session->lock);
        session->running.insert(recorder);
    }
    slot<Recorder *>(thread, saqut::lab::kRecorderSlot) = recorder;
    slot<uint64_t *>(thread, saqut::lab::kEventsSlot) =
        recorder ? recorder->often.counted.data() : nullptr;
    slot<uint64_t *>(thread, saqut::lab::kCountsSlot) =
        recorder ? recorder->counts.data() : nullptr;
}

void threadEnded(GreenThread *thread) {
    Recorder *&held = slot<Recorder *>(thread, saqut::lab::kRecorderSlot);
    Recorder *recorder = held;
    if (!recorder)
        return;
    held = nullptr;
    keepPlace(thread, *recorder);
    slot<uint64_t>(thread, saqut::lab::kLastWorkerSlot) = 0; // the record will be used again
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
    // before the report takes the lock, which a picture needs as well
    endLive();
    shardHere(); // the first call takes the lock
    // a signal handler may end the process while this very thread holds the lock: do not hang
    for (int attempt = 0; !session->lock.try_lock(); ++attempt) {
        if (attempt == 1000)
            return;
        usleep(1000);
    }
    if (!session->written) {
        session->written = true;
        // the run of a thread that ends the process is as long as it got
        // (the lab's own thread, which ends a stopped program, runs none)
        GreenThread *self = workerOfThisOsThread() ? currentThread() : nullptr;
        if (self && shardHere().worker.index >= 0 && !shardHere().worker.idle &&
            slot<Recorder *>(self, saqut::lab::kRecorderSlot)) {
            keepPlace(self, *slot<Recorder *>(self, saqut::lab::kRecorderSlot));
            session->lock.unlock();
            threadStopped(self);
            session->lock.lock();
        }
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

void parked(Recorder &recorder) {
    // mutation 1182: who waits now is not known
    if (compilerMutation() == 1182)
        return;
    Parked here{&recorder, recorder.receiving, placeOf(*gSession, recorder),
                recorder.switchedAt - recorder.operationWaited};
    std::lock_guard<std::mutex> lock(recorder.object->parkedLock);
    recorder.object->parked.push_back(here);
}

void unparked(const Recorder &recorder) {
    std::lock_guard<std::mutex> lock(recorder.object->parkedLock);
    std::erase_if(recorder.object->parked,
                  [&](const Parked &other) { return other.recorder == &recorder; });
}

} // namespace lab

extern "C" {

void rt_lab_start(const char *output, const char *table, const char *programFolder,
                  const char *compilerFolder, const char *findings) {
    size_t functions = 0, limit = lab::nodeLimit();
    std::vector<lab::Entry> entries = lab::parseTable(table, functions);
    lab::gSession = new lab::Session{.program = lab::Program(std::move(entries), functions, limit),
                                     .output = output,
                                     .findings = findings};
    for (const lab::Entry &entry : lab::gSession->program.entries)
        // (said to be a definition: it is not the line that ran)
        lab::gSession->definitions.push_back("\t" + entry.name + " (" + entry.file + ":" +
                                             std::to_string(entry.line) + ")");
    lab::gSession->program.rcKeys = lab::parseRcKeys(saqut_lab_rc_keys);
    lab::Program &program = lab::gSession->program;
    program.often.prepare(functions, program.rcKeys.size(), 0);
    lab::gSession->firstExtern = lab::firstExtern(program.entries);
    lab::gSession->startMilliseconds = lab::monotonicMilliseconds();
    setForeignSearchFolders(programFolder, compilerFolder);
    lab::guardEndingSignals();
    if (const char *path = std::getenv("SAQUT_LAB_LIVE")) {
        std::string live = path;
        unsetenv("SAQUT_LAB_LIVE"); // not for the processes the program starts
        lab::gSession->live = true;
        if (!lab::startLive(*lab::gSession, live))
            _exit(2);
    }
}

} // extern "C"
} // namespace saqut::rt
