// What a live picture holds (runtime/lab/Live.h, docs/research/lab-live.md).
#include "runtime/lab/Live.h"
#include "runtime/lab/LiveJson.h"
#include "runtime/lab/Session.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>

namespace saqut::rt::lab {

namespace {

constexpr int kVersion = 2;
constexpr size_t kMostNodes = 200;

struct Row {
    const Node *node;
    uint64_t total, self, waited;
    int depth;
};

// Preorder; `total` and `waited` include the entries below.
Row collect(const Node &node, int depth, std::vector<Row> &rows) {
    size_t at = rows.size();
    Row row{&node, node.self + node.waited, node.self, node.waited, depth};
    rows.push_back(row);
    for (const Node *child = node.first; child; child = child->next) {
        Row below = collect(*child, depth + 1, rows);
        row.total += below.total;
        row.waited += below.waited;
    }
    rows[at] = row;
    return row;
}

// The entries with the most time; a parent has no less than its child, so none is left hanging.
void writeTree(Json &out, const Program &program, double rate) {
    std::vector<Row> rows;
    for (const Node *node = const_cast<Program &>(program).tree.root()->first; node;
         node = node->next)
        collect(*node, 0, rows);
    std::vector<size_t> order(rows.size());
    for (size_t i = 0; i < order.size(); ++i)
        order[i] = i;
    std::stable_sort(order.begin(), order.end(),
                     [&](size_t a, size_t b) { return rows[a].total > rows[b].total; });
    // mutation 1166: the tree of a picture has no limit
    if (order.size() > kMostNodes && compilerMutation() != 1166)
        order.resize(kMostNodes);
    std::sort(order.begin(), order.end());
    out.open("tree", '[');
    for (size_t i : order) {
        const Row &row = rows[i];
        uint32_t number = row.node->number;
        out.open(nullptr);
        out.add("depth", uint64_t(row.depth));
        out.add("name", entryName(program, number));
        out.add("place", entryPlace(program, number));
        out.add("calls", row.node->calls.load());
        out.add("totalMs", row.total / rate);
        out.add("selfMs", row.self / rate);
        out.add("waitedMs", row.waited / rate);
        out.close();
    }
    out.close(']');
}

void writeWindows(Json &out, const Session &session, uint64_t second, double rate) {
    out.open("windows");
    for (auto [name, seconds] : kWindows) {
        uint64_t times[kWaitKinds] = {}, ticks[kWaitKinds] = {};
        uint64_t first = second > seconds ? second - seconds : 0;
        session.program.waits.window(first, second, times, ticks);
        out.open(name);
        for (size_t i = 0; i < kWaitKinds; ++i) {
            if (!times[i] && !ticks[i])
                continue;
            out.open(waitKindName(static_cast<WaitKind>(i)));
            out.add("waits", times[i]);
            out.add("ms", ticks[i] / rate);
            out.close();
        }
        out.close();
    }
    out.close();
}

struct Totals {
    Durations ready;
    uint64_t migrations = 0, steals = 0, preemptions = 0, allocations = 0, bytes = 0;
    std::vector<ExternCall> calls;
};

void writeWorkers(Json &out, Session &session, Totals &all, double rate) {
    uint64_t now = ticks();
    std::vector<std::pair<int, Shard *>> numbered;
    for (Shard &shard : session.shards) {
        std::lock_guard<std::mutex> lock(shard.lock);
        numbered.push_back({shard.worker.index, &shard});
    }
    std::stable_sort(numbered.begin(), numbered.end(),
                     [](const auto &a, const auto &b) { return a.first < b.first; });
    out.open("workers", '[');
    for (auto [index, each] : numbered) {
        Shard &shard = *each;
        std::lock_guard<std::mutex> lock(shard.lock);
        all.allocations += shard.allocations.load(std::memory_order_relaxed);
        all.bytes += shard.allocatedBytes.load(std::memory_order_relaxed);
        all.calls.insert(all.calls.end(), shard.recent.last.begin(), shard.recent.last.end());
        const WorkerStats &worker = shard.worker;
        if (worker.index < 0)
            continue;
        all.ready.add(worker.readyWaits);
        all.migrations += worker.migrations;
        all.steals += worker.steals;
        all.preemptions += worker.preemptions;
        uint64_t running =
            worker.running +
            (worker.idle || worker.surplusSince || !worker.runStart ? 0 : now - worker.runStart);
        uint64_t surplus = worker.surplus + (worker.surplusSince ? now - worker.surplusSince : 0);
        uint64_t life = now - worker.started;
        uint64_t idle = life > running + surplus ? life - running - surplus : 0;
        uint64_t idleReady = worker.idleWhileReady;
        if (worker.idle && !worker.reserved)
            idleReady += backlog().total() - worker.backlogSeen;
        out.open(nullptr);
        out.add("index", uint64_t(worker.index));
        out.add("runningMs", running / rate);
        out.add("idleMs", idle / rate);
        out.add("idleWhileReadyMs", std::min(idleReady, idle) / rate);
        out.add("mainsOwn", worker.reserved);
        out.close();
    }
    out.close(']');
}

void writeScheduler(Json &out, const Totals &all, uint64_t runTicks, double rate) {
    out.open("scheduler");
    out.add("readyShare", runTicks ? std::min(100.0 * backlog().total() / runTicks, 100.0) : 0.0);
    out.add("readyWaits", all.ready.times);
    out.add("readyMs", all.ready.total / rate);
    out.add("medianMs", all.ready.percentile(0.5) / rate);
    out.add("p99Ms", all.ready.percentile(0.99) / rate);
    out.add("longestMs", all.ready.longest / rate);
    out.add("moved", all.migrations);
    out.add("taken", all.steals);
    out.add("forced", all.preemptions);
    out.add("standIns", standIns().times.load());
    out.close();
}

void writeExterns(Json &out, const Session &session, std::vector<ExternCall> &calls, double rate) {
    std::sort(calls.begin(), calls.end(),
              [](const ExternCall &a, const ExternCall &b) { return a.start < b.start; });
    out.open("externs", '[');
    size_t first = calls.size() > kLastExterns ? calls.size() - kLastExterns : 0;
    for (size_t i = first; i < calls.size(); ++i) {
        out.open(nullptr);
        out.add("atMs", (calls[i].start - session.startTicks) / rate);
        out.add("ms", calls[i].duration / rate);
        out.add("name", session.program.entries[calls[i].number].name);
        out.add("place", placeText(calls[i].site));
        out.close();
    }
    out.close(']');
}

// Of each C function since the start, the one that took longest first.
void writeExternTotals(Json &out, Session &session, const std::vector<ExternCall> &recent,
                       double rate) {
    std::map<uint32_t, ExternTimes> totals;
    for (Shard &shard : session.shards) {
        std::lock_guard<std::mutex> lock(shard.lock);
        for (const auto &[number, theirs] : shard.recent.externs) {
            totals[number].all.add(theirs.all);
            totals[number].longest = std::max(totals[number].longest, theirs.longest);
        }
    }
    // mutation 1184: only the latest calls make the totals
    if (compilerMutation() == 1184) {
        totals.clear();
        for (size_t i = recent.size() > kLastExterns ? recent.size() - kLastExterns : 0;
             i < recent.size(); ++i)
            totals[recent[i].number].all.add(recent[i].site, recent[i].duration);
    }
    std::vector<std::pair<uint32_t, ExternTimes>> order(totals.begin(), totals.end());
    std::stable_sort(order.begin(), order.end(), [](const auto &a, const auto &b) {
        return a.second.all.ticks > b.second.all.ticks;
    });
    out.open("externTotals", '[');
    for (const auto &[number, times] : order) {
        out.open(nullptr);
        out.add("name", session.program.entries[number].name);
        out.add("calls", times.all.times);
        out.add("ms", times.all.ticks / rate);
        out.add("longestMs", times.longest / rate);
        out.close();
    }
    out.close(']');
}

uint64_t residentBytes() {
    std::FILE *in = std::fopen("/proc/self/statm", "re");
    if (!in)
        return 0;
    unsigned long long size = 0, resident = 0;
    int read = std::fscanf(in, "%llu %llu", &size, &resident);
    std::fclose(in);
    return read == 2 ? resident * sysconf(_SC_PAGESIZE) : 0;
}

} // namespace

std::string liveSnapshot(Session &session, unsigned long long sequence, bool ended) {
    std::lock_guard<std::mutex> lock(session.lock);
    double milliseconds = monotonicMilliseconds() - session.startMilliseconds;
    uint64_t runTicks = ticks() - session.startTicks;
    double rate = runTicks / (milliseconds > 0 ? milliseconds : 1);
    rate = rate > 0 ? rate : 1;
    Program program(session.program.entries, session.program.functions, session.program.limit);
    session.program.now(program, session.running);
    Totals all;
    Json out;
    out.open(nullptr);
    out.add("version", uint64_t(kVersion));
    out.add("sequence", uint64_t(sequence));
    out.add("ms", milliseconds);
    out.add("ended", ended);
    out.add("threads", uint64_t(program.threads));
    writeTree(out, program, rate);
    uint64_t second = static_cast<uint64_t>(milliseconds / 1000);
    writeChannels(out, session, second, rate);
    writeWindows(out, session, second, rate);
    writeWorkers(out, session, all, rate);
    writeScheduler(out, all, runTicks, rate);
    writeExterns(out, session, all.calls, rate);
    writeExternTotals(out, session, all.calls, rate);
    out.open("memory");
    out.add("allocations", all.allocations);
    out.add("bytes", all.bytes);
    out.add("residentBytes", residentBytes());
    out.close();
    out.close();
    return out.take() + "\n";
}

} // namespace saqut::rt::lab
