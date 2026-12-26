// The hooks of the generated code and the per-thread record (runtime/lab/Recorder.h).
#include "runtime/lab/Recorder.h"

#include "lab/Layout.h"
#include "runtime/isolate.h"
#include "runtime/lab/Hooks.h"
#include "support/CompilerMutation.h"

namespace saqut::rt::lab {

Recorder::Recorder(size_t functions, size_t limit, std::string origin)
    : tree(limit), counts(functions + 1), current(tree.root()), last(ticks()),
      origin(std::move(origin)) {
    callers.reserve(64);
}

void Recorder::settle() {
    uint64_t now = ticks();
    // mutation 1133: time the thread was not running counts as running
    (waiting && compilerMutation() != 1133 ? current->waited : current->self) += now - last;
    last = now;
    if (isFunction(current->number)) {
        current->calls += counts[current->number] - base;
        base = counts[current->number];
    }
}

void Recorder::become(Node *node) {
    current = node;
    // mutation 1139: calls counted while another entry was current stay pending
    if (compilerMutation() != 1139)
        base = isFunction(node->number) ? counts[node->number] : 0;
}

void Recorder::enter(uint32_t number) {
    settle();
    if (callers.size() == callers.capacity())
        stackHeadroom(); // a stack overflow must not come while the allocator is locked
    callers.push_back(current);
    Node *node = tree.enter(current, number);
    // saQut functions are counted by their own counters, which also see the inlined calls
    if (!isFunction(number))
        ++node->calls;
    become(node);
}

void Recorder::leave() {
    settle();
    if (callers.empty())
        return;
    become(callers.back());
    callers.pop_back();
}

void Recorder::switchedOut() {
    settle();
    waiting = true;
}

void Recorder::switchedIn() {
    settle();
    waiting = false;
}

namespace {

Recorder *recorderOf(GreenThread *thread) {
    return *reinterpret_cast<Recorder **>(reinterpret_cast<char *>(thread) +
                                          saqut::lab::kRecorderSlot);
}

} // namespace

void switchedOut(GreenThread *thread) {
    if (Recorder *recorder = recorderOf(thread))
        recorder->switchedOut();
}

void switchedIn(GreenThread *thread) {
    if (Recorder *recorder = recorderOf(thread))
        recorder->switchedIn();
}

} // namespace saqut::rt::lab

extern "C" void saqut_lab_enter(int32_t number) {
    using namespace saqut::rt;
    if (auto *recorder = lab::recorderOf(currentThread()))
        recorder->enter(static_cast<uint32_t>(number));
}

extern "C" void saqut_lab_leave(int32_t) {
    using namespace saqut::rt;
    if (auto *recorder = lab::recorderOf(currentThread()))
        recorder->leave();
}
