// The traced side (Debuggee.h).
#include "debugger/Debuggee.h"

#include "debugger/ArchX86.h"
#include "driver/SqtDriver.h"
#include "runtime/handle.h"
#include "runtime/isolate.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

// Defined by the GDB JIT interface support of LLVM.
extern "C" char __jit_debug_descriptor[];

namespace saqut::debugger {

namespace {

DebuggeeInformation gInformation;

void announce() {
    gInformation.jitDescriptor = __jit_debug_descriptor;
    gInformation.panicFunction = reinterpret_cast<const void *>(&rt::rt_panic);
    gInformation.isolate = rt::currentIsolate();
    gInformation.channelDescriptor = &rt::rt_desc_channel;
    gInformation.mutexDescriptor = &rt::rt_desc_mutex;
    gInformation.atomicDescriptor = &rt::rt_desc_atomic;
    gInformation.decimalAtomicDescriptor = &rt::rt_desc_atomic_decimal;
    trapWithInformation(&gInformation);
}

} // namespace

bool runDebuggeeIfRequested(int argc, char **argv, int &code) {
    if (argc < 2 || std::strcmp(argv[1], kDebuggeeCommand) != 0)
        return false;
    int next = 2;
    bool trap = next < argc && std::strcmp(argv[next], "--trap") == 0;
    if (trap)
        ++next;
    if (next >= argc) {
        std::fprintf(stderr, "saqut: %s needs a program\n", kDebuggeeCommand);
        code = 2;
        return true;
    }
    // what the program printed must be visible while it is stopped
    std::setvbuf(stdout, nullptr, _IOLBF, BUFSIZ);
    const char *program = argv[next++];
    std::vector<std::string> arguments(argv + next, argv + argc);
    code = driver::sqtDebugRun(program, arguments, trap ? announce : nullptr);
    std::fflush(stdout);
    return true;
}

} // namespace saqut::debugger
