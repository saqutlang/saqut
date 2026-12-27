// `defer` at run time (DECISIONS.md K-191): the generated code lists a body when it reaches the
// `defer` and takes it off on every ordinary way out, so that only a panic ever finds one here. A
// panic runs them, latest first, on top of the dead stack, whose frames are still in place.
#pragma once

#include <cstdint>

namespace saqut::rt {

// After the panic message: runs what the running thread has listed. A stack overflow runs nothing:
// its handler has already written over the frames the bodies read.
void runPanicDeferred(int32_t code);

// A wait for another thread (channel, mutex, join). While a panic runs the `defer`s it is limited
// (config::kPanicDeferMillis); then the thread dies without the rest.
void parkForPeer();
// `sleep` until the monotonic time `wakeAtNanos`, under the same limit.
void sleepWithinPanic(int64_t wakeAtNanos);

} // namespace saqut::rt
