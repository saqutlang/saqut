// Cycle collector (docs/ADR.md ADR-1, ADR-5): Bacon-Rajan synchronous trial deletion.
// Walks objects through the TypeDesc field tables with explicit stacks, so a ring of a million
// nodes does not touch the machine stack. Candidate bookkeeping (K-113): a candidate is an object
// with the RC_BUFFERED bit set in its counter word; there is no buffer. A collection finds the
// candidates by walking the pages of the heap (heapForEachObject), and `marked` counts them so the
// trigger needs no walk.
#include "runtime/cycles.h"

#include "compiler/CompilerMutation.h"
#include "runtime/config.h"
#include "runtime/heap.h"
#include "runtime/isolate.h"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
#include <vector>

extern "C" {
void rt_free(void *p);
void rt_release_dead(void *obj);
void rt_cc_candidate(void *object);
void rt_handle_release(void *object);
}

namespace saqut::rt {

namespace {

std::atomic<CycleMode> gMode{CycleMode::Auto};
std::atomic<int64_t> gCandidates{0}, gCollected{0}, gRuns{0};

// The per-thread candidate count joins the process total at collections, reads and the thread's
// end.
void flushCandidates(Memory &memory) {
    gCandidates.fetch_add(memory.collector.candidates, std::memory_order_relaxed);
    memory.collector.candidates = 0;
}

void clearBuffered(ObjHeader *o) { o->rc &= ~RC_BUFFERED; }
int64_t countOf(const ObjHeader *o) { return o->rc & RC_COUNT_MASK; }
RcColor colorOf(const ObjHeader *o) { return (RcColor)((o->rc & RC_COLOR_MASK) >> RC_COLOR_SHIFT); }
void setColor(ObjHeader *o, RcColor color) {
    o->rc = (o->rc & ~RC_COLOR_MASK) | ((int64_t)color << RC_COLOR_SHIFT);
}

// A heap child that takes part in the trial deletion: not an immortal literal, not a string
// (strings have no edges; they are released normally when their owner is collected).
bool isGraphNode(const ObjHeader *o) {
    return o->rc >= 0 && o->desc->kind != KIND_STRING && !(o->desc->flags & TYPEDESC_HANDLE);
}

template <typename Visit>
void walkFields(const FieldDesc *fields, uint32_t count, const char *base, Visit &visit) {
    for (uint32_t i = 0; i < count; ++i) {
        const FieldDesc &field = fields[i];
        if (field.code == CODE_REF || field.code == CODE_OPT) {
            auto *child = *reinterpret_cast<ObjHeader *const *>(base + field.offset);
            if (child)
                visit(child);
        } else if (field.code == CODE_STRUCT && (field.flags & FIELD_HAS_REFS)) {
            walkFields(field.type->fields, field.type->fieldCount, base + field.offset, visit);
        }
    }
}

// Calls visit(child) for every non-null owned reference of `o`, read from its own descriptor.
template <typename Visit> void forEachChild(ObjHeader *o, Visit visit) {
    const TypeDesc *desc = o->desc;
    if (desc->kind == KIND_OBJ) {
        walkFields(desc->fields, desc->fieldCount, reinterpret_cast<const char *>(o), visit);
    } else if (desc->kind == KIND_ARRAY) {
        auto *array = reinterpret_cast<ArrayHeader *>(o);
        const char *data = static_cast<const char *>(array->data);
        for (int64_t i = 0; i < array->len; ++i) {
            const char *slot = data + i * desc->elemSize;
            if (desc->elemCode == CODE_REF || desc->elemCode == CODE_OPT) {
                auto *child = *reinterpret_cast<ObjHeader *const *>(slot);
                if (child)
                    visit(child);
            } else if (desc->elemCode == CODE_STRUCT && desc->elem && desc->elem->fieldCount) {
                walkFields(desc->elem->fields, desc->elem->fieldCount, slot, visit);
            }
        }
    }
}

// MarkGray: trial deletion. Every edge from a node that turns gray removes one count from its
// target.
void markGray(ObjHeader *start, size_t &visited) {
    std::vector<ObjHeader *> stack{start};
    while (!stack.empty()) {
        ObjHeader *node = stack.back();
        stack.pop_back();
        if (colorOf(node) == COLOR_GRAY)
            continue;
        setColor(node, COLOR_GRAY);
        ++visited;
        forEachChild(node, [&](ObjHeader *child) {
            if (!isGraphNode(child))
                return;
            if (compiler::compilerMutation() !=
                152) // mutation 152: trial deletion removes no count
                child->rc -= 1;
            stack.push_back(child);
        });
    }
}

// ScanBlack: the node is alive, so give back what trial deletion took from everything it reaches.
void scanBlack(ObjHeader *start) {
    std::vector<ObjHeader *> stack{start};
    setColor(start, COLOR_BLACK);
    while (!stack.empty()) {
        ObjHeader *node = stack.back();
        stack.pop_back();
        forEachChild(node, [&](ObjHeader *child) {
            if (!isGraphNode(child))
                return;
            if (compiler::compilerMutation() !=
                153) // mutation 153: ScanBlack gives the counts back to nobody
                child->rc += 1;
            if (colorOf(child) != COLOR_BLACK) {
                setColor(child, COLOR_BLACK);
                stack.push_back(child);
            }
        });
    }
}

void scan(ObjHeader *start) {
    std::vector<ObjHeader *> stack{start};
    while (!stack.empty()) {
        ObjHeader *node = stack.back();
        stack.pop_back();
        if (colorOf(node) != COLOR_GRAY)
            continue;
        if (countOf(node) > 0) {
            scanBlack(node);
            continue;
        }
        setColor(node, COLOR_WHITE);
        forEachChild(node, [&](ObjHeader *child) {
            if (isGraphNode(child))
                stack.push_back(child);
        });
    }
}

// Gathers the white nodes reachable from `start`; gathered nodes are re-coloured gray so a node is
// taken once.
void gatherWhite(ObjHeader *start, std::vector<ObjHeader *> &garbage) {
    if (colorOf(start) != COLOR_WHITE)
        return;
    std::vector<ObjHeader *> stack{start};
    setColor(start, COLOR_GRAY);
    while (!stack.empty()) {
        ObjHeader *node = stack.back();
        stack.pop_back();
        garbage.push_back(node);
        forEachChild(node, [&](ObjHeader *child) {
            if (isGraphNode(child) && colorOf(child) == COLOR_WHITE) {
                setColor(child, COLOR_GRAY);
                stack.push_back(child);
            }
        });
    }
}

// A string owned by a collected node is released normally. Graph children need nothing: trial
// deletion already removed the collected node's edge from their counts (MarkGray), and a live child
// keeps the rest.
void releaseString(ObjHeader *child) {
    if (child->desc->flags & TYPEDESC_HANDLE)
        return rt_handle_release(child);
    if (child->rc < 0)
        return; // immortal literal
    child->rc -= 1;
    if (countOf(child) == 0)
        rt_release_dead(child);
}

void freeGarbageNode(ObjHeader *node) {
    noteCollectedObject(node);
    if (node->desc->kind == KIND_ARRAY)
        rt_free(reinterpret_cast<ArrayHeader *>(node)->data);
    rt_free(node);
}

// The candidates of `memory`: found by walking its heap, plus the moved objects it holds (ADR-9/4:
// the walk skips those, another thread may hold them).
std::vector<ObjHeader *> findCandidates(Memory &memory) {
    std::vector<ObjHeader *> found;
    heapForEachObject(
        memory.heap,
        [](void *object, void *context) {
            auto *o = static_cast<ObjHeader *>(object);
            int64_t word = __atomic_load_n(&o->rc, __ATOMIC_RELAXED);
            if ((word & (RC_BUFFERED | RC_MOVED)) == RC_BUFFERED)
                static_cast<std::vector<ObjHeader *> *>(context)->push_back(o);
        },
        &found);
    for (void *object : memory.movedCandidates)
        found.push_back(static_cast<ObjHeader *>(object));
    return found;
}

// Trial deletion from the roots in `work`, which are all candidates.
int64_t collectFrom(Memory &memory, const std::vector<ObjHeader *> &work) {
    if (compiler::compilerMutation() != 173) // mutation 173: the epoch never advances
        ++memory.epoch;
    // MarkRoots
    std::vector<ObjHeader *> kept;
    for (ObjHeader *root : work) {
        if (colorOf(root) == COLOR_PURPLE && countOf(root) > 0) {
            markGray(root, memory.collector.visited);
            kept.push_back(root);
            continue;
        }
        clearBuffered(root);
    }
    // ScanRoots
    for (ObjHeader *root : kept)
        scan(root);
    // CollectRoots: roots stop being candidates first, so white roots are not skipped as "still
    // buffered"
    for (ObjHeader *root : kept)
        clearBuffered(root);
    std::vector<ObjHeader *> garbage;
    for (ObjHeader *root : kept)
        gatherWhite(root, garbage);
    for (ObjHeader *node : garbage) // every collected node is gray now; survivors are not
        if (node->rc & RC_HAS_WEAK)
            weakTargetDied(node);
    for (ObjHeader *node : garbage)
        forEachChild(node, [&](ObjHeader *child) {
            if (!isGraphNode(child) &&
                compiler::compilerMutation() != 154) // mutation 154: strings of garbage leak
                releaseString(child);
            else if (isGraphNode(child) &&
                     compiler::compilerMutation() ==
                         155) // mutation 155: collected children released again
                child->rc -= 1;
        });
    for (ObjHeader *node : garbage)
        freeGarbageNode(node);
    return (int64_t)garbage.size();
}

int64_t collectOnce(Memory &memory) {
    std::vector<ObjHeader *> work = findCandidates(memory);
    memory.movedCandidates.clear();
    memory.collector.marked = 0;
    return collectFrom(memory, work);
}

} // namespace

void collectProtected(Memory &memory) {
    if (memory.protectedCandidates.empty() || memory.collector.running ||
        cycleMode() != CycleMode::Auto)
        return;
    std::vector<ObjHeader *> work;
    for (void *object : memory.protectedCandidates)
        work.push_back(static_cast<ObjHeader *>(object));
    memory.protectedCandidates.clear();
    memory.collector.marked -= std::min(memory.collector.marked, work.size());
    memory.collector.running = true;
    gRuns.fetch_add(1, std::memory_order_relaxed);
    gCollected.fetch_add(collectFrom(memory, work), std::memory_order_relaxed);
    memory.collector.running = false;
}

namespace {

// Debug checking: every object that crossed to this thread carries RC_MOVED.
__attribute__((noinline)) void checkOwnObject(const Memory &memory, const void *object) {
    if (heapOf(object) == memory.heap)
        return;
    std::fputs("saqut runtime: a thread met another thread's object that was not moved\n", stderr);
    _exit(102);
}

// The rare paths stay out of line: they would give every registration a stack frame.
__attribute__((noinline)) void bufferMovedCandidate(Memory &memory, void *object) {
    // no walk of this thread finds it (ADR-9/4); inside a held mutex it must go before the unlock
    if ((static_cast<ObjHeader *>(object)->rc & RC_PROTECTED) && !memory.heldMutexes.empty())
        memory.protectedCandidates.insert(object);
    else
        memory.movedCandidates.insert(object);
}

} // namespace

extern "C" void rt_cc_candidate(void *object) {
    auto *o = static_cast<ObjHeader *>(object);
    Memory &memory = *currentMemory();
    if (__builtin_expect((o->rc & (RC_FROZEN | RC_MOVED)) != 0, 0)) {
        if (o->rc & RC_FROZEN) // a frozen graph is held by several threads: never trial deleted
            return;
        bufferMovedCandidate(memory, o);
    } else if (__builtin_expect(gDebugChecks, 0)) {
        checkOwnObject(memory, o);
    }
    o->rc |= RC_BUFFERED;
    setColor(o, COLOR_PURPLE);
    CollectorState &state = memory.collector;
    ++state.marked;
    ++state.candidates;
    if (state.marked < state.threshold)
        return;
    state.threshold = std::max(config::kCycleCandidateThreshold, state.marked * 2);
    if (gMode.load(std::memory_order_relaxed) != CycleMode::Auto || state.marked < state.collectAt)
        return;
    // A collection walks the whole heap and everything the candidates reach, live data included: it
    // must cost O(1) per allocation, so it also waits until the candidates are a share of the heap
    // (config::kHeapShareDivisor).
    if ((int64_t)state.marked <
        std::max<int64_t>(memory.live, 0) / (int64_t)config::kHeapShareDivisor)
        return;
    memory.collectionPending = true;
}

int64_t collectCycles() {
    Memory &memory = *currentMemory();
    CollectorState &state = memory.collector;
    if (state.running)
        return 0;
    state.running = true;
    memory.collectionPending = false;
    state.visited = 0;
    int64_t freed = collectOnce(memory);
    state.running = false;
    // A collection that freed almost nothing of what it walked (live data full of candidates, e.g.
    // a big tree) makes the next one wait four times longer; a productive one resets the wait.
    state.collectAt = (size_t)freed * config::kCycleProductivityDivisor < state.visited
                          ? std::min(state.collectAt * 4, config::kCycleBackoffLimit)
                          : config::kCycleCandidateThreshold;
    gRuns.fetch_add(1, std::memory_order_relaxed);
    gCollected.fetch_add(freed, std::memory_order_relaxed);
    state.threshold = config::kCycleCandidateThreshold;
    return freed;
}

void runPendingCollection() {
    if (cycleMode() != CycleMode::Auto) {
        currentMemory()->collectionPending = false;
        return;
    }
    collectCycles();
}

static bool gPreemptDisabled = false;
void setPreemptDisabled(bool disabled) { gPreemptDisabled = disabled; }
bool preemptDisabled() { return gPreemptDisabled; }
static bool gPollCounting = false;
static int64_t gPollCount = 0;
void setPreemptPollCounting(bool counting) { gPollCounting = counting; }
bool preemptPollCounting() { return gPollCounting; }
int64_t preemptPollCount() { return gPollCount; }
void countPreemptPoll() { ++gPollCount; }
static std::atomic<bool> gRuntimePreemption{true};
void setRuntimePreemption(bool on) { gRuntimePreemption.store(on); }
bool runtimePreemptionOn() { return gRuntimePreemption.load(); }

static bool gCyclesDisabled = false;
void setCyclesDisabled(bool disabled) {
    gCyclesDisabled = disabled;
    if (disabled)
        setCycleMode(CycleMode::Off);
}
bool cyclesDisabled() { return gCyclesDisabled; }

void setCycleMode(CycleMode mode) { gMode.store(mode); }
CycleMode cycleMode() { return gMode.load(); }
CycleStats cycleStats() {
    flushCandidates(*currentMemory());
    return {gCandidates.load(), gCollected.load(), gRuns.load()};
}

void finishCycles(Memory *memory, bool debugReport) {
    flushCandidates(*memory);
    if (std::getenv(
            "SAQUT_CC_STATS")) // diagnostics for tuning: candidates, collections, objects freed
        std::fprintf(
            stderr,
            "cycle stats: candidates=%lld runs=%lld collected=%lld marked=%zu collectAt=%zu\n",
            (long long)gCandidates.load(), (long long)gRuns.load(), (long long)gCollected.load(),
            memory->collector.marked, memory->collector.collectAt);
    if (cycleMode() == CycleMode::Auto) {
        if (compiler::compilerMutation() ==
            159) // mutation 159: no collection when the program ends
            return;
        collectCycles();
        return;
    }
    if (cycleMode() == CycleMode::Off && debugReport) {
        // Count what a collection would free without freeing it: trial deletion up to the white
        // nodes.
        std::vector<ObjHeader *> kept;
        size_t visited = 0;
        for (ObjHeader *root : findCandidates(*memory))
            if (colorOf(root) == COLOR_PURPLE && countOf(root) > 0) {
                markGray(root, visited);
                kept.push_back(root);
            }
        for (ObjHeader *root : kept)
            scan(root);
        std::vector<ObjHeader *> garbage;
        for (ObjHeader *root : kept)
            gatherWhite(root, garbage);
        if (!garbage.empty())
            std::fprintf(stderr, "warning: %zu objects leaked in reference cycles\n",
                         garbage.size());
    }
}

} // namespace saqut::rt

// Primitives of std/memory.sqt (docs/ADR.md ADR-1).
extern "C" {
int64_t rt_cc_collect() { return saqut::rt::collectCycles(); }
void rt_cc_set_mode(int64_t mode) {
    saqut::rt::setCycleMode(mode == 1   ? saqut::rt::CycleMode::Manual
                            : mode == 2 ? saqut::rt::CycleMode::Off
                                        : saqut::rt::CycleMode::Auto);
}
// 0: candidates registered, 1: objects collected, 2: collections run
int64_t rt_cc_stat(int64_t which) {
    saqut::rt::CycleStats stats = saqut::rt::cycleStats();
    return which == 0 ? stats.candidates : which == 1 ? stats.collected : stats.runs;
}
}
