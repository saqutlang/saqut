// C code of an `extern` library runs on the stack of the worker's OS thread, not on the green
// thread's (DECISIONS.md K-170): deep libraries fit, whatever the green stack is.
#pragma once

namespace saqut::rt {

// Runs `function(argument)` on the free part of the calling worker's OS stack and returns. The
// green thread stays on this OS thread meanwhile; `function` must not call into the runtime's
// scheduler or anything that finds the running thread from the stack pointer.
void runOnForeignStack(void (*function)(void *), void *argument);

} // namespace saqut::rt
