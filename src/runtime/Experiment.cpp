// T-0 experiment state and the NORC region (see Experiment.h, NEXT-MISSION T-0).
#include "runtime/Experiment.h"

#ifdef SAQUT_EXPERIMENT
#include <chrono>
#include <cstdio>
#include <sys/mman.h>

namespace saqut::experiment {

State gState;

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

// ---- T-0b fast allocator. One reserved virtual region split into 64 KiB chunks; a chunk serves a
// single size class (16-byte multiples up to 512), recorded in a side table so a chunk has no
// header. Free objects form a per-class intrusive list (the next pointer lives in the first
// 8 bytes). Single thread, memory is never returned to the OS (experiment).
namespace {
constexpr size_t kChunkBytes = 64 * 1024;
constexpr size_t kClassCount = 32;
constexpr size_t kMaxChunks = (size_t)1 << 20; // 64 GiB / 64 KiB
uint8_t *fastBase = nullptr;
size_t fastChunks = 0, fastNextChunk = 0;
uint8_t classOfChunk[kMaxChunks];
void *freeList[kClassCount + 1];
uint8_t *bumpCursor[kClassCount + 1], *bumpEnd[kClassCount + 1];
} // namespace

bool openFastAllocator(size_t reserveBytes) {
    size_t bytes = reserveBytes > kMaxChunks * kChunkBytes ? kMaxChunks * kChunkBytes : reserveBytes;
    void *p = mmap(nullptr, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (p == MAP_FAILED) return false;
    fastBase = static_cast<uint8_t *>(p);
    fastChunks = bytes / kChunkBytes;
    fastNextChunk = 0;
    state().fastAlloc = true;
    state().special = true;
    return true;
}

bool fastOwns(const void *p) {
    auto *b = static_cast<const uint8_t *>(p);
    return b >= fastBase && b < fastBase + fastChunks * kChunkBytes;
}

void *fastAllocate(size_t size) {
    if (size > 512) return nullptr;
    size_t cls = (size + 15) >> 4;
    if (cls == 0) cls = 1;
    if (void *head = freeList[cls]) {
        freeList[cls] = *static_cast<void **>(head);
        return head;
    }
    size_t bytes = cls << 4;
    if (bumpCursor[cls] + bytes > bumpEnd[cls] || !bumpCursor[cls]) {
        if (fastNextChunk >= fastChunks) return nullptr; // region exhausted: malloc takes over
        classOfChunk[fastNextChunk] = (uint8_t)cls;
        bumpCursor[cls] = fastBase + fastNextChunk * kChunkBytes;
        bumpEnd[cls] = bumpCursor[cls] + kChunkBytes;
        ++fastNextChunk;
    }
    void *p = bumpCursor[cls];
    bumpCursor[cls] += bytes;
    return p;
}

void fastRelease(void *p) {
    size_t cls = classOfChunk[(static_cast<uint8_t *>(p) - fastBase) / kChunkBytes];
    *static_cast<void **>(p) = freeList[cls];
    freeList[cls] = p;
}

// Unit test (`saqut fastalloctest`): every class allocates, frees and reuses; then 10 M random
// operations with a fixed seed keep 4096 live blocks, each filled with a per-block pattern that is
// verified before it is freed.
int fastAllocatorSelfTest() {
    int failed = 0;
    auto check = [&](bool ok, const char *what) {
        if (!ok) { ++failed; std::fprintf(stderr, "FAIL fast allocator: %s\n", what); }
    };
    if (!openFastAllocator((size_t)1 << 32)) { std::fputs("FAIL: no region\n", stderr); return 1; }
    for (size_t size = 1; size <= 512; ++size) {
        void *a = fastAllocate(size), *b = fastAllocate(size);
        check(a && b && a != b && fastOwns(a), "class allocate");
        fastRelease(a);
        check(fastAllocate(size) == a, "freed block is reused first");
        fastRelease(b);
    }
    check(fastAllocate(513) == nullptr, "513 bytes goes to malloc");
    struct Slot { uint8_t *p; size_t size; uint8_t tag; };
    static Slot slots[4096];
    uint64_t x = 88172645463325252ull;
    auto next = [&] { x ^= x << 13; x ^= x >> 7; x ^= x << 17; return x; };
    for (int i = 0; i < 10000000; ++i) {
        Slot &s = slots[next() % 4096];
        if (s.p) {
            bool ok = true;
            for (size_t k = 0; k < s.size; ++k) ok &= s.p[k] == s.tag;
            check(ok, "content pattern intact");
            fastRelease(s.p);
            s.p = nullptr;
        } else {
            s.size = 1 + next() % 512;
            s.tag = (uint8_t)next();
            s.p = static_cast<uint8_t *>(fastAllocate(s.size));
            check(s.p != nullptr, "allocation");
            if (s.p) for (size_t k = 0; k < s.size; ++k) s.p[k] = s.tag;
        }
        if (failed > 5) break;
    }
    std::printf("fast allocator self test: %d failed\n", failed);
    return failed;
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
