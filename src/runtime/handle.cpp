// Counting of handles and the thread boundary of strings and objects (runtime/handle.h).
#include "runtime/handle.h"
#include "runtime/heap.h"

#include "compiler/CompilerMutation.h"
#include "runtime/cycles.h"
#include "runtime/graph.h"
#include "runtime/isolate.h"

#include <atomic>
#include <cstring>
#include <mutex>
#include <unordered_set>
#include <vector>

extern "C" {
void *rt_new(const saqut::rt::TypeDesc *desc, int64_t size);
void rt_release_dead(void *object);
void rt_cc_candidate(void *object);
void rt_free(void *p);
}

namespace saqut::rt {

namespace {

std::atomic<int64_t> gLiveHandles{0};
std::mutex gHandleLock; // guards `gHandles`; taken at the birth and death of a handle only
std::unordered_set<Handle *> gHandles;

// {rc, desc, len, letters, bytes, tail}
int64_t stringLength(const ObjHeader *string) {
    return reinterpret_cast<const int64_t *>(string)[2];
}

constexpr TypeDesc handleDesc(const char *name) {
    return {
        TYPEDESC_VERSION, KIND_OBJ, name, (int64_t)sizeof(Handle), nullptr, nullptr, CODE_VOID, 0,
        nullptr,          0,        0,    TYPEDESC_HANDLE,         nullptr};
}

bool privateString(const ObjHeader *string) {
    return string->rc < 0 || (string->rc & RC_COUNT_MASK) <= 1;
}

// The slot's string becomes one nobody else holds.
void separate(ObjHeader **slot) {
    ObjHeader *string = *slot;
    if (compiler::compilerMutation() == 211) // mutation 211: the string is not copied
        return;
    if (!privateString(string)) {
        *slot = copyString(string);
        string->rc -= 1;
        string = *slot;
    }
    if (string->rc >= 0 && compiler::compilerMutation() != 216) // mutation 216: no moved bit
        string->rc |= RC_MOVED;
}

// An object that is not marked yet leaves the candidates of this thread and gets the moved bit.
void markMoved(Memory &memory, ObjHeader *node) {
    if (node->rc & RC_BUFFERED)
        candidateDied(memory, node, false);
    node->rc &= ~(RC_BUFFERED | RC_COLOR_MASK);
    if (compiler::compilerMutation() != 216) // mutation 216: no moved bit
        node->rc |= RC_MOVED;
}

// Handles first: other threads count a handle atomically, so only `isHandle` (the descriptor, which
// never changes) may be asked about it before its count word is read.
bool needsMark(const ObjHeader *o) { return !isHandle(o) && o->rc >= 0 && !(o->rc & RC_MOVED); }

} // namespace

const TypeDesc rt_desc_channel = handleDesc("channel");
const TypeDesc rt_desc_mutex = handleDesc("mutex");
const TypeDesc rt_desc_atomic = handleDesc("atomic");

void handleBorn(Handle &handle, const TypeDesc &desc, void (*destroy)(Handle *)) {
    handle.header = {1, &desc};
    handle.destroy = destroy;
    gLiveHandles.fetch_add(1, std::memory_order_relaxed);
    noteCreatedObject();
    std::lock_guard<std::mutex> guard(gHandleLock);
    gHandles.insert(&handle);
}

int64_t liveHandles() { return gLiveHandles.load(); }

void drainHandles() {
    if (compiler::compilerMutation() == 221) // mutation 221: nothing is drained
        return;
    std::vector<Handle *> alive;
    {
        std::lock_guard<std::mutex> guard(gHandleLock);
        alive.assign(gHandles.begin(), gHandles.end());
    }
    for (Handle *handle : alive) // none of them may die while the others are being drained
        rt_handle_retain(handle);
    for (Handle *handle : alive) {
        if (handle->header.desc == &rt_desc_channel)
            drainChannel(*handle);
        else if (handle->header.desc == &rt_desc_mutex)
            drainMutex(*handle);
    }
    for (Handle *handle : alive)
        rt_handle_release(handle);
}

ObjHeader *copyString(const ObjHeader *string) {
    size_t size = 32 + static_cast<size_t>(stringLength(string) + kStringTailBytes);
    auto *copy = static_cast<ObjHeader *>(rt_new(string->desc, static_cast<int64_t>(size)));
    std::memcpy(reinterpret_cast<char *>(copy) + 16, reinterpret_cast<const char *>(string) + 16,
                size - 16);
    return copy;
}

void countLetters(ObjHeader *string) {
    auto *words = reinterpret_cast<int64_t *>(string);
    if (words[3] >= 0)
        return;
    const auto *bytes = reinterpret_cast<const unsigned char *>(words + 4);
    int64_t letters = 0;
    for (int64_t i = 0; i < words[2]; ++i)
        letters += (bytes[i] & 0xC0) != 0x80;
    words[3] = letters;
}

void releaseReference(ObjHeader *object) {
    if (!object)
        return;
    if (isHandle(object))
        return rt_handle_release(object);
    if (object->rc < 0) {
        if (object->rc != RT_IMMORTAL)
            rt_frozen_release(object);
        return;
    }
    object->rc -= 1;
    if ((object->rc & RC_COUNT_MASK) == 0)
        rt_release_dead(object);
    else if ((object->desc->flags & TYPEDESC_MAY_CYCLE) && !(object->rc & RC_BUFFERED))
        rt_cc_candidate(object);
}

ObjHeader *crossBoundary(ObjHeader *value) {
    if (!value)
        return value;
    if (isString(value)) {
        separate(&value);
        return value;
    }
    if (!needsMark(value))
        return value; // a handle, or checked (and marked as a whole) by rt_transfer_check
    Memory &memory = *currentMemory();
    std::vector<ObjHeader *> work{value};
    markMoved(memory, value);
    for (size_t i = 0; i < work.size(); ++i)
        forEachSlot(work[i], [&](ObjHeader **slot) {
            ObjHeader *child = *slot;
            if (isString(child)) {
                separate(slot);
            } else if (needsMark(child)) {
                markMoved(memory, child);
                work.push_back(child);
            }
        });
    return value;
}

void crossArguments(ObjHeader *box) {
    forEachSlot(box, [](ObjHeader **slot) { *slot = crossBoundary(*slot); });
    markMoved(*currentMemory(), box);
}

} // namespace saqut::rt

