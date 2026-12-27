// The text of the report (runtime/lab/Program.h, DECISIONS.md K-179).
#include "runtime/lab/Session.h"

#include "support/CompilerMutation.h"

#include <algorithm>
#include <cstdlib>

namespace saqut::rt::lab {

namespace {

constexpr size_t kMostListed = 20;

// Entries below this share of all measured time are folded; SAQUT_LAB_FOLD (tests) changes it.
double foldPercent() {
    const char *text = std::getenv("SAQUT_LAB_FOLD");
    return text ? std::atof(text) : 1;
}

// "thread spawned at x" -> "8 threads spawned at x"
std::string threadsName(const Program &program, size_t origin) {
    std::string name = program.origins[origin];
    size_t count = program.perOrigin[origin], at = name.find("thread");
    if (count < 2 || at == std::string::npos)
        return name;
    name.insert(at + 6, "s");
    return std::to_string(count) + " " + name;
}

struct Sums {
    uint64_t total = 0, waited = 0;
};

Sums sumsOf(const Node &node) {
    Sums sums{node.self + node.waited, node.waited.load()};
    for (const Node *child = node.first; child; child = child->next) {
        Sums below = sumsOf(*child);
        sums.total += below.total;
        sums.waited += below.waited;
    }
    return sums;
}

struct Writer {
    std::FILE *out;
    const Program &program;
    double rate; // ticks per millisecond
    Sums least;  // an entry below both is folded

    double ms(uint64_t value) const { return value / rate; }

    std::string nameOf(uint32_t number) const { return entryName(program, number); }
    std::string placeOf(uint32_t number) const { return entryPlace(program, number); }

    void line(const Node &node, const Sums &sums, int depth) const {
        std::string calls = node.number >= kThreadNumbers ? "" : std::to_string(node.calls);
        std::fprintf(out, "%11.3f %11.3f %11.3f %12s  %*s%s", ms(sums.total), ms(node.self.load()),
                     ms(sums.waited), calls.c_str(), depth * 2, "", nameOf(node.number).c_str());
        std::string place = placeOf(node.number);
        if (!place.empty())
            std::fprintf(out, "  %s", place.c_str());
        std::fputc('\n', out);
    }

