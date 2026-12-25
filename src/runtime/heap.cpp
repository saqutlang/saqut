#include "runtime/heap.h"
#include "runtime/RuntimeFunctions.h"

#include "support/CompilerMutation.h"
#include "runtime/config.h"
#include "runtime/rt.h"

#include <atomic>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <sys/mman.h>

namespace saqut::rt {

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

// Guards what more than one thread touches besides the remote lists: the large objects of every
// heap, the whole bookkeeping of malloc mode (ASan and unit tests) and the recycled heap records.
std::recursive_mutex gSharedLists;
Heap *gRetiredHeaps[2] = {};                                  // [malloc mode]
void *const kClosed = reinterpret_cast<void *>(uintptr_t(1)); // the remote list of a retired heap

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
    if (compilerMutation() == 174 && index > 0)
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

// `head`: heap->pages (the owner alone) or heap->largePages (under gSharedLists).
void linkPage(Heap *heap, Page *&head, Page *page) {
    page->owner.store(heap, std::memory_order_relaxed);
    page->previous = nullptr;
    page->next = head;
    if (head)
        head->previous = page;
    head = page;
}

void unlinkPage(Page *&head, Page *page) {
    if (page->previous)
        page->previous->next = page->next;
    else
        head = page->next;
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
    page->partialOwner.store(heap, std::memory_order_relaxed);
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
    if (compilerMutation() != 218) // mutation 218: the page keeps its old partial owner
        page->partialOwner.store(nullptr, std::memory_order_relaxed);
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
        compilerMutation() == 188) // mutation 188: no shared pool
        return false;
    page->next = pool.head;
    pool.head = page;
    ++pool.count;
    return true;
}

// The page this heap emptied last is still set up: taken again for the same blocks, only the lists
// change. A thread that allocates and releases one object in a loop empties its page every time.
bool takeSameIdlePage(Heap *heap, size_t classIndex, BlockKind kind) {
    Page *page = heap->idle;
    // mutation 706: a page of another size class is taken as it is
    // mutation 707: a page of the other block kind is taken as it is
    if (!page || (page->classIndex != classIndex && compilerMutation() != 706) ||
        (page->kind != kind && compilerMutation() != 707))
        return false;
    heap->idle = page->next;
    --heap->idleCount;
    linkPage(heap, heap->pages, page);
    partialAdd(heap, page);
    return true;
}

