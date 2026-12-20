// T-0 experiment state and the NORC region (see Experiment.h, NEXT-MISSION T-0).
#include "runtime/Experiment.h"

#ifdef SAQUT_EXPERIMENT
#include <chrono>
#include <cstdio>
#include <sys/mman.h>

namespace saqut::experiment {

State &state() {
    static State s;
    return s;
}

bool openRegion(size_t bytes) {
    auto t0 = std::chrono::steady_clock::now();
    // No MADV_HUGEPAGE in either mode: the THP setting stays whatever the system has (reported).
    void *p = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_POPULATE, -1, 0);
    if (p == MAP_FAILED) return false;
    auto t1 = std::chrono::steady_clock::now();
    State &s = state();
    s.region = static_cast<uint8_t *>(p);
    s.regionBytes = bytes;
    s.used = 0;
    s.fillMilliseconds = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return true;
}

void printCounters() {
    State &s = state();
    if (s.countRc) {
        double perAllocation = s.allocations ? (double)(s.retains + s.releases) / (double)s.allocations : 0.0;
        std::fprintf(stderr,
                     "[rc-count] allocations=%lld retains=%lld releases=%lld bytes_allocated=%lld "
                     "retain+release_per_allocation=%.3f\n",
                     (long long)s.allocations, (long long)s.retains, (long long)s.releases,
                     (long long)s.bytesAllocated, perAllocation);
    }
    if (s.noRc)
        std::fprintf(stderr, "[norc] region=%zu used=%zu fill_ms=%.1f\n", s.regionBytes, s.used,
                     s.fillMilliseconds);
}

} // namespace saqut::experiment
#endif
