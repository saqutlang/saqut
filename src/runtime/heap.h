// Size-class allocator of one isolate (docs/ADR.md, NEXT-MISSION B2). Memory comes in 64 KiB pages
// aligned to their size; the owner of any block is found from the page header (heapOf). Objects
// (blocks that start with the {rc, desc} header) and raw data blocks live on separate pages, so the
// cycle collector can walk every object of a heap (K-113) without meeting raw bytes.
#pragma once

#include <cstddef>
#include <cstdint>

namespace saqut::rt {

struct Heap;

enum class BlockKind : uint8_t { Object, Raw };

// A free block carries this value in its first word. No live object can: a count has 59 bits.
inline constexpr int64_t kFreeBlockMarker = INT64_MAX;

struct HeapStats {
    size_t pages = 0;         // pages in use (small-block pages and large objects)
    size_t idlePages = 0;     // empty pages kept for reuse
    size_t largeObjects = 0;
    size_t liveBlocks = 0;
    size_t liveBytes = 0;     // sum of the class sizes (large: the requested size) of the live blocks
};

Heap *heapCreate();
void heapDestroy(Heap *heap);                 // every page and large object at once
void *heapAlloc(Heap *heap, size_t bytes, BlockKind kind); // not zeroed; never null (panics on OOM)
void heapFree(void *block);                   // only the owning isolate calls this
Heap *heapOf(const void *block);
void heapAdopt(Heap *destination, Heap *source); // `source` pages and large objects become `destination`'s
HeapStats heapStats(const Heap *heap);
// Calls `visit` for every live block of kind Object (not for free blocks). `visit` must not allocate
// or free in the heap it walks.
void heapForEachObject(Heap *heap, void (*visit)(void *object, void *context), void *context);

// Size classes (exposed for the unit tests).
// Pages and large mappings the process holds right now (tests: heapDestroy must give them all back).
size_t heapMappedCount();
size_t heapClassCount();
size_t heapClassOf(size_t bytes);             // class index of a small request (bytes <= kLargeObjectBytes)
size_t heapClassBytes(size_t classIndex);

// Malloc mode: every block is its own malloc (AddressSanitizer sees use-after-free; also --alloc=malloc).
void heapSetMallocMode(bool on);
bool heapMallocMode();

} // namespace saqut::rt
