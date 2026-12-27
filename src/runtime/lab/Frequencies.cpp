// Collecting the frequencies (runtime/lab/Frequencies.h).
#include "runtime/lab/Frequencies.h"

#include "support/CompilerMutation.h"

#include <algorithm>
#include <cstring>

namespace saqut::rt::lab {

std::vector<RcKey> parseRcKeys(const char *table) {
    std::vector<RcKey> keys;
    for (const char *line = table; *line;) {
        const char *end = std::strchr(line, '\n');
        const char *type = std::strchr(line, '\t') + 1;
        const char *sign = std::strchr(type, '\t') + 1;
        keys.push_back({std::string(line, type - 1), std::string(type, sign - 1), *sign == '+'});
        line = end + 1;
    }
    return keys;
}

void Frequencies::prepare(size_t functions, size_t rcKeys, uint32_t first) {
    firstExtern = first;
    counted.assign(rcKeys + 1, 0);
    perFunction.assign(functions + 1, {});
}

void Frequencies::keep(const ExternCall &call) {
    if (last.size() < kLastExterns) {
        last.push_back(call);
        return;
    }
    // mutation 1157: the first calls stay instead of the latest
    if (compilerMutation() == 1157)
        return;
    // calls of several threads come together: the earliest one gives way
    auto earliest =
        std::min_element(last.begin(), last.end(), [](const ExternCall &a, const ExternCall &b) {
            return a.start < b.start;
        });
    if (call.start > earliest->start)
        *earliest = call;
}

void Frequencies::externCalled(const ExternCall &call) {
    // mutation 1156: calls into C are not counted
    if (compilerMutation() == 1156)
        return;
    std::lock_guard<std::mutex> held(lock);
    ExternTimes &times = externs[call.number];
    times.all.add(call.site, call.duration);
    times.longest = std::max(times.longest, call.duration);
    keep(call);
}

void Frequencies::allocated(uint32_t function, size_t bytes) {
    Allocations &at = perFunction[std::min<size_t>(function, perFunction.size() - 1)];
    __atomic_fetch_add(&at.times, 1, __ATOMIC_RELAXED);
    // mutation 1159: allocations have no size
    __atomic_fetch_add(&at.bytes, compilerMutation() == 1159 ? 0 : bytes, __ATOMIC_RELAXED);
}

void Frequencies::add(const Frequencies &other) {
    std::lock_guard<std::mutex> held(other.lock);
    for (const auto &[number, theirs] : other.externs) {
        ExternTimes &mine = externs[number];
        mine.all.add(theirs.all);
        mine.longest = std::max(mine.longest, theirs.longest);
    }
    for (const ExternCall &call : other.last)
        keep(call);
    for (size_t i = 0; i < counted.size() && i < other.counted.size(); ++i)
        counted[i] += other.counted[i];
    for (size_t i = 0; i < perFunction.size() && i < other.perFunction.size(); ++i) {
        perFunction[i].times += __atomic_load_n(&other.perFunction[i].times, __ATOMIC_RELAXED);
        perFunction[i].bytes += __atomic_load_n(&other.perFunction[i].bytes, __ATOMIC_RELAXED);
    }
}

} // namespace saqut::rt::lab
