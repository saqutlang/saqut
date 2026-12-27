// Tunable runtime constants in one place (docs/ADR.md). Sizes are bytes unless the name says
// otherwise.
#pragma once

#include <cstddef>
#include <cstdint>

namespace saqut::rt::config {

// Cycle collector (ADR-1, ADR-5): a collection is requested when this many candidates are buffered;
// afterwards the threshold becomes max(this, 2 x the candidates that stayed alive).
inline constexpr size_t kCycleCandidateThreshold = 10000;
// ... and when the candidate buffer holds at least live-objects / kHeapShareDivisor entries, so the
// cost of walking live data stays proportional to the allocations that paid for it.
inline constexpr size_t kHeapShareDivisor = 2;
// A collection is "unproductive" when it freed less than 1 / kCycleProductivityDivisor of the nodes
// it walked; each unproductive one multiplies the wait for the next by 4, up to kCycleBackoffLimit
// candidates.
inline constexpr size_t kCycleProductivityDivisor = 16;
inline constexpr size_t kCycleBackoffLimit = size_t(1) << 40;

// Heap (docs/ADR.md ADR-6, NEXT-MISSION B2): pages are kHeapPageBytes, aligned to that size; an
// object bigger than kLargeObjectBytes gets a mapping of its own (K-117): an isolate keeps at most
// kLocalIdlePages empty pages for reuse; the next ones go to a process-wide pool of at most
// kSharedIdlePages, the rest to the system.
inline constexpr size_t kHeapPageBytes = size_t(64) << 10;
inline constexpr size_t kLargeObjectBytes = size_t(32) << 10;
inline constexpr size_t kLocalIdlePages = 16;
inline constexpr size_t kSharedIdlePages = 1024;
// Freed large objects stay mapped for reuse (the page faults of a fresh mapping cost more than the
// allocation): at most this many bytes per isolate. A cached mapping is reused for a request it
// fits, if it is at most kLargeReuseSlack times as large.
inline constexpr size_t kLargeCacheBytes = size_t(128) << 20;
inline constexpr size_t kLargeReuseSlack = 2;

// Stacks (NEXT-MISSION B1): every stack is a reservation of kStackAlignBytes, aligned to its own
// size, so the green thread record is found by masking the stack pointer. The usable part (below
// the top) defaults to kDefaultStackBytes; the rest of the reservation, down to the record, is a
// guard region (PROT_NONE).
inline constexpr size_t kStackAlignBytes = size_t(16) << 20;
inline constexpr size_t kDefaultStackBytes = size_t(8) << 20;
inline constexpr size_t kStackRecordBytes = 4096;
inline constexpr size_t kMaxIdleStacks = 16;
inline constexpr size_t kThreadStackBytes = size_t(256)
                                            << 10; // usable stack of a spawned green thread
// How long the `defer`s of a panic may wait for another thread (runtime/defer.cpp): what they wait
// for may never come, the panic having stopped the thread that would send it.
inline constexpr int64_t kPanicDeferMillis = 2000;
// Safepoint loop splitting (K-115): a loop whose trip count is known at entry runs at most this
// many iterations between two polls; the poll sits in the outer loop, the inner loop has none.
inline constexpr int64_t kPreemptChunkIterations = 4096;
// Green thread preemption (K-103): the sysmon thread looks every kSysmonIntervalMillis and flags a
// thread that has run longer than that while another one waits.
inline constexpr int kSysmonIntervalMillis = 10;
// Blocking calls (K-107): OS threads of the process-wide pool.
inline constexpr size_t kBlockingPoolThreads = 2;

// Name resolution for `tcpConnect` (`getaddrinfo` blocks and cannot be cancelled): threads of its
// own, so that a slow name server does not stop the file operations of the blocking pool.
inline constexpr size_t kResolverThreads = 4;
// `net`: the most bytes one `read` takes from the socket, and the longest pause between two tries
// of `accept` while the process has no free descriptor.
inline constexpr size_t kNetReadChunkBytes = size_t(256) << 10;
inline constexpr int kAcceptBackoffLimitMillis = 1000;
// `http` (docs/research/native-libraries.md §5): a whole request, an idle kept connection, the
// time a handler has to reply (and each step of writing the reply), the drain of the two-step
// close, open connections per server, and the bytes asked for at once.
inline constexpr int kHttpRequestMillis = 30000;
inline constexpr int kHttpIdleMillis = 60000;
inline constexpr int kHttpReplyMillis = 60000;
inline constexpr int kHttpLingerMillis = 1000;
inline constexpr int kHttpConnectionLimit = 1024;
inline constexpr size_t kHttpReadBytes = size_t(16) << 10;
inline constexpr int kHttpIdlePerHost = 8; // kept client connections of one host and port

// `send` / `spawn` move a struct or array only when nothing outside it refers to it (K-120/24c).
// false only to measure what the check costs (bench/send_*.sqt): without it an alias can reach
// another thread's data.
inline constexpr bool kTransferUniquenessCheck = true;

} // namespace saqut::rt::config
