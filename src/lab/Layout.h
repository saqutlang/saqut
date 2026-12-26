// Where the generated code of a `saqut lab` program finds its counters (DECISIONS.md K-179): two
// slots at the end of the green thread's record, filled by the lab runtime (runtime/lab/). The
// normal runtime does not know them.
#pragma once

#include "runtime/config.h"

#include <cstddef>

namespace saqut::lab {

// uint64_t[]: how often each saQut function of the program was entered on this thread.
inline constexpr size_t kCountsSlot = rt::config::kStackRecordBytes - 16;
// The thread's recorder (runtime/lab/Recorder.h).
inline constexpr size_t kRecorderSlot = rt::config::kStackRecordBytes - 8;

} // namespace saqut::lab
