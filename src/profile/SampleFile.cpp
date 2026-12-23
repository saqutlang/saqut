// Reading a sample file (profile/SampleFile.h). Addresses outside the executable stay outside it
// after the load address is taken away.
#include "profile/SampleFile.h"

#include "support/ProfileFormat.h"

#include <algorithm>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace saqut::profile {

namespace {

Record recordOf(const Sample &sample, uint32_t weight, uint64_t base) {
    Record record;
    record.weight = weight;
    record.pc = sample.pc - base;
    int frames = std::min<int>(sample.frameCount, kMaxFrames);
    int candidates = std::min<int>(sample.candidateCount, kMaxCandidates);
    for (int i = 0; i < frames; ++i)
        record.frames.push_back(sample.frames[i] - base);
    for (int i = 0; i < candidates; ++i)
        record.candidates.push_back(sample.candidates[i] - base);
    return record;
}

} // namespace

bool readSamples(const std::string &path, SampleSet &set) {
    int file = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (file < 0)
        return false;
    struct stat status{};
    void *memory = MAP_FAILED;
    if (fstat(file, &status) == 0 && status.st_size >= (off_t)sizeof(SampleHeader))
        memory = mmap(nullptr, status.st_size, PROT_READ, MAP_PRIVATE, file, 0);
    close(file);
    if (memory == MAP_FAILED)
        return false;
    const auto *header = static_cast<const SampleHeader *>(memory);
    const auto *samples = reinterpret_cast<const Sample *>(header + 1);
    uint64_t room = (status.st_size - sizeof(SampleHeader)) / sizeof(Sample);
    bool valid = header->magic == kSampleMagic && header->capacity <= room;
    if (valid) {
        uint64_t claimed = header->next.load();
        for (uint64_t i = 0; i < std::min(claimed, header->capacity); ++i)
            if (uint32_t weight = samples[i].weight.load())
                set.records.push_back(recordOf(samples[i], weight, header->loadBase));
        set.dropped += claimed > header->capacity ? claimed - header->capacity : 0;
        set.threadFailures += header->threadFailures.load();
    }
    munmap(memory, status.st_size);
    return valid;
}

} // namespace saqut::profile
