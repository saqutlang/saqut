// Groups of frozen graphs (runtime/frozen.h).
#include "runtime/frozen.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/heap.h"

#include "support/CompilerMutation.h"
#include "runtime/graph.h"
#include "runtime/handle.h"
#include "runtime/isolate.h"
#include "runtime/letters.h"

#include <atomic>
#include <vector>

namespace saqut::rt {

namespace {

struct Group {
    std::atomic<int64_t> references{0};
    ObjHeader *root = nullptr;
};

// The count word of a member once its group is being destroyed: no address, so never a tag.
constexpr int64_t kGone = INT64_MIN;

int64_t tagOf(const Group *group) { return INT64_MIN | reinterpret_cast<int64_t>(group); }
Group *groupOf(int64_t word) { return reinterpret_cast<Group *>(word & INT64_MAX); }

// Every member is reachable from the root. Iterative: a chain of any length takes no stack.
void destroyGroup(Group *group) {
    int64_t tag = tagOf(group);
    std::vector<ObjHeader *> members{group->root}, outside;
    group->root->rc = kGone;
    for (size_t i = 0; i < members.size(); ++i) {
        if (isString(members[i]))
            continue;
        forEachSlot(members[i], [&](ObjHeader **slot) {
            ObjHeader *child = *slot;
            if (child->rc == kGone)
                return;
            if (child->rc == tag) {
                child->rc = kGone;
                members.push_back(child);
            } else {
                outside.push_back(child); // a handle or another group: one reference each
            }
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
    delete group;
}

} // namespace

void freezeGraph(ObjHeader *root) {
    auto *group = new Group();
    group->root = root;
    int64_t tag = tagOf(group);
    // the references from outside are all the counts minus the edges between the members
    int64_t references = 0;
    std::vector<ObjHeader *> work{root};
    auto join = [&](ObjHeader *member) {
        references += member->rc & RC_COUNT_MASK;
        if (isString(member))
            indexLetters(member);
        member->rc = tag;
    };
    join(root);
    for (size_t i = 0; i < work.size(); ++i) {
        if (isString(work[i]))
            continue;
        forEachSlot(work[i], [&](ObjHeader **slot) {
            ObjHeader *child = *slot;
            if (child->rc == tag) {
                --references;
            } else if (!isHandle(child) && child->rc >= 0) {
                join(child);
                --references;
                work.push_back(child);
            }
        });
    }
    group->references.store(references, std::memory_order_release);
}

extern "C" {

using namespace saqut::rt;

void rt_frozen_retain(void *object) {
    int64_t word = static_cast<ObjHeader *>(object)->rc;
    if (word != RT_IMMORTAL)
        groupOf(word)->references.fetch_add(1, std::memory_order_relaxed);
}

// The last reference destroys the graph, on whichever thread it is. A group released while another
// one is being destroyed waits in a list: nested groups do not grow the stack.
void rt_frozen_release(void *object) {
    stackHeadroom();
    int64_t word = static_cast<ObjHeader *>(object)->rc;
    if (word == RT_IMMORTAL || word == kGone)
        return;
    Group *group = groupOf(word);
    if (saqut::compilerMutation() == 213) // mutation 213: the group is never let go
        return;
    if (group->references.fetch_sub(1, std::memory_order_acq_rel) != 1)
        return;
    Memory *memory = currentMemory();
    memory->deadGroups.push_back(group);
    if (memory->destroyingGroups)
        return;
    memory->destroyingGroups = true;
    while (!memory->deadGroups.empty()) {
        auto *dead = static_cast<Group *>(memory->deadGroups.back());
        memory->deadGroups.pop_back();
        destroyGroup(dead);
    }
    memory->destroyingGroups = false;
}

} // extern "C"
} // namespace saqut::rt
