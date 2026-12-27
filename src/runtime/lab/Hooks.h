// Where the runtime tells the lab about its threads (DECISIONS.md K-179). Only libsaqutrt-lab.a is
// compiled with SAQUT_LAB; in every other build these are empty.
#pragma once

#include <cstddef>
#include <cstdint>

// A hook among the steps of a runtime function: not even an empty call is left of it without the
// lab, so that the normal runtime is compiled from the same code as before.
#ifdef SAQUT_LAB
#define SAQUT_LAB_HOOK(call) ::saqut::rt::lab::call
#else
#define SAQUT_LAB_HOOK(call) ((void)0)
#endif

namespace saqut::rt {

struct GreenThread;
struct Channel;
struct Mutex;

namespace lab {

#ifdef SAQUT_LAB
// On the new thread, before any code of the program.
void threadStarted(GreenThread *thread);
// The thread runs no more code of the program: its tree joins the program's.
void threadEnded(GreenThread *thread);
// Around every switch to the scheduler: the time between is time the thread waited.
void switchedOut(GreenThread *thread);
void switchedIn(GreenThread *thread);
// The process is about to end: the report is written, once.
void programEnding();
// SIGTERM, SIGINT, SIGHUP and SIGQUIT that nothing else handles: a thread of the lab writes the
// report and the last picture, then the process ends as it would have (runtime/lab/Signals.cpp).
void guardEndingSignals();
void endingSignal(int number);
// From a signal handler of the runtime that ends the process: true when the lab's thread does.
bool endFromThread(int code);
// The scheduler (runtime/lab/Scheduling.cpp). A thread is queued; a worker's loop starts; the
// worker runs a thread and gets it back; it takes one from another; it sleeps as one too many.
void threadReadied(GreenThread *thread);
void workerStarted(int index);
void threadRunning(GreenThread *thread, int worker, bool reserved);
void threadStopped(GreenThread *thread);
void threadStolen();
void preempting(GreenThread *thread, bool now);
void workerSurplus(bool begins);
void standInStarted(int atOnce);
// A block of the heap of the running thread.
void allocated(size_t bytes);
// Between the hooks of the lab: a thread is switched out.
void keepPlace(GreenThread *thread, struct Recorder &recorder);
void countPreemption(GreenThread *thread);
// The life of channels and mutexes.
void channelCreated(Channel &channel);
void channelSending(Channel &channel);
void channelSent(Channel &channel); // under the channel's lock, after the value is in
void channelReceiving(Channel &channel);
void channelReceived(Channel &channel);
void mutexCreated(Mutex &mutex);
void mutexLocking(Mutex &mutex);
void mutexLocked(Mutex &mutex);
void mutexUnlocking(Mutex &mutex);
#else
inline void threadStarted(GreenThread *) {}
inline void threadEnded(GreenThread *) {}
inline void switchedOut(GreenThread *) {}
inline void switchedIn(GreenThread *) {}
inline void programEnding() {}
#endif

} // namespace lab
} // namespace saqut::rt

#ifdef SAQUT_LAB
// Called by the generated code around a function or a runtime operation.
extern "C" void saqut_lab_enter(int32_t number, const char *site);
extern "C" void saqut_lab_leave(int32_t number);
// The program is about to call into the library from `site`.
extern "C" void saqut_lab_called(const char *site);
#endif
