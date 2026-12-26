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

void Program::merge(Node *into, const Node &from, const Moment *seen, uint64_t counted) {
    bool charging = seen && &from == seen->current;
    uint64_t calls = charging ? seen->calls + counted : from.calls.load();
    uint64_t self = charging ? seen->self : from.self.load();
    uint64_t waited = charging ? seen->waited : from.waited.load();
    // mutation 1163: the time a running thread has not been charged yet is left out
    if (charging && compilerMutation() != 1163)
        (seen->waiting ? waited : self) += seen->pending;
    bump(into->calls, calls);
    bump(into->self, self);
    bump(into->waited, waited);
    for (const Node *child = from.first.load(std::memory_order_acquire); child;
         child = child->next.load(std::memory_order_acquire))
        merge(tree.child(into, child->number), *child, seen, counted);
}

void Program::addTree(const Node &root, const std::string &origin, const Moment *seen,
                      uint64_t counted) {
    uint32_t number = originNumber(origin);
    ++perOrigin[number - kThreadNumbers];
    merge(tree.child(tree.root(), number), root, seen, counted);
}

void Program::add(const Recorder &recorder, bool running) {
    ++threads;
    Moment seen{};
    uint64_t counted = 0;
    if (running) {
        seen = recorder.look();
        if (seen.current->number < functions)
            counted = recorder.counts[seen.current->number] - recorder.base;
    }
    // mutation 1135: only the first thread's tree is kept
    if (threads > 1 && compilerMutation() == 1135)
        return;
    for (size_t i = 0; i < functions; ++i)
        totals[i] += recorder.counts[i];
    often.add(recorder.often);
    Tree &theirs = const_cast<Tree &>(recorder.tree);
    folded += theirs.folded();
    addTree(*theirs.root(), recorder.origin, running ? &seen : nullptr, counted);
}

void Program::now(Program &copy, const std::unordered_set<Recorder *> &running) const {
    copy.threads = threads;
    copy.origins = origins;
    copy.perOrigin = perOrigin;
    Tree &ended = const_cast<Tree &>(tree);
    copy.merge(copy.tree.root(), *ended.root(), nullptr, 0);
    for (const Recorder *recorder : running) {
        // the counters of the generated code are the thread's own: they are not read
        Moment seen = recorder->look();
        ++copy.threads;
        copy.addTree(*const_cast<Recorder *>(recorder)->tree.root(), recorder->origin, &seen, 0);
    }
}

} // namespace saqut::rt::lab
