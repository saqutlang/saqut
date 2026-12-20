// Tunable runtime constants in one place (docs/ADR.md). Sizes are bytes unless the name says otherwise.
#pragma once

#include <cstddef>
#include <cstdint>

namespace saqut::rt::config {

// Cycle collector (ADR-1, ADR-5): a collection is requested when this many candidates are buffered;
// afterwards the threshold becomes max(this, 2 x the candidates that stayed alive).
inline constexpr size_t kCycleCandidateThreshold = 10000;
// ... and when the candidate buffer holds at least live-objects / kHeapShareDivisor entries, so the cost of
// walking live data stays proportional to the allocations that paid for it.
inline constexpr size_t kHeapShareDivisor = 2;
// A collection is "unproductive" when it freed less than 1 / kCycleProductivityDivisor of the nodes it walked;
// each unproductive one multiplies the wait for the next by 4, up to kCycleBackoffLimit candidates.
inline constexpr size_t kCycleProductivityDivisor = 16;
inline constexpr size_t kCycleBackoffLimit = size_t(1) << 40;

} // namespace saqut::rt::config
