// What crosses a thread boundary (DECISIONS.md K-120, K-121): the check that a moved object graph
// has no other owner, and the deep copy behind `copy`. Both walk the graph over the TypeDesc field
// tables. Strings are immutable values, not graph nodes; a channel inside a struct is a handle that
// both sides share.
#include "compiler/CompilerMutation.h"
#include "runtime/config.h"
#include "runtime/cycles.h"
#include "runtime/isolate.h"
#include "runtime/rt.h"

#include <atomic>
#include <cstring>
#include <unordered_map>
#include <vector>

extern "C" {
void *rt_new(const saqut::rt::TypeDesc *desc, int64_t size);
void *rt_array_new(const saqut::rt::TypeDesc *desc, int64_t cap);
void rt_release_dead(void *object);
[[noreturn]] void rt_panic_at(void *file, int32_t code, int32_t line, int32_t col);
}

namespace saqut::rt {
namespace {

bool isString(const ObjHeader *o) { return o->desc->kind == KIND_STRING; }
// The classes behind `channel<T>`, `mutex<T>` and `atomic<T>` (std); no other class is sendable.
// This runs for every node of a checked graph: the last plain type seen skips the name test.
bool isHandle(const ObjHeader *o) {
    static std::atomic<const void *> plain{nullptr};
    if (o->desc->kind != KIND_OBJ || plain.load(std::memory_order_relaxed) == o->desc)
        return false;
    const char *at = std::strstr(o->desc->name, ".__");
    if (at != nullptr) {
        at += 3;
        if (std::strncmp(at, "Channel", 7) == 0 || std::strncmp(at, "Mutex", 5) == 0 ||
            std::strncmp(at, "Atomic", 6) == 0)
            return true;
    }
    plain.store(o->desc, std::memory_order_relaxed);
    return false;
}
bool isNode(const ObjHeader *o) { return o->rc >= 0 && !isString(o) && !isHandle(o); }

template <typename Visit>
void walkFields(const FieldDesc *fields, uint32_t count, char *base, Visit &visit) {
    for (uint32_t i = 0; i < count; ++i) {
        const FieldDesc &field = fields[i];
        if (field.code == CODE_REF || field.code == CODE_OPT) {
            auto **slot = reinterpret_cast<ObjHeader **>(base + field.offset);
            if (*slot)
                visit(slot);
        } else if (field.code == CODE_STRUCT && (field.flags & FIELD_HAS_REFS)) {
            walkFields(field.type->fields, field.type->fieldCount, base + field.offset, visit);
        }
    }
}

// visit(ObjHeader **slot) for every non-null reference `o` holds.
template <typename Visit> void forEachSlot(ObjHeader *o, Visit visit) {
    const TypeDesc *desc = o->desc;
    if (desc->kind == KIND_OBJ) {
        walkFields(desc->fields, desc->fieldCount, reinterpret_cast<char *>(o), visit);
    } else if (desc->kind == KIND_ARRAY) {
        auto *array = reinterpret_cast<ArrayHeader *>(o);
        char *data = static_cast<char *>(array->data);
        if (desc->elemCode == CODE_REF || desc->elemCode == CODE_OPT) {
            for (int64_t i = 0; i < array->len; ++i) {
                auto **slot = reinterpret_cast<ObjHeader **>(data + i * desc->elemSize);
                if (*slot)
                    visit(slot);
            }
        } else if (desc->elemCode == CODE_STRUCT && desc->elem && desc->elem->fieldCount) {
            for (int64_t i = 0; i < array->len; ++i)
                walkFields(desc->elem->fields, desc->elem->fieldCount, data + i * desc->elemSize,
                           visit);
        }
    }
}

ObjHeader *copyString(const ObjHeader *string) {
    // {rc, desc, len, letters, bytes, tail}
    int64_t length = reinterpret_cast<const int64_t *>(string)[2];
    size_t size = 32 + static_cast<size_t>(length + kStringTailBytes);
    auto *copy = static_cast<ObjHeader *>(rt_new(string->desc, static_cast<int64_t>(size)));
    std::memcpy(reinterpret_cast<char *>(copy) + 16, reinterpret_cast<const char *>(string) + 16,
                size - 16);
    return copy;
}

struct Visited {
    ObjHeader *node;
    int64_t color; // the colour bits to restore
};

// Kept between calls: after it has grown to the size of a graph, the check allocates nothing.
std::vector<Visited> gVisited;
std::vector<ObjHeader **> gSharedStrings;

// The graph is unique when every node's count equals the edges coming from inside the graph (the
// root: one more, the sender's). The edges are subtracted from the counts themselves (as in trial
// deletion) and given back.
bool uniqueGraph(ObjHeader *root) {
    constexpr int64_t kVisited = static_cast<int64_t>(COLOR_GRAY) << RC_COLOR_SHIFT;
    gVisited.clear();
    gSharedStrings.clear();
    auto enter = [](ObjHeader *node) {
        gVisited.push_back({node, node->rc & RC_COLOR_MASK});
        node->rc = (node->rc & ~RC_COLOR_MASK) | kVisited;
    };
    enter(root);
    for (size_t i = 0; i < gVisited.size(); ++i) {
        forEachSlot(gVisited[i].node, [&](ObjHeader **slot) {
            ObjHeader *child = *slot;
            if (isString(child)) {
                if (child->rc >= 0 && (child->rc & RC_COUNT_MASK) == 1)
                    child->rc |= RC_MOVED;
                else if (child->rc >= 0)
                    gSharedStrings.push_back(slot);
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
    for (const Visited &visited : gVisited) {
        int64_t outside = visited.node->rc & RC_COUNT_MASK;
        if (outside != (visited.node == root ? 1 : 0))
            unique = false;
    }
    for (const Visited &visited : gVisited)
        forEachSlot(visited.node, [&](ObjHeader **slot) {
            if (isNode(*slot))
                (*slot)->rc += 1;
        });
    for (const Visited &visited : gVisited) {
        ObjHeader *node = visited.node;
        if (!unique) {
            node->rc = (node->rc & ~RC_COLOR_MASK) | visited.color;
            continue;
        }
        node->rc &= ~RC_COLOR_MASK; // black: it leaves the collector's candidates
        if (node->rc & RC_BUFFERED) {
            candidateDied(*currentMemory(), node, (node->rc & RC_MOVED) != 0);
            node->rc &= ~RC_BUFFERED;
        }
        node->rc |= RC_MOVED;
    }
    return unique;
}

// A moved graph takes its strings along: a string that someone else also holds is copied (K-121/5).
void separateStrings() {
    for (ObjHeader **slot : gSharedStrings) {
        ObjHeader *shared = *slot;
        if ((shared->rc & RC_COUNT_MASK) <= 1)
            continue; // the others were in this graph and are copied already
        *slot = copyString(shared);
        (*slot)->rc |= RC_MOVED;
        shared->rc -= 1;
    }
}

} // namespace
} // namespace saqut::rt

extern "C" {

using namespace saqut::rt;

// `value` is about to be moved to another thread and the sender holds one reference of it.
void rt_transfer_check(int64_t value, void *file, int32_t line, int32_t col) {
    auto *root = reinterpret_cast<ObjHeader *>(value);
    if (!config::kTransferUniquenessCheck || !root || !isNode(root))
        return;
    bool unique = uniqueGraph(root);
    if (!unique &&
        saqut::compiler::compilerMutation() != 203) // mutation 203: a shared graph is moved
        rt_panic_at(file, PANIC_SHARED, line, col);
    if (unique)
        separateStrings();
}

// `share value`: the first time like a move, a later time (a loop) only another reference.
void rt_share_freeze(int64_t value, void *file, int32_t line, int32_t col) {
    auto *root = reinterpret_cast<ObjHeader *>(value);
    if (!root || root->rc < 0 || (root->rc & RC_FROZEN))
        return;
    rt_transfer_check(value, file, line, col);
    std::vector<ObjHeader *> work{root};
    root->rc |= RC_FROZEN;
    for (size_t i = 0; i < work.size(); ++i)
        forEachSlot(work[i], [&](ObjHeader **slot) {
            ObjHeader *child = *slot;
            if (isNode(child) && !(child->rc & RC_FROZEN)) {
                child->rc |= RC_FROZEN;
                work.push_back(child);
            }
        });
}

// The `copy` of a struct or array: the same shape (sharing and cycles kept), no object in common.
// Returns +1.
int64_t rt_deep_copy(int64_t value) {
    auto *root = reinterpret_cast<ObjHeader *>(value);
    if (!root)
        return 0;
    if (!isNode(root)) { // an immortal object or a handle: the same one, counted once more
        if (root->rc >= 0)
            root->rc += 1;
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
        copy->rc |= RC_MOVED;
        copies.emplace(original, copy);
        return copy;
    };
    ObjHeader *result = duplicate(root);
    for (size_t i = 0; i < work.size(); ++i) { // the slots still point to the originals
        forEachSlot(work[i], [&](ObjHeader **slot) {
            ObjHeader *original = *slot;
            if (original->rc < 0)
                return; // immortal
            if (isHandle(original)) {
                original->rc += 1;
                return;
            }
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

} // extern "C"
