// The threads of `onMessage` callbacks (DECISIONS.md K-120/2, 11, 17). A thread and the callback
// threads it registered form a group with one baton: only its holder may run. Parking, sleeping and
// finishing give the baton up, preemption and `yieldNow` keep it, so a callback runs only while the
// registering thread is idle and never in the middle of a computation.
#include "compiler/CompilerMutation.h"
#include "runtime/isolate.h"

namespace saqut::rt {

bool mayRun(const GreenThread *thread) {
    return !thread->group || thread->group->holder == nullptr || thread->group->holder == thread ||
           compiler::compilerMutation() == 209; // mutation 209: callbacks interrupt their thread
}

void releaseBaton(GreenThread *thread) {
    if (thread->group && thread->group->holder == thread)
        thread->group->holder = nullptr;
}

int64_t spawnCallbackThread(Isolate *isolate, void (*entry)(int64_t), int64_t argument) {
    GreenThread *owner = isolate->current;
    if (!owner->group) {
        owner->group = std::make_shared<CallbackGroup>();
        owner->group->holder = owner;
        owner->group->members.push_back(owner->id);
    }
    int64_t id = spawnThreadWithArgument(isolate, entry, argument, owner->memory);
    GreenThread *callback = isolate->threads[(size_t)id];
    callback->group = owner->group;
    callback->isCallback = true;
    callback->panicEndsThread = owner->panicEndsThread; // `main`'s callbacks end the program
    callback->group->members.push_back(id);
    return id;
}

// A panic on a thread of a group: the other members never run again (their stacks are dropped).
void dropCallbackGroup(Isolate *isolate) {
    GreenThread *current = isolate->current;
    if (!current->group || compiler::compilerMutation() == 210) // mutation 210: callbacks survive
        return;
    for (int64_t id : current->group->members) {
        GreenThread *member = isolate->threads[(size_t)id];
        if (member && member != current)
            discardThread(isolate, member);
    }
}

// A callback waiting for its channel keeps the program waiting (K-121/8): no deadlock report.
bool anyCallbackThread(const Isolate *isolate) {
    for (const GreenThread *thread : isolate->threads)
        if (thread && thread->isCallback && thread->state != ThreadState::Done)
            return true;
    return false;
}

} // namespace saqut::rt
