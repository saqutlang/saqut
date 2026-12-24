// The threads of `onMessage` callbacks (DECISIONS.md K-120/2, 11, 17). A thread and the callback
// threads it registered form a group with one baton: only its holder may run. Parking, sleeping and
// finishing give the baton up, preemption and `yieldNow` keep it, so a callback runs only while the
// registering thread is idle and never in the middle of a computation. The baton itself lives in
// the scheduler (makeReady, releaseBaton).
#include "runtime/scheduler.h"
#include "support/CompilerMutation.h"

#include <algorithm>

namespace saqut::rt {

int64_t spawnCallbackThread(Isolate *isolate, void (*entry)(int64_t), int64_t argument) {
    Scheduler &scheduler = *isolate->scheduler;
    GreenThread *owner = currentThread();
    {
        std::lock_guard<std::mutex> lock(scheduler.lock);
        if (!owner->group) {
            owner->group = std::make_shared<CallbackGroup>();
            owner->grouped.store(true, std::memory_order_release);
            owner->group->holder = owner;
            owner->group->members.push_back(currentRef());
        }
    }
    return spawnThreadWithArgument(isolate, entry, argument, owner->memory, owner);
}

// A panic on a thread of a group: the other members never run again (their stacks are dropped).
// None of them runs now, the baton is the caller's.
void dropCallbackGroup(Isolate *isolate) {
    GreenThread *current = currentThread();
    if (!current->group || compilerMutation() == 210) // mutation 210: callbacks survive
        return;
    Scheduler &scheduler = *isolate->scheduler;
    std::vector<GreenThread *> dropped;
    {
        std::lock_guard<std::mutex> lock(scheduler.lock);
        current->group->waiting.clear();
        for (ThreadRef ref : current->group->members) {
            GreenThread *member = ref.thread;
            if (member == current || member->id.load() != ref.id)
                continue;
            auto drop = [&](auto &list) {
                list.erase(std::remove(list.begin(), list.end(), member), list.end());
            };
            drop(scheduler.ready);
            scheduler.readyCount.store(scheduler.ready.size());
            forgetSleeper(scheduler, member);
            retireThread(scheduler, member);
            dropped.push_back(member);
        }
    }
    for (GreenThread *member : dropped) {
        if (member->blockedOn)
            channelAbandon(*member->blockedOn, member->blockedPlace);
        dropSpawnArgument(member);
        releaseMemory(isolate, member->memory, false); // it did not run to its end
        threadDestroy(member);
    }
}

} // namespace saqut::rt
