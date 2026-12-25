// The handles of `extern` blocks (DECISIONS.md K-162, K-164). A saQut handle value is a struct with
// one number; this table holds the C pointer behind it. The entry goes when the handle is closed,
// so a copy of the value, or a second `close()`, finds nothing. A handle with a closer is listed
// with the thread that owns it (resources.h): a panic closes it, a normal end does not.
#pragma once

#include <cstdint>

namespace saqut::rt {

struct ObjHeader;

// The pointer of the open handle behind `value`; false when it is closed.
bool foreignHandlePointer(const ObjHeader *value, int64_t &pointer);
// The call that is about to run ends the handle with this number.
void foreignHandleRetire(int64_t id);
int64_t foreignHandleId(const ObjHeader *value);
// A borrowed handle cannot be ended, by `close()` or by a `closes` function.
bool foreignHandleBorrowed(int64_t id);

} // namespace saqut::rt
