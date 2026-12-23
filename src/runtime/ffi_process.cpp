// The bodies of `pid`, `cwd` and `chdir` of std/process.sqt (DECISIONS.md K-129, K-139).
#include "ForeignPrototypes.h"
#include "runtime/ffi.h"
#include "runtime/heap.h"
#include "runtime/rt.h"

#include <cerrno>
#include <climits>
#include <string>
#include <unistd.h>

namespace saqut::rt {

extern "C" {

int32_t rt_process_pid() { return getpid(); }

// Empty: it failed.
void *rt_process_cwd() {
    stackHeadroom();
    char path[PATH_MAX];
    bool known = getcwd(path, sizeof path) != nullptr;
    setForeignError(known ? 0 : errno);
    return makeString(known ? path : "");
}

bool rt_process_chdir(void *path) {
    stackHeadroom();
    std::string text(stringBytes(path));
    int error = text.find('\0') != std::string::npos ? kErrorZeroByte
                : chdir(text.c_str()) == 0           ? 0
                                                     : errno;
    setForeignError(error);
    return error == 0;
}

} // extern "C"

} // namespace saqut::rt
