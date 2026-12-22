// The blocking call pool (NEXT-MISSION C5, DECISIONS.md K-107): a few OS threads that run calls
// which would block a worker. A green thread hands a job over and parks; the pool thread finishes
// the call and unparks it.
#pragma once

#include "runtime/isolate.h"

namespace saqut::rt {

// `thread` parks after this; the job is a sleep of `milliseconds` (the only job kind this phase
// has). The caller has counted it in the scheduler's pendingBlocking.
void blockingSubmit(ThreadRef thread, int64_t milliseconds);

} // namespace saqut::rt
