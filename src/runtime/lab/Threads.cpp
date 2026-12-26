// The life of the recorders: made with their thread, joined to the program when it ends, and the
// report when the process does (DECISIONS.md K-179).
#include "lab/Layout.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/foreign_library.h"
#include "runtime/isolate.h"
#include "runtime/lab/Hooks.h"
#include "runtime/lab/Program.h"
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
    writeReport(out, session.program, milliseconds, rate > 0 ? rate : 1);
    if (out != stderr)
        std::fclose(out);
    else
        std::fflush(stderr);
}

} // namespace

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
            for (Recorder *recorder : session->running)
                session->program.add(*recorder, true);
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
