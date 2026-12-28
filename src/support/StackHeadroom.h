// Whether the thread is about to run out of stack: the recursive walks over the tree ask before
// going one level deeper, so that a very long expression is a diagnostic and not a crash.
#pragma once

#include <cstddef>
#include <cstdint>
#include <pthread.h>

namespace saqut {

// What is left for the deepest level and the report itself.
inline constexpr std::size_t kStackReserve = 192 * 1024;

inline bool stackNearlyExhausted() {
    static thread_local const std::uintptr_t floor = []() -> std::uintptr_t {
        pthread_attr_t attributes;
        if (pthread_getattr_np(pthread_self(), &attributes) != 0)
            return 0; // unknown: no limit
        void *low = nullptr;
        std::size_t size = 0;
        pthread_attr_getstack(&attributes, &low, &size);
        pthread_attr_destroy(&attributes);
        return reinterpret_cast<std::uintptr_t>(low) + kStackReserve;
    }();
    return reinterpret_cast<std::uintptr_t>(__builtin_frame_address(0)) < floor;
}

} // namespace saqut
