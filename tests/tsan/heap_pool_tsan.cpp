// ThreadSanitizer check of the process-wide empty page pool (K-117): several OS threads create heaps, allocate,
// free and destroy them at the same time. Build and run: scripts/tsan_heap_pool.sh
#include "runtime/config.h"
#include "runtime/heap.h"

#include <cstdio>
#include <thread>
#include <vector>

extern "C" [[noreturn]] void rt_panic(int32_t, const char *, int32_t, int32_t) {
    std::fputs("panic in the heap test\n", stderr);
    std::abort();
}

int main() {
    using namespace saqut::rt;
    heapSetMallocMode(false);
    size_t perPage = (config::kHeapPageBytes - 96) / 256;
    std::vector<std::thread> threads;
    for (int t = 0; t < 8; ++t)
        threads.emplace_back([&] {
            for (int round = 0; round < 30; ++round) {
                Heap *heap = heapCreate();
                std::vector<void *> held;
                for (size_t i = 0; i < perPage * 40; ++i) held.push_back(heapAlloc(heap, 256, BlockKind::Raw));
                for (void *block : held) heapFree(block);
                heapDestroy(heap);
            }
        });
    for (std::thread &thread : threads) thread.join();
    if (heapSharedPoolPages() > config::kSharedIdlePages) {
        std::puts("FAIL: pool over its limit");
        return 1;
    }
    heapTrimSharedPool();
    std::puts("heap pool tsan test: ok");
    return 0;
}
