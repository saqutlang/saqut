// The hooks of the generated code and the per-thread record (runtime/lab/Recorder.h).
#include "runtime/lab/Recorder.h"

#include "lab/Layout.h"
#include "runtime/isolate.h"
#include "runtime/lab/Hooks.h"
#include "support/CompilerMutation.h"

namespace saqut::rt::lab {

Recorder::Recorder(size_t functions, size_t limit, std::string origin)
    : tree(limit), counts(functions + 1), current(tree.root()), last(ticks()),
      origin(std::move(origin)), runTicks(functions) {
    callers.reserve(64);
    ranIn.reserve(functions);
}

void Recorder::settle() {
    uint64_t now = ticks();
    // mutation 1133: time the thread was not running counts as running
    (waiting && compilerMutation() != 1133 ? current->waited : current->self) += now - last;
    // mutation 1168: a run is named after where it ended only
    if (!waiting && inside < runTicks.size() && now > last && compilerMutation() != 1168) {
        if (!runTicks[inside])
            ranIn.push_back(inside);
        runTicks[inside] += now - last;
    }
    last = now;
    if (isFunction(current->number)) {
        current->calls += counts[current->number] - base;
        base = counts[current->number];
    }
}

uint32_t Recorder::mostRun() {
    uint32_t most = kRootNumber;
    for (uint32_t number : ranIn)
        if (most == kRootNumber || runTicks[number] > runTicks[most])
            most = number;
    return most;
}

void Recorder::newRun() {
    for (uint32_t number : ranIn)
        runTicks[number] = 0;
    ranIn.clear();
}

void Recorder::become(Node *node) {
    current = node;
    // a runtime operation belongs to the function that called it
    if (isFunction(node->number))
        inside = node->number;
    else if (node->number == kRootNumber || node->number >= kThreadNumbers)
        inside = kRootNumber;
    // mutation 1139: calls counted while another entry was current stay pending
    if (compilerMutation() != 1139)
        base = isFunction(node->number) ? counts[node->number] : 0;
}

void Recorder::enter(uint32_t number, Site at) {
    settle();
    if (callers.size() == callers.capacity())
        stackHeadroom(); // a stack overflow must not come while the allocator is locked
    callers.push_back(current);
    Node *node = tree.enter(current, number);
    // saQut functions are counted by their own counters, which also see the inlined calls
    if (!isFunction(number)) {
        ++node->calls;
        operation = number;
        site = at;
        object = nullptr;
        operationWaited = 0;
        operationStart = last;
    }
    become(node);
}

void Recorder::leave() {
    settle();
    if (operation != kRootNumber && !isFunction(current->number)) {
        // however often the operation was woken, it waited once
        if (operationWaited)
            recordWait(*this, waitStart, operationWaited, false, false);
        if (operation >= often.firstExtern)
            often.externCalled(
                {operationStart, last - operationStart, operation, placeHere(*this)});
        operation = kRootNumber;
        site = nullptr;
        object = nullptr;
    }
    if (callers.empty())
        return;
    become(callers.back());
    callers.pop_back();
}

void Recorder::switchedOut() {
    settle();
    waiting = true;
    switchedAt = last;
    if (operation != kRootNumber && !operationWaited)
        waitStart = last;
}

void Recorder::switchedIn() {
    settle();
    waiting = false;
    newRun();
    uint64_t duration = last - switchedAt;
    // mutation 1147: every wake-up of one operation is a wait of its own
    if (operation != kRootNumber && compilerMutation() != 1147)
        operationWaited += duration;
    else // outside any operation: the thread was made to give up the processor
        recordWait(*this, switchedAt, duration, operation == kRootNumber, false);
}

namespace {

Recorder *recorderOf(GreenThread *thread) {
    return *reinterpret_cast<Recorder **>(reinterpret_cast<char *>(thread) +
                                          saqut::lab::kRecorderSlot);
}

} // namespace

void switchedOut(GreenThread *thread) {
    Recorder *recorder = recorderOf(thread);
    if (!recorder)
        return;
    keepPlace(thread, *recorder);
    countPreemption(thread);
    recorder->switchedOut();
}

void switchedIn(GreenThread *thread) {
    if (Recorder *recorder = recorderOf(thread))
        recorder->switchedIn();
}

} // namespace saqut::rt::lab

extern "C" void saqut_lab_enter(int32_t number, const char *site) {
    using namespace saqut::rt;
    if (auto *recorder = lab::recorderOf(currentThread()))
        recorder->enter(static_cast<uint32_t>(number), site);
}

extern "C" void saqut_lab_leave(int32_t) {
    using namespace saqut::rt;
    if (auto *recorder = lab::recorderOf(currentThread()))
        recorder->leave();
}
