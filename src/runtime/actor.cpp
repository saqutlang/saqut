// Actors of one isolate (DECISIONS.md K-116, K-118, K-119; NEXT-MISSION-ACTOR AK-1): a green thread with an
// unbounded mailbox. The runtime knows no classes: the frontend hands over four callbacks (start, dispatch by
// message type id, stop, drop of an undelivered message) and an opaque `self` value.
//  - `stop`: the message being handled (or `onStart`) finishes, the queue is dropped, the children are closed
//    (children first), then `onStop` runs. A closed or closing actor refuses messages (`send` returns 0).
//  - A panic in `onStart`/`onMessage` ends only that actor: its stack is abandoned and `onStop` runs on a new
//    green thread; a panic in `onStop` closes the actor silently.
//  - `main` returning stops every actor, the last created first (children before their parents).
#include "compiler/CompilerMutation.h"
#include "runtime/config.h"
#include "runtime/cycles.h"
#include "runtime/isolate.h"
#include "runtime/rt.h"

#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <deque>
#include <unistd.h>
#include <thread>
#include <utility>
#include <vector>

extern "C" {
void rt_park();
void rt_yield();
}

namespace saqut::rt {

struct ActorRecord {
    int64_t id = 0;
    Isolate *isolate = nullptr;
    void (*start)(int64_t) = nullptr;
    void (*dispatch)(int64_t, int64_t, int64_t) = nullptr;
    void (*stop)(int64_t) = nullptr;
    void (*drop)(int64_t, int64_t) = nullptr;
    int64_t self = 0;
    std::deque<std::pair<int64_t, int64_t>> mailbox;
    bool stopRequested = false; // `stop()` was called (or the actor is finishing): sends are refused
    bool waiting = false;       // parked, waiting for a message
    bool inStop = false;        // `onStop` is running (a panic then closes silently)
    ActorRecord *parent = nullptr;
    std::vector<int64_t> children;     // ids of live children, in creation order
    std::vector<int64_t> closeWaiters; // green threads parked until this actor is closed
    int64_t threadId = 0;
};

struct ActorTable {
    std::vector<ActorRecord *> byId{nullptr}; // index = handle; closed actors leave a null
    int64_t alive = 0;
};

namespace {

std::atomic<bool> gAnyActor{false};
std::atomic<int> gInterrupts{0};
std::atomic<int64_t> gMaxRunning{1};

ActorTable &tableOf(Isolate *isolate) {
    if (!isolate->actors) isolate->actors = new ActorTable();
    return *isolate->actors;
}

ActorRecord *find(Isolate *isolate, int64_t id) {
    ActorTable &table = tableOf(isolate);
    if (id <= 0 || (size_t)id >= table.byId.size()) return nullptr;
    return table.byId[(size_t)id];
}

void requestStop(Isolate *isolate, ActorRecord *actor) {
    if (compiler::compilerMutation() == 190) return; // mutation 190: stop does nothing
    actor->stopRequested = true;
    if (actor->waiting) unparkThread(isolate, actor->threadId);
}

// Parks the calling thread until `actor` (a live record) is closed.
void waitClosed(Isolate *isolate, int64_t id) {
    while (ActorRecord *actor = find(isolate, id)) {
        actor->closeWaiters.push_back(isolate->current->id);
        rt_park();
    }
}

void closeRecord(ActorRecord *actor) {
    Isolate *isolate = actor->isolate;
    ActorTable &table = tableOf(isolate);
    table.byId[(size_t)actor->id] = nullptr;
    --table.alive;
    if (actor->parent) {
        auto &siblings = actor->parent->children;
        siblings.erase(std::remove(siblings.begin(), siblings.end(), actor->id), siblings.end());
    }
    for (int64_t waiter : actor->closeWaiters) unparkThread(isolate, waiter);
    delete actor;
}

// The end of an actor's life: drop the queue, close the children (the last created first), run `onStop`.
void finish(ActorRecord *actor) {
    Isolate *isolate = actor->isolate;
    actor->stopRequested = true; // from here on `send` returns 0
    actor->inStop = true;        // a panic anywhere in the ending closes the actor silently
    if (compiler::compilerMutation() != 191) { // mutation 191: the queue is not dropped, its messages leak
        while (!actor->mailbox.empty()) {
            auto message = actor->mailbox.front();
            actor->mailbox.pop_front();
            actor->drop(message.first, message.second);
        }
    }
    if (compiler::compilerMutation() != 192) { // mutation 192: the children stay alive
        std::vector<int64_t> children = actor->children;
        for (size_t i = children.size(); i-- > 0;) {
            if (ActorRecord *child = find(isolate, children[i])) {
                requestStop(isolate, child);
                waitClosed(isolate, children[i]);
            }
        }
    }
    actor->stop(actor->self);
    closeRecord(actor);
}

void actorMain() {
    ActorRecord *actor = currentThread()->actor;
    actor->start(actor->self); // `onStart` always runs, so `onStop` always follows an `onStart`
    while (!actor->stopRequested) {
        if (actor->mailbox.empty()) {
            actor->waiting = true;
            rt_park();
            actor->waiting = false;
            continue;
        }
        auto message = actor->mailbox.front();
        actor->mailbox.pop_front();
        actor->dispatch(actor->self, message.first, message.second);
        rt_yield(); // fairness: the other actors get a turn between two messages
    }
    finish(actor);
}

// `onStop` of an actor whose thread panicked: a thread of its own (the old stack is abandoned).
void cleanupMain() { finish(currentThread()->actor); }

void interrupted(int) {
    if (gInterrupts.fetch_add(1) >= 1) _exit(130); // the second Ctrl-C forces the exit (K-119 (1))
}

} // namespace

bool actorHandlePanic(int32_t code, const char *file, int32_t line, int32_t col) {
    if (!gAnyActor.load(std::memory_order_relaxed)) return false;
    GreenThread *thread = currentThread();
    ActorRecord *actor = thread->actor;
    if (!actor) return false;
    if (debugChecksEnabled()) { // release prints nothing (K-119 (8))
        std::fflush(stdout);
        std::fprintf(stderr, "panic: %s at %s:%d:%d\n", panicMessage(code), file ? file : "<unknown>", line, col);
        std::fflush(stderr);
    }
    if (compiler::compilerMutation() == 193) return false; // mutation 193: a panic in an actor ends the program
    Isolate *isolate = actor->isolate;
    if (actor->inStop) {
        closeRecord(actor);
        abandonCurrentThread(isolate);
    }
    // a panic in onStart / onMessage: `onStop` (after the queue and the children) runs on a new thread
    actor->threadId = spawnThread(isolate, cleanupMain, actor);
    if (compiler::compilerMutation() == 194) { // mutation 194: onStop is never called after a panic
        actor->stop = [](int64_t) {};
    }
    abandonCurrentThread(isolate);
}

void actorsShutdown() {
    Isolate *isolate = currentIsolate();
    if (!isolate->actors) return;
    std::signal(SIGINT, interrupted);
    ActorTable &table = tableOf(isolate);
    for (size_t id = table.byId.size(); id-- > 1;) {
        if (ActorRecord *actor = find(isolate, (int64_t)id)) {
            requestStop(isolate, actor);
            waitClosed(isolate, (int64_t)id);
        }
    }
}

void actorsDestroy(Isolate *isolate) {
    if (!isolate->actors) return;
    for (ActorRecord *actor : isolate->actors->byId) delete actor;
    delete isolate->actors;
    isolate->actors = nullptr;
}

} // namespace saqut::rt

