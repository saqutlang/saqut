// T-0 experiment switches (NEXT-MISSION T-0, DECISIONS.md K-104): an RC operation counter
// (--rc-count) and a no-RC bump-allocator mode (--norc=<bytes>) used to measure the ceiling of an
// ideal tracing GC. Exists only in -DSAQUT_EXPERIMENT=ON builds; the normal binary has constant
// `false` flags and no code. The experiment never changes language behaviour.
#pragma once

#include <cstddef>
#include <cstdint>

namespace saqut::experiment {

#ifdef SAQUT_EXPERIMENT
struct State {
    bool countRc = false;     // generated code calls rt_exp_retain / rt_exp_release
    bool perfMap = false;     // --perf-map: JIT symbols to /tmp/perf-<pid>.map
    bool fastAlloc = false;   // --alloc=fast: size-class allocator in a reserved region (T-0b)
    bool special = false;     // any experiment mode that changes rt_alloc / rt_free
    bool noRc = false;        // no retain/release is generated; rt_alloc bumps a region
    uint8_t *region = nullptr;
    size_t regionBytes = 0;
    size_t used = 0;
    int64_t allocations = 0;  // rt_new calls
    int64_t retains = 0;
    int64_t releases = 0;
    int64_t bytesAllocated = 0; // every rt_alloc, 16-byte rounded (array data blocks included)
    double fillMilliseconds = 0;
};
extern State gState; // a plain global: no function-local static guard on the allocation path
inline State &state() { return gState; }
inline bool countRc() { return state().countRc; }
inline bool noRc() { return state().noRc; }
// Maps the NORC region (MAP_POPULATE) and records the fill time; false on failure.
bool openRegion(size_t bytes);
// T-0b fast allocator (size classes 16..512, 64 KiB chunks, no header, free lists); null = use malloc.
bool openFastAllocator(size_t reserveBytes);
void *fastAllocate(size_t size);
bool fastOwns(const void *p);
void fastRelease(void *p);
int fastAllocatorSelfTest(); // returns the number of failed checks
void printCounters();
#else
constexpr bool countRc() { return false; }
constexpr bool noRc() { return false; }
#endif

} // namespace saqut::experiment
