// Child processes (ffi_process.cpp): starting one with pipes on its three streams.
#pragma once

#include <cstdint>
#include <optional>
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

// How a child is started, apart from its program and arguments.
struct SpawnSettings {
    std::optional<std::string> directory;                // none: that of this program
    std::optional<std::vector<std::string>> environment; // "name=value"; none: the program's own
    bool ownGroup = false; // a process group of its own, so that it can be killed with its children
};

// The paths `execvp` would try for a name without `/`, in order, for this `PATH`.
std::vector<std::string> programCandidates(const std::string &name, const std::string &path);

// The value of `PATH` in an environment of "name=value"; what `execvp` uses when it has none.
std::string searchPath(const std::vector<std::string> &environment);

// Starts `arguments[0]` without a shell. A name without `/` is searched in the `PATH` of the
// environment the child gets; relative paths start in the child's directory. 0 or the error.
int spawnChild(std::vector<std::string> &arguments, bool withInput, const SpawnSettings &settings,
               Child &child);

// The exit code of an ended child, 128 + the number of the signal that killed it; reaps it.
int reapChild(pid_t pid);

void closeAndForget(int &descriptor);

// A `channel<byte[]>` (made by std, not used yet) that gives what `descriptor` has to read; it
// owns the descriptor; the number of the source (sources.h). `sample` is an empty `byte[]`, for its
// descriptor of the type.
int64_t readChannelFrom(void *channel, int descriptor, const void *sample);

// The thread that had the `Process` died: our ends of its pipes are closed. The child lives on.
void processAbandon(int64_t id);

} // namespace saqut::rt
