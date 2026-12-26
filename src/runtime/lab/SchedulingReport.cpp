// The report card of the scheduler (runtime/lab/Scheduling.h).
#include "runtime/lab/Session.h"

#include <algorithm>
#include <cstring>

namespace saqut::rt::lab {

namespace {

struct Totals {
    Durations readyWaits;
    uint64_t migrations = 0, steals = 0, preemptions = 0, idleWhileReady = 0;
    std::vector<Run> runs;
};

void writeWorker(std::FILE *out, const WorkerStats &worker, uint64_t now, uint64_t idleReady,
                 double rate) {
    uint64_t running =
        worker.running +
        (worker.idle || worker.surplusSince || !worker.runStart ? 0 : now - worker.runStart);
    uint64_t surplus = worker.surplus + (worker.surplusSince ? now - worker.surplusSince : 0);
    uint64_t life = now - worker.started;
    uint64_t idle = life > running + surplus ? life - running - surplus : 0;
    std::fprintf(out, "%8d %12.3f %12.3f %22.3f%s\n", worker.index, running / rate, idle / rate,
                 std::min(idleReady, idle) / rate,
                 worker.reserved ? "  (main's own: runs nothing else)" : "");
}

void writeRuns(std::FILE *out, std::vector<Run> &runs, double rate) {
    std::stable_sort(runs.begin(), runs.end(),
                     [](const Run &a, const Run &b) { return a.duration > b.duration; });
    std::fprintf(out, "longest runs without giving up the processor\n          ms  function\n");
    for (size_t i = 0; i < runs.size() && i < kLongestRuns; ++i) {
        const char *place = runs[i].place;
        const char *tab = place ? std::strchr(place, '\t') : nullptr;
        std::string where = tab ? std::string(tab + 1) + "  " + std::string(place, tab)
                                : std::string("(outside the program's functions)");
        std::fprintf(out, "%12.3f  %s\n", runs[i].duration / rate, where.c_str());
    }
}

} // namespace

void writeSchedulingSummary(std::FILE *out, uint64_t runTicks) {
    double share = runTicks ? 100.0 * backlog().total() / runTicks : 0;
    std::fprintf(out, "Threads were ready but waiting for a processor %.1f %% of the time\n",
                 std::min(share, 100.0));
}

void writeScheduling(std::FILE *out, Session &session, double rate) {
    Totals all;
    uint64_t now = ticks();
    std::fprintf(out, "\nscheduler\n  worker   running ms   not running     while a thread was "
                      "ready (ms)\n");
    std::vector<std::pair<WorkerStats, uint64_t>> workers;
    for (Shard &shard : session.shards) {
        std::lock_guard<std::mutex> lock(shard.lock);
        const WorkerStats &worker = shard.worker;
        if (worker.index < 0)
            continue;
        uint64_t idleReady = worker.idleWhileReady;
        if (worker.idle && !worker.reserved)
            idleReady += backlog().total() - worker.backlogSeen;
        workers.push_back({worker, idleReady});
    }
    std::sort(workers.begin(), workers.end(),
              [](const auto &a, const auto &b) { return a.first.index < b.first.index; });
    for (const auto &[worker, idleReady] : workers) {
        writeWorker(out, worker, now, idleReady, rate);
        all.idleWhileReady += idleReady;
        all.readyWaits.add(worker.readyWaits);
        all.migrations += worker.migrations;
        all.steals += worker.steals;
        all.preemptions += worker.preemptions;
        all.runs.insert(all.runs.end(), worker.longest.begin(), worker.longest.end());
    }
    const Durations &ready = all.readyWaits;
    std::fprintf(out,
                 "workers not running a thread while another was ready: %.3f ms in all\n"
                 "waits for a processor: %llu, %.3f ms in all, median %.3f ms, 99 %% below "
                 "%.3f ms, longest %.3f ms\n",
                 all.idleWhileReady / rate, (unsigned long long)ready.times, ready.total / rate,
                 ready.percentile(0.5) / rate, ready.percentile(0.99) / rate, ready.longest / rate);
    std::fprintf(out,
                 "threads moved to another worker: %llu; taken from another worker's queue: "
                 "%llu; forced to give up the processor: %llu\n"
                 "OS threads let run beside long extern calls: %llu (at most %llu at once)\n",
                 (unsigned long long)all.migrations, (unsigned long long)all.steals,
                 (unsigned long long)all.preemptions, (unsigned long long)standIns().times.load(),
                 (unsigned long long)standIns().mostAtOnce.load());
    writeRuns(out, all.runs, rate);
}

} // namespace saqut::rt::lab
