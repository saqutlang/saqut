// The child of an `exec` whose thread died: nobody waits for it any more, yet it has to be reaped,
// and the time limit it was started with still holds (DECISIONS.md K-139, K-162).
#pragma once

#include <cstdint>
#include <sys/types.h>

namespace saqut::rt {

// Takes over `pidfd` of the child `pid`, which is not reaped yet. `deadline` is the `nowNanos()`
// time it is killed at (with its group if `ownGroup`), or `kNoDeadline`: it runs as long as it
// likes.
void orphanChild(pid_t pid, int pidfd, bool ownGroup, int64_t deadline);

} // namespace saqut::rt
