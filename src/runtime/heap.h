// Size-class allocator, one heap per green thread or callback group (docs/ADR.md ADR-9). Memory
// comes in 64 KiB pages aligned to their size; the owner of any block is found from the page header
// (heapOf). Objects (blocks that start with the {rc, desc} header) and raw data blocks live on
// separate pages, so the cycle collector can walk every object of a heap (K-113) without meeting
// raw bytes. A block may be released by another thread (a moved value): it is pushed on the owner's
// remote list and the owner takes it back on its slow path. A heap whose thread ended leaves its
// used pages orphaned; the last release of an orphaned page gives it back. Heap records are
// recycled, never freed, so a late remote push into a retired one is harmless.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

#include "runtime/lab/Hooks.h"
#include "runtime/config.h"
#include "support/CompilerMutation.h"

namespace saqut::rt {

enum class BlockKind : uint8_t { Object, Raw };

// A free block carries this value in its first word. No live object can: a count has 59 bits.
inline constexpr int64_t kFreeBlockMarker = INT64_MAX;

using HeapVisitor = void (*)(void *object, int64_t word, void *context);

struct HeapStats {
    size_t pages = 0;     // pages in use (small-block pages and large objects)
    size_t idlePages = 0; // empty pages kept for reuse
    size_t largeObjects = 0;
    size_t liveBlocks = 0;
    size_t liveBytes = 0; // sum of the class sizes (large: the requested size) of the live blocks
};

inline constexpr size_t kPage = config::kHeapPageBytes;
inline constexpr size_t kClassCount = 32;
inline constexpr uint32_t kLargeClass = 0xFFFF;
inline constexpr size_t kPageHeaderBytes = 112;

// The header at the start of every page (small-block pages and the mapping of a large object).
struct Heap;
struct Page {
    std::atomic<Heap *> owner; // null: orphaned (its heap is gone)
    // the owner while the page is in a partial list, else null: one compare answers "small block,
    // mine, and the page stays listed" on the release path
    std::atomic<Heap *> partialOwner;
    Page *next, *previous;               // the heap's list of pages in use
    Page *partialNext, *partialPrevious; // pages of one class that still have room
    void *freeList;                      // freed blocks: {kFreeBlockMarker, next}
    uint32_t classIndex;                 // kLargeClass for a large object
    uint32_t blockBytes;
    uint32_t capacity; // blocks that fit
    uint32_t bumped;   // blocks handed out at least once (the rest is untouched)
    uint32_t live;
    BlockKind kind;
    bool inPartial;
    size_t mapBytes;  // large object: the size of the mapping
    size_t requested; // large object: the requested size
    std::atomic<int64_t>
        orphanLive; // orphaned page: blocks still out (may dip below 0 while closing)
};
static_assert(sizeof(Page) <= kPageHeaderBytes);

struct Heap {
    Page *pages = nullptr;
    Page *idle = nullptr; // singly linked through `next`
    size_t idleCount = 0;
    // pages without a live block that stay in `pages` and `partial` (staysListed); together with
    // `idleCount` never above kLocalIdlePages
    size_t emptyListed = 0;
    size_t largeCount = 0;
    Page *largePages = nullptr; // large objects in use: other threads unlink them (under a lock)
    Page *largeCache = nullptr; // freed large mappings, singly linked through `next`
    size_t largeCacheBytes = 0;
    Page *partial[2][kClassCount] = {};
    std::atomic<void *> remote{
        nullptr}; // blocks released by other threads, linked through their 2nd word
    Heap *nextRetired = nullptr;
};

// A stack overflow ends a spawned thread wherever it faults, and its heap is then swept
// (runtime/unwind.cpp). A runtime function that changes shared structures first reads this far
// below its frame, so that the fault happens before anything is half done.
inline void stackHeadroom() { __asm__ volatile("testb $0, -16384(%%rsp)" ::: "cc"); }

extern bool gHeapSlowOnly; // malloc mode (and one mutation): no inline fast path

Heap *heapCreate();
void heapDestroy(Heap *heap);        // every page and large object at once
void heapRetire(Heap *heap);         // the thread ended: used pages are orphaned, not dropped
void heapDrainRemote(Heap *heap);    // takes back what other threads released
void heapReleaseRemote(void *block); // `block` belongs to another heap (or to none)
void *heapAllocSlow(Heap *heap, size_t bytes, BlockKind kind);
void heapFreeSlow(void *block);

// A block of the free list of `page` goes out. A page without a live block that has one stayed
// listed (staysListed in heap.cpp), so it leaves Heap::emptyListed.
inline void heapCountReused(Heap *heap, Page *page) {
    if (__builtin_expect(page->live++ == 0, 0) &&
        compilerMutation() != 1062) // mutation 1062: a reused page stays counted
        --heap->emptyListed;
}

// K-108: the common cases stay inline in the caller: a request of up to 256 bytes served from a
// page of its class that has a freed block, and the release of a block whose page stays partly
// used. Everything else is out of line. Not zeroed; never null (panics on out-of-memory).
inline void *heapAlloc(Heap *heap, size_t bytes, BlockKind kind) {
    SAQUT_LAB_HOOK(allocated(bytes));
    if (__builtin_expect(bytes - 1 < 256 && !gHeapSlowOnly, 1)) {
        Page *page = heap->partial[(int)kind][((bytes + 15) >> 4) - 1];
        if (__builtin_expect(page != nullptr && page->freeList != nullptr, 1)) {
            void *block = page->freeList;
            void *next = *reinterpret_cast<void **>(static_cast<char *>(block) + 8);
            if (__builtin_expect(next != nullptr || page->bumped != page->capacity, 1)) {
                page->freeList = next;
                heapCountReused(heap, page);
                return block;
            }
        }
    }
    return heapAllocSlow(heap, bytes, kind);
}

inline Page *heapPageOf(const void *block) {
    return reinterpret_cast<Page *>(reinterpret_cast<uintptr_t>(block) & ~(uintptr_t)(kPage - 1));
}

Heap *heapOf(const void *block);

// Releases `block` from the thread that runs on `current`.
void heapReleaseSlow(Heap *current, void *block);
inline void heapRelease(Heap *current, void *block) {
    if (__builtin_expect(!gHeapSlowOnly, 1)) {
        Page *page = heapPageOf(block);
        if (__builtin_expect(page->partialOwner.load(std::memory_order_relaxed) == current &&
                                 page->live > 1,
                             1)) {
            auto *words = static_cast<int64_t *>(block);
            words[0] = kFreeBlockMarker;
            *reinterpret_cast<void **>(&words[1]) = page->freeList;
            page->freeList = block;
            --page->live;
            return;
        }
    }
    heapReleaseSlow(current, block);
}
// Only the owning thread calls this.
inline void heapFree(void *block) { heapRelease(heapOf(block), block); }
void heapAdopt(Heap *destination,
               Heap *source); // `source` pages and large objects become `destination`'s
HeapStats heapStats(const Heap *heap);
// Calls `visit` for every live block of kind Object (not for free blocks). `visit` must not
// allocate or free in the heap it walks.
// `word` is the count word the walk read: the visitor must not read it from `object` again.
void heapForEachObject(Heap *heap, HeapVisitor visit, void *context);

// Size classes (exposed for the unit tests).
// Pages and large mappings the process holds right now (tests: heapDestroy must give them all
// back).
size_t heapMappedCount();
size_t heapSharedPoolPages(); // empty pages in the process-wide pool (K-117)
void heapTrimSharedPool();    // gives the pooled pages back to the system (tests)
size_t heapClassCount();
size_t heapClassOf(size_t bytes); // class index of a small request (bytes <= kLargeObjectBytes)
size_t heapClassBytes(size_t classIndex);

// Malloc mode: every block is its own malloc (AddressSanitizer sees use-after-free; also
// --alloc=malloc).
void heapSetMallocMode(bool on);
bool heapMallocMode();

} // namespace saqut::rt
