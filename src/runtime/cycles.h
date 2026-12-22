// Cycle collector and weak references of the runtime (docs/ADR.md ADR-1, ADR-5).
// Bacon-Rajan synchronous trial deletion over the TypeDesc field tables. Candidates are objects of
// types that may cycle whose count dropped to a non-zero value (the release in generated code calls
// rt_cc_candidate, which sets the object's candidate bit; K-113). A collection only runs at an
// allocation point (rt_new) or on request, never inside a release, so no half-updated object is
// ever walked.
#pragma once

#include "runtime/rt.h"

namespace saqut::rt {

enum class CycleMode : int { Auto = 0, Manual = 1, Off = 2 };

struct CycleStats {
    int64_t candidates; // objects ever registered as candidates
    int64_t collected;  // objects freed by the collector
    int64_t runs;       // collections that ran
};

void setCycleMode(CycleMode mode);
CycleMode cycleMode();
CycleStats cycleStats();
// Frees every unreachable cycle among the candidates; returns the number of objects freed.
int64_t collectCycles();
// Called when the program ends: Auto mode collects one last time; Off + debug reports what stays
// behind.
void finishCycles(bool debugReport);

// --preempt=off: the HIR safepoint instruction lowers to nothing (K-103).
void setPreemptDisabled(bool disabled);
bool preemptDisabled();
// Test mode (`// POLLS: n` in .sqt): every safepoint takes the slow path, which only counts and
// does not yield.
void setPreemptPollCounting(bool counting);
bool preemptPollCounting();
int64_t preemptPollCount();
void countPreemptPoll();
// `setPreemption(on)` of std/thread.sqt: switches the sysmon thread's flag setting on and off at
// run time.
void setRuntimePreemption(bool on);
bool runtimePreemptionOn();

// Experiment (--cycles=none-exp, K-113 measurement): generated code registers no candidates at all
// and no collection ever runs; the difference to the normal mode is what the cycle machinery costs.
void setCyclesDisabled(bool disabled);
bool cyclesDisabled();

// Called by rt_new before it allocates; a no-op unless a collection was requested.
extern bool gCycleCollectionPending;
void setCollectionPending(bool pending); // keeps rt_new's single slow-path flag in step (rt.cpp)
void runPendingCollection();

// An object that dies while it is a candidate only has to be counted out (K-113: no buffer to
// leave).
void candidateDied();

// The heap the collector walks to find the candidates (rt.cpp).
struct Heap;
Heap *collectorHeap();

// Weak reference bookkeeping used by rt_release_dead and the collector.
void weakTargetDied(void *target);

} // namespace saqut::rt
