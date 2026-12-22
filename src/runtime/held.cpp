// The references a thread's running frames own that a panic cleanup could not find otherwise:
// locals and temporaries of handle and `shared` types, mirrored by the generated code
// (compiler/PanicRoots.h, docs/ADR.md ADR-9/10). One list per green thread; a frame's slots start
// where the list ended when it was entered.
#include "runtime/RuntimeFunctions.h"
#include "runtime/heap.h"
#include "runtime/isolate.h"

namespace saqut::rt {

void keepDeadHeld(GreenThread *thread) {
    for (void *reference : thread->held)
        if (reference != nullptr)
            thread->memory->deadHeld.push_back(reference);
    thread->held.clear();
}

extern "C" {

using namespace saqut::rt;

// The room check is here, before the frame takes its first reference: a stack overflow between a
// retain and the update that lists it would leak, and `rt_held_set` may call the allocator, which
// the thread must not die inside.
int64_t rt_held_enter() {
    stackHeadroom();
    return static_cast<int64_t>(currentThread()->held.size());
}

void rt_held_set(int64_t base, int64_t slot, int64_t reference) {
    GreenThread *thread = currentThread();
    size_t index = static_cast<size_t>(base + slot);
    if (index >= thread->held.size()) {
        thread->held.resize(index + 1);
    }
    thread->held[index] = reinterpret_cast<void *>(reference);
}

void rt_held_leave(int64_t base) {
    std::vector<void *> &held = currentThread()->held;
    if (static_cast<size_t>(base) < held.size())
        held.resize(static_cast<size_t>(base));
}

} // extern "C"
} // namespace saqut::rt
