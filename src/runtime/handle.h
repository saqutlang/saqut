// The handles behind `channel<T>`, `mutex<T>` and `atomic<T>` (docs/ADR.md ADR-9/6) and what
// crosses a thread boundary with them. A handle lives in the process heap, not in a thread's heap,
// starts with the ordinary {rc, desc} header and is counted atomically; whoever drops the last
// reference destroys it.
#pragma once

#include "runtime/rt.h"

namespace saqut::rt {

struct Handle {
    ObjHeader header;                // rc = 1 at birth, desc carries TYPEDESC_HANDLE
    void (*destroy)(Handle *handle); // releases what the handle holds, then deletes it
};

extern const TypeDesc rt_desc_channel, rt_desc_mutex, rt_desc_atomic;

// Fills the header of a new handle and counts it.
void handleBorn(Handle &handle, const TypeDesc &desc, void (*destroy)(Handle *));
int64_t liveHandles(); // of the whole process: part of the leak counter

// At the end of the program (globals released, threads done): every channel and mutex that is still
// alive lets go of what it holds. A channel that carries itself has no other way out; the handles
// that are alive only through such a ring die here, any other one stays and counts as leaked.
void drainHandles();
void drainChannel(Handle &handle); // channel.cpp: the messages nobody received
void drainMutex(Handle &handle);   // mutex.cpp: the value

// Gives up one reference of any heap value: a handle, a string, or an object.
void releaseReference(ObjHeader *object);

// `value` leaves this thread and the caller gives its one reference away: a string somebody else
// also holds is replaced by a private copy (K-126/2), and every object of the graph is marked moved
// so that no walk of this thread's heap takes it. Returns what to hand over.
ObjHeader *crossBoundary(ObjHeader *value);
// The same for everything `box` holds (the arguments of `spawn`), and the box itself.
void crossArguments(ObjHeader *box);
// A copy of a string with a count of 1.
ObjHeader *copyString(const ObjHeader *string);
// The letter count of a string that several threads will read, so that none of them writes it.
void countLetters(ObjHeader *string);

} // namespace saqut::rt

extern "C" {
void rt_handle_retain(void *handle);
void rt_handle_release(void *handle);
void rt_handle_destroy(void *handle);
// A reference to an object or string of a frozen graph (frozen.cpp); nothing for an immortal one.
void rt_frozen_retain(void *object);
void rt_frozen_release(void *object);
}
