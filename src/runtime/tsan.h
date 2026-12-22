// ThreadSanitizer must be told about every switch between green threads and the worker loops: each
// is a "fiber" of its own to it (docs/ADR.md ADR-9/8). Empty unless built with SAQUT_TSAN.
#pragma once

#ifdef SAQUT_TSAN_BUILD
#include <sanitizer/tsan_interface.h>
#endif

namespace saqut::rt {

#ifdef SAQUT_TSAN_BUILD
inline void *tsanNewFiber() { return __tsan_create_fiber(0); }
inline void tsanDeleteFiber(void *fiber) { __tsan_destroy_fiber(fiber); }
inline void *tsanThisFiber() { return __tsan_get_current_fiber(); }
// Called right before the stack switch. It orders the two sides, as one OS thread running them one
// after the other does.
inline void tsanSwitchTo(void *fiber) { __tsan_switch_to_fiber(fiber, 0); }
// Around a lock ThreadSanitizer does not know (`flockfile`): right after taking it, and right
// before giving it back.
inline void tsanLocked(void *lock) { __tsan_acquire(lock); }
inline void tsanUnlocking(void *lock) { __tsan_release(lock); }
#else
inline void *tsanNewFiber() { return nullptr; }
inline void tsanDeleteFiber(void *) {}
inline void *tsanThisFiber() { return nullptr; }
inline void tsanSwitchTo(void *) {}
inline void tsanLocked(void *) {}
inline void tsanUnlocking(void *) {}
#endif

} // namespace saqut::rt
