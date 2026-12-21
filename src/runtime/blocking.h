// The blocking call pool (NEXT-MISSION C5, DECISIONS.md K-107): a few OS threads that run calls which would block
// the isolate's thread. A green thread hands a job over and parks; the pool thread finishes the call and tells the
// isolate through its wake eventfd; the green thread continues on its own isolate's OS thread.
#pragma once

#include "runtime/isolate.h"

#include <functional>

namespace saqut::rt {

int blockingMakeWakeFd();
// `thread` parks after this; the job is a sleep of `milliseconds` (the only job kind this phase has).
void blockingSubmit(Isolate *isolate, int64_t thread, int64_t milliseconds);
// Calls `wake(threadId)` for every completed job and counts them out of isolate->pendingBlocking.
void blockingDrainCompletions(Isolate *isolate, const std::function<void(int64_t)> &wake);

} // namespace saqut::rt
