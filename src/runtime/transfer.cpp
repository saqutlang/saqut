// What crosses a thread boundary (DECISIONS.md K-120, K-121): the check that a moved object graph
// has no other owner, and the deep copy behind `copy`. Both walk the graph over the TypeDesc field
// tables. Strings are immutable values, not graph nodes; a channel inside a struct is a handle that
// both sides share.
#include "runtime/RuntimeFunctions.h"
#include "runtime/config.h"
#include "runtime/cycles.h"
#include "runtime/frozen.h"
#include "runtime/graph.h"
#include "runtime/handle.h"
#include "runtime/heap.h"
#include "runtime/isolate.h"
#include "runtime/resources.h"
#include "runtime/rt.h"
#include "support/CompilerMutation.h"

#include <cstring>
#include <unordered_map>
#include <vector>

namespace saqut::rt {
namespace {

// The descriptor first: the count word of a handle is another threads' to change.
bool isNode(const ObjHeader *o) { return !isString(o) && !isHandle(o) && o->rc >= 0; }

// Mutation 226: one scratch list for the whole process instead of one per thread.
Memory &scratch() {
    static Memory shared;
    return compilerMutation() == 226 ? shared : *currentMemory();
}

// The graph is unique when every node's count equals the edges coming from inside the graph (the
// root: one more, the sender's). The edges are subtracted from the counts themselves (as in trial
// deletion) and given back.
bool uniqueGraph(ObjHeader *root) {
    constexpr int64_t kVisited = static_cast<int64_t>(COLOR_GRAY) << RC_COLOR_SHIFT;
    Memory &memory = scratch();
    auto &visitedList = memory.transferVisited;
    auto &sharedStrings = memory.transferSharedStrings;
    visitedList.clear();
    sharedStrings.clear();
    auto nodeOf = [](const TransferVisit &visit) { return static_cast<ObjHeader *>(visit.node); };
    auto enter = [&](ObjHeader *node) {
        visitedList.push_back({node, node->rc & RC_COLOR_MASK});
        node->rc = (node->rc & ~RC_COLOR_MASK) | kVisited;
    };
    enter(root);
    for (size_t i = 0; i < visitedList.size(); ++i) {
        forEachSlot(nodeOf(visitedList[i]), [&](ObjHeader **slot) {
            ObjHeader *child = *slot;
            if (isString(child)) {
                if (child->rc >= 0 && (child->rc & RC_COUNT_MASK) == 1 && compilerMutation() != 216)
                    child->rc |= RC_MOVED;
                else if (child->rc >= 0)
                    sharedStrings.push_back(slot);
                return;
            }
            if (!isNode(child))
                return;
            if ((child->rc & RC_COLOR_MASK) != kVisited)
                enter(child);
            child->rc -= 1;
        });
    }
    bool unique = true;
    for (const TransferVisit &visited : visitedList) {
        int64_t outside = nodeOf(visited)->rc & RC_COUNT_MASK;
        if (outside != (nodeOf(visited) == root ? 1 : 0))
            unique = false;
    }
    for (const TransferVisit &visited : visitedList)
        forEachSlot(nodeOf(visited), [&](ObjHeader **slot) {
            if (isNode(*slot))
                (*slot)->rc += 1;
        });
    for (const TransferVisit &visited : visitedList) {
        ObjHeader *node = nodeOf(visited);
        if (!unique) {
            node->rc = (node->rc & ~RC_COLOR_MASK) | visited.color;
            continue;
        }
        node->rc &= ~RC_COLOR_MASK; // black: it leaves the collector's candidates
        if (node->rc & RC_BUFFERED) {
            candidateDied(*currentMemory(), node, (node->rc & RC_MOVED) != 0);
            node->rc &= ~RC_BUFFERED;
        }
        if (compilerMutation() != 216) // mutation 216: no moved bit
            node->rc |= RC_MOVED;
    }
    return unique;
}

// A moved graph takes its strings along: a string that someone else also holds is copied (K-121/5).
void separateStrings() {
    for (void *entry : scratch().transferSharedStrings) {
        auto **slot = static_cast<ObjHeader **>(entry);
        ObjHeader *shared = *slot;
        if ((shared->rc & RC_COUNT_MASK) <= 1) {
            // the others were in this graph and are copied already: this one leaves as it is
            if (compilerMutation() != 216) // mutation 216: no moved bit
                shared->rc |= RC_MOVED;
            continue;
        }
        if (compilerMutation() == 211) // mutation 211: the string is not copied
            continue;
        *slot = copyString(shared);
        (*slot)->rc |= RC_MOVED;
        shared->rc -= 1;
    }
}

// The `copy` of a struct or array: the same shape (sharing and cycles kept), no object in common.
// Returns +1.
template <int64_t Marks> int64_t deepCopy(int64_t value) {
    stackHeadroom();
    auto *root = reinterpret_cast<ObjHeader *>(value);
    if (!root)
        return 0;
    if (isHandle(root) || root->rc == RT_IMMORTAL) { // the same one, counted once more
        if (isHandle(root))
            rt_handle_retain(root);
        return value;
    }
    std::unordered_map<ObjHeader *, ObjHeader *> copies;
    std::vector<ObjHeader *> work;
    auto duplicate = [&](ObjHeader *original) {
        ObjHeader *copy;
        if (isString(original)) {
            copy = copyString(original);
        } else if (original->desc->kind == KIND_ARRAY) {
            auto *from = reinterpret_cast<ArrayHeader *>(original);
            auto *to = static_cast<ArrayHeader *>(rt_array_new(original->desc, from->len));
            to->len = from->len;
            if (from->len)
                std::memcpy(to->data, from->data,
                            static_cast<size_t>(from->len * original->desc->elemSize));
            copy = reinterpret_cast<ObjHeader *>(to);
            work.push_back(copy);
        } else {
            copy = static_cast<ObjHeader *>(rt_new(original->desc, original->desc->size));
            std::memcpy(reinterpret_cast<char *>(copy) + 16,
                        reinterpret_cast<char *>(original) + 16,
                        static_cast<size_t>(original->desc->size - 16));
            work.push_back(copy);
        }
        copy->rc |= Marks;
        copies.emplace(original, copy);
        return copy;
    };
    ObjHeader *result = duplicate(root);
    for (size_t i = 0; i < work.size(); ++i) { // the slots still point to the originals
        forEachSlot(work[i], [&](ObjHeader **slot) {
            ObjHeader *original = *slot;
            if (isHandle(original)) {
                rt_handle_retain(original);
                return;
            }
            if (original->rc == RT_IMMORTAL)
                return;
            auto found = copies.find(original);
            if (found == copies.end()) {
                *slot = duplicate(original); // born with count 1: this edge
                return;
            }
            found->second->rc += 1;
            *slot = found->second;
        });
    }
    return reinterpret_cast<int64_t>(result);
}

} // namespace

extern "C" {

using namespace saqut::rt;

} // extern "C"

namespace {

// False: there is nothing to check.
bool checkUnique(ObjHeader *root, void *file, int32_t line, int32_t col) {
    if (!config::kTransferUniquenessCheck || !root || !isNode(root))
        return false;
    bool unique = uniqueGraph(root);
    if (!unique && saqut::compilerMutation() != 203) // mutation 203: a shared graph is moved
        rt_panic_at(file, PANIC_SHARED, line, col);
    if (unique)
        separateStrings();
    return true;
}

} // namespace

extern "C" {

// `value` is about to be moved to another thread and the sender holds one reference of it. The
// handles it carries go with it (resources.h).
void rt_transfer_check(int64_t value, void *file, int32_t line, int32_t col) {
    stackHeadroom();
    auto *root = reinterpret_cast<ObjHeader *>(value);
    if (!checkUnique(root, file, line, col) || !resourcesListed())
        return;
    std::vector<const ObjHeader *> nodes;
    for (const TransferVisit &visited : scratch().transferVisited)
        nodes.push_back(static_cast<ObjHeader *>(visited.node));
    resourceSend(root, nodes);
}

// `share value`: the first time like a move, a later time (a loop) only another reference.
void rt_share_freeze(int64_t value, void *file, int32_t line, int32_t col) {
    stackHeadroom();
    auto *root = reinterpret_cast<ObjHeader *>(value);
    if (!root || root->rc < 0)
        return;
    checkUnique(root, file, line, col); // shared, not moved: the handles stay where they are
    freezeGraph(root);
}

int64_t rt_deep_copy(int64_t value) { return deepCopy<0>(value); }

// The same for a copy that leaves at once (`send(copy x)`, `spawn f(copy x)`): every object and
// string of it is born moved, so the boundary does not walk it again.
int64_t rt_deep_copy_crossing(int64_t value) {
    if (saqut::compilerMutation() == 216) // mutation 216: no moved bit
        return deepCopy<0>(value);
    return deepCopy<RC_MOVED>(value);
}

} // extern "C"
} // namespace saqut::rt
