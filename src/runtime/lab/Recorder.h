// What one green thread records about itself. Only its own thread writes it.
#pragma once

#include "runtime/lab/Frequencies.h"
#include "runtime/lab/Tree.h"
#include "runtime/lab/Waits.h"

#include <string>
#include <vector>

namespace saqut::rt::lab {

inline uint64_t ticks() { return __builtin_ia32_rdtsc(); }

// What a recorder is doing, seen from outside: one consistent view of the entry it charges.
struct Moment {
    const Node *current;
    uint64_t calls, self, waited; // of `current`
    uint64_t pending;             // ticks since the last charge
    bool waiting;
};

struct Recorder {
    Recorder(size_t functions, size_t limit, std::string origin);

    // `site`: where a runtime operation was called from (null for a function).
    void enter(uint32_t number, Site site);
    void leave();
    void switchedOut();
    void switchedIn();
    // The root, "other" and runtime operations have numbers beyond the functions'.
    bool isFunction(uint32_t number) const { return number + size_t(1) < counts.size(); }
    // Charges the time and the counted calls since the last change to the current entry.
    void settle();
    // From any thread, while the recorder lives.
    Moment look() const;
    // Over the run since the last `newRun`: the function that had most of its time (none:
    // kRootNumber).
    uint32_t mostRun();
    void newRun();

    Tree tree;
    std::vector<uint64_t> counts; // one for each function, written by the generated code
    std::vector<Node *> callers;  // the entries to come back to
    // For each of them, where the program called the entry above it, when that was into the
    // library; null: not told.
    std::vector<Site> calledFrom;
    Site calling = nullptr; // told for the next function entered
    // The channel operation that is running receives.
    bool receiving = false;
    // `current`, `last` and `waiting` change under `version` (odd: being changed).
    std::atomic<uint64_t> version{0};
    std::atomic<Node *> current;
    std::atomic<uint64_t> last; // when the current entry was last charged
    uint64_t base = 0;          // the current function's count at that moment
    std::atomic<bool> waiting{false};
    // The runtime operation that is running, and what it has waited so far.
    uint32_t operation = kRootNumber;
    Site site = nullptr;
    Object *object = nullptr; // the channel or mutex it works on
    uint64_t operationWaited = 0, operationStart = 0, waitStart = 0, switchedAt = 0;
    struct Held {
        Object *mutex;
        uint64_t since;
        Site site;
    };
    std::vector<Held> held; // the mutexes this thread is inside
    std::string origin;     // "main thread", "thread spawned at ..."
    Frequencies often;

  private:
    void become(Node *node);
    // Around a change of what `look` reads.
    void changing() { bump(version, 1); }
    void changed() { bump(version, 1); }
    void leaveFunction();
    uint32_t inside = kRootNumber;  // the function the current entry belongs to
    uint64_t stayed = 0;            // ticks in it that are not in `runTicks` yet
    std::vector<uint64_t> runTicks; // of the current run, one for each function
    std::vector<uint32_t> ranIn;    // the functions with a tick in it
};

// A call into C that has returned, for the live pictures.
void showExtern(const ExternCall &call);

// The running channel operation parks its thread, and the thread goes on again.
void parked(Recorder &recorder);
void unparked(const Recorder &recorder);

// Where the running operation of `recorder` was called from.
Site placeHere(const Recorder &recorder);

// Adds one finished or unfinished wait of `recorder` to what the program knows.
void recordWait(Recorder &recorder, uint64_t start, uint64_t duration, bool preempted,
                bool unfinished);

} // namespace saqut::rt::lab
