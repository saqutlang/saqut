// Who owns what is open (DECISIONS.md K-162): every file, socket or other handle is listed under
// the green threads that may close it, a `Memory` (a thread and its callbacks share one). A panic
// closes what the dead threads own, newest first; a normal end closes nothing.
//
// The list knows no std type: an entry is a number and the function that closes it, so a handle of
// the user's own FFI can be listed the same way. A struct value that "carries" the entry (the one
// the open call returned, not a copy) takes it along when it is moved: at the send the entry is
// nobody's, the receiving thread claims it.
//
// One lock guards the list. It is a leaf: nothing is called while it is held, in particular no
// closer (which may park). Programs that open nothing pay one atomic load where they look.
#pragma once

#include "runtime/memory.h"
#include "runtime/rt.h"

#include <cstdint>
#include <vector>

namespace saqut::rt {

using ResourceCloser = void (*)(int64_t handle);

// Lists `handle` under the running thread. `carrier`: the struct whose first field is the handle,
// or null for a handle that no value takes along (a watched channel).
void resourceOwn(ResourceCloser close, int64_t handle, const ObjHeader *carrier);
// The handle has been closed, by whoever: it leaves the list. Nothing when it is not listed.
void resourceForget(ResourceCloser close, int64_t handle);
bool resourcesListed();

// The graph of `root` is about to leave this thread: what its nodes carry is nobody's until
// `resourceClaim(root)`.
void resourceSend(const ObjHeader *root, const std::vector<const ObjHeader *> &nodes);
void resourceClaim(const ObjHeader *root, Memory *receiver);

// The threads of `owner` died of a panic. Call with no runtime lock held: the closers may park.
void resourceCloseAll(Memory *owner);
// The last thread of `owner` ended normally: what it left open stays open.
void resourceDisown(Memory *owner);

} // namespace saqut::rt
