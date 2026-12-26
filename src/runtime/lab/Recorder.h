// What one green thread records about itself. Only its own thread writes it.
#pragma once

#include "runtime/lab/Tree.h"

#include <string>
#include <vector>

namespace saqut::rt::lab {

inline uint64_t ticks() { return __builtin_ia32_rdtsc(); }

struct Recorder {
    Recorder(size_t functions, size_t limit, std::string origin);

    void enter(uint32_t number);
    void leave();
    void switchedOut();
    void switchedIn();
    // The root, "other" and runtime operations have numbers beyond the functions'.
    bool isFunction(uint32_t number) const { return number + size_t(1) < counts.size(); }
    // Charges the time and the counted calls since the last change to the current entry.
    void settle();

    Tree tree;
    std::vector<uint64_t> counts; // one for each function, written by the generated code
    std::vector<Node *> callers;  // the entries to come back to
    Node *current;
    uint64_t last;     // when the current entry was last charged
    uint64_t base = 0; // the current function's count at that moment
    bool waiting = false;
    std::string origin; // "main thread", "thread spawned at ..."

  private:
    void become(Node *node);
};

} // namespace saqut::rt::lab
