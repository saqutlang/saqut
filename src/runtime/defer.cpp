// `defer` at run time (DECISIONS.md K-189): the generated code lists a body when it reaches the
// `defer` and takes it off on every ordinary way out.
#include "runtime/RuntimeFunctions.h"
#include "runtime/heap.h"
#include "runtime/isolate.h"

namespace saqut::rt {

extern "C" {

using namespace saqut::rt;

void rt_defer_push(RuntimeBound body) {
    stackHeadroom(); // the list may grow, and the thread must not die inside the allocator
    currentThread()->deferred.emplace_back(body.function, body.environment);
}

void rt_defer_pop() { currentThread()->deferred.pop_back(); }

} // extern "C"
} // namespace saqut::rt
