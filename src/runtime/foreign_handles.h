// The handles of `extern` blocks (DECISIONS.md K-162, K-164). A saQut handle value is a struct with
// one number; this table holds the C pointer behind it. The entry goes when the handle is closed,
// so a copy of the value, or a second `close()`, finds nothing. A handle with a closer is listed
// with the thread that owns it (resources.h): a panic closes it, a normal end does not. A handle
// that C keeps has no entry: its number carries the pointer.
#pragma once

#include <cstdint>

namespace saqut::rt {

struct ObjHeader;

struct ForeignHandle {
    int64_t id; // what `foreignHandleRetire` takes
    int64_t pointer;
    bool borrowed; // cannot be ended, by `close()` or by a `closes` function
    bool live;     // false when it is closed
};
ForeignHandle foreignHandle(const ObjHeader *value);
// The call that is about to run ends the handle with this number.
void foreignHandleRetire(int64_t id);
int64_t foreignHandleId(const ObjHeader *value);

} // namespace saqut::rt
