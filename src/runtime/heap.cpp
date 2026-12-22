#include "runtime/heap.h"

#include "compiler/CompilerMutation.h"
#include "runtime/config.h"
#include "runtime/rt.h"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <sys/mman.h>

namespace saqut::rt {

extern "C" [[noreturn]] void rt_panic(int32_t code, const char *file, int32_t line, int32_t col);

// True in malloc mode and under mutation 175: heapAlloc/heapFree then take the out-of-line path
// (heap.h).
bool gHeapSlowOnly =
#ifdef SAQUT_ASAN_BUILD
    true;
#else
    false;
#endif

namespace {

// malloc mode: a header in front of every block.
struct MallocBlock {
    Heap *owner;
    MallocBlock *next, *previous;
    size_t bytes;
    BlockKind kind;
    char padding[7];
    size_t unused;
};
constexpr size_t kMallocHeaderBytes = 48;
static_assert(sizeof(MallocBlock) == kMallocHeaderBytes);

struct MallocHeap : Heap {
    MallocBlock *blocks = nullptr;
};

std::atomic<size_t> gMappedBlocks{
    0}; // pages and large mappings the process holds right now (heapMappedCount)

bool gMallocMode =
#ifdef SAQUT_ASAN_BUILD
    true;
#else
    false;
#endif

[[noreturn]] void outOfMemory() { rt_panic(PANIC_OOM, nullptr, 0, 0); }

// ---- size classes: 16..256 step 16; four steps per power of two up to 2 KiB; powers of two to 32
// KiB
size_t classBytes(size_t index) {
    if (compiler::compilerMutation() == 174 && index > 0)
        --index; // mutation 174: a class one step too small
    if (index < 16)
        return (index + 1) * 16;
    if (index < 28) {
        size_t power = 8 + (index - 16) / 4, step = size_t(1) << (power - 2);
        return (size_t(1) << power) + ((index - 16) % 4 + 1) * step;
    }
    return size_t(4096) << (index - 28);
}

size_t classOf(size_t bytes) {
    if (bytes <= 16)
        return 0;
    if (bytes <= 256)
        return (bytes + 15) / 16 - 1;
    if (bytes <= 2048) {
        unsigned power = 63 - (unsigned)__builtin_clzl(bytes - 1);
        size_t step = size_t(1) << (power - 2);
        return 16 + (power - 8) * 4 + ((bytes - 1 - (size_t(1) << power)) / step);
    }
    unsigned ceilLog = 64 - (unsigned)__builtin_clzl(bytes - 1);
    return 28 + (ceilLog - 12);
}

Page *mapAligned(size_t bytes) {
    size_t total = bytes + kPage;
    void *raw = mmap(nullptr, total, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (raw == MAP_FAILED)
        outOfMemory();
    auto start = reinterpret_cast<uintptr_t>(raw);
    uintptr_t aligned = (start + kPage - 1) & ~(uintptr_t)(kPage - 1);
    if (aligned > start)
        munmap(raw, aligned - start);
    uintptr_t end = start + total, wanted = aligned + bytes;
    if (end > wanted)
        munmap(reinterpret_cast<void *>(wanted), end - wanted);
    ++gMappedBlocks;
    return reinterpret_cast<Page *>(aligned);
}

void unmapPage(void *page, size_t bytes) {
    munmap(page, bytes);
    --gMappedBlocks;
}

void linkPage(Heap *heap, Page *page) {
    page->owner = heap;
    page->previous = nullptr;
    page->next = heap->pages;
    if (heap->pages)
        heap->pages->previous = page;
    heap->pages = page;
}

void unlinkPage(Heap *heap, Page *page) {
    if (page->previous)
        page->previous->next = page->next;
    else
        heap->pages = page->next;
    if (page->next)
        page->next->previous = page->previous;
}

void partialAdd(Heap *heap, Page *page) {
    Page *&head = heap->partial[(int)page->kind][page->classIndex];
    page->partialPrevious = nullptr;
    page->partialNext = head;
    if (head)
        head->partialPrevious = page;
    head = page;
    page->inPartial = true;
}

void partialRemove(Heap *heap, Page *page) {
    Page *&head = heap->partial[(int)page->kind][page->classIndex];
    if (page->partialPrevious)
        page->partialPrevious->partialNext = page->partialNext;
    else
        head = page->partialNext;
    if (page->partialNext)
        page->partialNext->partialPrevious = page->partialPrevious;
    page->inPartial = false;
}

// The process-wide pool of empty pages (K-117): one list behind one mutex. Several OS threads (one
// per isolate thread) take from and give to it; every other part of the heap belongs to a single
// isolate.
struct SharedPool {
    std::mutex lock;
    Page *head = nullptr;
    size_t count = 0;
};
SharedPool &sharedPool() {
    static SharedPool *pool =
        new SharedPool(); // never destroyed: threads may still run at process exit
    return *pool;
}

Page *sharedTake() {
    SharedPool &pool = sharedPool();
    std::lock_guard<std::mutex> guard(pool.lock);
    Page *page = pool.head;
    if (page) {
        pool.head = page->next;
        --pool.count;
    }
    return page;
}

// True when the pool kept the page; false when it is full (the caller unmaps the page).
bool sharedGive(Page *page) {
    SharedPool &pool = sharedPool();
    std::lock_guard<std::mutex> guard(pool.lock);
    if (pool.count >= config::kSharedIdlePages ||
        compiler::compilerMutation() == 188) // mutation 188: no shared pool
        return false;
    page->next = pool.head;
    pool.head = page;
    ++pool.count;
    return true;
}

Page *newSmallPage(Heap *heap, size_t classIndex, BlockKind kind) {
    Page *page;
    if (heap->idle) {
        page = heap->idle;
        heap->idle = page->next;
        --heap->idleCount;
    } else if ((page = sharedTake()) == nullptr) {
        page = mapAligned(kPage);
    }
    std::memset(page, 0, sizeof(Page));
    page->classIndex = (uint32_t)classIndex;
    page->blockBytes = (uint32_t)classBytes(classIndex);
    page->capacity = (uint32_t)((kPage - kPageHeaderBytes) / page->blockBytes);
    page->kind = kind;
    linkPage(heap, page);
    partialAdd(heap, page);
    return page;
}

char *blockAt(Page *page, uint32_t index) {
    return reinterpret_cast<char *>(page) + kPageHeaderBytes + (size_t)index * page->blockBytes;
}

// A cached mapping that fits `mapBytes` without wasting more than kLargeReuseSlack times the size.
Page *takeCachedLarge(Heap *heap, size_t mapBytes) {
    for (Page **link = &heap->largeCache; *link; link = &(*link)->next) {
        Page *page = *link;
        if (page->mapBytes < mapBytes || page->mapBytes > mapBytes * config::kLargeReuseSlack)
            continue;
        *link = page->next;
        heap->largeCacheBytes -= page->mapBytes;
        return page;
    }
    return nullptr;
}

void cacheLarge(Heap *heap, Page *page) {
    if (page->mapBytes > config::kLargeCacheBytes) {
        unmapPage(page, page->mapBytes);
        return;
    }
    while (heap->largeCache && heap->largeCacheBytes + page->mapBytes > config::kLargeCacheBytes) {
        Page *oldest = heap->largeCache; // drop from the front: the most recently freed stay
        heap->largeCache = oldest->next;
        heap->largeCacheBytes -= oldest->mapBytes;
        unmapPage(oldest, oldest->mapBytes);
    }
    page->next = heap->largeCache;
    heap->largeCache = page;
    heap->largeCacheBytes += page->mapBytes;
}

void *allocLarge(Heap *heap, size_t bytes, BlockKind kind) {
    if (bytes > SIZE_MAX - kPage - kPageHeaderBytes - 4096)
        outOfMemory();
    size_t mapBytes = (kPageHeaderBytes + bytes + 4095) & ~size_t(4095);
    Page *page = takeCachedLarge(heap, mapBytes);
    if (!page)
        page = mapAligned(mapBytes);
    else
        mapBytes = page->mapBytes;
    page->classIndex = kLargeClass;
    page->blockBytes = 0;
    page->capacity = 1;
    page->bumped = 1;
    page->live = 1;
    page->kind = kind;
    page->mapBytes = mapBytes;
    page->requested = bytes;
    linkPage(heap, page);
    ++heap->largeCount;
    return reinterpret_cast<char *>(page) + kPageHeaderBytes;
}

void *allocSmall(Heap *heap, size_t bytes, BlockKind kind) {
    size_t classIndex = classOf(bytes);
    Page *page = heap->partial[(int)kind][classIndex];
    if (!page)
        page = newSmallPage(heap, classIndex, kind);
    void *block;
    if (page->freeList) {
        block = page->freeList;
        page->freeList = *reinterpret_cast<void **>(static_cast<char *>(block) + 8);
    } else {
        block = blockAt(page, page->bumped++);
    }
    ++page->live;
    if (!page->freeList && page->bumped == page->capacity && page->inPartial)
        partialRemove(heap, page);
    return block;
}

void releasePage(Heap *heap, Page *page) {
    unlinkPage(heap, page);
    if (heap->idleCount < config::kLocalIdlePages &&
        compiler::compilerMutation() != 185) { // mutation 185: no idle pool
        page->next = heap->idle;
        heap->idle = page;
        ++heap->idleCount;
        return;
    }
    if (!sharedGive(page))
        unmapPage(page, kPage);
}

void freeSmall(Heap *heap, Page *page, void *block) {
    auto *words = static_cast<int64_t *>(block);
    words[0] = kFreeBlockMarker;
    *reinterpret_cast<void **>(&words[1]) = page->freeList;
    page->freeList = block;
    if (compiler::compilerMutation() != 175) // mutation 175: the live count of the page never drops
        --page->live;
    if (page->live == 0) {
        if (page->inPartial)
            partialRemove(heap, page);
        releasePage(heap, page);
        return;
    }
    if (!page->inPartial)
        partialAdd(heap, page);
}

// ---- malloc mode
void *mallocAlloc(Heap *heap, size_t bytes, BlockKind kind) {
    auto *block = static_cast<MallocBlock *>(std::malloc(kMallocHeaderBytes + bytes));
    if (!block)
        outOfMemory();
    auto *owner = static_cast<MallocHeap *>(heap);
    block->owner = heap;
    block->bytes = bytes;
    block->kind = kind;
    block->previous = nullptr;
    block->next = owner->blocks;
    if (owner->blocks)
        owner->blocks->previous = block;
    owner->blocks = block;
    return reinterpret_cast<char *>(block) + kMallocHeaderBytes;
}

MallocBlock *mallocHeaderOf(const void *block) {
    return reinterpret_cast<MallocBlock *>(const_cast<char *>(static_cast<const char *>(block)) -
                                           kMallocHeaderBytes);
}

void mallocFree(void *block) {
    MallocBlock *header = mallocHeaderOf(block);
    auto *owner = static_cast<MallocHeap *>(header->owner);
    if (header->previous)
        header->previous->next = header->next;
    else
        owner->blocks = header->next;
    if (header->next)
        header->next->previous = header->previous;
    std::free(header);
}

Page *pageOf(const void *block) {
    return reinterpret_cast<Page *>(reinterpret_cast<uintptr_t>(block) & ~(uintptr_t)(kPage - 1));
}

void walkPage(Page *page, void (*visit)(void *, void *), void *context) {
    if (page->kind != BlockKind::Object)
        return;
    if (page->classIndex == kLargeClass) {
        visit(reinterpret_cast<char *>(page) + kPageHeaderBytes, context);
        return;
    }
    for (uint32_t i = 0; i < page->bumped; ++i) {
        char *block = blockAt(page, i);
        if (*reinterpret_cast<int64_t *>(block) != kFreeBlockMarker)
            visit(block, context);
    }
}

} // namespace

size_t heapMappedCount() { return gMappedBlocks.load(); }
size_t heapSharedPoolPages() { return sharedPool().count; }
void heapTrimSharedPool() {
    SharedPool &pool = sharedPool();
    std::lock_guard<std::mutex> guard(pool.lock);
    while (pool.head) {
        Page *page = pool.head;
        pool.head = page->next;
        unmapPage(page, kPage);
    }
    pool.count = 0;
}
size_t heapClassCount() { return kClassCount; }
size_t heapClassOf(size_t bytes) { return classOf(bytes); }
size_t heapClassBytes(size_t classIndex) { return classBytes(classIndex); }
void heapSetMallocMode(bool on) {
    gMallocMode = on;
    gHeapSlowOnly = on || compiler::compilerMutation() == 175;
}
bool heapMallocMode() { return gMallocMode; }

Heap *heapCreate() {
    // mutation 175: the live count never drops. Written only when it changes (the first heap of the
    // process), so heaps created by several OS threads at once only read it.
    bool slowOnly = gMallocMode || compiler::compilerMutation() == 175;
    if (gHeapSlowOnly != slowOnly)
        gHeapSlowOnly = slowOnly;
    return gMallocMode ? new MallocHeap() : new Heap();
}

void *heapAllocSlow(Heap *heap, size_t bytes, BlockKind kind) {
    // fast path: a small request served from the first page of its class that has a freed block
    if (__builtin_expect(!gMallocMode && bytes - 1 < config::kLargeObjectBytes, 1)) {
        size_t classIndex = bytes <= 256 ? ((bytes + 15) >> 4) - 1 : classOf(bytes);
        Page *page = heap->partial[(int)kind][classIndex];
        if (__builtin_expect(page != nullptr && page->freeList != nullptr, 1)) {
            void *block = page->freeList;
            page->freeList = *reinterpret_cast<void **>(static_cast<char *>(block) + 8);
            ++page->live;
            if (__builtin_expect(!page->freeList && page->bumped == page->capacity, 0))
                partialRemove(heap, page);
            return block;
        }
        return allocSmall(heap, bytes, kind);
    }
    if (bytes == 0)
        bytes = 1;
    if (gMallocMode)
        return mallocAlloc(heap, bytes, kind);
    return allocLarge(heap, bytes, kind);
}

Heap *heapOf(const void *block) {
    return gMallocMode ? mallocHeaderOf(block)->owner : pageOf(block)->owner;
}

void heapFreeSlow(void *block) {
    if (__builtin_expect(gMallocMode, 0))
        return mallocFree(block);
    Page *page = pageOf(block);
    Heap *heap = page->owner;
    if (__builtin_expect(page->classIndex == kLargeClass, 0)) {
        unlinkPage(heap, page);
        --heap->largeCount;
        cacheLarge(heap, page);
        return;
    }
    freeSmall(heap, page, block);
}

void heapDestroy(Heap *heap) {
    if (gMallocMode) {
        auto *owner = static_cast<MallocHeap *>(heap);
        for (MallocBlock *b = owner->blocks; b;) {
            MallocBlock *next = b->next;
            std::free(b);
            b = next;
        }
        delete owner;
        return;
    }
    for (Page *page = heap->pages; page;) {
        Page *next = page->next;
        if (page->classIndex != kLargeClass ||
            compiler::compilerMutation() != 176) { // mutation 176: large objects are skipped
            if (page->classIndex == kLargeClass)
                unmapPage(page, page->mapBytes);
            else if (!sharedGive(page))
                unmapPage(page, kPage);
        }
        page = next;
    }
    for (Page *page = heap->idle; page;) {
        Page *next = page->next;
        if (!sharedGive(page))
            unmapPage(page, kPage);
        page = next;
    }
    for (Page *page = heap->largeCache; page;) {
        Page *next = page->next;
        unmapPage(page, page->mapBytes);
        page = next;
    }
    delete heap;
}

void heapAdopt(Heap *destination, Heap *source) {
    if (gMallocMode) {
        auto *from = static_cast<MallocHeap *>(source),
             *to = static_cast<MallocHeap *>(destination);
        MallocBlock *tail = nullptr;
        for (MallocBlock *b = from->blocks; b; b = b->next) {
            b->owner = destination;
            tail = b;
        }
        if (tail) {
            tail->next = to->blocks;
            if (to->blocks)
                to->blocks->previous = tail;
            to->blocks = from->blocks;
            from->blocks = nullptr;
        }
        return;
    }
    for (Page *page = source->pages; page;) {
        Page *next = page->next;
        page->owner = destination;
        if (page->inPartial)
            partialRemove(source, page);
        page->partialNext = page->partialPrevious = nullptr;
        page->inPartial = false;
        unlinkPage(source, page);
        linkPage(destination, page);
        if (page->classIndex != kLargeClass && (page->freeList || page->bumped < page->capacity))
            partialAdd(destination, page);
        page = next;
    }
    destination->largeCount += source->largeCount;
    source->largeCount = 0;
}

HeapStats heapStats(const Heap *heap) {
    HeapStats stats;
    if (gMallocMode) {
        for (const MallocBlock *b = static_cast<const MallocHeap *>(heap)->blocks; b; b = b->next) {
            ++stats.liveBlocks;
            stats.liveBytes += b->bytes;
        }
        stats.pages = stats.liveBlocks;
        return stats;
    }
    for (const Page *page = heap->pages; page; page = page->next) {
        ++stats.pages;
        stats.liveBlocks += page->live;
        stats.liveBytes += page->classIndex == kLargeClass ? page->requested
                                                           : (size_t)page->live * page->blockBytes;
    }
    stats.idlePages = heap->idleCount;
    stats.largeObjects = heap->largeCount;
    return stats;
}

void heapForEachObject(Heap *heap, void (*visit)(void *, void *), void *context) {
    if (gMallocMode) {
        for (MallocBlock *b = static_cast<MallocHeap *>(heap)->blocks; b; b = b->next)
            if (b->kind == BlockKind::Object)
                visit(reinterpret_cast<char *>(b) + kMallocHeaderBytes, context);
        return;
    }
    for (Page *page = heap->pages; page; page = page->next)
        walkPage(page, visit, context);
}

} // namespace saqut::rt
