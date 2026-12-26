// Where the runtime tells the lab about its threads (DECISIONS.md K-179). Only libsaqutrt-lab.a is
// compiled with SAQUT_LAB; in every other build these are empty.
#pragma once

#include <cstdint>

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
inline void channelCreated(Channel &) {}
inline void channelSending(Channel &) {}
inline void channelSent(Channel &) {}
inline void channelReceiving(Channel &) {}
inline void channelReceived(Channel &) {}
inline void mutexCreated(Mutex &) {}
inline void mutexLocking(Mutex &) {}
inline void mutexLocked(Mutex &) {}
inline void mutexUnlocking(Mutex &) {}
#endif

} // namespace lab
} // namespace saqut::rt

#ifdef SAQUT_LAB
// Called by the generated code around a function or a runtime operation.
extern "C" void saqut_lab_enter(int32_t number, const char *site);
extern "C" void saqut_lab_leave(int32_t number);
#endif