extern "C" {

using namespace saqut::rt;

void rt_handle_retain(void *handle) {
    __atomic_fetch_add(&static_cast<ObjHeader *>(handle)->rc, 1, __ATOMIC_RELAXED);
}

// Destroying a handle releases what it holds, which may be further handles: they wait in a list, so
// a long chain does not grow the stack.
void rt_handle_release(void *object) {
    stackHeadroom();
    auto *header = static_cast<ObjHeader *>(object);
    if (__atomic_sub_fetch(&header->rc, 1, __ATOMIC_ACQ_REL) == 0)
        rt_handle_destroy(object);
}

// The last reference is gone (the generated code counts on its own and calls only then).
void rt_handle_destroy(void *object) {
    stackHeadroom();
    Memory *memory = currentMemory();
    memory->deadHandles.push_back(object);
    if (memory->destroyingHandles)
        return;
    memory->destroyingHandles = true;
    while (!memory->deadHandles.empty()) {
        auto *handle = static_cast<Handle *>(memory->deadHandles.back());
        memory->deadHandles.pop_back();
        noteCollectedObject(handle);
        gLiveHandles.fetch_sub(1, std::memory_order_relaxed);
        {
            std::lock_guard<std::mutex> guard(gHandleLock);
            gHandles.erase(handle);
        }
        handle->destroy(handle);
    }
    memory->destroyingHandles = false;
}

} // extern "C"
