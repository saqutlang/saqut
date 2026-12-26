// The part of the report about how often things happen (runtime/lab/Frequencies.h).
#include "runtime/lab/Program.h"

#include <algorithm>
#include <cstring>
#include <map>

namespace saqut::rt::lab {

namespace {

constexpr size_t kMostListed = 20;

std::string place(Site site) {
    if (!site)
        return "(unknown place)";
    const char *tab = std::strchr(site, '\t');
    return tab ? std::string(tab + 1) + "  " + std::string(site, tab) : std::string(site);
}

void writeExterns(std::FILE *out, const Program &program, uint64_t startTicks, double rate) {
    const Frequencies &often = program.often;
    if (often.externs.empty())
        return;
    std::vector<std::pair<uint32_t, const ExternTimes *>> order;
    for (const auto &[number, times] : often.externs)
        order.push_back({number, &times});
    std::stable_sort(order.begin(), order.end(), [](const auto &a, const auto &b) {
        return a.second->all.ticks > b.second->all.ticks;
    });
    std::fprintf(out, "\ncalls into C\n       calls    total ms  longest ms  function\n");
    for (const auto &[number, times] : order) {
        std::fprintf(out, "%12llu %11.3f %11.3f  %s\n", (unsigned long long)times->all.times,
                     times->all.ticks / rate, times->longest / rate,
                     program.entries[number].name.c_str());
        const SiteTimes &most = *std::max_element(
            times->all.sites.begin(), times->all.sites.end(),
            [](const SiteTimes &a, const SiteTimes &b) { return a.times < b.times; });
        std::fprintf(out, "        called most by %s (%llu times)\n", place(most.site).c_str(),
                     (unsigned long long)most.times);
    }
    std::vector<ExternCall> last = often.last;
    std::sort(last.begin(), last.end(),
              [](const ExternCall &a, const ExternCall &b) { return a.start < b.start; });
    std::fprintf(out, "last calls into C\n       at ms          ms  function, where\n");
    for (const ExternCall &call : last)
        std::fprintf(out, "%12.3f %11.3f  %s, %s\n", (call.start - startTicks) / rate,
                     call.duration / rate, program.entries[call.number].name.c_str(),
                     place(call.site).c_str());
}

struct Counted {
    uint64_t up = 0, down = 0;
};

void writeCounted(std::FILE *out, const char *head, const std::map<std::string, Counted> &by) {
    std::vector<std::pair<std::string, Counted>> order(by.begin(), by.end());
    std::stable_sort(order.begin(), order.end(), [](const auto &a, const auto &b) {
        return a.second.up + a.second.down > b.second.up + b.second.down;
    });
    std::fprintf(out, "  increments   decrements  %s\n", head);
    for (size_t i = 0; i < order.size() && i < kMostListed; ++i)
        std::fprintf(out, "%12llu %12llu  %s\n", (unsigned long long)order[i].second.up,
                     (unsigned long long)order[i].second.down, order[i].first.c_str());
    if (order.size() > kMostListed)
        std::fprintf(out, "  (%zu more)\n", order.size() - kMostListed);
}

void writeReferences(std::FILE *out, const Program &program) {
    std::map<std::string, Counted> functions, types;
    Counted all;
    for (size_t i = 0; i < program.rcKeys.size(); ++i) {
        const RcKey &key = program.rcKeys[i];
        uint64_t times = program.often.counted[i];
        if (!times)
            continue;
        for (Counted *into : {&functions[key.function], &types[key.type], &all})
            (key.retain ? into->up : into->down) += times;
    }
    std::fprintf(out,
                 "\nreference counts changed by the program's code after optimization (what the "
                 "runtime does itself is not counted)\n%llu increments, %llu decrements\n",
                 (unsigned long long)all.up, (unsigned long long)all.down);
    if (functions.empty())
        return;
    writeCounted(out, "function", functions);
    writeCounted(out, "type", types);
}

void writeAllocations(std::FILE *out, const Program &program) {
    const std::vector<Allocations> &each = program.often.perFunction;
    std::vector<size_t> order;
    Allocations all;
    for (size_t i = 0; i < each.size(); ++i)
        if (each[i].times) {
            order.push_back(i);
            all.times += each[i].times;
            all.bytes += each[i].bytes;
        }
    std::stable_sort(order.begin(), order.end(),
                     [&](size_t a, size_t b) { return each[a].bytes > each[b].bytes; });
    std::fprintf(out, "\nallocations: %llu, %llu bytes asked for\n", (unsigned long long)all.times,
                 (unsigned long long)all.bytes);
    if (order.empty())
        return;
    std::fprintf(out, "  allocations        bytes  function\n");
    for (size_t i = 0; i < order.size() && i < kMostListed; ++i) {
        size_t number = order[i];
        std::string name = "(outside the functions)";
        if (number < program.functions) {
            const Entry &entry = program.entries[number];
            name = entry.name + "  " + entry.file + ":" + std::to_string(entry.line);
        }
        std::fprintf(out, "%13llu %12llu  %s\n", (unsigned long long)each[number].times,
                     (unsigned long long)each[number].bytes, name.c_str());
    }
}

} // namespace

void writeFrequencies(std::FILE *out, const Program &program, uint64_t startTicks, double rate) {
    writeExterns(out, program, startTicks, rate);
    writeReferences(out, program);
    writeAllocations(out, program);
}

} // namespace saqut::rt::lab