    void tree(const Node &node, const Sums &sums, int depth) const {
        line(node, sums, depth);
        std::vector<std::pair<const Node *, Sums>> children;
        for (const Node *child = node.first; child; child = child->next)
            children.push_back({child, sumsOf(*child)});
        std::stable_sort(children.begin(), children.end(), [](const auto &a, const auto &b) {
            return a.second.total > b.second.total;
        });
        size_t folded = 0;
        uint64_t foldedTicks = 0;
        for (const auto &[child, below] : children) {
            bool small = below.total - below.waited < least.total - least.waited &&
                         below.waited <= least.waited;
            // mutation 1142: long waits are folded away with short running times
            if (compilerMutation() == 1142)
                small = below.total - below.waited < least.total - least.waited;
            if (small && child->number != kOtherNumber) {
                ++folded;
                foldedTicks += below.total;
            } else {
                tree(*child, below, depth + 1);
            }
        }
        // what rounds to nothing is not worth a line
        if (folded && ms(foldedTicks) >= 0.0005)
            std::fprintf(out, "%11.3f %37s%*s(%zu below the fold)\n", ms(foldedTicks), "",
                         (depth + 1) * 2, "", folded);
    }
};

struct Flat {
    uint64_t calls = 0; // in the tree
    uint64_t self = 0;
    bool inTree = false;
};

void collect(const Node &node, std::vector<Flat> &flat) {
    if (node.number < flat.size()) {
        flat[node.number].calls += node.calls;
        flat[node.number].self += node.self;
        flat[node.number].inTree = true;
    }
    for (const Node *child = node.first; child; child = child->next)
        collect(*child, flat);
}

void mostCalled(const Writer &writer, const std::vector<Flat> &flat) {
    const Program &program = writer.program;
    std::vector<std::pair<uint64_t, uint32_t>> order;
    for (uint32_t i = 0; i < program.entries.size(); ++i) {
        uint64_t calls = i < program.functions ? program.totals[i] : flat[i].calls;
        if (calls)
            order.push_back({calls, i});
    }
    std::stable_sort(order.begin(), order.end(),
                     [](const auto &a, const auto &b) { return a.first > b.first; });
    std::fprintf(writer.out, "\nmost called functions\n       calls     self ms  function\n");
    for (size_t i = 0; i < order.size() && i < kMostListed; ++i) {
        auto [calls, number] = order[i];
        std::fprintf(writer.out, "%12llu %11.3f  %s  %s\n", (unsigned long long)calls,
                     writer.ms(flat[number].self), writer.nameOf(number).c_str(),
                     writer.placeOf(number).c_str());
    }
}

void neverReached(const Writer &writer) {
    const Program &program = writer.program;
    size_t count = 0;
    for (uint32_t i = 0; i < program.functions; ++i) {
        // mutation 1137: functions of the standard library are listed as well
        bool own = program.entries[i].kind == 'u' || compilerMutation() == 1137;
        if (!own || program.totals[i])
            continue;
        if (!count)
            std::fprintf(writer.out, "\nnever reached (your functions)\n");
        std::fprintf(writer.out, "  %s  %s\n", writer.nameOf(i).c_str(), writer.placeOf(i).c_str());
        ++count;
    }
}

void inlined(const Writer &writer, const std::vector<Flat> &flat) {
    const Program &program = writer.program;
    size_t count = 0;
    for (uint32_t i = 0; i < program.functions; ++i) {
        uint64_t all = program.totals[i], seen = flat[i].calls;
        if (!all || seen >= all)
            continue;
        if (!count)
            std::fprintf(writer.out,
                         "\ninlined into its callers (counted; their time is in the caller's)\n");
        std::fprintf(writer.out, "  %s  %s: %llu of %llu calls\n", writer.nameOf(i).c_str(),
                     writer.placeOf(i).c_str(), (unsigned long long)(all - seen),
                     (unsigned long long)all);
        ++count;
    }
}

} // namespace

std::string entryName(const Program &program, uint32_t number) {
    if (number == kOtherNumber)
        return "(other: entries over the limit)";
    if (number >= kThreadNumbers)
        return threadsName(program, number - kThreadNumbers);
    return program.entries[number].name;
}

std::string entryPlace(const Program &program, uint32_t number) {
    if (number >= program.entries.size())
        return "";
    const Entry &entry = program.entries[number];
    if (entry.kind == 'r')
        return "runtime";
    if (entry.kind == 'x')
        return "C";
    return entry.file + ":" + std::to_string(entry.line);
}

void writeReport(std::FILE *out, Session &session, double milliseconds,
                 double ticksPerMillisecond) {
    Program &program = session.program;
    uint64_t startTicks = session.startTicks;
    const Node &root = *program.tree.root();
    Sums all = sumsOf(root);
    double share = foldPercent() / 100;
    // the share of all running time and the share of all waiting time
    Sums least;
    least.waited = static_cast<uint64_t>(all.waited * share);
    least.total = least.waited + static_cast<uint64_t>((all.total - all.waited) * share);
    Writer writer{out, program, ticksPerMillisecond, least};
    std::fprintf(out, "saQut lab report\nrun time %.3f ms, %zu thread%s\n", milliseconds,
                 program.threads, program.threads == 1 ? "" : "s");
    writeSchedulingSummary(out, ticks() - startTicks);
    std::fprintf(out, "\ncall tree (total and waited include callees; self is the function's own "
                      "running time)\n");
    std::fprintf(out, "   total ms     self ms   waited ms        calls  function\n");
    std::vector<std::pair<const Node *, Sums>> threads;
    for (const Node *node = root.first; node; node = node->next)
        threads.push_back({node, sumsOf(*node)});
    uint32_t mainOrigin = kThreadNumbers;
    for (size_t i = 0; i < program.origins.size(); ++i)
        if (program.origins[i] == "main thread")
            mainOrigin = kThreadNumbers + i;
    std::stable_sort(threads.begin(), threads.end(), [mainOrigin](const auto &a, const auto &b) {
        // the main thread first, then the threads that took longest
        bool first = a.first->number == mainOrigin, second = b.first->number == mainOrigin;
        return first != second ? first : a.second.total > b.second.total;
    });
    for (const auto &[node, sums] : threads)
        writer.tree(*node, sums, 0);
    uint64_t folded = program.folded + program.tree.folded();
    if (folded)
        std::fprintf(out, "node limit %zu reached: %llu entries were folded into (other)\n",
                     program.limit, (unsigned long long)folded);
    writeScheduling(out, session, ticksPerMillisecond);
    program.waits.write(out, startTicks, ticksPerMillisecond);
    writeFrequencies(out, program, startTicks, ticksPerMillisecond);
    std::vector<Flat> flat(program.entries.size());
    collect(root, flat);
    mostCalled(writer, flat);
    neverReached(writer);
    inlined(writer, flat);
    std::fputs(session.findings.c_str(), out);
}

} // namespace saqut::rt::lab
