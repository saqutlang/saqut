// The channels of a live picture: those that hold their threads longest, each with its windows and
// the places that wait there, and the others added up.
#include "runtime/lab/LiveJson.h"
#include "runtime/lab/Session.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <unordered_map>

namespace saqut::rt::lab {

namespace {

constexpr size_t kMostChannels = 50;
constexpr size_t kMostPlaces = 3;

struct ChannelNow {
    const Object *object;
    ObjectWaits waits; // the ended ones and those still going on
    std::vector<Parked> parked;
    uint64_t waiting[2];
};

struct WindowSum {
    uint64_t waits[2] = {}, ticks[2] = {};
};

// The waits of `at` that ended in [first, last], and those still going on; a window of
// `seconds` holds no more of one of these than it is long.
void addWindow(const ChannelNow &at, uint64_t first, uint64_t last, uint64_t now, uint64_t longest,
               WindowSum &sum) {
    const Object &channel = *at.object;
    for (size_t i = 0; channel.seconds && i < kChannelSeconds; ++i) {
        const ChannelSecond &slot = channel.seconds[i];
        uint64_t second = slot.second.load();
        // mutation 1183: a window of a channel holds its last second only
        if (second > last || second < (compilerMutation() == 1183 ? last : first))
            continue;
        for (int side = 0; side < 2; ++side) {
            sum.waits[side] += slot.waits[side].load();
            sum.ticks[side] += slot.ticks[side].load();
        }
    }
    for (const Parked &thread : at.parked) {
        ++sum.waits[thread.receiving];
        sum.ticks[thread.receiving] +=
            std::min(longest, now > thread.since ? now - thread.since : 0);
    }
}

void writeSides(Json &out, const uint64_t (&waits)[2], const uint64_t (&ticks)[2], double rate) {
    out.add("senderWaits", waits[0]);
    out.add("senderMs", ticks[0] / rate);
    out.add("receiverWaits", waits[1]);
    out.add("receiverMs", ticks[1] / rate);
}

void writeChannelWindows(Json &out, const std::vector<const ChannelNow *> &channels,
                         uint64_t second, double rate) {
    uint64_t now = ticks();
    out.open("windows");
    for (auto [name, seconds] : kWindows) {
        WindowSum sum;
        for (const ChannelNow *channel : channels)
            addWindow(*channel, second > seconds ? second - seconds : 0, second, now,
                      static_cast<uint64_t>(seconds * 1000 * rate), sum);
        out.open(name);
        writeSides(out, sum.waits, sum.ticks, rate);
        out.close();
    }
    out.close();
}

void writePlaces(Json &out, const char *name, const WaitTimes &waits, double rate) {
    std::vector<SiteTimes> sites = waits.sites;
    std::stable_sort(sites.begin(), sites.end(),
                     [](const SiteTimes &a, const SiteTimes &b) { return a.ticks > b.ticks; });
    out.open(name, '[');
    // mutation 1181: who waits at a channel is not said
    for (size_t i = 0; i < sites.size() && i < kMostPlaces && compilerMutation() != 1181; ++i) {
        out.open(nullptr);
        out.add("place", placeText(sites[i].site));
        out.add("waits", sites[i].times);
        out.add("ms", sites[i].ticks / rate);
        out.close();
    }
    out.close(']');
}

void writeChannel(Json &out, const ChannelNow &at, uint64_t second, double rate) {
    const Object &channel = *at.object;
    out.open(nullptr);
    out.add("number", uint64_t(channel.number));
    out.add("created", placeText(channel.created));
    out.add("capacity", uint64_t(channel.capacity));
    out.add("sends", channel.sends.load());
    out.add("receives", channel.receives.load());
    out.add("values", channel.values.load());
    out.add("mostHeld", channel.mostHeld.load());
    writeSides(out, {at.waits.senders.times, at.waits.receivers.times},
               {at.waits.senders.ticks, at.waits.receivers.ticks}, rate);
    out.add("sendersWaiting", at.waiting[0]);
    out.add("receiversWaiting", at.waiting[1]);
    writePlaces(out, "senderPlaces", at.waits.senders, rate);
    writePlaces(out, "receiverPlaces", at.waits.receivers, rate);
    writeChannelWindows(out, {&at}, second, rate);
    out.close();
}

// The channels beyond the listed ones, added up.
void writeOtherChannels(Json &out, const std::vector<ChannelNow> &channels, uint64_t second,
                        double rate) {
    std::vector<const ChannelNow *> rest;
    uint64_t waits[2] = {}, ticks[2] = {}, waiting[2] = {};
    for (size_t i = kMostChannels; i < channels.size(); ++i) {
        const ChannelNow &at = channels[i];
        rest.push_back(&at);
        waits[0] += at.waits.senders.times;
        waits[1] += at.waits.receivers.times;
        ticks[0] += at.waits.senders.ticks;
        ticks[1] += at.waits.receivers.ticks;
        waiting[0] += at.waiting[0];
        waiting[1] += at.waiting[1];
    }
    out.open("otherChannels");
    out.add("count", uint64_t(rest.size()));
    writeSides(out, waits, ticks, rate);
    out.add("sendersWaiting", waiting[0]);
    out.add("receiversWaiting", waiting[1]);
    writeChannelWindows(out, rest, second, rate);
    out.close();
}

} // namespace

// The one that held its threads longest first.
void writeChannels(Json &out, Session &session, uint64_t second, double rate) {
    std::unordered_map<const Object *, ObjectWaits> waits;
    for (Shard &shard : session.shards) {
        std::lock_guard<std::mutex> lock(shard.lock);
        for (const auto &[object, seen] : shard.waits.objects) {
            waits[object].senders.add(seen.senders);
            waits[object].receivers.add(seen.receivers);
        }
    }
    std::vector<ChannelNow> channels;
    uint64_t now = ticks();
    for (const Object &channel : session.program.waits.objects()) {
        if (!channel.channel)
            continue;
        ChannelNow at{&channel, waits[&channel], {}, {}};
        {
            std::lock_guard<std::mutex> lock(channel.parkedLock);
            at.parked = channel.parked;
        }
        for (const Parked &thread : at.parked) {
            ++at.waiting[thread.receiving];
            WaitTimes &side = thread.receiving ? at.waits.receivers : at.waits.senders;
            side.add(thread.place, now > thread.since ? now - thread.since : 0);
        }
        channels.push_back(std::move(at));
    }
    std::stable_sort(channels.begin(), channels.end(), [](const auto &a, const auto &b) {
        uint64_t first = a.waits.senders.ticks + a.waits.receivers.ticks;
        uint64_t next = b.waits.senders.ticks + b.waits.receivers.ticks;
        return first != next ? first > next
                             : a.waiting[0] + a.waiting[1] > b.waiting[0] + b.waiting[1];
    });
    out.open("channels", '[');
    for (size_t i = 0; i < channels.size() && i < kMostChannels; ++i)
        writeChannel(out, channels[i], second, rate);
    out.close(']');
    writeOtherChannels(out, channels, second, rate);
}

} // namespace saqut::rt::lab
