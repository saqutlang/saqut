// Creation and end of a thread's memory (docs/ADR.md ADR-9/1, 2).
#include "runtime/memory.h"

#include "runtime/config.h"

namespace saqut::rt {

Memory *memoryCreate() {
    auto *memory = new Memory();
    memory->heap = heapCreate();
    memory->collector.threshold = config::kCycleCandidateThreshold;
    memory->collector.collectAt = config::kCycleCandidateThreshold;
    return memory;
}

void memoryDestroy(Memory *memory) {
    heapDestroy(memory->heap);
    delete memory;
}

void memoryRetire(Memory *memory) {
    heapRetire(memory->heap);
    delete memory;
}

} // namespace saqut::rt
