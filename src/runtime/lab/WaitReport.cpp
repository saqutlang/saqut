// The part of the report about waiting (runtime/lab/Waits.h).
#include "runtime/lab/Waits.h"

#include "support/CompilerMutation.h"

#include <algorithm>
#include <cstring>

namespace saqut::rt::lab {

namespace {

constexpr size_t kMostObjectsListed = 20;

// "x.sqt:12\tproduce" -> "produce  x.sqt:12"
std::string place(Site site) {
    if (!site)
        return "(unknown place)";
    const char *tab = std::strchr(site, '\t');
    if (!tab)
        return site;
    return std::string(tab + 1) + "  " + std::string(site, tab);
}

// Only "x.sqt:12"
std::string line(Site site) {
    if (!site)
        return "(unknown place)";
    const char *tab = std::strchr(site, '\t');
    return tab ? std::string(site, tab) : std::string(site);
}

std::string objectName(const Object &object) {
    const char *what = object.channel ? "channel" : "mutex";
    if (!object.number)
        return std::string("all further ") + what + (object.channel ? "s" : "es");
    return std::string(what) + " #" + std::to_string(object.number) + " (" + line(object.created) +
           ")";
}

void writeMostAt(std::FILE *out, const char *who, const WaitTimes &waits, double rate) {
    if (waits.sites.empty())
        return;
    const SiteTimes &most =
        *std::max_element(waits.sites.begin(), waits.sites.end(),
                          [](const SiteTimes &a, const SiteTimes &b) { return a.ticks < b.ticks; });
    std::fprintf(out, "        %s most in %s (%llu times, %.3f ms)\n", who,
                 place(most.site).c_str(), (unsigned long long)most.times, most.ticks / rate);
}

} // namespace

void Waits::writeKinds(std::FILE *out, double rate) const {
    std::fprintf(out, "\nwaiting (a wait: one operation that gave up the processor, however often "
                      "it was woken)\n       waits    total ms  kind\n");
    bool any = false;
    for (size_t i = 0; i < kWaitKinds; ++i)
        if (kinds_[i].times) {
            std::fprintf(out, "%12llu %11.3f  %s\n", (unsigned long long)kinds_[i].times,
                         kinds_[i].ticks / rate, waitKindName(static_cast<WaitKind>(i)));
            any = true;
        }
    if (!any)
        std::fprintf(out, "  nothing waited\n");
    if (busiest_.ticks)
        std::fprintf(out, "busiest second: second %llu, %.3f ms of waiting, %llu waits ended\n",
                     (unsigned long long)busiest_.second, busiest_.ticks / rate,
                     (unsigned long long)busiest_.waits);
}

void Waits::writeChannels(std::FILE *out, double rate) const {
    std::vector<const Object *> channels;
    for (const Object &object : objects_)
        if (object.channel)
            channels.push_back(&object);
    if (others_[0].sends || others_[0].receives)
        channels.push_back(&others_[0]);
    if (channels.empty())
        return;
    // mutation 1145: the order of creation instead of who held senders longest
    if (compilerMutation() != 1145)
        std::stable_sort(channels.begin(), channels.end(), [](const Object *a, const Object *b) {
            if (a->senders.ticks != b->senders.ticks)
                return a->senders.ticks > b->senders.ticks;
            return a->receivers.ticks > b->receivers.ticks;
        });
    std::fprintf(out, "\nchannels (the one that held its senders longest first)\n"
                      "  senders waited       receivers waited\n"
                      "   times          ms    times          ms      values  most held  "
                      "capacity  channel\n");
    for (size_t i = 0; i < channels.size() && i < kMostObjectsListed; ++i) {
        const Object &it = *channels[i];
        std::fprintf(out, "%8llu %11.3f %8llu %11.3f %11llu %10llu %9lld  %s\n",
                     (unsigned long long)it.senders.times, it.senders.ticks / rate,
                     (unsigned long long)it.receivers.times, it.receivers.ticks / rate,
                     (unsigned long long)it.values.load(), (unsigned long long)it.mostHeld.load(),
                     (long long)it.capacity, objectName(it).c_str());
        writeMostAt(out, "senders wait", it.senders, rate);
        writeMostAt(out, "receivers wait", it.receivers, rate);
    }
    if (channels.size() > kMostObjectsListed)
        std::fprintf(out, "  (%zu more channels)\n", channels.size() - kMostObjectsListed);
    size_t onesided = 0;
    for (const Object *it : channels) {
        const char *what = nullptr;
        if (it->sends && !it->receives)
            what = "sent to, never received from";
        // mutation 1146: a channel fed by the system is said to be never sent to
        else if (it->receives && !it->sends && (!it->fed || compilerMutation() == 1146))
            what = "received from, never sent to";
        if (!what)
            continue;
        if (!onesided++)
            std::fprintf(out, "\nchannels used on one side only\n");
        std::fprintf(out, "  %s: %s\n", objectName(*it).c_str(), what);
    }
}

void Waits::writeMutexes(std::FILE *out, double rate) const {
    std::vector<const Object *> mutexes;
    for (const Object &object : objects_)
        if (!object.channel)
            mutexes.push_back(&object);
    if (others_[1].locks)
        mutexes.push_back(&others_[1]);
    if (mutexes.empty())
        return;
    std::stable_sort(mutexes.begin(), mutexes.end(), [](const Object *a, const Object *b) {
        return a->senders.ticks > b->senders.ticks;
    });
    std::fprintf(out, "\nmutexes (the most waited for first)\n"
                      "   locks    waits          ms  longest held ms  mutex\n");
    for (size_t i = 0; i < mutexes.size() && i < kMostObjectsListed; ++i) {
        const Object &it = *mutexes[i];
        std::fprintf(out, "%8llu %8llu %11.3f %16.3f  %s\n", (unsigned long long)it.locks.load(),
                     (unsigned long long)it.senders.times, it.senders.ticks / rate,
                     it.longestHeld / rate, objectName(it).c_str());
        writeMostAt(out, "threads wait", it.senders, rate);
        if (it.longestHolder)
            std::fprintf(out, "        held longest by %s\n", place(it.longestHolder).c_str());
    }
    if (mutexes.size() > kMostObjectsListed)
        std::fprintf(out, "  (%zu more mutexes)\n", mutexes.size() - kMostObjectsListed);
}

void Waits::writeLongest(std::FILE *out, uint64_t startTicks, double rate) const {
    if (longest_.empty())
        return;
    std::vector<const Listed *> order;
    for (const Listed &listed : longest_)
        order.push_back(&listed);
    std::stable_sort(order.begin(), order.end(), [](const Listed *a, const Listed *b) {
        return a->wait.duration > b->wait.duration;
    });
    std::fprintf(out,
                 "\nlongest waits (at least %.3f ms)\n          ms       at ms  what, "
                 "where, which thread\n",
                 leastListed / rate);
    for (const Listed *listed : order) {
        const Wait &wait = listed->wait;
        std::string what = waitKindName(wait.kind);
        if (wait.object)
            what += " on " + objectName(*wait.object);
        std::fprintf(out, "%12.3f %11.3f  %s, %s, %s%s\n", wait.duration / rate,
                     (wait.start - startTicks) / rate, what.c_str(), place(wait.site).c_str(),
                     listed->thread.c_str(), wait.unfinished ? " (still waiting at the end)" : "");
    }
}

void Waits::write(std::FILE *out, uint64_t startTicks, double ticksPerMillisecond) const {
    writeKinds(out, ticksPerMillisecond);
    writeChannels(out, ticksPerMillisecond);
    writeMutexes(out, ticksPerMillisecond);
    writeLongest(out, startTicks, ticksPerMillisecond);
}

} // namespace saqut::rt::lab