Page *newSmallPage(Heap *heap, size_t classIndex, BlockKind kind) {
    if (takeSameIdlePage(heap, classIndex, kind))
        return heap->partial[(int)kind][classIndex];
    Page *page;
    if (heap->idle) {
        page = heap->idle;
        heap->idle = page->next;
        --heap->idleCount;
    } else if ((page = sharedTake()) == nullptr) {
        page = mapAligned(kPage);
    }
    std::memset(static_cast<void *>(page), 0, sizeof(Page));
    page->classIndex = (uint32_t)classIndex;
    page->blockBytes = (uint32_t)classBytes(classIndex);
    page->capacity = (uint32_t)((kPage - kPageHeaderBytes) / page->blockBytes);
    page->kind = kind;
    linkPage(heap, heap->pages, page);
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
    page->partialOwner.store(nullptr, std::memory_order_relaxed);
    page->blockBytes = 0;
    page->capacity = 1;
    page->bumped = 1;
    page->live = 1;
    page->kind = kind;
    page->mapBytes = mapBytes;
    page->requested = bytes;
    {
        std::lock_guard<std::recursive_mutex> guard(gSharedLists);
        linkPage(heap, heap->largePages, page);
        ++heap->largeCount;
    }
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

void dropPage(Page *page) {
    if (!sharedGive(page))
        unmapPage(page, kPage);
}

// The empty pages that stayed in their partial list, without `except`.
size_t keptEmpty(const Heap *heap, const Page *except) {
    size_t count = 0;
    for (const auto &kind : heap->kept)
        for (const Page *page : kind)
            count += page != nullptr && page != except && page->live == 0;
    return count;
}

void releasePage(Heap *heap, Page *page) {
    Page *&kept = heap->kept[(int)page->kind][page->classIndex];
    if (kept == page)
        kept = nullptr;
    unlinkPage(heap->pages, page);
    if (heap->idleCount + keptEmpty(heap, nullptr) < config::kLocalIdlePages &&
        compilerMutation() != 185) { // mutation 185: no idle pool
        page->next = heap->idle;
        heap->idle = page;
        ++heap->idleCount;
        return;
    }
    if (!sharedGive(page))
        unmapPage(page, kPage);
}

// True when an empty page stays where it is: it is the only page of its class with room, so the next
// request of that class would only set it up again. A loop that allocates and releases one block
// next to full pages would otherwise unlink and link the page on every turn. Such a page counts as
// one of the kLocalIdlePages; when those are taken, a page of the idle list makes room for it.
bool staysListed(Heap *heap, Page *page) {
    if (!page->inPartial || page->partialPrevious || page->partialNext ||
        compilerMutation() == 1060) // mutation 1060: every empty page leaves its list
        return false;
    if (heap->idleCount + keptEmpty(heap, page) >= config::kLocalIdlePages) {
        Page *spare = heap->idle;
        if (spare == nullptr)
            return false;
        heap->idle = spare->next;
        --heap->idleCount;
        dropPage(spare);
    }
    heap->kept[(int)page->kind][page->classIndex] = page;
    return true;
}

void freeSmall(Heap *heap, Page *page, void *block) {
    auto *words = static_cast<int64_t *>(block);
    words[0] = kFreeBlockMarker;
    *reinterpret_cast<void **>(&words[1]) = page->freeList;
    page->freeList = block;
    if (compilerMutation() != 175) // mutation 175: the live count of the page never drops
        --page->live;
    if (page->live == 0) {
        if (staysListed(heap, page))
            return;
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
    std::lock_guard<std::recursive_mutex> guard(gSharedLists);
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
    std::lock_guard<std::recursive_mutex> guard(gSharedLists);
    MallocBlock *header = mallocHeaderOf(block);
    auto *owner = static_cast<MallocHeap *>(header->owner);
    if (owner == nullptr) { // its heap is gone
        std::free(header);
        return;
    }
    if (header->previous)
        header->previous->next = header->next;
    else
        owner->blocks = header->next;
    if (header->next)
        header->next->previous = header->previous;
    std::free(header);
}

Page *pageOf(const void *block) { return heapPageOf(block); }

// One block of an orphaned small page came back.
void orphanFree(Page *page) {
    if (page->orphanLive.fetch_sub(1, std::memory_order_acq_rel) == 1 &&
        compilerMutation() != 217) // mutation 217: an orphaned page is never let go
        dropPage(page);
}

// Takes `list` (blocks other threads released) into `heap`.
void takeRemote(Heap *heap, void *list) {
    while (list) {
        void *next = *reinterpret_cast<void **>(static_cast<char *>(list) + 8);
        Page *page = pageOf(list);
        if (page->owner.load(std::memory_order_acquire) == heap)
            freeSmall(heap, page, list);
        else // a late push into a retired record: the block's page is an orphan
            orphanFree(page);
        list = next;
    }
}

// Reads the count words of blocks another thread may own (moved values) while that thread counts
// them without atomics. Not a harmful race: the visitors only ask for a candidate (BUFFERED, not
// MOVED) or a dead object (not negative, not MOVED), and every word stored in a block that has left
// its thread fails both tests: its owner keeps MOVED in each store (counting, the dead list), a
// frozen word is negative, the free marker has MOVED set. An aligned 8 byte word does not tear.
// This read is the only one, so only this function is hidden from ThreadSanitizer.
__attribute__((no_sanitize("thread"))) void walkPage(Page *page, HeapVisitor visit, void *context) {
    if (page->kind != BlockKind::Object)
        return;
    if (page->classIndex == kLargeClass) {
        char *block = reinterpret_cast<char *>(page) + kPageHeaderBytes;
        visit(block, __atomic_load_n(reinterpret_cast<int64_t *>(block), __ATOMIC_RELAXED),
              context);
        return;
    }
    for (uint32_t i = 0; i < page->bumped; ++i) {
        char *block = blockAt(page, i);
        int64_t word = __atomic_load_n(reinterpret_cast<int64_t *>(block), __ATOMIC_RELAXED);
        if (word != kFreeBlockMarker)
            visit(block, word, context);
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
    gHeapSlowOnly = on || compilerMutation() == 175;
}
bool heapMallocMode() { return gMallocMode; }

Heap *heapCreate() {
    // mutation 175: the live count never drops. Written only when it changes (the first heap of the
    // process), so heaps created by several OS threads at once only read it.
    bool slowOnly = gMallocMode || compilerMutation() == 175;
    if (gHeapSlowOnly != slowOnly)
        gHeapSlowOnly = slowOnly;
    std::lock_guard<std::recursive_mutex> guard(gSharedLists);
    Heap *heap = gRetiredHeaps[gMallocMode];
    if (heap == nullptr)
        return gMallocMode ? new MallocHeap() : new Heap();
    gRetiredHeaps[gMallocMode] = heap->nextRetired;
    heap->nextRetired = nullptr;
    heap->remote.store(nullptr, std::memory_order_release);
    return heap;
}

void *heapAllocSlow(Heap *heap, size_t bytes, BlockKind kind) {
    stackHeadroom();
    if (__builtin_expect(heap->remote.load(std::memory_order_relaxed) != nullptr, 0))
        heapDrainRemote(heap);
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
    return gMallocMode ? mallocHeaderOf(block)->owner
                       : pageOf(block)->owner.load(std::memory_order_relaxed);
}

void heapFreeSlow(void *block) {
    stackHeadroom();
    if (__builtin_expect(gMallocMode, 0))
        return mallocFree(block);
    Page *page = pageOf(block);
    Heap *heap = page->owner.load(std::memory_order_relaxed);
    if (__builtin_expect(page->classIndex == kLargeClass, 0)) {
        {
            std::lock_guard<std::recursive_mutex> guard(gSharedLists);
            unlinkPage(heap->largePages, page);
            --heap->largeCount;
        }
        cacheLarge(heap, page);
        return;
    }
    freeSmall(heap, page, block);
}

void heapReleaseSlow(Heap *current, void *block) {
    if (!gMallocMode && pageOf(block)->owner.load(std::memory_order_relaxed) != current)
        return heapReleaseRemote(block);
    heapFreeSlow(block);
}

void heapReleaseRemote(void *block) {
    if (gMallocMode)
        return mallocFree(block);
    Page *page = pageOf(block);
    if (page->classIndex ==
        kLargeClass) { // a large block is given straight back by whoever releases it
        {
            std::lock_guard<std::recursive_mutex> guard(gSharedLists);
            if (Heap *owner = page->owner.load(std::memory_order_relaxed)) {
                unlinkPage(owner->largePages, page);
                --owner->largeCount;
            }
        }
        unmapPage(page, page->mapBytes);
        return;
    }
    Heap *owner = page->owner.load(std::memory_order_acquire);
    if (owner == nullptr)
        return orphanFree(page);
    auto *words = static_cast<int64_t *>(block);
    __atomic_store_n(&words[0], kFreeBlockMarker, __ATOMIC_RELAXED); // a walk of the owner skips it
    void *head = owner->remote.load(std::memory_order_relaxed);
    do {
        if (head == kClosed)
            return orphanFree(page);
        *reinterpret_cast<void **>(&words[1]) = head;
    } while (!owner->remote.compare_exchange_weak(head, block, std::memory_order_release,
                                                  std::memory_order_relaxed));
}

void heapDrainRemote(Heap *heap) {
    if (heap->remote.load(std::memory_order_relaxed) != nullptr)
        takeRemote(heap, heap->remote.exchange(nullptr, std::memory_order_acquire));
}

void heapRetire(Heap *heap) {
    if (gMallocMode) {
        std::lock_guard<std::recursive_mutex> guard(gSharedLists);
        auto *owner = static_cast<MallocHeap *>(heap);
        for (MallocBlock *b = owner->blocks; b; b = b->next)
            b->owner = nullptr;
        owner->blocks = nullptr;
    } else {
        takeRemote(heap, heap->remote.exchange(kClosed, std::memory_order_acq_rel));
        std::lock_guard<std::recursive_mutex> guard(gSharedLists);
        for (Page *page = heap->pages; page;) {
            Page *next = page->next;
            page->inPartial = false;
            page->partialOwner.store(nullptr, std::memory_order_relaxed);
            int64_t live =
                page->live; // blocks released remotely from now on are still counted here
            page->owner.store(nullptr, std::memory_order_release);
            if (page->orphanLive.fetch_add(live, std::memory_order_acq_rel) + live == 0)
                dropPage(page);
            page = next;
        }
        for (Page *page = heap->largePages; page; page = page->next)
            page->owner.store(nullptr, std::memory_order_release);
        for (Page *page = heap->idle; page;) {
            Page *next = page->next;
            dropPage(page);
            page = next;
        }
        for (Page *page = heap->largeCache; page;) {
            Page *next = page->next;
            unmapPage(page, page->mapBytes);
            page = next;
        }
        heap->pages = heap->largePages = heap->idle = heap->largeCache = nullptr;
        heap->idleCount = heap->largeCount = heap->largeCacheBytes = 0;
        std::memset(heap->partial, 0, sizeof heap->partial);
        std::memset(heap->kept, 0, sizeof heap->kept);
    }
    std::lock_guard<std::recursive_mutex> guard(gSharedLists);
    heap->nextRetired = gRetiredHeaps[gMallocMode];
    gRetiredHeaps[gMallocMode] = heap;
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
        dropPage(page);
        page = next;
    }
    for (Page *page = heap->largePages; page;) {
        Page *next = page->next;
        if (compilerMutation() != 176) // mutation 176: large objects are skipped
            unmapPage(page, page->mapBytes);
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
        if (page->live == 0 && compilerMutation() != 1061) { // mutation 1061: empty pages move too
            page = next; // stays with `source`, which reuses it or gives it back
            continue;
        }
        if (page->inPartial)
            partialRemove(source, page);
        page->partialNext = page->partialPrevious = nullptr;
        page->inPartial = false;
        Page *&kept = source->kept[(int)page->kind][page->classIndex];
        if (kept == page)
            kept = nullptr;
        unlinkPage(source->pages, page);
        linkPage(destination, destination->pages, page);
        if (page->freeList || page->bumped < page->capacity)
            partialAdd(destination, page);
        page = next;
    }
    while (Page *page = source->largePages) {
        unlinkPage(source->largePages, page);
        linkPage(destination, destination->largePages, page);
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
    stats.idlePages = heap->idleCount;
    for (const Page *page = heap->pages; page; page = page->next) {
        if (page->live == 0) { // kept in its list (staysListed)
            ++stats.idlePages;
            continue;
        }
        ++stats.pages;
        stats.liveBlocks += page->live;
        stats.liveBytes += (size_t)page->live * page->blockBytes;
    }
    for (const Page *page = heap->largePages; page; page = page->next) {
        ++stats.pages;
        ++stats.liveBlocks;
        stats.liveBytes += page->requested;
    }
    stats.largeObjects = heap->largeCount;
    return stats;
}

void heapForEachObject(Heap *heap, HeapVisitor visit, void *context) {
    if (gMallocMode) {
        std::lock_guard<std::recursive_mutex> guard(gSharedLists);
        for (MallocBlock *b = static_cast<MallocHeap *>(heap)->blocks; b; b = b->next)
            if (b->kind == BlockKind::Object) {
                char *block = reinterpret_cast<char *>(b) + kMallocHeaderBytes;
                visit(block, __atomic_load_n(reinterpret_cast<int64_t *>(block), __ATOMIC_RELAXED),
                      context);
            }
        return;
    }
    heapDrainRemote(heap);
    for (Page *page = heap->pages; page; page = page->next)
        walkPage(page, visit, context);
    std::lock_guard<std::recursive_mutex> guard(
        gSharedLists); // another thread may unmap a large block
    for (Page *page = heap->largePages; page; page = page->next)
        walkPage(page, visit, context);
}

} // namespace saqut::rt
