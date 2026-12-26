// Where the generated code of a `saqut lab` program finds its counters (DECISIONS.md K-179): some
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
// Of the scheduling measures (runtime/lab/Scheduling.h): when the thread was queued (0: it was
// not), the worker it ran on last (its number + 1), whether its preemption was asked for, and the
// function it gave the processor up in.
inline constexpr size_t kReadySlot = rt::config::kStackRecordBytes - 24;
inline constexpr size_t kLastWorkerSlot = rt::config::kStackRecordBytes - 32;
inline constexpr size_t kPreemptSlot = rt::config::kStackRecordBytes - 40;
inline constexpr size_t kPlaceSlot = rt::config::kStackRecordBytes - 48;
// uint64_t[]: how often each counting of a reference ran (the keys: saqut_lab_rc_keys).
inline constexpr size_t kEventsSlot = rt::config::kStackRecordBytes - 56;
inline constexpr size_t kLowestSlot = kEventsSlot;

} // namespace saqut::lab
