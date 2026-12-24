// The foreign functions of std/terminal.sqt that change or ask about the terminal (DECISIONS.md
// K-153). `isTTY` is in ffi_system.cpp; raw mode itself in terminal_mode.cpp.
#include "ForeignPrototypes.h"
#include "runtime/RuntimeFunctions.h"
#include "runtime/ffi.h"
#include "runtime/heap.h"
#include "runtime/rt.h"
#include "runtime/terminal_mode.h"
#include "support/CompilerMutation.h"

#include <cerrno>
#include <sys/ioctl.h>
#include <unistd.h>

namespace saqut::rt {

extern "C" {

bool rt_terminal_set_raw(int32_t on) {
    stackHeadroom();
    int error = setRawMode(on != 0);
    setForeignError(error);
    return error == 0;
}

// `into` (an empty `int[]`) gets the columns and the rows. 1: no standard stream is a terminal,
// 2: the terminal does not say its size.
int32_t rt_terminal_size(void *into) {
    stackHeadroom();
    for (int descriptor : {STDOUT_FILENO, STDIN_FILENO, STDERR_FILENO}) {
        // mutation 907: only standard output is asked
        if (compilerMutation() == 907 && descriptor != STDOUT_FILENO)
            break;
        if (isatty(descriptor) != 1)
            continue;
        winsize window{};
        if (ioctl(descriptor, TIOCGWINSZ, &window) != 0 || window.ws_col == 0 || window.ws_row == 0)
            return 2;
        auto *array = static_cast<ArrayHeader *>(into);
        rt_array_reserve(into, 2);
        static_cast<int32_t *>(array->data)[0] = window.ws_col;
        static_cast<int32_t *>(array->data)[1] = window.ws_row;
        array->len = 2;
        return 0;
    }
    return 1;
}

} // extern "C"

} // namespace saqut::rt
