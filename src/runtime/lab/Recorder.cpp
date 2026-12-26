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
    calledFrom.reserve(64);
    ranIn.reserve(functions);
}

void Recorder::settle() {
    uint64_t now = ticks(), since = last.load(std::memory_order_relaxed);
    Node *node = current.load(std::memory_order_relaxed);
    bool waits = waiting.load(std::memory_order_relaxed);
    changing();
    // mutation 1133: time the thread was not running counts as running
    bump(waits && compilerMutation() != 1133 ? node->waited : node->self, now - since);
    // added up only when the thread gets to another function: most charges stay in one
    if (!waits)
        stayed += now - since;
    last.store(now, std::memory_order_release);
    if (isFunction(node->number)) {
        bump(node->calls, counts[node->number] - base);
        base = counts[node->number];
    }
    changed();
}

Moment Recorder::look() const {
    Moment seen;
    uint64_t before, after;
    // a signal may have stopped the owner in the middle of a change: do not hang at the end
    int attempts = 1000000;
    do {
        before = version.load(std::memory_order_acquire);
        seen.current = current.load(std::memory_order_acquire);
        seen.calls = seen.current->calls.load(std::memory_order_acquire);
        seen.self = seen.current->self.load(std::memory_order_acquire);
        seen.waited = seen.current->waited.load(std::memory_order_acquire);
        seen.waiting = waiting.load(std::memory_order_acquire);
        uint64_t since = last.load(std::memory_order_acquire), now = ticks();
        seen.pending = now > since ? now - since : 0;
        after = version.load(std::memory_order_relaxed);
    } while (((before & 1) || before != after) && --attempts);
    return seen;
}

void Recorder::leaveFunction() {
    // mutation 1168: a run is named after where it ended only
    if (inside < runTicks.size() && stayed && compilerMutation() != 1168) {
        if (!runTicks[inside])
            ranIn.push_back(inside);
        runTicks[inside] += stayed;
    }
    stayed = 0;
}

uint32_t Recorder::mostRun() {
    leaveFunction();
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
    stayed = 0;
}

void Recorder::become(Node *node) {
    // no version change: the old entry was charged just now, either is right for `look`
    current.store(node, std::memory_order_release);
    // a runtime operation belongs to the function that called it
    uint32_t to = inside;
    if (isFunction(node->number))
        to = node->number;
    else if (node->number == kRootNumber || node->number >= kThreadNumbers)
        to = kRootNumber;
    if (to != inside) {
        leaveFunction();
        inside = to;
    }
    // mutation 1139: calls counted while another entry was current stay pending
    if (compilerMutation() != 1139)
        base = isFunction(node->number) ? counts[node->number] : 0;
}

void Recorder::enter(uint32_t number, Site at) {
    settle();
    if (callers.size() == callers.capacity())
        stackHeadroom(); // a stack overflow must not come while the allocator is locked
    Node *from = current.load(std::memory_order_relaxed);
    callers.push_back(from);
    calledFrom.push_back(isFunction(number) ? calling : nullptr);
    if (isFunction(number))
        calling = nullptr;
    Node *node = tree.enter(from, number);
    // saQut functions are counted by their own counters, which also see the inlined calls
    if (!isFunction(number)) {
        bump(node->calls, 1);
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
    if (operation != kRootNumber && !isFunction(current.load()->number)) {
        // however often the operation was woken, it waited once
        if (operationWaited)
            recordWait(*this, waitStart, operationWaited, false, false);
        if (operation >= often.firstExtern) {
            ExternCall call{operationStart, last.load() - operationStart, operation,
                            placeHere(*this)};
            often.externCalled(call);
            showExtern(call);
        }
        operation = kRootNumber;
        site = nullptr;
        object = nullptr;
    }
    if (callers.empty())
        return;
    become(callers.back());
    callers.pop_back();
    calledFrom.pop_back();
}

void Recorder::switchedOut() {
    settle();
    changing();
    waiting.store(true, std::memory_order_release);
    changed();
    switchedAt = last;
    if (operation != kRootNumber && !operationWaited)
        waitStart = last;
    // (not when made to give up the processor: that runs in a signal handler)
    if (operation != kRootNumber && object && object->channel)
        parked(*this);
}

void Recorder::switchedIn() {
    settle();
    changing();
    waiting.store(false, std::memory_order_release);
    changed();
    newRun();
    if (operation != kRootNumber && object && object->channel)
        unparked(*this);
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

extern "C" void saqut_lab_called(const char *site) {
    using namespace saqut::rt;
    if (auto *recorder = lab::recorderOf(currentThread()))
        recorder->calling = site;
}

extern "C" void saqut_lab_leave(int32_t) {
    using namespace saqut::rt;
    if (auto *recorder = lab::recorderOf(currentThread()))
        recorder->leave();
}
