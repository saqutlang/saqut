// The hashes behind `__hash` (std/map.sqt, the `Hashable` constraint): SipHash-1-3 keyed with a
// seed drawn once per process, so that keys that come from outside cannot be chosen to collide.
// Maps keep insertion order, so the seed never shows in the output of a program.
#include "runtime/RuntimeFunctions.h"
#include "runtime/ffi.h"
#include "runtime/rt.h"
#include "support/CompilerMutation.h"

#include <atomic>
#include <cstring>
#include <sys/random.h>
#include <time.h>

namespace saqut::rt {

namespace {

struct HashSeed {
    uint64_t first = 0;
    uint64_t second = 0;
    HashSeed() {
        uint64_t words[2];
        if (getrandom(words, sizeof words, GRND_NONBLOCK) == static_cast<ssize_t>(sizeof words)) {
            first = words[0];
            second = words[1];
        } else { // the pool of the kernel is not ready (early boot): the clock and an address
            timespec now{};
            clock_gettime(CLOCK_MONOTONIC, &now);
            first = static_cast<uint64_t>(now.tv_nsec) ^ 0x9E3779B97F4A7C15u;
            second = reinterpret_cast<uintptr_t>(this);
        }
    }
};

const HashSeed &hashSeed() {
    static const HashSeed seed;
    return seed;
}

uint64_t rotate(uint64_t value, int count) { return (value << count) | (value >> (64 - count)); }

struct SipState {
    uint64_t v0, v1, v2, v3;

    void round() {
        v0 += v1;
        v1 = rotate(v1, 13) ^ v0;
        v0 = rotate(v0, 32);
        v2 += v3;
        v3 = rotate(v3, 16) ^ v2;
        v0 += v3;
        v3 = rotate(v3, 21) ^ v0;
        v2 += v1;
        v1 = rotate(v1, 17) ^ v2;
        v2 = rotate(v2, 32);
    }

    void block(uint64_t word) {
        v3 ^= word;
        round();
        v0 ^= word;
    }
};

uint64_t sipHash(const unsigned char *bytes, size_t length) {
    const HashSeed &seed = hashSeed();
    SipState state{seed.first ^ 0x736f6d6570736575u, seed.second ^ 0x646f72616e646f6du,
                   seed.first ^ 0x6c7967656e657261u, seed.second ^ 0x7465646279746573u};
    size_t at = 0;
    for (; at + 8 <= length; at += 8) {
        uint64_t word;
        std::memcpy(&word, bytes + at, 8);
        state.block(word);
    }
    uint64_t last = static_cast<uint64_t>(length) << 56;
    if (at < length) {
        uint64_t rest = 0;
        std::memcpy(&rest, bytes + at, length - at);
        last |= rest;
    }
    state.block(last);
    state.v2 ^= 0xff;
    state.round();
    state.round();
    state.round();
    return state.v0 ^ state.v1 ^ state.v2 ^ state.v3;
}

std::atomic<uint64_t> gCalls{0}; // only for the mutations

} // namespace

extern "C" {

int64_t rt_hash_integer(int64_t value) {
    unsigned char bytes[8];
    std::memcpy(bytes, &value, 8);
    uint64_t hash = sipHash(bytes, 8);
    if (compilerMutation() == 983) // mutation 983: the hash of a number differs between calls
        hash += gCalls.fetch_add(1);
    return static_cast<int64_t>(hash);
}

int64_t rt_hash_string(void *text) {
    std::string_view bytes = stringBytes(text);
    if (compilerMutation() == 982) // mutation 982: the hash of the object, not of its bytes
        return rt_hash_integer(reinterpret_cast<int64_t>(text));
    return static_cast<int64_t>(
        sipHash(reinterpret_cast<const unsigned char *>(bytes.data()), bytes.size()));
}

} // extern "C"

} // namespace saqut::rt
