// What each sample counts for: a kind of work, and the user's function it happened in.
#pragma once

#include "profile/Categories.h"
#include "profile/SampleFile.h"

#include <array>
#include <map>
#include <string>
#include <tuple>

namespace saqut::profile {

struct FunctionKey {
    std::string name;
    std::string file;
    unsigned line = 0;
    bool operator<(const FunctionKey &other) const {
        return std::tie(name, file, line) < std::tie(other.name, other.file, other.line);
    }
};

struct Totals {
    uint64_t all = 0;     // timer periods of the program's work
    uint64_t start = 0;   // timer periods of its start and exit, not in `all`
    size_t samples = 0;   // the samples in `all`
    std::array<uint64_t, kKinds> kinds{};
    std::map<FunctionKey, uint64_t> functions;
};

Totals attribute(const SampleSet &samples, ProgramImage &image);

} // namespace saqut::profile
