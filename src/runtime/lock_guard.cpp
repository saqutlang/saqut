// What gets into and out of the value of a `mutex` (docs/ADR.md ADR-9/7; DECISIONS.md K-121/13,
// K-126/2). The compiler calls `rt_mutex_enter` where a reference is stored inside a `lock` block
// and `rt_mutex_leave` where a string (or a boxed value) is read into a place that keeps it. The
// protected bit on the object answers whether there is anything to do, so no alias analysis is
// needed, and both cost only as much as the value that moves.
#include "compiler/CompilerMutation.h"
#include "runtime/cycles.h"
#include "runtime/graph.h"
#include "runtime/heap.h"
#include "runtime/isolate.h"
#include "runtime/mutex.h"

#include <cstdio>
#include <unistd.h>
#include <unordered_map>
#include <unordered_set>
#include <vector>

extern "C" {
void rt_free(void *p);
int64_t rt_deep_copy(int64_t value);
}

namespace saqut::rt {

namespace {

bool isProtected(const ObjHeader *o) { return o->rc >= 0 && (o->rc & RC_PROTECTED); }

void markProtected(Memory &memory, ObjHeader *node) {
    if (node->rc & RC_BUFFERED) {
        candidateDied(memory, node, (node->rc & RC_MOVED) != 0);
        node->rc &= ~RC_BUFFERED;
    }
    node->rc = (node->rc & ~RC_COLOR_MASK) | RC_PROTECTED;
    if (compiler::compilerMutation() != 216) // mutation 216: no moved bit
        node->rc |= RC_MOVED;
}

// The reference in `slot` (to a string that is not protected yet) becomes the value's own string.
void takeString(ObjHeader **slot) {
    ObjHeader *string = *slot;
    if ((string->rc & RC_COUNT_MASK) > 1 &&
        compiler::compilerMutation() != 211) { // mutation 211: the string is not copied
        *slot = copyString(string);
        string->rc -= 1;
    }
    (*slot)->rc |= RC_MOVED | RC_PROTECTED;
}

// Handles, frozen graphs and literals need nothing; what is protected already is complete.
bool isNew(const ObjHeader *o) { return o->rc >= 0 && !isHandle(o) && !(o->rc & RC_PROTECTED); }

[[noreturn]] void broken(const char *what) {
    std::fprintf(stderr, "saqut runtime: internal error: %s in the value of a mutex\n", what);
    _exit(102);
}

} // namespace

ObjHeader *enterProtected(Memory &memory, ObjHeader *value) {
    if (!value || !isNew(value))
        return value;
    if (isString(value)) {
        takeString(&value);
        return value;
    }
    std::vector<ObjHeader *> work{value};
    markProtected(memory, value);
    for (size_t i = 0; i < work.size(); ++i)
        forEachSlot(work[i], [&](ObjHeader **slot) {
            ObjHeader *child = *slot;
            if (!isNew(child))
                return;
            if (isString(child)) {
                takeString(slot);
                return;
            }
            markProtected(memory, child);
            work.push_back(child);
        });
    return value;
}

void checkProtected(ObjHeader *root) {
    if (!root || root->rc < 0 || isHandle(root))
        return;
    std::unordered_map<ObjHeader *, int64_t> edges{{root, 1}}; // the mutex holds the root
    std::vector<ObjHeader *> work{root};
    for (size_t i = 0; i < work.size(); ++i) {
        ObjHeader *node = work[i];
        if (!(node->rc & RC_PROTECTED) || !(node->rc & RC_MOVED))
            broken(isString(node) ? "an unprotected string" : "an unprotected object");
        if (isString(node))
            continue;
        forEachSlot(node, [&](ObjHeader **slot) {
            ObjHeader *child = *slot;
            if (child->rc >= 0 && !isHandle(child) && ++edges[child] == 1)
                work.push_back(child);
        });
    }
    for (const auto &[node, count] : edges)
        if (isString(node) && (node->rc & RC_COUNT_MASK) != count)
            broken("a string that is held outside");
}

void freeProtected(ObjHeader *root) {
    if (!root || root->rc < 0 || isHandle(root)) {
        releaseReference(root);
        return;
    }
    std::unordered_set<ObjHeader *> seen{root};
    std::vector<ObjHeader *> members{root}, outside;
    for (size_t i = 0; i < members.size(); ++i) {
        if (isString(members[i]))
            continue;
        forEachSlot(members[i], [&](ObjHeader **slot) {
            ObjHeader *child = *slot;
            if (child->rc < 0 || isHandle(child))
                outside.push_back(child); // one reference each
            else if (seen.insert(child).second)
                members.push_back(child);
        });
    }
    for (ObjHeader *child : outside)
        releaseReference(child);
    for (ObjHeader *member : members) {
        noteCollectedObject(member);
        if (member->desc->kind == KIND_ARRAY)
            rt_free(reinterpret_cast<ArrayHeader *>(member)->data);
        rt_free(member);
    }
}

} // namespace saqut::rt

extern "C" {

using namespace saqut::rt;

// `value` is about to be stored into `container`. Returns what to store, with the same reference.
int64_t rt_mutex_enter(int64_t container, int64_t value) {
    auto *into = reinterpret_cast<ObjHeader *>(container);
    if (!into || !isProtected(into))
        return value;
    stackHeadroom();
    return reinterpret_cast<int64_t>(
        enterProtected(*currentMemory(), reinterpret_cast<ObjHeader *>(value)));
}

// `value` is read into a place that keeps it: a reference of the reader's own, to a copy when the
// original belongs to a protected value.
int64_t rt_mutex_leave(int64_t value) {
    auto *object = reinterpret_cast<ObjHeader *>(value);
    if (!object)
        return value;
    if (isHandle(object)) {
        rt_handle_retain(object);
    } else if (object->rc < 0) {
        if (object->rc != RT_IMMORTAL)
            rt_frozen_retain(object);
    } else if (!(object->rc & RC_PROTECTED)) {
        object->rc += 1;
    } else {
        stackHeadroom();
        if (isString(object))
            return reinterpret_cast<int64_t>(copyString(object));
        return rt_deep_copy(value);
    }
    return value;
}

} // extern "C"
