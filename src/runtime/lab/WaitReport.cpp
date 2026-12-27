// The part of the report about waiting (runtime/lab/Waits.h).
#include "runtime/lab/Waits.h"

#include "support/CompilerMutation.h"

#include <algorithm>
#include <cstring>

namespace saqut::rt::lab {

// "x.sqt:12\tproduce" -> "produce  x.sqt:12"
std::string placeText(Site site) {
    const char *tab = site ? std::strchr(site, '\t') : nullptr;
    if (!tab)
        return site ? site : "(unknown place)";
    const char *through = std::strchr(tab + 1, '\t');
    std::string function = through ? std::string(tab + 1, through) : std::string(tab + 1);
    std::string text = tab == site ? function : function + "  " + std::string(site, tab);
    return through ? text + " via " + (through + 1) : text;
}

namespace {

constexpr size_t kMostObjectsListed = 20;

// Only "x.sqt:12"
std::string line(Site site) {
    if (!site)
        return "(unknown place)";
    const char *tab = std::strchr(site, '\t');
    if (tab == site) // no line: what the place says
        return placeText(site);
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
                 placeText(most.site).c_str(), (unsigned long long)most.times, most.ticks / rate);
}

} // namespace

void Waits::writeKinds(std::FILE *out, double rate) const {
    bool any = false;
    for (size_t i = 0; i < kWaitKinds; ++i) {
        if (!all_.kinds[i].times)
            continue;
        if (!any)
            std::fprintf(out, "\nwaiting (a wait: one operation that gave up the processor, "
                              "however often it was woken)\n       waits    total ms  kind\n");
        any = true;
        std::fprintf(out, "%12llu %11.3f  %s\n", (unsigned long long)all_.kinds[i].times,
                     all_.kinds[i].ticks / rate, waitKindName(static_cast<WaitKind>(i)));
    }
    if (any && busiestTicks_)
        std::fprintf(out, "busiest second: second %llu, %.3f ms of waiting, %llu waits ended\n",
                     (unsigned long long)busiestSecond_, busiestTicks_ / rate,
                     (unsigned long long)busiestWaits_);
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
            if (a->waited.senders.ticks != b->waited.senders.ticks)
                return a->waited.senders.ticks > b->waited.senders.ticks;
            return a->waited.receivers.ticks > b->waited.receivers.ticks;
        });
    std::fprintf(out, "\nchannels (the one that held its senders longest first)\n"
                      "  senders waited       receivers waited\n"
                      "   times          ms    times          ms      values  most held  "
                      "capacity  channel\n");
    for (size_t i = 0; i < channels.size() && i < kMostObjectsListed; ++i) {
        const Object &it = *channels[i];
        std::fprintf(out, "%8llu %11.3f %8llu %11.3f %11llu %10llu %9lld  %s\n",
                     (unsigned long long)it.waited.senders.times, it.waited.senders.ticks / rate,
                     (unsigned long long)it.waited.receivers.times,
                     it.waited.receivers.ticks / rate, (unsigned long long)it.values.load(),
                     (unsigned long long)it.mostHeld.load(), (long long)it.capacity,
                     objectName(it).c_str());
        writeMostAt(out, "senders wait", it.waited.senders, rate);
        writeMostAt(out, "receivers wait", it.waited.receivers, rate);
    }
    if (channels.size() > kMostObjectsListed)
        std::fprintf(out, "  (%zu more channels)\n", channels.size() - kMostObjectsListed);
    size_t onesided = 0;
    for (const Object *it : channels) {
        const char *what = nullptr;
        // mutation 1146: a channel nobody reads is not said
        if (it->sends && !it->receives && compilerMutation() != 1146)
            what = "sent to, never received from";
        else if (it->receives && !it->sends && !it->fed)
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
        return a->waited.senders.ticks > b->waited.senders.ticks;
    });
    std::fprintf(out, "\nmutexes (the most waited for first)\n"
                      "   locks    waits          ms  longest held ms  mutex\n");
    for (size_t i = 0; i < mutexes.size() && i < kMostObjectsListed; ++i) {
        const Object &it = *mutexes[i];
        std::fprintf(out, "%8llu %8llu %11.3f %16.3f  %s\n", (unsigned long long)it.locks.load(),
                     (unsigned long long)it.waited.senders.times, it.waited.senders.ticks / rate,
                     it.waited.longestHeld / rate, objectName(it).c_str());
        writeMostAt(out, "threads wait", it.waited.senders, rate);
        if (it.waited.longestHolder)
            std::fprintf(out, "        held longest by %s\n",
                         placeText(it.waited.longestHolder).c_str());
    }
    if (mutexes.size() > kMostObjectsListed)
        std::fprintf(out, "  (%zu more mutexes)\n", mutexes.size() - kMostObjectsListed);
}

void Waits::writeLongest(std::FILE *out, uint64_t startTicks, double rate) const {
    if (all_.longest.empty())
        return;
    std::vector<const ListedWait *> order;
    for (const ListedWait &listed : all_.longest)
        order.push_back(&listed);
    std::stable_sort(order.begin(), order.end(), [](const ListedWait *a, const ListedWait *b) {
        return a->wait.duration > b->wait.duration;
    });
    std::fprintf(out,
                 "\nlongest waits (at least %.3f ms)\n          ms       at ms  what, "
                 "where, which thread\n",
                 leastListed / rate);
    for (const ListedWait *listed : order) {
        const Wait &wait = listed->wait;
        std::string what = waitKindName(wait.kind);
        if (wait.object)
            what += " on " + objectName(*wait.object);
        std::fprintf(out, "%12.3f %11.3f  %s, %s, %s%s\n", wait.duration / rate,
                     (wait.start - startTicks) / rate, what.c_str(), placeText(wait.site).c_str(),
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