extern "C" {

using namespace saqut::rt;

int64_t rt_actor_new(void (*start)(int64_t), void (*dispatch)(int64_t, int64_t, int64_t), void (*stop)(int64_t),
                     void (*drop)(int64_t, int64_t), int64_t self) {
    Isolate *isolate = currentIsolate();
    gAnyActor.store(true, std::memory_order_relaxed);
    ActorTable &table = tableOf(isolate);
    auto *actor = new ActorRecord();
    actor->id = (int64_t)table.byId.size();
    actor->isolate = isolate;
    actor->start = start;
    actor->dispatch = dispatch;
    actor->stop = stop;
    actor->drop = drop;
    actor->self = self;
    actor->parent = currentThread()->actor; // the actor that runs this `new`, null for main
    if (actor->parent) actor->parent->children.push_back(actor->id);
    table.byId.push_back(actor);
    ++table.alive;
    actor->threadId = spawnThread(isolate, actorMain, actor);
    return actor->id;
}

// 1: queued; 0: the actor is closed or closing (the message is not taken: the caller keeps ownership).
int64_t rt_actor_send(int64_t id, int64_t type, int64_t payload) {
    Isolate *isolate = currentIsolate();
    ActorRecord *actor = find(isolate, id);
    if (!actor || actor->stopRequested) return 0;
    actor->mailbox.emplace_back(type, payload);
    if (actor->waiting) unparkThread(isolate, actor->threadId);
    return 1;
}

void rt_actor_stop(int64_t id) {
    Isolate *isolate = currentIsolate();
    if (ActorRecord *actor = find(isolate, id)) requestStop(isolate, actor);
}

int64_t rt_actor_count() {
    Isolate *isolate = currentIsolate();
    return isolate->actors ? isolate->actors->alive : 0;
}

// The handle of the actor whose thread is running (0 for main and for plain threads).
int64_t rt_actor_self() {
    ActorRecord *actor = currentThread()->actor;
    return actor ? actor->id : 0;
}

// Scheduler settings (std/thread.sqt). One OS thread runs all actors until `isolated` actors exist (AK-2), so the
// limit is stored and read back; preemption can be switched off at run time (the sysmon thread then sets no flag).
int64_t rt_cpu_count() { return (int64_t)std::max(1u, std::thread::hardware_concurrency()); }
void rt_set_max_running(int64_t n) { gMaxRunning.store(n < 1 ? 1 : n); }
int64_t rt_max_running() { return gMaxRunning.load(); }
void rt_set_preemption(int64_t on) { saqut::rt::setRuntimePreemption(on != 0); }

} // extern "C"
