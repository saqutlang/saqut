// Who owns what is open (DECISIONS.md K-162): every file, socket or other handle is listed under
// the green threads that may close it, a `Memory` (a thread and its callbacks share one). A panic
// closes what the dead threads own, newest first; a normal end closes nothing.
//
// The list knows no std type: an entry is a number and the function that closes it, so a handle of
// the user's own FFI can be listed the same way. A struct value that "carries" the entry takes it
// along when it is moved: at the send the entry is nobody's, the receiving thread claims it. A std
// entry is carried by the struct the open call returned, not a copy; an FFI one by every struct
// that holds its number.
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
// The same for a handle that its number stands for: any struct of type `desc` that holds it takes
// it along when the thread that owns it moves the struct (FFI handles, K-173/7).
void resourceOwnNumbered(ResourceCloser close, int64_t handle, const TypeDesc *desc);
// The handle has been closed, by whoever: it leaves the list. Nothing when it is not listed.
void resourceForget(ResourceCloser close, int64_t handle);
bool resourcesListed();

// What has just been taken from the system is listed at once, before the thread may park or run
// saQut code again (both can end it); `resourceOwn` with the carrier follows when a std struct
// holds it.
void resourceOpened(ResourceCloser close, int64_t handle);

// Lists a numbered handle for as long as a runtime frame holds it. The frames of a dead thread are
// never unwound, so the entry stays and the panic closes it. Only for numbers that are not used
// again: a descriptor goes into an `AbandonGuard` (abandon.h).
class ResourceHold {
  public:
    ResourceHold(ResourceCloser close, int64_t handle) : close_(close), handle_(handle) {
        resourceOpened(close_, handle_);
    }
    ~ResourceHold() { resourceForget(close_, handle_); }
    ResourceHold(const ResourceHold &) = delete;
    ResourceHold &operator=(const ResourceHold &) = delete;

  private:
    ResourceCloser close_;
    int64_t handle_;
};

// The graph of `root` is about to leave this thread: what its nodes carry is nobody's until
// `resourceClaim(root)`.
void resourceSend(const ObjHeader *root, const std::vector<const ObjHeader *> &nodes);
void resourceClaim(const ObjHeader *root, Memory *receiver);

// The threads of `owner` died of a panic. Call with no runtime lock held: the closers may park.
void resourceCloseAll(Memory *owner);
// The last thread of `owner` ended normally: what it left open stays open.
void resourceDisown(Memory *owner);

} // namespace saqut::rt
