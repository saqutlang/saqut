// The foreign functions of std/random.sqt: the generator of the module (xoshiro256**, one state
// per OS thread, so no lock) and the kernel's `getrandom` for secrets.
#include "ForeignPrototypes.h"
#include "runtime/ffi.h"
#include "runtime/heap.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cerrno>
#include <sys/random.h>
#include <time.h>
#include <vector>

namespace saqut::rt {

namespace {

// Requests up to this size are answered at once; larger ones run on the blocking pool.
constexpr int64_t kInlineRandomBytes = 256;

// 0, or the errno of the failure.
int fillFromKernel(void *into, size_t length, unsigned flags) {
    auto *at = static_cast<unsigned char *>(into);
    while (length > 0) {
        ssize_t got = getrandom(at, length, flags);
        if (got < 0 && errno == EINTR)
            continue;
        if (got < 0)
            return errno;
        at += got; // a call may give less than asked
        length -= static_cast<size_t>(got);
    }
    return 0;
}

struct RandomJob final : BlockingJob {
    std::vector<unsigned char> bytes;
    int error = 0;
    void run() override { error = fillFromKernel(bytes.data(), bytes.size(), 0); }
};

struct Generator {
    uint64_t state[4] = {};
    bool seeded = false;
};

thread_local Generator tGenerator;

void seed(Generator &generator) {
    if (fillFromKernel(generator.state, sizeof generator.state, GRND_NONBLOCK) != 0) {
        // the pool of the kernel is not ready (early boot): the clock and the place in memory
        timespec now{};
        clock_gettime(CLOCK_MONOTONIC, &now);
        generator.state[0] = static_cast<uint64_t>(now.tv_nsec) ^ 0x9E3779B97F4A7C15u;
        generator.state[1] = reinterpret_cast<uintptr_t>(&generator);
    }
    if ((generator.state[0] | generator.state[1] | generator.state[2] | generator.state[3]) == 0)
        generator.state[0] = 1;      // the all-zero state gives only zeros
    if (compilerMutation() == 961) { // mutation 961: every run has the same seed
        generator.state[0] = 1;
        generator.state[1] = generator.state[2] = generator.state[3] = 0;
    }
    generator.seeded = true;
}

uint64_t rotate(uint64_t value, int count) { return (value << count) | (value >> (64 - count)); }

} // namespace

extern "C" {

uint64_t rt_random_next() {
    stackHeadroom();
    Generator &generator = tGenerator;
    if (!generator.seeded)
        seed(generator);
    uint64_t *s = generator.state;
    uint64_t result = rotate(s[1] * 5, 7) * 9;
    uint64_t shifted = s[1] << 17;
    s[2] ^= s[0];
    s[3] ^= s[1];
    s[1] ^= s[2];
    s[0] ^= s[3];
    s[2] ^= shifted;
    s[3] = rotate(s[3], 45);
    return result;
}

// `into` (an empty `byte[]`) gets `count` bytes of the kernel's generator.
bool rt_random_secure(void *into, int32_t count) {
    stackHeadroom();
    if (count <= kInlineRandomBytes) {
        unsigned char small[kInlineRandomBytes];
        if (fillFromKernel(small, static_cast<size_t>(count), GRND_NONBLOCK) == 0) {
            fillBytes(into, {reinterpret_cast<char *>(small), static_cast<size_t>(count)});
            return true;
        }
    }
    auto job = std::make_shared<RandomJob>();
    job->bytes.resize(static_cast<size_t>(count));
    runBlocking(job);
    setForeignError(job->error);
    if (job->error != 0)
        return false;
    if (compilerMutation() == 963) // mutation 963: the pool's answer is replaced by zeros
        std::fill(job->bytes.begin(), job->bytes.end(), 0);
    fillBytes(into, {reinterpret_cast<char *>(job->bytes.data()), job->bytes.size()});
    return true;
}

} // extern "C"

} // namespace saqut::rt
