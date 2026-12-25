#include "runner/HeapTests.h"
#include "runtime/RuntimeFunctions.h"

#include "runtime/config.h"
#include "runtime/heap.h"
#include "runtime/isolate.h"
#include "runtime/rt.h"

#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>

namespace saqut::driver {

namespace {

using namespace saqut::rt;

int gFails = 0, gChecks = 0;

void check(bool ok, const char *what) {
    ++gChecks;
    if (!ok) {
        ++gFails;
        std::printf("  [FAIL] heap: %s\n", what);
    }
}

void sizeClasses() {
    check(heapClassCount() == 32, "32 size classes");
    check(heapClassBytes(0) == 16 && heapClassBytes(15) == 256, "16..256 in steps of 16");
    check(heapClassBytes(16) == 320 && heapClassBytes(19) == 512, "four steps between 256 and 512");
    check(heapClassBytes(27) == 2048 && heapClassBytes(28) == 4096 && heapClassBytes(31) == 32768,
          "powers of two up to 32 KiB");
    bool monotone = true;
    for (size_t bytes = 1; bytes <= config::kLargeObjectBytes; ++bytes) {
        size_t index = heapClassOf(bytes);
        if (heapClassBytes(index) < bytes || (index > 0 && heapClassBytes(index - 1) >= bytes))
            monotone = false;
    }
    check(monotone, "every request size maps to the smallest class that fits");
}

void allocFreeReuse() {
    Heap *heap = heapCreate();
    void *a = heapAlloc(heap, 24, BlockKind::Object);
    check(heapOf(a) == heap, "heapOf finds the owner of a small block");
    heapFree(a);
    void *b = heapAlloc(heap, 24, BlockKind::Object);
    check(heapMallocMode() || a == b, "a freed block is reused");
    heapFree(b);
    check(heapStats(heap).liveBlocks == 0, "no live blocks after freeing");
    heapDestroy(heap);
}

void pageFillsAndEmpties() {
    Heap *heap = heapCreate();
    std::vector<void *> blocks;
    size_t perPage = (config::kHeapPageBytes - 96) / 256;
    for (size_t i = 0; i < perPage * 3; ++i)
        blocks.push_back(heapAlloc(heap, 256, BlockKind::Raw));
    HeapStats full = heapStats(heap);
    check(heapMallocMode() || full.pages == 3, "three pages hold three pages of blocks");
    check(full.liveBlocks == perPage * 3, "live block count");
    for (void *block : blocks)
        heapFree(block);
    HeapStats empty = heapStats(heap);
    check(empty.liveBlocks == 0 && empty.pages == 0, "a page with no live block leaves the heap");
    check(heapMallocMode() || empty.idlePages == 3, "empty pages are kept for reuse");
    heapDestroy(heap);
}

// The page emptied last is taken again as it is for the same size class and kind; for another one
// it is set up anew.
void emptiedPageIsTakenAgain() {
    heapTrimSharedPool();
    Heap *heap = heapCreate();
    for (int round = 0; round < 100; ++round) {
        void *block = heapAlloc(heap, 48, BlockKind::Object);
        std::memset(block, 1, 48);
        heapFree(block);
    }
    check(heapStats(heap).pages == 0 && (heapMallocMode() || heapStats(heap).idlePages == 1),
          "one block allocated and freed in a loop keeps one idle page");
    std::vector<unsigned char *> blocks;
    for (int i = 0; i < 8; ++i)
        blocks.push_back(static_cast<unsigned char *>(heapAlloc(heap, 48, BlockKind::Object)));
    for (int i = 0; i < 8; ++i)
        std::memset(blocks[i], i, 48);
    bool own = true;
    for (int i = 0; i < 8; ++i)
        own = own && blocks[i][0] == i && blocks[i][47] == i;
    check(own, "the blocks of a page taken again do not overlap");
    for (unsigned char *block : blocks)
        heapFree(block);
    // another size class, then another kind, on the same page
    for (BlockKind kind : {BlockKind::Object, BlockKind::Raw}) {
        auto *first = static_cast<unsigned char *>(heapAlloc(heap, 200, kind));
        auto *second = static_cast<unsigned char *>(heapAlloc(heap, 200, kind));
        std::memset(first, 1, 200);
        std::memset(second, 2, 200);
        check(first[0] == 1 && first[199] == 1, "an idle page of another class is set up anew");
        check(heapMallocMode() || heapStats(heap).pages == 1, "the idle page is the one in use");
        heapFree(first);
        heapFree(second);
    }
    check(heapStats(heap).liveBlocks == 0 && heapStats(heap).pages == 0, "the page left again");
    heapDestroy(heap);
}

// A loop that allocates and releases one block next to a full page of the same class: the only page
// with room stays in its list when it empties, counts as idle, and does not move to another heap.
void onlyOpenPageStays() {
    Heap *heap = heapCreate();
    size_t perPage = (config::kHeapPageBytes - kPageHeaderBytes) / 256;
    std::vector<void *> full;
    for (size_t i = 0; i < perPage; ++i)
        full.push_back(heapAlloc(heap, 256, BlockKind::Object));
    void *block = heapAlloc(heap, 256, BlockKind::Object);
    Page *open = heapPageOf(block);
    heapFree(block);
    check(heapMallocMode() || open->inPartial, "the only open page stays in its list");
    HeapStats stats = heapStats(heap);
    check(stats.liveBlocks == perPage, "the released block is not live");
    check(heapMallocMode() || (stats.pages == 1 && stats.idlePages == 1),
          "a kept empty page counts as idle");
    Heap *destination = heapCreate();
    heapAdopt(destination, heap);
    check(heapStats(destination).liveBlocks == perPage, "the full page moved");
    check(heapMallocMode() ||
              (heapStats(destination).idlePages == 0 && heapStats(heap).idlePages == 1),
          "the empty page stayed with its heap");
    for (void *held : full)
        heapFree(held);
    check(heapStats(destination).liveBlocks == 0, "the moved blocks were released");
    heapDestroy(heap);
    heapDestroy(destination);
}

// The counter of the listed empty pages against the pages themselves.
bool countsListedPages(const Heap *heap) {
    size_t listed = 0;
    for (const Page *page = heap->pages; page; page = page->next)
        listed += page->live == 0;
    return listed == heap->emptyListed &&
           heap->idleCount + heap->emptyListed <= config::kLocalIdlePages;
}

// Many classes empty one after another: the listed pages stop at the limit, a page over the limit
// leaves its list, and a loop at the limit keeps the count.
void listedPagesAreBounded() {
    if (heapMallocMode())
        return;
    Heap *heap = heapCreate();
    constexpr size_t kLimit = config::kLocalIdlePages, kClasses = kLimit + 4;
    bool bounded = true;
    for (size_t i = 0; i < kClasses; ++i) {
        void *block = heapAlloc(heap, heapClassBytes(i), BlockKind::Raw);
        bounded &= countsListedPages(heap);
        heapFree(block);
        bounded &= countsListedPages(heap) && heap->emptyListed == (i < kLimit ? i + 1 : kLimit);
    }
    check(bounded, "the listed empty pages stop at kLocalIdlePages");
    check(heapStats(heap).idlePages == kLimit && heapStats(heap).pages == 0,
          "the listed empty pages are reported as idle");
    for (int turn = 0; turn < 100; ++turn) {
        void *over = heapAlloc(heap, heapClassBytes(kLimit), BlockKind::Raw); // no listed page yet
        heapFree(over);
        bounded &= heap->emptyListed == kLimit && countsListedPages(heap);
        void *listed = heapAlloc(heap, heapClassBytes(0), BlockKind::Raw);
        bounded &= heap->emptyListed == kLimit - 1 && countsListedPages(heap);
        heapFree(listed);
        bounded &= heap->emptyListed == kLimit && countsListedPages(heap);
    }
    check(bounded, "a loop at the limit keeps the count");
    std::vector<void *> held;
    for (size_t i = 0; i < kClasses; ++i)
        held.push_back(heapAlloc(heap, heapClassBytes(i), BlockKind::Raw));
    check(heap->emptyListed == 0 && countsListedPages(heap), "the count returns to zero");
    for (void *block : held)
        heapFree(block);
    check(countsListedPages(heap), "releasing everything stays within the limit");
    heapDestroy(heap);
}

// Full pages fill the idle list, then a loop next to a full page: the first turn still releases
// the page, later turns keep it, because the turn took a page from the idle list.
void listedPageNextToAFullIdleList() {
    if (heapMallocMode())
        return;
    Heap *heap = heapCreate();
    size_t perPage = (config::kHeapPageBytes - kPageHeaderBytes) / 256;
    std::vector<void *> blocks;
    for (size_t i = 0; i < perPage * (config::kLocalIdlePages + 4); ++i)
        blocks.push_back(heapAlloc(heap, 256, BlockKind::Raw));
    for (void *block : blocks)
        heapFree(block);
    check(countsListedPages(heap) && heapStats(heap).idlePages == config::kLocalIdlePages,
          "idle and listed pages share one limit");
    bool bounded = true;
    for (int turn = 0; turn < 50; ++turn) {
        void *block = heapAlloc(heap, 64, BlockKind::Raw);
        bounded &= countsListedPages(heap);
        heapFree(block);
        bounded &= countsListedPages(heap);
    }
    check(bounded && heap->emptyListed == 2,
          "a second class gets its listed page within the limit");
    heapDestroy(heap);
}

// A listed empty page when its heap is adopted from, emptied by another thread, and retired.
void listedPageAcrossHeaps() {
    if (heapMallocMode())
        return;
    heapTrimSharedPool();
    size_t before = heapMappedCount();
    Heap *source = heapCreate(), *destination = heapCreate();
    void *block = heapAlloc(source, 64, BlockKind::Object);
    heapReleaseRemote(block);
    heapDrainRemote(source);
    check(source->emptyListed == 1 && countsListedPages(source),
          "a page emptied by a remote release is listed and counted");
    heapAdopt(destination, source);
    check(source->emptyListed == 1 && countsListedPages(source) && countsListedPages(destination) &&
              destination->emptyListed == 0,
          "adopting leaves the listed empty page and its count");
    void *again = heapAlloc(source, 64, BlockKind::Object);
    check(heapOf(again) == source && source->emptyListed == 0, "the source serves it again");
    heapFree(again);
    heapRetire(source);
    Heap *recycled = heapCreate();
    check(recycled == source && recycled->emptyListed == 0 && recycled->pages == nullptr,
          "a retired heap starts again with no listed page");
    heapDestroy(recycled);
    heapDestroy(destination);
    heapTrimSharedPool();
    check(heapMappedCount() == before, "retiring gives the listed page back");
}

// K-117: an isolate keeps kLocalIdlePages empty pages, the next ones go to the process-wide pool
// (at most kSharedIdlePages), the rest are unmapped; a new page is taken from the local list first,
// then the pool.
void idlePagesAreBounded() {
    heapTrimSharedPool();
    Heap *heap = heapCreate();
    size_t perPage = (config::kHeapPageBytes - 96) / 256;
    size_t pages = config::kLocalIdlePages + config::kSharedIdlePages + 40;
    std::vector<void *> blocks;
    for (size_t i = 0; i < perPage * pages; ++i)
        blocks.push_back(heapAlloc(heap, 256, BlockKind::Raw));
    size_t mappedFull = heapMappedCount();
    for (void *block : blocks)
        heapFree(block);
    HeapStats empty = heapStats(heap);
    check(heapMallocMode() || empty.idlePages == config::kLocalIdlePages,
          "local idle pages stop at kLocalIdlePages");
    check(heapMallocMode() || heapSharedPoolPages() == config::kSharedIdlePages,
          "the shared pool fills up to kSharedIdlePages");
    check(heapMallocMode() || mappedFull - heapMappedCount() == 40,
          "pages beyond both limits are unmapped");
    blocks.clear();
    for (size_t i = 0; i < perPage * config::kLocalIdlePages; ++i)
        blocks.push_back(heapAlloc(heap, 256, BlockKind::Raw));
    check(heapMallocMode() ||
              (heapStats(heap).idlePages == 0 && heapSharedPoolPages() == config::kSharedIdlePages),
          "local pages are reused before the pool is touched");
    for (size_t i = 0; i < perPage * 10; ++i)
        blocks.push_back(heapAlloc(heap, 256, BlockKind::Raw));
    check(heapMallocMode() || heapSharedPoolPages() == config::kSharedIdlePages - 10,
          "then the pool gives its pages");
    for (void *block : blocks)
        heapFree(block);
    heapDestroy(heap);
    heapTrimSharedPool();
}

// Another isolate (another OS thread) reuses the pages the first one released through the shared
// pool.
void sharedPoolAcrossThreads() {
    heapTrimSharedPool();
    size_t perPage = (config::kHeapPageBytes - 96) / 256;
    Heap *first = heapCreate();
    std::vector<void *> blocks;
    for (size_t i = 0; i < perPage * 200; ++i)
        blocks.push_back(heapAlloc(first, 256, BlockKind::Raw));
    for (void *block : blocks)
        heapFree(block);
    heapDestroy(first); // its idle pages and its remaining pages go to the pool
    size_t pooled = heapSharedPoolPages();
    check(heapMallocMode() || pooled >= 200 - config::kLocalIdlePages,
          "a destroyed heap hands its pages to the pool");
    size_t mapped = heapMappedCount();
    size_t reused = 0;
    std::thread other([&] {
        Heap *second = heapCreate();
        std::vector<void *> held;
        for (size_t i = 0; i < perPage * 100; ++i)
            held.push_back(heapAlloc(second, 256, BlockKind::Raw));
        reused = heapMappedCount();
        for (void *block : held)
            heapFree(block);
        heapDestroy(second);
    });
    other.join();
    check(heapMallocMode() || reused == mapped,
          "a heap of another thread takes its pages from the pool, no new mapping");
    // four threads cycle pages through the pool at the same time
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t)
        threads.emplace_back([&] {
            for (int round = 0; round < 20; ++round) {
                Heap *heap = heapCreate();
                std::vector<void *> held;
                for (size_t i = 0; i < perPage * 20; ++i)
                    held.push_back(heapAlloc(heap, 256, BlockKind::Raw));
                for (void *block : held)
                    heapFree(block);
                heapDestroy(heap);
            }
        });
    for (std::thread &thread : threads)
        thread.join();
    check(heapMallocMode() || heapSharedPoolPages() <= config::kSharedIdlePages,
          "the pool never exceeds its limit");
    heapTrimSharedPool();
}

void fullPages() {
    Heap *heap = heapCreate();
    std::vector<void *> held{heapAlloc(heap, 256, BlockKind::Raw)};
    while (heapPageOf(held.back()) == heapPageOf(held.front())) // until the first page is full
        held.push_back(heapAlloc(heap, 256, BlockKind::Raw));
    held.pop_back();
    heapFree(held[1]); // the full page has room again
    bool found = false;
    for (size_t i = 0; i < 2 * held.size() && !found; ++i)
        found = heapAlloc(heap, 256, BlockKind::Raw) == held[1];
    check(heapMallocMode() || found, "a block freed in a full page is served again");
    heapDestroy(heap);
}

void orphanedPages() {
    heapTrimSharedPool();
    size_t before = heapMappedCount();
    Heap *heap = heapCreate();
    std::vector<void *> held;
    for (int i = 0; i < 2000; ++i)
        held.push_back(heapAlloc(heap, 256, BlockKind::Raw));
    heapRetire(heap); // the pages are orphaned: their blocks are still out
    for (void *block : held)
        heapReleaseRemote(block);
    heapTrimSharedPool();
    check(heapMallocMode() || heapMappedCount() == before,
          "the last block of an orphaned page gives the page back");
}

void largeObjects() {
    Heap *heap = heapCreate();
    size_t big = config::kLargeObjectBytes * 5 + 7;
    auto *p = static_cast<unsigned char *>(heapAlloc(heap, big, BlockKind::Raw));
    std::memset(p, 0x5A, big);
    check(heapOf(p) == heap, "heapOf finds the owner of a large object");
    check(heapMallocMode() || heapStats(heap).largeObjects == 1, "one large object counted");
    check(heapStats(heap).liveBytes >= big, "large object bytes are counted");
    heapFree(p);
    check(heapStats(heap).liveBlocks == 0 && heapStats(heap).largeObjects == 0,
          "freeing a large object empties the stats");
    void *q = heapAlloc(heap, big, BlockKind::Raw);
    check(heapMallocMode() || q == p,
          "a freed large mapping is reused for the next request of its size");
    heapDestroy(heap); // takes q with it
}

void destroyCounters() {
    heapTrimSharedPool();
    size_t before = heapMappedCount();
    Heap *heap = heapCreate();
    for (int i = 0; i < 1000; ++i)
        heapAlloc(heap, 40 + (size_t)i, BlockKind::Raw);
    heapAlloc(heap, config::kLargeObjectBytes + 1, BlockKind::Raw);
    check(heapStats(heap).liveBlocks == 1001, "1001 live blocks before destroy");
    check(heapMallocMode() || heapMappedCount() > before, "the heap holds mappings before destroy");
    heapDestroy(heap);
    heapTrimSharedPool(); // the pages of a destroyed heap wait in the pool (K-117)
    check(heapMallocMode() || heapMappedCount() == before,
          "heapDestroy gives back every page and every large object");
}

void adopt() {
    Heap *from = heapCreate(), *to = heapCreate();
    void *small = heapAlloc(from, 64, BlockKind::Object);
    void *large = heapAlloc(from, config::kLargeObjectBytes * 2, BlockKind::Raw);
    heapAdopt(to, from);
    check(heapOf(small) == to && heapOf(large) == to,
          "heapOf returns the new owner after heapAdopt");
    check(heapStats(from).liveBlocks == 0 && heapStats(to).liveBlocks == 2,
          "the stats move with the pages");
    heapFree(small); // the adopted heap serves the freed block again
    void *again = heapAlloc(to, 64, BlockKind::Object);
    check(heapOf(again) == to, "an adopted heap keeps allocating");
    heapDestroy(from);
    heapDestroy(to);
}

struct Counter {
    size_t objects = 0;
};

void walker() {
    Heap *heap = heapCreate();
    std::vector<void *> objects;
    for (int i = 0; i < 100; ++i) {
        auto *o = static_cast<int64_t *>(heapAlloc(heap, 48, BlockKind::Object));
        o[0] = 1;
        objects.push_back(o);
        heapAlloc(heap, 48, BlockKind::Raw); // raw data is never visited
    }
    for (size_t i = 0; i < objects.size(); i += 2)
        heapFree(objects[i]);
    Counter counter;
    heapForEachObject(
        heap, [](void *, int64_t, void *context) { ++static_cast<Counter *>(context)->objects; },
        &counter);
    check(counter.objects == 50,
          "the walker visits live objects only (no free blocks, no raw blocks)");
    heapDestroy(heap);
}

// 1 million random allocations and frees with a fixed seed; every live block keeps a byte pattern.
void randomOperations() {
    Heap *heap = heapCreate();
    struct Live {
        unsigned char *pointer;
        size_t bytes;
        unsigned char pattern;
    };
    std::vector<Live> live;
    uint64_t state = 0x9E3779B97F4A7C15ull;
    auto next = [&] {
        state ^= state << 13;
        state ^= state >> 7;
        state ^= state << 17;
        return state;
    };
    bool intact = true;
    for (int step = 0; step < 1000000; ++step) {
        if (live.size() < 2000 && (live.empty() || next() % 5 < 3)) {
            size_t bytes = 1 + next() % (next() % 50 == 0 ? 70000 : 3000);
            auto *p = static_cast<unsigned char *>(
                heapAlloc(heap, bytes, next() % 2 ? BlockKind::Object : BlockKind::Raw));
            unsigned char pattern = (unsigned char)next();
            std::memset(p, pattern, bytes);
            live.push_back({p, bytes, pattern});
        } else {
            size_t index = next() % live.size();
            Live entry = live[index];
            for (size_t i = 0; i < entry.bytes; i += 97)
                if (entry.pointer[i] != entry.pattern)
                    intact = false;
            heapFree(entry.pointer);
            live[index] = live.back();
            live.pop_back();
        }
    }
    check(intact, "no block was overwritten by another during 1 million operations");
    check(heapStats(heap).liveBlocks == live.size(), "the live block count matches after the run");
    for (auto &entry : live)
        heapFree(entry.pointer);
    check(heapStats(heap).liveBlocks == 0, "everything freed");
    heapDestroy(heap);
}

const TypeDesc kIntArrayDesc = {
    TYPEDESC_VERSION, KIND_ARRAY, "int[]",  (int64_t)sizeof(ArrayHeader),
    nullptr,          nullptr,    CODE_I64, 0,
    nullptr,          8,          0,        0,
    nullptr};

struct GrowProbe {
    Heap *owner = nullptr;
    Heap *running = nullptr;
    Heap *dataHeap = nullptr;
};

// Runs on a thread's stack while the array lives in heap B (a moved array): the grown data block
// comes from the running thread's heap (ADR-9/1).
void growForeignArray(void *raw) {
    auto *probe = static_cast<GrowProbe *>(raw);
    probe->running = currentMemory()->heap;
    auto *array =
        static_cast<ArrayHeader *>(heapAlloc(probe->owner, sizeof(ArrayHeader), BlockKind::Object));
    array->rc = 1;
    array->desc = &kIntArrayDesc;
    array->len = array->cap = 0;
    array->data = nullptr;
    rt_array_grow(array);
    probe->dataHeap = heapOf(array->data);
    heapRelease(probe->running, array->data);
    heapRelease(probe->running, array);
}

void arrayGrowsInRunningHeap() {
    Isolate *running = isolateCreate();
    Heap *other = heapCreate();
    GrowProbe probe;
    probe.owner = other;
    runOnNewStack(running, 0, growForeignArray, &probe);
    check(probe.running != other, "the two heaps differ");
    check(probe.dataHeap == probe.running,
          "an array grows in the running thread's heap, not in its own");
    isolateDestroy(running);
    heapDestroy(other);
}

struct OwnerProbe {
    Isolate *isolate = nullptr;
    bool ownThread = false, foreignThread = true;
};

void probeOwner(void *raw) {
    auto *probe = static_cast<OwnerProbe *>(raw);
    probe->isolate = currentIsolate();
    probe->ownThread = isolateOwnedByCurrentThread(probe->isolate);
    bool foreign = true;
    std::thread other([&] { foreign = isolateOwnedByCurrentThread(probe->isolate); });
    other.join();
    probe->foreignThread = foreign;
}

// C5.3: isolate code belongs to the OS thread that started the isolate; another thread is told
// apart.
void ownerThreadCheck() {
    Isolate *isolate = isolateCreate();
    OwnerProbe probe;
    runOnNewStack(isolate, 0, probeOwner, &probe);
    check(probe.ownThread, "the isolate's own OS thread passes the owner check");
    check(
        !probe.foreignThread,
        "another OS thread fails the owner check (debug checking ends the process with exit 102)");
    isolateDestroy(isolate);
}

struct StackProbe {
    Isolate *isolate = nullptr;
    uintptr_t record = 0;
    uint64_t magic = 0;
    size_t usable = 0;
    char *localAddress = nullptr;
    char *top = nullptr, *guardHigh = nullptr;
};

void probeStack(void *raw) {
    auto *probe = static_cast<StackProbe *>(raw);
    GreenThread *thread = currentThread();
    probe->record = reinterpret_cast<uintptr_t>(thread);
    probe->magic = thread->magic;
    probe->isolate = currentIsolate();
    probe->usable = thread->usableBytes;
    probe->top = thread->stackTop;
    probe->guardHigh = thread->guardHigh;
    uintptr_t stackPointer; // not the address of a local: AddressSanitizer may move locals to a
                            // fake stack
    asm("movq %%rsp, %0" : "=r"(stackPointer));
    probe->localAddress = reinterpret_cast<char *>(stackPointer);
}

// The thread record is found from the stack pointer; the stack lies between the guard region and
// the top.
void isolateStacks() {
    Isolate *isolate = isolateCreate();
    StackProbe probe;
    runOnNewStack(isolate, 128 * 1024, probeStack, &probe);
    check(probe.isolate == isolate, "currentIsolate() finds the isolate from the stack pointer");
    check(probe.magic == kThreadMagic, "the thread record is at the aligned base of the stack");
    check((probe.record & (config::kStackAlignBytes - 1)) == 0,
          "the stack reservation is aligned to its size");
    check(probe.usable == 128 * 1024, "the usable stack size is the requested one");
    check(probe.localAddress < probe.top && probe.localAddress >= probe.guardHigh,
          "locals live in the usable part, above the guard region");
    isolateDestroy(isolate);
}

} // namespace

int heapTests() {
    gFails = gChecks = 0;
    sizeClasses();
    allocFreeReuse();
    pageFillsAndEmpties();
    emptiedPageIsTakenAgain();
    onlyOpenPageStays();
    listedPagesAreBounded();
    listedPageNextToAFullIdleList();
    listedPageAcrossHeaps();
    idlePagesAreBounded();
    sharedPoolAcrossThreads();
    largeObjects();
    destroyCounters();
    fullPages();
    orphanedPages();
    adopt();
    walker();
    randomOperations();
    isolateStacks();
    arrayGrowsInRunningHeap();
    ownerThreadCheck();
    std::printf("heap tests: %d/%d passed%s\n", gChecks - gFails, gChecks,
                heapMallocMode() ? " (malloc mode)" : "");
    return gFails;
}

} // namespace saqut::driver
