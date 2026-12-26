// Joins the trees of the threads (runtime/lab/Program.h).
#include "runtime/lab/Program.h"

#include "support/CompilerMutation.h"

namespace saqut::rt::lab {

Program::Program(std::vector<Entry> entries, size_t functions, size_t limit)
    : entries(std::move(entries)), functions(functions), limit(limit), tree(limit),
      totals(functions) {}

uint32_t Program::originNumber(const std::string &origin) {
    for (size_t i = 0; i < origins.size(); ++i)
        if (origins[i] == origin)
            return kThreadNumbers + i;
    origins.push_back(origin);
    perOrigin.push_back(0);
    return kThreadNumbers + origins.size() - 1;
}

void Program::merge(Node *into, const Node &from, const Recorder &recorder, uint64_t pending,
                    uint64_t counted) {
    into->calls += from.calls;
    into->self += from.self;
    into->waited += from.waited;
    if (&from == recorder.current) { // still running: what has not been charged yet
        (recorder.waiting ? into->waited : into->self) += pending;
        into->calls += counted;
    }
    for (const Node *child = from.first.load(std::memory_order_acquire); child;
         child = child->next.load(std::memory_order_acquire))
        merge(tree.child(into, child->number), *child, recorder, pending, counted);
}

void Program::add(const Recorder &recorder, bool running) {
    ++threads;
    uint64_t pending = 0, counted = 0;
    if (running) {
        uint64_t now = ticks(), last = recorder.last;
        pending = now > last ? now - last : 0;
        if (recorder.current->number < functions)
            counted = recorder.counts[recorder.current->number] - recorder.base;
    }
    // mutation 1135: only the first thread's tree is kept
    if (threads > 1 && compilerMutation() == 1135)
        return;
    for (size_t i = 0; i < functions; ++i)
        totals[i] += recorder.counts[i];
    often.add(recorder.often);
    folded += const_cast<Tree &>(recorder.tree).folded();
    uint32_t origin = originNumber(recorder.origin);
    ++perOrigin[origin - kThreadNumbers];
    merge(tree.child(tree.root(), origin), *const_cast<Tree &>(recorder.tree).root(), recorder,
          pending, counted);
}

} // namespace saqut::rt::lab
