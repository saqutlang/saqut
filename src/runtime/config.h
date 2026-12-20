// Tunable runtime constants in one place (docs/ADR.md). Sizes are bytes unless the name says otherwise.
#pragma once

#include <cstddef>
#include <cstdint>

namespace saqut::rt::config {

// Cycle collector (ADR-1, ADR-5): a collection is requested when this many candidates are buffered;
// afterwards the threshold becomes max(this, 2 x the candidates that stayed alive).
inline constexpr size_t kCycleCandidateThreshold = 10000;

} // namespace saqut::rt::config
