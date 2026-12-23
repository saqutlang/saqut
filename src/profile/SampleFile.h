// The sample files of the profiled runs, read back (support/ProfileFormat.h).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace saqut::profile {

struct Record {
    uint32_t weight = 0;
    uint64_t pc = 0; // addresses are those of the file, not of the run
    std::vector<uint64_t> frames;
    std::vector<uint64_t> candidates;
};

struct SampleSet {
    std::vector<Record> records;
    uint64_t dropped = 0;        // samples that found the buffer full
    uint64_t threadFailures = 0; // OS threads that were not sampled
};

// Adds the samples of one run; false: the file is missing or is not a sample file.
bool readSamples(const std::string &path, SampleSet &set);

} // namespace saqut::profile
