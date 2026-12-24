// The traced side: the hidden command the engine starts (`<self> __debug-target ...`). It compiles
// the program unoptimized with debug information and runs it. It contains no debugger logic: with
// `--trap` it stops once before `main` so that the engine can read the code that was generated.
#pragma once

namespace saqut::debugger {

inline constexpr const char *kDebuggeeCommand = "__debug-target";

// What the debuggee hands to the engine at its first trap (addresses in the debuggee).
struct DebuggeeInformation {
    const void *jitDescriptor; // __jit_debug_descriptor (the GDB JIT interface)
    const void *panicFunction; // rt_panic
    const void *isolate;       // rt::Isolate
    const void *channelDescriptor;
    const void *mutexDescriptor;
    const void *atomicDescriptor;
    const void *decimalAtomicDescriptor;
};

// True when this process is a debuggee: it ran the program and `code` is the exit code. Every
// executable that uses the engine calls this first thing in `main`.
bool runDebuggeeIfRequested(int argc, char **argv, int &code);

} // namespace saqut::debugger
