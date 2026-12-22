// What a green thread allocates with and collects (docs/ADR.md ADR-9/1): its heap, the dead-object
// list, the leak counter, the cycle collector's state and epoch, and its weak boxes. A thread and
// the callback threads it registered share one (only the holder of the baton runs). It moves with
// the thread: nothing here needs a lock.
#pragma once

#include "runtime/heap.h"

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace saqut::rt {

// Cycle collector state (cycles.cpp).
struct CollectorState {
    size_t marked = 0;      // objects whose candidate bit is set
    size_t threshold = 0;   // marked count that triggers the next check
    size_t collectAt = 0;   // marked count a collection waits for (backs off)
    size_t visited = 0;     // gray nodes of the running collection
    int64_t candidates = 0; // registered and not yet added to the process total
    bool running = false;
};

// Scratch of the move check (transfer.cpp): a node of the graph and the colour bits to restore.
struct TransferVisit {
    void *node;
    int64_t color;
};

struct Memory {
    int64_t epoch = 0; // first: generated code reads it (counts collections, K-109)
    Heap *heap = nullptr;
    int64_t live = 0;         // allocations minus releases made with this memory; may be negative
    void *deadHead = nullptr; // dead objects waiting for the drain loop
    bool draining = false;
    bool collectionPending = false;
    CollectorState collector;
    // candidates the heap walk cannot find: moved objects (another thread's pages)
    std::unordered_set<void *> movedCandidates;
    std::unordered_map<void *, void *> weakBoxes; // target -> box
    // candidates inside the value of a mutex this thread holds: collected before it unlocks
    std::unordered_set<void *> protectedCandidates;
    std::vector<void *> heldMutexes; // innermost last
    std::vector<void *> deadHandles; // handles whose count reached 0, waiting to be destroyed
    bool destroyingHandles = false;
    std::vector<void *> deadGroups; // frozen graphs whose count reached 0
    bool destroyingGroups = false;
    bool panicked = false;             // a thread on it died of a panic or never ran to its end
    std::vector<void *> deadArguments; // `spawn` argument boxes of threads that died of a panic
    std::vector<void *> deadHeld;      // one reference each that their frames owned (held.cpp)
    // kept between calls: after they have grown to the size of a graph, a send allocates nothing
    std::vector<TransferVisit> transferVisited;
    std::vector<void *> transferSharedStrings; // slots (ObjHeader **) of strings held elsewhere
    int users = 1;                             // green threads that run with it
    size_t registry = 0;                       // index in the isolate's list
};
static_assert(offsetof(Memory, epoch) == 0, "generated code reads the epoch at offset 0");

Memory *memoryCreate();
void memoryDestroy(Memory *memory); // drops the heap with everything in it (program end)
void memoryRetire(Memory *memory);  // the thread ended: blocks others still hold stay valid

} // namespace saqut::rt
