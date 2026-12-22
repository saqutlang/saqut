// Cleanup after a thread that died of a panic (docs/ADR.md ADR-9/10). Its frames are not unwound,
// so nothing tells which references they held. But whatever another thread can reach is marked: a
// moved or protected object, a frozen graph, a handle. Everything else in the dead thread's heap is
// unreachable and is released in one sweep, giving up one reference of each marked object, string,
// group or handle it held. A marked object that only the stack held stays (a leak).
#include "runtime/cycles.h"
#include "runtime/graph.h"
#include "runtime/handle.h"
#include "runtime/heap.h"
#include "runtime/isolate.h"

#include <algorithm>
#include <unordered_set>
#include <vector>

extern "C" {
void rt_free(void *p);
void rt_finish_drain(void *memory);
void rt_cc_candidate(void *object);
}

namespace saqut::rt {

namespace {

using Dead = std::unordered_set<ObjHeader *>;

// A marked object may hold objects made after it was marked (the dead thread stored them into a
// value it had received): they belong to it and leave the sweep.
void keepReachable(ObjHeader *root, Dead &dead, std::unordered_set<ObjHeader *> &seen) {
    std::vector<ObjHeader *> work{root};
    while (!work.empty()) {
        ObjHeader *node = work.back();
        work.pop_back();
        if (isString(node))
            continue;
        forEachSlot(node, [&](ObjHeader **slot) {
            ObjHeader *child = *slot;
            if (isHandle(child) || child->rc < 0 || !seen.insert(child).second)
                return;
            dead.erase(child);
            child->rc |= RC_MOVED;
            work.push_back(child);
        });
    }
}

void freeObject(ObjHeader *object) {
    noteCollectedObject(object);
    if (object->desc->kind == KIND_ARRAY)
        rt_free(reinterpret_cast<ArrayHeader *>(object)->data);
    rt_free(object);
}

// The references the dead frames owned (held.cpp): handles and frozen graphs, which the sweep
// does not reach. Anything else a listed variable points at is in the dead heap and is swept (or
// is a protected value, which goes with its mutex).
void addFrameReferences(Memory &memory, std::vector<ObjHeader *> &held) {
    for (void *entry : memory.deadHeld) {
        auto *object = static_cast<ObjHeader *>(entry);
        if (isHandle(object) || object->rc < 0)
            held.push_back(object);
    }
    memory.deadHeld.clear();
}

// Gives up the references in `work` (one per entry) that dead objects held of survivors. `cyclic`
// gets the survivors that may now be the garbage of a ring.
void dropReferences(std::vector<ObjHeader *> work, const Dead &dead,
                    std::vector<ObjHeader *> &cyclic) {
    std::unordered_set<ObjHeader *> freed;
    while (!work.empty()) {
        ObjHeader *object = work.back();
        work.pop_back();
        if (isHandle(object)) {
            rt_handle_release(object);
        } else if (object->rc < 0) {
            if (object->rc != RT_IMMORTAL)
                rt_frozen_release(object);
        } else {
            object->rc -= 1;
            if ((object->rc & RC_COUNT_MASK) != 0) {
                if (object->desc->flags & TYPEDESC_MAY_CYCLE)
                    cyclic.push_back(object);
                continue;
            }
            if (!isString(object))
                forEachSlot(object, [&](ObjHeader **slot) {
                    if (dead.count(*slot) == 0)
                        work.push_back(*slot);
                });
            freed.insert(object); // freed last: a later entry may still read its header
        }
    }
    cyclic.erase(std::remove_if(cyclic.begin(), cyclic.end(),
                                [&](ObjHeader *o) { return freed.count(o) != 0; }),
                 cyclic.end());
    for (ObjHeader *object : freed)
        freeObject(object);
}

} // namespace

void dropSpawnArgument(GreenThread *thread) {
    keepDeadHeld(thread);
    if (thread->isCallback || !thread->entryWithArgument || thread->argument == 0)
        return; // a callback's box is in the group's heap: swept with it
    thread->memory->deadArguments.push_back(reinterpret_cast<void *>(thread->argument));
    thread->argument = 0;
}

void reclaimDeadMemory(Memory &memory) {
    // releases and collections work on the memory of the running thread
    struct Borrow {
        GreenThread *thread = currentThread();
        Memory *own = thread->memory;
        ~Borrow() { thread->memory = own; }
    } borrow;
    borrow.thread->memory = &memory;
    pinHeld(memory);
    for (auto &[target, box] : memory.weakBoxes) // boxes and targets die together
        static_cast<ObjHeader *>(target)->rc &= ~RC_HAS_WEAK;
    memory.weakBoxes.clear();
    // a stack overflow can have cut off a drain
    rt_finish_drain(&memory);
    memory.destroyingHandles = false;
    memory.destroyingGroups = false;
    // the candidate sets may point at anything: they start over
    for (void *object : memory.movedCandidates)
        static_cast<ObjHeader *>(object)->rc &= ~(RC_BUFFERED | RC_COLOR_MASK);
    for (void *object : memory.protectedCandidates)
        static_cast<ObjHeader *>(object)->rc &= ~(RC_BUFFERED | RC_COLOR_MASK);
    memory.movedCandidates.clear();
    memory.protectedCandidates.clear();

    Dead dead;
    heapForEachObject(
        memory.heap,
        [](void *object, int64_t word, void *context) {
            auto *o = static_cast<ObjHeader *>(object);
            if (word >= 0 && !(word & RC_MOVED))
                static_cast<Dead *>(context)->insert(o);
        },
        &dead);
    std::unordered_set<ObjHeader *> seen;
    std::vector<ObjHeader *> held; // one entry per reference a dead object holds of a survivor
    std::vector<ObjHeader *> sweep(dead.begin(), dead.end());
    for (void *box : memory.deadArguments) // the thunk would have released it
        held.push_back(static_cast<ObjHeader *>(box));
    memory.deadArguments.clear();
    for (ObjHeader *object : sweep) {
        if (isString(object))
            continue;
        forEachSlot(object, [&](ObjHeader **slot) {
            ObjHeader *child = *slot;
            if (!isHandle(child) && child->rc >= 0 && (child->rc & RC_MOVED) &&
                seen.insert(child).second)
                keepReachable(child, dead, seen);
        });
    }
    for (ObjHeader *object : sweep) {
        if (dead.count(object) == 0 || isString(object))
            continue;
        forEachSlot(object, [&](ObjHeader **slot) {
            if (dead.count(*slot) == 0)
                held.push_back(*slot);
        });
    }
    addFrameReferences(memory, held);
    std::vector<ObjHeader *> cyclic;
    dropReferences(std::move(held), dead, cyclic);
    for (ObjHeader *object : dead)
        freeObject(object);
    for (ObjHeader *object : cyclic) // a ring the dead objects were the last to hold
        if (!(object->rc & (RC_BUFFERED | RC_PROTECTED)))
            rt_cc_candidate(object);
    releaseHeld(memory); // after the sweep: dead objects may still point into these values
    collectCycles();
}

} // namespace saqut::rt
