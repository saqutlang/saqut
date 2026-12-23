// Child processes (ffi_process.cpp): starting one with pipes on its three streams.
#pragma once

#include <string>
#include <sys/types.h>
#include <vector>

namespace saqut::rt {

// A started child and our ends of its pipes. Every descriptor is above 2 and `CLOEXEC`; our ends
// are non blocking, the child's are not. `in` is -1 when the child reads `/dev/null`.
struct Child {
    pid_t pid = -1;
    int pidfd = -1;
    int in = -1, out = -1, err = -1;
};

// Starts `arguments[0]`, searched in `PATH`, without a shell; 0 or the error.
int spawnChild(std::vector<std::string> &arguments, bool withInput, Child &child);

// The exit code of an ended child, 128 + the number of the signal that killed it; reaps it.
int reapChild(pid_t pid);

void closeAndForget(int &descriptor);

// A `channel<byte[]>` (made by std, not used yet) that gives what `descriptor` has to read; it
// owns the descriptor. `sample` is an empty `byte[]`, for its descriptor of the type.
void readChannelFrom(void *channel, int descriptor, const void *sample);

} // namespace saqut::rt
