// The sample file of `saqut bench --profile` (K-146): written through a shared mapping by the
// sampler inside the profiled program (runtime/profile/), read by the driver (profile/). A mapping
// keeps every sample however the program ends: return, `exit()` or a panic.
#pragma once

#include <atomic>
#include <cstdint>

namespace saqut::profile {

inline constexpr uint64_t kSampleMagic = 0x31464f5250715361; // "aSqPROF1"
inline constexpr uint64_t kSampleCapacity = uint64_t{1} << 17;
inline constexpr int kMaxFrames = 24;    // return addresses found through the frame pointers
inline constexpr int kMaxCandidates = 8; // words near the stack pointer that point into the code
inline constexpr long kSampleIntervalNanos = 1000000; // of CPU time of one OS thread

struct SampleHeader {
    uint64_t magic;
    uint64_t loadBase; // where the executable was loaded
    uint64_t textLow;  // its executable segment, as loaded
    uint64_t textHigh;
    uint64_t capacity;
    std::atomic<uint64_t> next;           // slots claimed; beyond `capacity` they were dropped
    std::atomic<uint64_t> threadFailures; // OS threads that could not be given a timer
};

struct Sample {
    std::atomic<uint32_t> weight; // timer periods it stands for; written last, 0: incomplete
    uint16_t frameCount;
    uint16_t candidateCount;
    uint64_t pc;
    uint64_t frames[kMaxFrames];
    uint64_t candidates[kMaxCandidates];
};

} // namespace saqut::profile
