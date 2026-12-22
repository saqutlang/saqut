// Walking the stack of a thread: generated code by its frame pointer chain, native code (runtime,
// libc) by its call frame information. Only frames of generated code are reported.
#pragma once

#include "debugger/NativeFrames.h"
#include "debugger/Symbols.h"

#include <cstdint>
#include <string>
#include <vector>

namespace saqut::debugger {

struct RawFrame {
    const Function *function = nullptr;
    uint64_t pc = 0;           // where the frame goes on (the innermost one: where it stands)
    uint64_t codeAddress = 0;  // the address its source line is looked up with
    uint64_t framePointer = 0; // its rbp
};

struct StackWalk {
    std::vector<RawFrame> frames;          // innermost first
    std::vector<std::string> nativeCalls;  // symbols of the native frames inside the first frame
};

StackWalk walkStack(const TracedProcess &process, const Symbols &symbols, NativeFrames &native,
                    Registers registers, size_t limit = 2000);

} // namespace saqut::debugger
